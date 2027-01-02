// JWPLC_OTA: busca, descarga a la microSD y pide a la recuperación que instale (doc A22_8).
//
// Todo lo que espera a la red o a la microSD va en la tarea «jwplc_ota»; el sketch solo lee el estado. El programa
// nunca escribe su propia partición: deja el archivo y el registro JWPLC_OtaRecord, y la recuperación hace el resto.
#include "JWPLC_OTA.h"

#include <JWPLC_GlobalPeripherals.h>
#include <JWPLC_OtaRecord.h>
#include <JWPLC_TLS.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#if !defined(JWSIM)
#include <esp_image_format.h>
#include <mbedtls/pk.h>
#endif

#include "JWPLC_OTA_Manifest.h"
#include "JWPLC_OTA_Sha256.h"

using namespace jwota;

JWPLC_OTAClass JWPLC_OTA;

namespace
{
#if defined(JWPLC_BASIC_V3)
const char BOARD[] = "v3";
#else
const char BOARD[] = "v2";
#endif
const uint32_t CONFIRM_MS = 30000;       // un programa nuevo se da por bueno a los 30 s
const uint32_t FIRST_CHECK_MS = 10000;   // primera búsqueda: 10 s después de tener red
const uint32_t RETRY_MS = 5 * 60000;     // tras un fallo de red o de descarga
const uint32_t IDLE_TIMEOUT_MS = 15000;  // sin recibir nada
const uint8_t DOWNLOAD_TRIES = 3;
const uint8_t MAX_REDIRECTS = 3;
const size_t CHUNK = 4096;

bool loadRecord(Record &r)
{
    Preferences nvs;
    if (!nvs.begin(JWPLC_OTA_NVS_NAMESPACE, true))
        return false;
    const bool ok = nvs.isKey(JWPLC_OTA_NVS_KEY) && nvs.getBytesLength(JWPLC_OTA_NVS_KEY) == sizeof(r) &&
                    nvs.getBytes(JWPLC_OTA_NVS_KEY, &r, sizeof(r)) == sizeof(r) && r.magic == OTA_RECORD_MAGIC;
    nvs.end();
    if (!ok)
        memset(&r, 0, sizeof(r));
    r.version[sizeof(r.version) - 1] = '\0';
    return ok;
}

bool saveRecord(const Record &r)
{
    Preferences nvs;
    if (!nvs.begin(JWPLC_OTA_NVS_NAMESPACE, false))
        return false;
    const bool ok = nvs.putBytes(JWPLC_OTA_NVS_KEY, &r, sizeof(r)) == sizeof(r);
    nvs.end();
    return ok;
}

// Confirma el programa a los 30 s: hasta entonces, un reinicio hace que el arrancador lo descarte.
void confirmTask(void *)
{
    vTaskDelay(pdMS_TO_TICKS(CONFIRM_MS));
#if !defined(JWSIM)
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY)
        esp_ota_mark_app_valid_cancel_rollback();
#endif
    Record r;
    if (loadRecord(r) && (r.stage == STAGE_TRIAL || (r.boot != 0 && r.stage != STAGE_REQUESTED)))
    {
        if (r.stage == STAGE_TRIAL)
            r.stage = STAGE_DONE;
        r.boot = 0;
        saveRecord(r);
    }
    vTaskDelete(nullptr);
}

void startConfirm()
{
    static bool started = false;
    if (started)
        return;
    started = xTaskCreatePinnedToCore(confirmTask, "jwplc_ota_ok", 4096, nullptr, 1, nullptr, JWPLC_NETWORK_CORE) == pdPASS;
}

