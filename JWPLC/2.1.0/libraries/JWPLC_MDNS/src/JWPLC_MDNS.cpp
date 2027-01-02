// JWPLC_MDNS: respondedor mDNS mínimo (RFC 6762) para el W5500.
//
// Escucha 224.0.0.251:5353 con un socket UDP multicast del W5500 y responde las preguntas A (y ANY)
// por "<nombre>.local" con la IP del cable. Al abrir el socket anuncia el nombre dos veces. Por WiFi
// delega en ESPmDNS a través del enganche de JWPLC_WiFi (solo si el sketch lo incluye).
#include "JWPLC_MDNS.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>

JWPLC_MDNSClass JWPLC_MDNS;

// Definidos en JWPLC_WiFi.cpp (débiles: sin WiFi quedan en nulo).
bool jwplc_red_wifi_mdns_begin(const char *name) __attribute__((weak));
void jwplc_red_wifi_mdns_end() __attribute__((weak));

namespace
{
const uint16_t MDNS_PORT = 5353;
const uint32_t TTL = 120;

bool validName(const char *n)
{
    const size_t l = n != nullptr ? strlen(n) : 0;
    if (l == 0 || l > 32 || n[0] == '-' || n[l - 1] == '-')
        return false;
    for (size_t i = 0; i < l; i++)
        if (!isalnum((unsigned char)n[i]) && n[i] != '-')
            return false;
    return true;
}
} // namespace

struct JWPLC_MDNSState
{
    char name[33] = "";
    EthernetUDP udp;
    bool open = false;
    bool wifiStarted = false;
    uint8_t announce = 0;
    uint32_t announceAt = 0;
    TaskHandle_t task = nullptr;
    volatile bool running = false;
    volatile uint32_t answers = 0;
    uint8_t pkt[512];
};

