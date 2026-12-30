// JWPLC_MQTT: cliente MQTT 3.1.1 (QoS 0) en una tarea aparte.
//
// El loop solo pone mensajes en la cola de salida y toma de la de entrada, bajo un mutex corto.
// La tarea conecta (TCP o TLS por JWPLC_Red), manda CONNECT, espera CONNACK, se suscribe, vacía la
// cola, lee lo que llega y responde el keepalive. Si algo falla cierra y reintenta con espera
// creciente (2 s → 30 s).
#include "JWPLC_MQTT.h"

#include <JWPLC_TLS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <string.h>

JWPLC_MQTTClass JWPLC_MQTT;

namespace
{
const uint8_t OUT_QUEUE = 16;
const uint8_t IN_QUEUE = 8;
const size_t TOPIC_MAX = 96;    // con el '\0'
const size_t PAYLOAD_MAX = 256; // con el '\0'
const size_t PACKET_MAX = 512;
const uint32_t CONNACK_TIMEOUT_MS = 5000;
const uint32_t PACKET_TIMEOUT_MS = 3000;
const uint32_t RETRY_MIN_MS = 2000;
const uint32_t RETRY_MAX_MS = 30000;

struct Msg
{
    char topic[TOPIC_MAX];
    char payload[PAYLOAD_MAX];
    uint16_t len;
    bool retain;
};

void copyText(char *dst, size_t size, const char *src)
{
    if (src == nullptr)
        src = "";
    strncpy(dst, src, size - 1);
    dst[size - 1] = '\0';
}
} // namespace

struct JWPLC_MQTTState
{
    SemaphoreHandle_t lock = nullptr;

    char host[64] = "";
    uint16_t port = 1883;
    bool tls = false;
    char user[48] = "";
    char pass[64] = "";
    char clientId[40] = "";
    char willTopic[TOPIC_MAX] = "";
    char willOffline[32] = "offline";
    char willOnline[32] = "online";
    uint16_t keepAlive = 30;

    char subs[MQTT_MAX_SUBSCRIPTIONS][TOPIC_MAX];
    uint8_t subCount = 0;
    uint8_t subsSent = 0; // cuántas ya se mandaron en esta conexión

    Msg out[OUT_QUEUE];
    uint8_t outHead = 0, outCount = 0;
    Msg in[IN_QUEUE];
    uint8_t inHead = 0, inCount = 0;
    Msg current; // el último que entregó received()

    uint8_t packet[PACKET_MAX];
    JWPLC_TLSClient tlsClient;
    JWPLC_RedClient tcpClient;
    Client *c = nullptr;
    bool connected = false;
    uint16_t packetId = 1;
    uint32_t lastSentMs = 0;
    uint32_t lastRecvMs = 0;
    bool pingWaiting = false;
    uint32_t pingAt = 0;

    TaskHandle_t task = nullptr;
    volatile bool running = false;
    volatile uint8_t status = MQTT_OFF;
    volatile uint32_t sent = 0, received = 0, dropped = 0;

    void take() { xSemaphoreTake(lock, portMAX_DELAY); }
    void give() { xSemaphoreGive(lock); }
};