// JWPLCFile devuelve 0 si no consigue el bus: se reintenta un rato antes de dar la microSD por fallada.
size_t fileWrite(JWPLCFile &f, const uint8_t *data, size_t len)
{
    size_t done = 0;
    for (uint8_t tries = 0; done < len && tries < 40;)
    {
        const size_t w = f.write(data + done, len - done);
        if (w == 0)
        {
            tries++;
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        done += w;
    }
    return done;
}

size_t fileRead(JWPLCFile &f, uint8_t *out, size_t len)
{
    size_t done = 0;
    for (uint8_t tries = 0; done < len && tries < 40;)
    {
        const size_t r = f.read(out + done, len - done);
        if (r == 0)
        {
            tries++;
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        done += r;
    }
    return done;
}

bool isForThisChip(const uint8_t *image)
{
#if defined(JWSIM)
    (void)image;
    return true;
#else
    return image[0] == ESP_IMAGE_HEADER_MAGIC && (uint16_t)(image[12] | image[13] << 8) == CONFIG_IDF_FIRMWARE_CHIP_ID;
#endif
}

bool readLine(Client &c, char *buf, size_t size)
{
    size_t n = 0;
    uint32_t last = millis();
    while (millis() - last < IDLE_TIMEOUT_MS)
    {
        if (c.available() <= 0)
        {
            if (!c.connected())
                return false;
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        const int ch = c.read();
        last = millis();
        if (ch == '\n')
        {
            if (n > 0 && buf[n - 1] == '\r')
                n--;
            buf[n] = '\0';
            return true;
        }
        if (ch >= 0 && n + 1 < size)
            buf[n++] = (char)ch;
    }
    return false;
}

const char *errorText(uint8_t e)
{
    switch (e)
    {
    case OTA_ERROR_NONE: return "SIN ERROR";
    case OTA_ERROR_NETWORK: return "SIN RED O SIN RESPUESTA";
    case OTA_ERROR_SERVER: return "ERROR DEL SERVIDOR";
    case OTA_ERROR_TLS: return "CERTIFICADO NO VALIDO";
    case OTA_ERROR_INSECURE: return "HTTP SIN CIFRAR NI FIRMA";
    case OTA_ERROR_MANIFEST: return "MANIFIESTO NO VALIDO";
    case OTA_ERROR_SIGNATURE: return "FIRMA NO VALIDA";
    case OTA_ERROR_PROGRAM: return "ES DE OTRO PROGRAMA";
    case OTA_ERROR_BOARD: return "ES PARA OTRA PLACA";
    case OTA_ERROR_SD: return "FALLA EN LA MICROSD";
    case OTA_ERROR_CHECKSUM: return "DESCARGA DANADA";
    case OTA_ERROR_SIZE: return "NO CABE EN LA PLACA";
    case OTA_ERROR_RECOVERY: return "SIN RECUPERACION CON OTA";
    case OTA_ERROR_VERSION: return "VERSION NO VALIDA";
    default: return "ERROR";
    }
}
} // namespace

#if !defined(JWSIM)
// El core confirma el programa al arrancar; con esta librería lo confirma confirmTask() a los 30 s. Se llama antes de
// setup(), aunque el sketch nunca llegue a begin(): así ningún programa queda sin confirmar.
extern "C" bool verifyRollbackLater()
{
    startConfirm();
    return true;
}
#endif

struct JWPLC_OTAState
{
    SemaphoreHandle_t lock = nullptr;
    TaskHandle_t task = nullptr;

    char program[24] = "";
    char version[16] = "";
    char url[256] = "";
    char token[128] = "";
    const char *caPem = nullptr;
    const char *publicKey = nullptr;
    uint32_t intervalMs = 360UL * 60000UL;
    bool autoDownload = true;

    volatile uint8_t status = OTA_OFF;
    volatile uint8_t error = OTA_ERROR_NONE;
    volatile bool available = false;
    volatile bool ready = false;
    volatile bool wantCheck = false;
    volatile bool wantDownload = false;
    volatile uint32_t done = 0;
    Manifest found = {}; // con lock
    Url manifestUrl = {};

    void take() { xSemaphoreTake(lock, portMAX_DELAY); }
    void give() { xSemaphoreGive(lock); }
    uint8_t fail(uint8_t e)
    {
        error = e;
        return e;
    }
};

namespace
{
// Una conexión HTTP con la respuesta lista para leer el cuerpo.
struct Http
{
    JWPLC_RedClient tcp;
    JWPLC_TLSClient tls;
    Client *c = nullptr;
    long length = -1;

    ~Http()
    {
        if (c != nullptr)
            c->stop();
    }

    uint8_t open(JWPLC_OTAState *s, Url url)
    {
        char line[400];
        for (uint8_t hop = 0; hop <= MAX_REDIRECTS; hop++)
        {
            // Sin cifrar, cualquiera en el camino podría cambiar el programa: solo en la red local o con firma.
            if (!url.tls && s->publicKey == nullptr && !isPrivateHost(url.host))
                return OTA_ERROR_INSECURE;
            if (!JWPLC_Red.isReady())
                return OTA_ERROR_NETWORK;
            if (s->caPem != nullptr)
                tls.setCACert(s->caPem);
            c = url.tls ? (Client *)&tls : (Client *)&tcp;
            if (!c->connect(url.host, url.port))
                return url.tls && tls.lastError() == TLS_ERROR_CERTIFICATE ? OTA_ERROR_TLS : OTA_ERROR_NETWORK;
            String head = "GET ";
            head += url.path;
            head += " HTTP/1.1\r\nHost: ";
            head += url.host;
            if (url.port != (url.tls ? 443 : 80))
            {
                head += ':';
                head += url.port;
            }
            head += "\r\nUser-Agent: JWPLC-OTA\r\nAccept-Encoding: identity\r\nConnection: close\r\n";
            // El token solo va al servidor del manifiesto, nunca a otro al que redirija o del que se baje el binario.
            if (s->token[0] != '\0' && url.tls == s->manifestUrl.tls && url.port == s->manifestUrl.port &&
                strcasecmp(url.host, s->manifestUrl.host) == 0)
            {
                head += "Authorization: Bearer ";
                head += s->token;
                head += "\r\n";
            }
            head += "\r\n";
            if (c->write((const uint8_t *)head.c_str(), head.length()) != head.length())
                return OTA_ERROR_NETWORK;

            if (!readLine(*c, line, sizeof(line)))
                return OTA_ERROR_NETWORK;
            const char *sp = strchr(line, ' ');
            const int code = sp != nullptr ? atoi(sp + 1) : 0;
            length = -1;
            bool chunked = false;
            char location[256] = "";
            for (;;)
            {
                if (!readLine(*c, line, sizeof(line)))
                    return OTA_ERROR_NETWORK;
                if (line[0] == '\0')
                    break;
                const char *v = strchr(line, ':');
                if (v == nullptr)
                    continue;
                v++;
                while (*v == ' ')
                    v++;
                if (strncasecmp(line, "Content-Length:", 15) == 0)
                    length = atol(v);
                else if (strncasecmp(line, "Transfer-Encoding:", 18) == 0)
                    chunked = true;
                else if (strncasecmp(line, "Location:", 9) == 0)
                    strlcpy(location, v, sizeof(location));
            }
            if (code == 200)
                return chunked ? OTA_ERROR_SERVER : OTA_ERROR_NONE; // un archivo se sirve con Content-Length
            c->stop();
            if (code < 301 || code > 308 || location[0] == '\0')
                return OTA_ERROR_SERVER;
            const Url from = url;
            if (!resolveUrl(from, location, url) || (from.tls && !url.tls))
                return OTA_ERROR_SERVER;
        }
        return OTA_ERROR_SERVER;
    }

    // Lee hasta `cap` bytes. 0 = se cortó o se acabó.
    size_t read(uint8_t *out, size_t cap)
    {
        uint32_t last = millis();
        while (millis() - last < IDLE_TIMEOUT_MS)
        {
            const int a = c->available();
            if (a > 0)
            {
                const int got = c->read(out, (size_t)a < cap ? (size_t)a : cap);
                if (got > 0)
                    return (size_t)got;
            }
            else if (!c->connected())
                return 0;
            vTaskDelay(pdMS_TO_TICKS(2));
        }
        return 0;
    }
};

bool signatureOk(const char *pem, const char *text, const Manifest &m)
{
    if (m.sigLen == 0)
        return false;
#if defined(JWSIM)
    Serial.println("[JWPLC_OTA] JWPLC IDE: la firma no se comprueba en el simulador, solo en la placa");
    (void)pem;
    (void)text;
    return true;
#else
    uint8_t hash[32];
    Sha256 sha;
    sha.update((const uint8_t *)text, m.signedLen);
    sha.finish(hash);
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    const bool ok = mbedtls_pk_parse_public_key(&pk, (const unsigned char *)pem, strlen(pem) + 1) == 0 &&
                    mbedtls_pk_can_do(&pk, MBEDTLS_PK_ECDSA) &&
                    mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, hash, sizeof(hash), m.sig, m.sigLen) == 0;
    mbedtls_pk_free(&pk);
    return ok;
#endif
}

uint32_t programCapacity()
{
#if defined(JWSIM)
    return 0xFFFFFFFF;
#else
    const esp_partition_t *p =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
    return p != nullptr ? p->size : 0;
#endif
}

const esp_partition_t *recoveryPartition()
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
}

// ¿La recuperación grabada sabe instalar por OTA? Se busca su marca leyendo la partición (~0,1 s, una sola vez).
bool recoveryKnowsOta()
{
#if defined(JWSIM)
    return true;
#else
    const esp_partition_t *p = recoveryPartition();
    if (p == nullptr)
        return false;
    const char *mark = JWPLC_OTA_RECOVERY_MARK;
    const size_t ml = strlen(mark);
    uint8_t *buf = (uint8_t *)malloc(CHUNK);
    bool ok = false;
    for (uint32_t off = 0; buf != nullptr && !ok && off < p->size; off += CHUNK - ml)
    {
        const size_t n = p->size - off < CHUNK ? p->size - off : CHUNK;
        if (esp_partition_read(p, off, buf, n) != ESP_OK)
            break;
        for (size_t i = 0; !ok && i + ml <= n; i++)
            ok = buf[i] == (uint8_t)mark[0] && memcmp(buf + i, mark, ml) == 0;
        if ((off / CHUNK) % 16 == 15)
            vTaskDelay(1);
    }
    free(buf);
    return ok;
#endif
}

uint8_t doCheck(JWPLC_OTAState *s)
{
    char *text = (char *)malloc(MANIFEST_MAX + 1);
    Manifest *m = new Manifest();
    Http *http = new Http();
    uint8_t e = http->open(s, s->manifestUrl);
    size_t len = 0;
    if (e == OTA_ERROR_NONE && http->length > (long)MANIFEST_MAX)
        e = OTA_ERROR_MANIFEST;
    while (e == OTA_ERROR_NONE && len < MANIFEST_MAX && (http->length < 0 || len < (size_t)http->length))
    {
        const size_t got = http->read((uint8_t *)text + len, MANIFEST_MAX - len);
        if (got == 0)
            break;
        len += got;
    }
    if (e == OTA_ERROR_NONE && http->length >= 0 && len < (size_t)http->length)
        e = OTA_ERROR_NETWORK;
    delete http;
    if (e == OTA_ERROR_NONE)
    {
        text[len] = '\0';
        bool newer = false;
        if (parseManifest(text, len, *m) != MF_OK)
            e = OTA_ERROR_MANIFEST;
        else if (s->publicKey != nullptr && !signatureOk(s->publicKey, text, *m))
            e = OTA_ERROR_SIGNATURE;
        else
        {
            const uint8_t r = checkManifest(*m, s->program, s->version, BOARD, newer);
            e = r == MF_PROGRAM ? OTA_ERROR_PROGRAM
                : r == MF_BOARD ? OTA_ERROR_BOARD
                : r != MF_OK    ? OTA_ERROR_VERSION
                                : OTA_ERROR_NONE;
        }
        if (e == OTA_ERROR_NONE && newer && m->size > programCapacity())
            e = OTA_ERROR_SIZE;
        if (e == OTA_ERROR_NONE)
        {
            s->take();
            if (!newer || memcmp(m->sha, s->found.sha, 32) != 0)
            {
                s->ready = false;
                s->done = 0;
            }
            s->found = *m;
            s->available = newer;
            s->give();
        }
    }
    delete m;
    free(text);
    return s->fail(e);
}

// ¿Ya está en la microSD, entera? (por ejemplo, el equipo se reinició antes de instalar)
bool alreadyThere(const Manifest &m, uint8_t *buf)
{
    if (!JWPLC_SD.exists(JWPLC_OTA_FILE))
        return false;
    JWPLCFile f = JWPLC_SD.open(JWPLC_OTA_FILE, FILE_READ);
    if (!f || f.size() != m.size)
    {
        if (f)
            f.close();
        return false;
    }
    Sha256 sha;
    uint32_t off = 0;
    while (off < m.size)
    {
        const size_t n = m.size - off < CHUNK ? m.size - off : CHUNK;
        if (fileRead(f, buf, n) != n)
            break;
        sha.update(buf, n);
        off += n;
        vTaskDelay(1);
    }
    f.close();
    uint8_t digest[32];
    sha.finish(digest);
    return off == m.size && memcmp(digest, m.sha, 32) == 0;
}

uint8_t fetch(JWPLC_OTAState *s, const Manifest &m, uint8_t *buf)
{
    Url url;
    if (!resolveUrl(s->manifestUrl, m.url, url))
        return OTA_ERROR_MANIFEST;
    Http *http = new Http();
    uint8_t e = http->open(s, url);
    if (e == OTA_ERROR_NONE && http->length >= 0 && (uint32_t)http->length != m.size)
        e = OTA_ERROR_CHECKSUM;
    JWPLCFile f;
    if (e == OTA_ERROR_NONE)
    {
        if (!JWPLC_SD.exists("/JWPLC"))
            JWPLC_SD.mkdir("/JWPLC");
        if (!JWPLC_SD.exists(JWPLC_OTA_DIR))
            JWPLC_SD.mkdir(JWPLC_OTA_DIR);
        if (JWPLC_SD.exists(JWPLC_OTA_FILE))
            JWPLC_SD.remove(JWPLC_OTA_FILE);
        f = JWPLC_SD.open(JWPLC_OTA_FILE, FILE_WRITE);
        if (!f)
            e = OTA_ERROR_SD;
    }
    Sha256 sha;
    uint32_t off = 0;
    while (e == OTA_ERROR_NONE && off < m.size)
    {
        // Bloques completos de 4 KB: así la microSD escribe menos veces y suelta antes el bus.
        const size_t want = m.size - off < CHUNK ? m.size - off : CHUNK;
        size_t n = 0;
        while (n < want)
        {
            const size_t got = http->read(buf + n, want - n);
            if (got == 0)
                break;
            n += got;
        }
        if (n < want)
            e = OTA_ERROR_NETWORK;
        else if (off == 0 && !isForThisChip(buf))
            e = OTA_ERROR_BOARD;
        else if (fileWrite(f, buf, n) != n)
            e = OTA_ERROR_SD;
        else
        {
            sha.update(buf, n);
            off += n;
            s->done = off;
            vTaskDelay(1);
        }
    }
    if (f)
        f.close();
    delete http;
    if (e == OTA_ERROR_NONE)
    {
        uint8_t digest[32];
        sha.finish(digest);
        if (memcmp(digest, m.sha, 32) != 0)
            e = OTA_ERROR_CHECKSUM;
        else if (!alreadyThere(m, buf)) // se vuelve a leer de la tarjeta: una microSD mala acepta y no guarda
            e = OTA_ERROR_SD;
    }
    return e;
}

uint8_t doDownload(JWPLC_OTAState *s)
{
    if (!recoveryKnowsOta())
        return s->fail(OTA_ERROR_RECOVERY); // antes de gastar datos en algo que no se podrá instalar
    if (!JWPLC_SD.isReady())
        return s->fail(OTA_ERROR_SD);
    uint8_t *buf = (uint8_t *)malloc(CHUNK);
    Manifest *m = new Manifest();
    s->take();
    *m = s->found;
    s->give();
    s->done = 0;
    uint8_t e = buf == nullptr ? OTA_ERROR_SD : OTA_ERROR_NONE;
    if (e == OTA_ERROR_NONE && !alreadyThere(*m, buf))
        for (uint8_t i = 0; i < DOWNLOAD_TRIES; i++)
        {
            e = fetch(s, *m, buf);
            if (e != OTA_ERROR_NETWORK && e != OTA_ERROR_CHECKSUM)
                break;
            vTaskDelay(pdMS_TO_TICKS(3000));
        }
    if (e == OTA_ERROR_NONE)
    {
        s->done = m->size;
        s->ready = true;
    }
    delete m;
    free(buf);
    return s->fail(e);
}

// Una versión que ya no se pudo instalar o no arrancó no se baja sola otra vez: el equipo entraría en un ciclo de
// reinicios. download() sí la vuelve a intentar.
bool triedAndFailed(JWPLC_OTAState *s)
{
    Record r;
    return loadRecord(r) && (r.stage == STAGE_ROLLED_BACK || r.stage == STAGE_FAILED) && memcmp(r.sha, s->found.sha, 32) == 0;
}

void otaTask(void *arg)
{
    JWPLC_OTAState *s = static_cast<JWPLC_OTAState *>(arg);
    uint32_t next = millis() + FIRST_CHECK_MS;
    bool online = false;
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
        if (!online)
        {
            online = JWPLC_Red.isReady();
            next = millis() + FIRST_CHECK_MS;
        }
        const bool due = online && s->intervalMs != 0 && (int32_t)(millis() - next) >= 0;
        if (s->wantCheck || due)
        {
            s->wantCheck = false;
            const bool wasReady = s->ready;
            s->status = OTA_CHECKING;
            const uint8_t e = doCheck(s);
            next = millis() + (e == OTA_ERROR_NETWORK && s->intervalMs > RETRY_MS ? RETRY_MS : s->intervalMs);
            if (e == OTA_ERROR_NONE && s->available && !s->ready && s->autoDownload && !triedAndFailed(s))
                s->wantDownload = true;
            // Con una versión ya descargada, que el servidor no responda no la invalida.
            s->status = wasReady && s->ready ? OTA_READY
                        : e != OTA_ERROR_NONE ? OTA_ERROR
                        : s->available        ? OTA_AVAILABLE
                                              : OTA_WAITING;
        }
        if (s->wantDownload)
        {
            s->wantDownload = false;
            if (!s->available || s->ready)
                continue;
            s->status = OTA_DOWNLOADING;
            const uint8_t e = doDownload(s);
            if (e != OTA_ERROR_NONE && s->intervalMs > RETRY_MS && e != OTA_ERROR_RECOVERY)
                next = millis() + RETRY_MS;
            s->status = e == OTA_ERROR_NONE ? OTA_READY : OTA_ERROR;
        }
    }
}
} // namespace