namespace
{
// Lee un nombre DNS (con punteros de compresión) en "a.b.c". Devuelve la posición tras el nombre.
int readName(const uint8_t *p, int len, int pos, char *out, size_t size)
{
    size_t n = 0;
    int after = -1;
    for (uint8_t jumps = 0; pos < len && jumps < 16;)
    {
        const uint8_t l = p[pos];
        if (l == 0)
        {
            if (after < 0)
                after = pos + 1;
            break;
        }
        if ((l & 0xC0) == 0xC0)
        {
            if (pos + 1 >= len)
                return -1;
            if (after < 0)
                after = pos + 2;
            pos = ((l & 0x3F) << 8) | p[pos + 1];
            jumps++;
            continue;
        }
        if (pos + 1 + l > len)
            return -1;
        if (n > 0 && n < size - 1)
            out[n++] = '.';
        for (uint8_t i = 0; i < l && n < size - 1; i++)
            out[n++] = (char)p[pos + 1 + i];
        pos += 1 + l;
    }
    out[n] = '\0';
    return after;
}

size_t putName(uint8_t *p, const char *name)
{
    size_t n = 0;
    const size_t l = strlen(name);
    p[n++] = (uint8_t)l;
    memcpy(p + n, name, l);
    n += l;
    p[n++] = 5;
    memcpy(p + n, "local", 5);
    n += 5;
    p[n++] = 0;
    return n;
}

// Respuesta A. legacy: consulta desde un puerto distinto de 5353 (respuesta unicast con el id y la
// pregunta, como pide la RFC 6762 §6.7).
void sendAnswer(JWPLC_MDNSState *s, IPAddress to, uint16_t port, uint16_t id, bool legacy)
{
    const IPAddress ip = JWPLC_Ethernet.localIP();
    uint8_t out[128];
    size_t n = 0;
    out[n++] = legacy ? (uint8_t)(id >> 8) : 0;
    out[n++] = legacy ? (uint8_t)(id & 0xFF) : 0;
    out[n++] = 0x84; // respuesta, autoritativa
    out[n++] = 0x00;
    out[n++] = 0;
    out[n++] = legacy ? 1 : 0; // preguntas
    out[n++] = 0;
    out[n++] = 1; // respuestas
    out[n++] = 0;
    out[n++] = 0;
    out[n++] = 0;
    out[n++] = 0;
    if (legacy)
    {
        n += putName(out + n, s->name);
        out[n++] = 0;
        out[n++] = 1; // A
        out[n++] = 0;
        out[n++] = 1; // IN
    }
    n += putName(out + n, s->name);
    out[n++] = 0;
    out[n++] = 1; // A
    out[n++] = legacy ? 0x00 : 0x80; // «cache flush» solo en multicast
    out[n++] = 1;
    const uint32_t ttl = legacy ? 10 : TTL;
    out[n++] = (uint8_t)(ttl >> 24);
    out[n++] = (uint8_t)(ttl >> 16);
    out[n++] = (uint8_t)(ttl >> 8);
    out[n++] = (uint8_t)ttl;
    out[n++] = 0;
    out[n++] = 4;
    for (uint8_t i = 0; i < 4; i++)
        out[n++] = ip[i];
    if (s->udp.beginPacket(to, port))
    {
        s->udp.write(out, n);
        s->udp.endPacket();
    }
}

void handlePacket(JWPLC_MDNSState *s, int len)
{
    if (len < 12)
        return;
    const uint8_t *p = s->pkt;
    if (p[2] & 0x80) // es una respuesta, no una pregunta
        return;
    const uint16_t id = (uint16_t)((p[0] << 8) | p[1]);
    const uint16_t qd = (uint16_t)((p[4] << 8) | p[5]);
    char want[48];
    snprintf(want, sizeof(want), "%s.local", s->name);
    int pos = 12;
    for (uint16_t q = 0; q < qd && pos > 0 && pos < len; q++)
    {
        char name[96];
        pos = readName(p, len, pos, name, sizeof(name));
        if (pos < 0 || pos + 4 > len)
            return;
        const uint16_t type = (uint16_t)((p[pos] << 8) | p[pos + 1]);
        const bool unicast = (p[pos + 2] & 0x80) != 0; // bit QU
        pos += 4;
        if (strcasecmp(name, want) != 0 || (type != 1 && type != 255))
            continue;
        const uint16_t fromPort = s->udp.remotePort();
        const bool legacy = fromPort != MDNS_PORT;
        if (legacy || unicast)
            sendAnswer(s, s->udp.remoteIP(), fromPort, id, legacy);
        else
            sendAnswer(s, IPAddress(224, 0, 0, 251), MDNS_PORT, 0, false);
        s->answers = s->answers + 1;
        return;
    }
}

void mdnsTask(void *arg)
{
    JWPLC_MDNSState *s = static_cast<JWPLC_MDNSState *>(arg);
    while (s->running)
    {
        // Por WiFi: ESPmDNS (una vez que hay WiFi).
        if (!s->wifiStarted && jwplc_red_wifi_mdns_begin != nullptr && JWPLC_Red.wifiReady())
            s->wifiStarted = jwplc_red_wifi_mdns_begin(s->name);

        // Por cable: socket multicast mientras el cable tenga IP.
        const bool cable = JWPLC_Red.ethernetReady() && JWPLC_Red.mode() != RED_MODE_WIFI;
        if (cable && !s->open)
        {
            s->open = s->udp.beginMulticast(IPAddress(224, 0, 0, 251), MDNS_PORT) == 1;
            if (s->open)
            {
                s->announce = 2;
                s->announceAt = millis();
            }
        }
        else if (!cable && s->open)
        {
            s->udp.stop();
            s->open = false;
        }

        if (s->open)
        {
            if (s->announce > 0 && (int32_t)(millis() - s->announceAt) >= 0)
            {
                sendAnswer(s, IPAddress(224, 0, 0, 251), MDNS_PORT, 0, false);
                s->announce--;
                s->announceAt = millis() + 1000;
            }
            const int len = s->udp.parsePacket();
            if (len > 0)
            {
                const int got = s->udp.read(s->pkt, len < (int)sizeof(s->pkt) ? len : (int)sizeof(s->pkt));
                if (got > 0)
                    handlePacket(s, got);
                continue;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    if (s->open)
        s->udp.stop();
    s->open = false;
    if (s->wifiStarted && jwplc_red_wifi_mdns_end != nullptr)
        jwplc_red_wifi_mdns_end();
    s->wifiStarted = false;
    s->task = nullptr;
    vTaskDelete(nullptr);
}
} // namespace

bool JWPLC_MDNSClass::begin(const char name[])
{
    if (!validName(name))
        return false;
    if (state_ == nullptr)
        state_ = new JWPLC_MDNSState();
    JWPLC_MDNSState *s = state_;
    if (s->task != nullptr)
        return strcasecmp(s->name, name) == 0; // ya corre (cambiar el nombre: end() y begin())
    strncpy(s->name, name, sizeof(s->name) - 1);
    for (char *c = s->name; *c; c++)
        *c = (char)tolower((unsigned char)*c);
    s->answers = 0;
    s->running = true;
    return xTaskCreatePinnedToCore(mdnsTask, "jwplc_mdns", 3072, s, 1, &s->task, JWPLC_NETWORK_CORE) == pdPASS;
}

bool JWPLC_MDNSClass::begin(const String &name)
{
    return begin(name.c_str());
}

void JWPLC_MDNSClass::end()
{
    if (state_ != nullptr)
        state_->running = false;
}

String JWPLC_MDNSClass::hostname()
{
    if (state_ == nullptr || state_->name[0] == '\0')
        return String();
    return String(state_->name) + ".local";
}

bool JWPLC_MDNSClass::isRunning()
{
    return state_ != nullptr && state_->running && state_->task != nullptr;
}

uint32_t JWPLC_MDNSClass::answerCount()
{
    return state_ != nullptr ? state_->answers : 0;
}