namespace
{
size_t putLength(uint8_t *p, size_t len)
{
    size_t n = 0;
    do
    {
        uint8_t b = len % 128;
        len /= 128;
        if (len)
            b |= 0x80;
        p[n++] = b;
    } while (len && n < 4);
    return n;
}

size_t putString(uint8_t *p, const char *s, size_t len)
{
    p[0] = (uint8_t)(len >> 8);
    p[1] = (uint8_t)(len & 0xFF);
    memcpy(p + 2, s, len);
    return len + 2;
}

// Arma y manda un paquete: cabecera fija + cuerpo ya escrito en body[0..bodyLen).
bool sendPacket(JWPLC_MQTTState *s, uint8_t type, const uint8_t *body, size_t bodyLen)
{
    uint8_t head[5];
    head[0] = type;
    const size_t h = 1 + putLength(head + 1, bodyLen);
    // Un solo write cuando cabe (un segmento TCP por mensaje).
    static uint8_t frame[PACKET_MAX + 5];
    bool ok;
    if (h + bodyLen <= sizeof(frame))
    {
        memcpy(frame, head, h);
        memcpy(frame + h, body, bodyLen);
        ok = s->c->write(frame, h + bodyLen) == h + bodyLen;
    }
    else
        ok = s->c->write(head, h) == h && s->c->write(body, bodyLen) == bodyLen;
    if (ok)
        s->lastSentMs = millis();
    return ok;
}

int readByte(JWPLC_MQTTState *s, uint32_t timeoutMs)
{
    const uint32_t t0 = millis();
    while (millis() - t0 < timeoutMs)
    {
        if (s->c->available() > 0)
            return s->c->read();
        if (!s->c->connected())
            return -1;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return -1;
}

// Lee un paquete entero. Devuelve el primer byte (tipo y banderas) o -1; el cuerpo queda en
// s->packet (si es más largo que PACKET_MAX, se descarta y bodyLen = 0).
int readPacket(JWPLC_MQTTState *s, size_t &bodyLen, uint32_t firstTimeoutMs)
{
    const int type = readByte(s, firstTimeoutMs);
    if (type < 0)
        return -1;
    size_t len = 0, mult = 1;
    for (uint8_t i = 0; i < 4; i++)
    {
        const int b = readByte(s, PACKET_TIMEOUT_MS);
        if (b < 0)
            return -1;
        len += (size_t)(b & 0x7F) * mult;
        mult *= 128;
        if (!(b & 0x80))
            break;
    }
    const bool fits = len <= PACKET_MAX;
    for (size_t i = 0; i < len; i++)
    {
        const int b = readByte(s, PACKET_TIMEOUT_MS);
        if (b < 0)
            return -1;
        if (fits)
            s->packet[i] = (uint8_t)b;
    }
    bodyLen = fits ? len : 0;
    s->lastRecvMs = millis();
    return type;
}

void disconnect(JWPLC_MQTTState *s, bool polite)
{
    if (s->c != nullptr)
    {
        if (polite && s->connected)
        {
            const uint8_t bye[2] = {0xE0, 0x00};
            s->c->write(bye, 2);
        }
        s->c->stop();
    }
    s->connected = false;
    s->pingWaiting = false;
}

bool sendSubscribe(JWPLC_MQTTState *s, const char *topic)
{
    uint8_t body[TOPIC_MAX + 8];
    const uint16_t id = s->packetId++;
    if (s->packetId == 0)
        s->packetId = 1;
    size_t n = 0;
    body[n++] = (uint8_t)(id >> 8);
    body[n++] = (uint8_t)(id & 0xFF);
    n += putString(body + n, topic, strlen(topic));
    body[n++] = 0; // QoS 0
    return sendPacket(s, 0x82, body, n);
}

bool sendPublish(JWPLC_MQTTState *s, const char *topic, const char *payload, size_t len, bool retain)
{
    const size_t tl = strlen(topic);
    if (tl + 2 + len > PACKET_MAX)
        return true; // no cabe: se descarta sin cortar la conexión
    size_t n = putString(s->packet, topic, tl);
    memcpy(s->packet + n, payload, len);
    n += len;
    return sendPacket(s, retain ? 0x31 : 0x30, s->packet, n);
}

bool connectBroker(JWPLC_MQTTState *s)
{
    char host[64];
    uint16_t port;
    bool tls;
    s->take();
    memcpy(host, s->host, sizeof(host));
    port = s->port;
    tls = s->tls;
    s->give();
    s->c = tls ? (Client *)&s->tlsClient : (Client *)&s->tcpClient;
    if (!s->c->connect(host, port))
    {
        if (tls && s->tlsClient.lastError() != TLS_ERROR_NO_NETWORK)
            s->status = MQTT_TLS_ERROR;
        else
            s->status = MQTT_NO_NETWORK;
        return false;
    }

    // CONNECT
    uint8_t *b = s->packet;
    size_t n = putString(b, "MQTT", 4);
    b[n++] = 4; // MQTT 3.1.1
    uint8_t flags = 0x02; // sesión limpia
    const bool will = s->willTopic[0] != '\0';
    const bool hasUser = s->user[0] != '\0';
    const bool hasPass = hasUser && s->pass[0] != '\0';
    if (will)
        flags |= 0x04 | 0x20; // último deseo, retenido, QoS 0
    if (hasUser)
        flags |= 0x80;
    if (hasPass)
        flags |= 0x40;
    b[n++] = flags;
    b[n++] = (uint8_t)(s->keepAlive >> 8);
    b[n++] = (uint8_t)(s->keepAlive & 0xFF);
    n += putString(b + n, s->clientId, strlen(s->clientId));
    if (will)
    {
        n += putString(b + n, s->willTopic, strlen(s->willTopic));
        n += putString(b + n, s->willOffline, strlen(s->willOffline));
    }
    if (hasUser)
        n += putString(b + n, s->user, strlen(s->user));
    if (hasPass)
        n += putString(b + n, s->pass, strlen(s->pass));
    if (!sendPacket(s, 0x10, b, n))
    {
        disconnect(s, false);
        s->status = MQTT_NO_NETWORK;
        return false;
    }

    size_t len = 0;
    const int type = readPacket(s, len, CONNACK_TIMEOUT_MS);
    if (type != 0x20 || len < 2)
    {
        disconnect(s, false);
        s->status = MQTT_NO_NETWORK;
        return false;
    }
    if (s->packet[1] != 0)
    {
        // 1 versión, 2 id rechazado, 3 servidor no disponible, 4 usuario/clave, 5 no autorizado.
        disconnect(s, false);
        s->status = s->packet[1] == 3 ? MQTT_NO_NETWORK : MQTT_REFUSED;
        return false;
    }
    s->connected = true;
    s->pingWaiting = false;
    s->subsSent = 0;
    s->status = MQTT_CONNECTED;
    if (will && s->willOnline[0] != '\0')
        sendPublish(s, s->willTopic, s->willOnline, strlen(s->willOnline), true);
    return true;
}

void handleIncoming(JWPLC_MQTTState *s, int type, size_t len)
{
    const uint8_t kind = (uint8_t)type & 0xF0;
    if (kind == 0xD0) // PINGRESP
    {
        s->pingWaiting = false;
        return;
    }
    if (kind != 0x30 || len < 2) // solo nos interesa PUBLISH (SUBACK y demás se ignoran)
        return;
    const uint8_t qos = ((uint8_t)type >> 1) & 0x03;
    const size_t tl = ((size_t)s->packet[0] << 8) | s->packet[1];
    size_t pos = 2 + tl;
    if (pos > len)
        return;
    uint16_t id = 0;
    if (qos > 0)
    {
        if (pos + 2 > len)
            return;
        id = (uint16_t)((s->packet[pos] << 8) | s->packet[pos + 1]);
        pos += 2;
    }
    Msg m;
    const size_t tcopy = tl < TOPIC_MAX - 1 ? tl : TOPIC_MAX - 1;
    memcpy(m.topic, s->packet + 2, tcopy);
    m.topic[tcopy] = '\0';
    size_t plen = len - pos;
    if (plen > PAYLOAD_MAX - 1)
        plen = PAYLOAD_MAX - 1;
    memcpy(m.payload, s->packet + pos, plen);
    m.payload[plen] = '\0';
    m.len = (uint16_t)plen;
    m.retain = (type & 0x01) != 0;

    s->take();
    if (s->inCount == IN_QUEUE)
    {
        s->inHead = (s->inHead + 1) % IN_QUEUE;
        s->inCount--;
        s->dropped = s->dropped + 1;
    }
    s->in[(s->inHead + s->inCount) % IN_QUEUE] = m;
    s->inCount++;
    s->received = s->received + 1;
    s->give();

    if (qos == 1) // PUBACK (por si el broker manda QoS 1 aunque pedimos 0)
    {
        const uint8_t ack[2] = {(uint8_t)(id >> 8), (uint8_t)(id & 0xFF)};
        sendPacket(s, 0x40, ack, 2);
    }
}

void mqttTask(void *arg)
{
    JWPLC_MQTTState *s = static_cast<JWPLC_MQTTState *>(arg);
    uint32_t retryMs = RETRY_MIN_MS;
    uint32_t nextTry = 0;
    Msg m;
    while (s->running)
    {
        if (!s->connected)
        {
            if (!JWPLC_Red.isReady())
            {
                s->status = MQTT_NO_NETWORK;
                vTaskDelay(pdMS_TO_TICKS(500));
                continue;
            }
            if ((int32_t)(millis() - nextTry) < 0)
            {
                vTaskDelay(pdMS_TO_TICKS(100));
                continue;
            }
            if (s->status != MQTT_REFUSED && s->status != MQTT_TLS_ERROR)
                s->status = MQTT_CONNECTING;
            if (!connectBroker(s))
            {
                nextTry = millis() + retryMs;
                retryMs = retryMs * 2 > RETRY_MAX_MS ? RETRY_MAX_MS : retryMs * 2;
                continue;
            }
            retryMs = RETRY_MIN_MS;
        }

        bool ok = true;

        // Suscripciones pendientes (todas al conectar; las nuevas apenas se piden).
        while (ok && s->running)
        {
            char topic[TOPIC_MAX];
            s->take();
            const bool pending = s->subsSent < s->subCount;
            if (pending)
                memcpy(topic, s->subs[s->subsSent], TOPIC_MAX);
            s->give();
            if (!pending)
                break;
            ok = sendSubscribe(s, topic);
            if (ok)
                s->subsSent++;
        }

        // Cola de salida.
        while (ok && s->running)
        {
            s->take();
            const bool has = s->outCount > 0;
            if (has)
            {
                m = s->out[s->outHead];
                s->outHead = (s->outHead + 1) % OUT_QUEUE;
                s->outCount--;
            }
            s->give();
            if (!has)
                break;
            ok = sendPublish(s, m.topic, m.payload, m.len, m.retain);
            if (ok)
                s->sent = s->sent + 1;
        }

        // Lo que llegó.
        uint8_t reads = 0;
        while (ok && s->c->available() > 0 && reads++ < 8)
        {
            size_t len = 0;
            const int type = readPacket(s, len, PACKET_TIMEOUT_MS);
            if (type < 0)
            {
                ok = false;
                break;
            }
            handleIncoming(s, type, len);
        }

        // Keepalive: ping a la mitad del plazo sin tráfico; sin respuesta en el plazo, reconecta.
        const uint32_t now = millis();
        const uint32_t ka = (uint32_t)s->keepAlive * 1000UL;
        if (ok && !s->pingWaiting && now - s->lastSentMs >= ka / 2)
        {
            const uint8_t none = 0;
            ok = sendPacket(s, 0xC0, &none, 0);
            s->pingWaiting = true;
            s->pingAt = now;
        }
        if (ok && s->pingWaiting && now - s->pingAt > ka)
            ok = false;
        if (ok && !s->c->connected())
            ok = false;

        if (!ok)
        {
            disconnect(s, false);
            s->status = MQTT_CONNECTING;
            nextTry = millis() + RETRY_MIN_MS;
            continue;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    disconnect(s, true);
    s->status = MQTT_OFF;
    s->task = nullptr;
    vTaskDelete(nullptr);
}

bool queuePublish(JWPLC_MQTTState *s, const char *topic, const char *payload, size_t len, bool retain)
{
    if (topic == nullptr || topic[0] == '\0' || strlen(topic) >= TOPIC_MAX)
        return false;
    if (len >= PAYLOAD_MAX)
        len = PAYLOAD_MAX - 1;
    s->take();
    if (s->outCount == OUT_QUEUE)
    {
        s->outHead = (s->outHead + 1) % OUT_QUEUE;
        s->outCount--;
        s->dropped = s->dropped + 1;
    }
    Msg &m = s->out[(s->outHead + s->outCount) % OUT_QUEUE];
    copyText(m.topic, TOPIC_MAX, topic);
    memcpy(m.payload, payload, len);
    m.payload[len] = '\0';
    m.len = (uint16_t)len;
    m.retain = retain;
    s->outCount++;
    s->give();
    return true;
}
} // namespace

JWPLC_MQTTState *JWPLC_MQTTClass::st()
{
    if (state_ == nullptr)
    {
        state_ = new JWPLC_MQTTState();
        state_->lock = xSemaphoreCreateMutex();
        state_->current.topic[0] = '\0';
        state_->current.payload[0] = '\0';
        state_->current.len = 0;
        // Id por defecto: jwplc- y los 6 últimos dígitos de la MAC (único por equipo).
        const uint64_t mac = ESP.getEfuseMac();
        snprintf(state_->clientId, sizeof(state_->clientId), "jwplc-%02x%02x%02x", (unsigned)((mac >> 24) & 0xFF),
                 (unsigned)((mac >> 32) & 0xFF), (unsigned)((mac >> 40) & 0xFF));
    }
    return state_;
}

void JWPLC_MQTTClass::setServer(const char host[], uint16_t port, bool tls)
{
    JWPLC_MQTTState *s = st();
    s->take();
    copyText(s->host, sizeof(s->host), host);
    s->port = port;
    s->tls = tls;
    s->give();
}

void JWPLC_MQTTClass::setCredentials(const char user[], const char password[])
{
    JWPLC_MQTTState *s = st();
    s->take();
    copyText(s->user, sizeof(s->user), user);
    copyText(s->pass, sizeof(s->pass), password);
    s->give();
}

void JWPLC_MQTTClass::setClientId(const char id[])
{
    if (id == nullptr || id[0] == '\0')
        return;
    JWPLC_MQTTState *s = st();
    s->take();
    copyText(s->clientId, sizeof(s->clientId), id);
    s->give();
}

void JWPLC_MQTTClass::setWill(const char topic[], const char offlineMessage[], const char onlineMessage[])
{
    JWPLC_MQTTState *s = st();
    s->take();
    copyText(s->willTopic, sizeof(s->willTopic), topic);
    copyText(s->willOffline, sizeof(s->willOffline), offlineMessage);
    copyText(s->willOnline, sizeof(s->willOnline), onlineMessage);
    s->give();
}

void JWPLC_MQTTClass::setKeepAlive(uint16_t seconds)
{
    if (seconds < 5)
        seconds = 5;
    if (seconds > 300)
        seconds = 300;
    st()->keepAlive = seconds;
}

void JWPLC_MQTTClass::setCACert(const char pem[])
{
    st()->tlsClient.setCACert(pem);
}

void JWPLC_MQTTClass::setInsecure()
{
    st()->tlsClient.setInsecure();
}

bool JWPLC_MQTTClass::subscribe(const char topic[])
{
    if (topic == nullptr || topic[0] == '\0' || strlen(topic) >= TOPIC_MAX)
        return false;
    JWPLC_MQTTState *s = st();
    s->take();
    bool ok = s->subCount < MQTT_MAX_SUBSCRIPTIONS;
    for (uint8_t i = 0; i < s->subCount; i++)
        if (strcmp(s->subs[i], topic) == 0)
            ok = false; // ya estaba
    if (ok)
        copyText(s->subs[s->subCount++], TOPIC_MAX, topic);
    s->give();
    return ok;
}

bool JWPLC_MQTTClass::subscribe(const String &topic)
{
    return subscribe(topic.c_str());
}

void JWPLC_MQTTClass::begin()
{
    JWPLC_MQTTState *s = st();
    if (s->host[0] == '\0' || s->task != nullptr)
        return;
    s->running = true;
    s->status = MQTT_CONNECTING;
    xTaskCreatePinnedToCore(mqttTask, "jwplc_mqtt", 8192, s, 1, &s->task, JWPLC_NETWORK_CORE);
}

void JWPLC_MQTTClass::end()
{
    if (state_ != nullptr)
        state_->running = false;
}

bool JWPLC_MQTTClass::publish(const char topic[], const char message[], bool retain)
{
    if (message == nullptr)
        message = "";
    return queuePublish(st(), topic, message, strlen(message), retain);
}

bool JWPLC_MQTTClass::publish(const char topic[], const String &message, bool retain)
{
    return queuePublish(st(), topic, message.c_str(), message.length(), retain);
}

bool JWPLC_MQTTClass::publish(const char topic[], float value, uint8_t decimals, bool retain)
{
    return publish(topic, (double)value, decimals, retain);
}

bool JWPLC_MQTTClass::publish(const char topic[], double value, uint8_t decimals, bool retain)
{
    char t[32];
    snprintf(t, sizeof(t), "%.*f", (int)(decimals > 6 ? 6 : decimals), value);
    return queuePublish(st(), topic, t, strlen(t), retain);
}

bool JWPLC_MQTTClass::publish(const char topic[], int value, bool retain)
{
    return publish(topic, (long)value, retain);
}

bool JWPLC_MQTTClass::publish(const char topic[], long value, bool retain)
{
    char t[16];
    snprintf(t, sizeof(t), "%ld", value);
    return queuePublish(st(), topic, t, strlen(t), retain);
}

bool JWPLC_MQTTClass::publish(const char topic[], unsigned int value, bool retain)
{
    return publish(topic, (unsigned long)value, retain);
}

bool JWPLC_MQTTClass::publish(const char topic[], unsigned long value, bool retain)
{
    char t[16];
    snprintf(t, sizeof(t), "%lu", value);
    return queuePublish(st(), topic, t, strlen(t), retain);
}

bool JWPLC_MQTTClass::publish(const char topic[], bool value, bool retain)
{
    return queuePublish(st(), topic, value ? "1" : "0", 1, retain);
}

bool JWPLC_MQTTClass::received()
{
    JWPLC_MQTTState *s = state_;
    if (s == nullptr)
        return false;
    s->take();
    const bool has = s->inCount > 0;
    if (has)
    {
        s->current = s->in[s->inHead];
        s->inHead = (s->inHead + 1) % IN_QUEUE;
        s->inCount--;
    }
    s->give();
    return has;
}

String JWPLC_MQTTClass::topic()
{
    return state_ != nullptr ? String(state_->current.topic) : String();
}

String JWPLC_MQTTClass::message()
{
    return state_ != nullptr ? String(state_->current.payload) : String();
}

float JWPLC_MQTTClass::messageFloat()
{
    return state_ != nullptr ? (float)atof(state_->current.payload) : 0.0f;
}

long JWPLC_MQTTClass::messageInt()
{
    return state_ != nullptr ? atol(state_->current.payload) : 0;
}

uint8_t JWPLC_MQTTClass::status()
{
    return state_ != nullptr ? state_->status : MQTT_OFF;
}

const char *JWPLC_MQTTClass::statusString()
{
    switch (status())
    {
    case MQTT_CONNECTING:
        return "CONECTANDO";
    case MQTT_CONNECTED:
        return "CONECTADO";
    case MQTT_NO_NETWORK:
        return "SIN RED";
    case MQTT_REFUSED:
        return "RECHAZADO";
    case MQTT_TLS_ERROR:
        return "ERROR TLS";
    default:
        return "APAGADO";
    }
}

bool JWPLC_MQTTClass::isConnected()
{
    return status() == MQTT_CONNECTED;
}

uint32_t JWPLC_MQTTClass::sentCount()
{
    return state_ != nullptr ? state_->sent : 0;
}

uint32_t JWPLC_MQTTClass::receivedCount()
{
    return state_ != nullptr ? state_->received : 0;
}

uint32_t JWPLC_MQTTClass::droppedCount()
{
    return state_ != nullptr ? state_->dropped : 0;
}