JWPLC_OTAState *JWPLC_OTAClass::st()
{
    if (state_ == nullptr)
    {
        JWPLC_OTAState *s = new JWPLC_OTAState();
        s->lock = xSemaphoreCreateMutex();
        state_ = s;
    }
    return state_;
}

bool JWPLC_OTAClass::begin(const char program[], const char version[], const char manifestUrl[])
{
    JWPLC_OTAState *s = st();
    if (s->task != nullptr)
        return false;
    uint64_t code = 0;
    if (program == nullptr || program[0] == '\0' || strlen(program) >= sizeof(s->program) || version == nullptr ||
        strlen(version) >= sizeof(s->version) || !versionCode(version, code))
    {
        s->error = OTA_ERROR_VERSION;
        s->status = OTA_ERROR;
        return false;
    }
    strcpy(s->program, program);
    strcpy(s->version, version[0] == 'v' || version[0] == 'V' ? version + 1 : version);
    String url = manifestUrl != nullptr ? manifestUrl : "";
    url.replace("{placa}", BOARD);
    if (!parseUrl(url.c_str(), s->manifestUrl))
    {
        s->error = OTA_ERROR_MANIFEST;
        s->status = OTA_ERROR;
        return false;
    }
    startConfirm();
    s->status = OTA_WAITING;
    return xTaskCreatePinnedToCore(otaTask, "jwplc_ota", 8192, s, 1, &s->task, JWPLC_NETWORK_CORE) == pdPASS;
}

void JWPLC_OTAClass::setToken(const char token[])
{
    // Sin saltos de línea: irían dentro de la cabecera.
    if (token != nullptr && strcspn(token, "\r\n") == strlen(token))
        strlcpy(st()->token, token, sizeof(st()->token));
}

void JWPLC_OTAClass::setCACert(const char pem[])
{
    st()->caPem = pem;
}

void JWPLC_OTAClass::setPublicKey(const char pem[])
{
    st()->publicKey = pem;
}

void JWPLC_OTAClass::setInterval(uint32_t minutes)
{
    if (minutes != 0 && minutes < 5)
        minutes = 5;
    if (minutes > 7UL * 24 * 60)
        minutes = 7UL * 24 * 60;
    st()->intervalMs = minutes * 60000UL;
}

void JWPLC_OTAClass::setAutoDownload(bool on)
{
    st()->autoDownload = on;
}

void JWPLC_OTAClass::check()
{
    JWPLC_OTAState *s = st();
    if (s->task == nullptr || s->status == OTA_CHECKING || s->status == OTA_DOWNLOADING)
        return;
    s->wantCheck = true;
    xTaskNotifyGive(s->task);
}

void JWPLC_OTAClass::download()
{
    JWPLC_OTAState *s = st();
    if (s->task == nullptr || !s->available || s->ready || s->status == OTA_DOWNLOADING)
        return;
    s->wantDownload = true;
    xTaskNotifyGive(s->task);
}

bool JWPLC_OTAClass::install()
{
    JWPLC_OTAState *s = st();
    if (!s->ready || s->status != OTA_READY)
        return false;
    if (!JWPLC_SD.isReady() || !JWPLC_SD.exists(JWPLC_OTA_FILE))
    {
        // Sacaron la microSD: se vuelve a bajar en la próxima búsqueda.
        s->ready = false;
        s->error = OTA_ERROR_SD;
        s->status = OTA_ERROR;
        return false;
    }
    Record r;
    memset(&r, 0, sizeof(r));
    r.magic = OTA_RECORD_MAGIC;
    r.stage = STAGE_REQUESTED;
    s->take();
    r.size = s->found.size;
    r.date = s->found.date;
    memcpy(r.sha, s->found.sha, 32);
    snprintf(r.name, sizeof(r.name), "%s %s", s->program, s->found.version);
    snprintf(r.prevName, sizeof(r.prevName), "%s %s", s->program, s->version);
    strlcpy(r.version, s->found.version, sizeof(r.version));
    s->give();
    bool ok = saveRecord(r);
#if defined(JWSIM)
    s->ready = false;
    s->status = OTA_WAITING;
    Serial.println("[JWPLC_OTA] JWPLC IDE: en la placa, aqui reinicia en la recuperacion e instala");
    return ok;
#else
    const esp_partition_t *recovery = recoveryPartition();
    ok = ok && recovery != nullptr && esp_ota_set_boot_partition(recovery) == ESP_OK;
    if (!ok)
    {
        r.stage = STAGE_NONE;
        saveRecord(r);
        s->error = OTA_ERROR_RECOVERY;
        s->status = OTA_ERROR;
        s->ready = false;
        return false;
    }
    esp_restart();
    return true;
#endif
}

bool JWPLC_OTAClass::available()
{
    return state_ != nullptr && state_->available;
}

bool JWPLC_OTAClass::ready()
{
    return state_ != nullptr && state_->ready && state_->status == OTA_READY;
}

uint8_t JWPLC_OTAClass::progress()
{
    if (state_ == nullptr || state_->found.size == 0)
        return 0;
    return (uint8_t)((uint64_t)state_->done * 100 / state_->found.size);
}

uint8_t JWPLC_OTAClass::status()
{
    return state_ != nullptr ? state_->status : OTA_OFF;
}

const char *JWPLC_OTAClass::statusString()
{
    switch (status())
    {
    case OTA_OFF: return "APAGADO";
    case OTA_WAITING: return "AL DIA";
    case OTA_CHECKING: return "BUSCANDO";
    case OTA_AVAILABLE: return "HAY VERSION NUEVA";
    case OTA_DOWNLOADING: return "DESCARGANDO";
    case OTA_READY: return "LISTA PARA INSTALAR";
    default: return errorString();
    }
}

uint8_t JWPLC_OTAClass::lastError()
{
    return state_ != nullptr ? state_->error : OTA_ERROR_NONE;
}

const char *JWPLC_OTAClass::errorString()
{
    return errorText(lastError());
}

String JWPLC_OTAClass::newVersion()
{
    if (state_ == nullptr || !state_->available)
        return String();
    state_->take();
    String v(state_->found.version);
    state_->give();
    return v;
}

String JWPLC_OTAClass::notes()
{
    if (state_ == nullptr || !state_->available)
        return String();
    state_->take();
    String n(state_->found.notes);
    state_->give();
    return n;
}

uint8_t JWPLC_OTAClass::lastInstall()
{
    Record r;
    if (!loadRecord(r))
        return OTA_INSTALL_NONE;
    switch (r.stage)
    {
    case STAGE_TRIAL: return OTA_INSTALL_TRIAL;
    case STAGE_DONE: return OTA_INSTALL_OK;
    case STAGE_ROLLED_BACK: return OTA_INSTALL_ROLLED_BACK;
    case STAGE_FAILED:
    case STAGE_STUCK: return OTA_INSTALL_FAILED;
    default: return OTA_INSTALL_NONE;
    }
}

String JWPLC_OTAClass::lastInstallVersion()
{
    Record r;
    return loadRecord(r) ? String(r.version) : String();
}
