// JWPLC_NTP: consulta SNTP (RFC 4330) desde una tarea aparte. Guarda la hora Unix recibida y el
// millis() de ese momento: la hora actual es esa más lo que pasó desde entonces, así el loop nunca
// espera a la red y la hora sigue aunque no haya respuesta.
#include "JWPLC_NTP.h"

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

JWPLC_NTPClass JWPLC_NTP;

namespace
{
const uint32_t NTP_TO_UNIX = 2208988800UL;   // segundos entre 1900 y 1970
const uint32_t MIN_VALID_EPOCH = 1735689600; // 01/01/2025: lo anterior es una respuesta rota
const uint32_t ANSWER_TIMEOUT_MS = 2000;
const uint32_t RETRY_MS = 10000;             // sin hora todavía: reintento cada 10 s
} // namespace

struct JWPLC_NTPState
{
    portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
    char server[64] = "pool.ntp.org";
    int32_t offsetSec = 0;
    uint32_t intervalMs = 3600000UL;

    bool hasTime = false;
    uint32_t epochAtSync = 0; // UTC
    uint32_t msAtSync = 0;
    uint32_t lastTryMs = 0;
    uint32_t syncs = 0;

    TaskHandle_t task = nullptr;
    volatile bool running = false;
    volatile bool askNow = true;
    volatile uint8_t status = NTP_OFF;
};

namespace
{
// Una consulta. Devuelve la hora Unix UTC o 0 si no hubo respuesta válida.
uint32_t query(JWPLC_NTPState *s, uint32_t &msAnswer)
{
    JWPLC_RedUDP udp;
    if (!udp.begin(0))
        return 0;
    uint8_t pkt[48];
    memset(pkt, 0, sizeof(pkt));
    pkt[0] = 0x23; // LI 0, versión 4, modo 3 (cliente)
    char server[64];
    portENTER_CRITICAL(&s->mux);
    memcpy(server, s->server, sizeof(server));
    portEXIT_CRITICAL(&s->mux);
    if (!udp.beginPacket(server, 123) || udp.write(pkt, sizeof(pkt)) != sizeof(pkt) || !udp.endPacket())
    {
        udp.stop();
        return 0;
    }
    uint32_t result = 0;
    const uint32_t t0 = millis();
    while (millis() - t0 < ANSWER_TIMEOUT_MS && s->running)
    {
        if (udp.parsePacket() >= 48)
        {
            msAnswer = millis();
            if (udp.read(pkt, sizeof(pkt)) >= 48)
            {
                const uint8_t mode = pkt[0] & 0x07;
                const uint8_t stratum = pkt[1];
                const uint32_t secs = ((uint32_t)pkt[40] << 24) | ((uint32_t)pkt[41] << 16) |
                                      ((uint32_t)pkt[42] << 8) | pkt[43];
                // Modo 4 (servidor), stratum 1..15 (0 = «kiss of death»: el servidor pide esperar).
                if (mode == 4 && stratum >= 1 && stratum <= 15 && secs > NTP_TO_UNIX)
                {
                    const uint32_t unixTime = secs - NTP_TO_UNIX;
                    // Redondeo con la fracción del segundo (byte alto de pkt[44]).
                    result = unixTime + (pkt[44] >= 0x80 ? 1 : 0);
                    if (result < MIN_VALID_EPOCH)
                        result = 0;
                }
            }
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    udp.stop();
    return result;
}

void ntpTask(void *arg)
{
    JWPLC_NTPState *s = static_cast<JWPLC_NTPState *>(arg);
    while (s->running)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (!s->running)
            break;
        const uint32_t now = millis();
        const uint32_t wait = s->hasTime ? s->intervalMs : RETRY_MS;
        if (!s->askNow && now - s->lastTryMs < wait)
            continue;
        if (!JWPLC_Red.isReady())
            continue;
        s->askNow = false;
        s->lastTryMs = now;
        uint32_t msAnswer = 0;
        const uint32_t unixTime = query(s, msAnswer);
        if (unixTime == 0)
        {
            s->status = s->hasTime ? NTP_NO_ANSWER : NTP_WAITING;
            continue;
        }
        portENTER_CRITICAL(&s->mux);
        s->epochAtSync = unixTime;
        s->msAtSync = msAnswer;
        s->hasTime = true;
        s->syncs++;
        portEXIT_CRITICAL(&s->mux);
        s->status = NTP_SYNCED;
        // Hora del sistema (time(), localtime()).
        struct timeval tv = {(time_t)unixTime, 0};
        settimeofday(&tv, nullptr);
    }
    s->task = nullptr;
    vTaskDelete(nullptr);
}

bool localTm(JWPLC_NTPState *s, struct tm &out)
{
    if (s == nullptr)
        return false;
    portENTER_CRITICAL(&s->mux);
    const bool has = s->hasTime;
    const uint32_t local = s->epochAtSync + (millis() - s->msAtSync) / 1000 + s->offsetSec;
    portEXIT_CRITICAL(&s->mux);
    if (!has)
        return false;
    const time_t t = (time_t)local;
    gmtime_r(&t, &out);
    return true;
}
} // namespace

JWPLC_NTPState *JWPLC_NTPClass::st()
{
    if (state_ == nullptr)
        state_ = new JWPLC_NTPState();
    return state_;
}

void JWPLC_NTPClass::begin(float utcOffsetHours, const char server[])
{
    JWPLC_NTPState *s = st();
    setTimeZone(utcOffsetHours);
    if (server != nullptr && server[0] != '\0')
    {
        portENTER_CRITICAL(&s->mux);
        strncpy(s->server, server, sizeof(s->server) - 1);
        s->server[sizeof(s->server) - 1] = '\0';
        portEXIT_CRITICAL(&s->mux);
    }
    s->askNow = true;
    if (s->status == NTP_OFF)
        s->status = NTP_WAITING;
    if (s->task == nullptr)
    {
        s->running = true;
        xTaskCreatePinnedToCore(ntpTask, "jwplc_ntp", 4096, s, 1, &s->task, JWPLC_NETWORK_CORE);
    }
}

void JWPLC_NTPClass::end()
{
    if (state_ == nullptr)
        return;
    state_->running = false;
    state_->status = NTP_OFF;
}

void JWPLC_NTPClass::setInterval(uint32_t ms)
{
    if (ms < 60000UL)
        ms = 60000UL;
    if (ms > 86400000UL)
        ms = 86400000UL;
    st()->intervalMs = ms;
}

void JWPLC_NTPClass::setTimeZone(float utcOffsetHours)
{
    if (utcOffsetHours < -12)
        utcOffsetHours = -12;
    if (utcOffsetHours > 14)
        utcOffsetHours = 14;
    JWPLC_NTPState *s = st();
    portENTER_CRITICAL(&s->mux);
    s->offsetSec = (int32_t)lroundf(utcOffsetHours * 3600.0f);
    portEXIT_CRITICAL(&s->mux);
}

void JWPLC_NTPClass::update()
{
    st()->askNow = true;
}

bool JWPLC_NTPClass::isSynced()
{
    return state_ != nullptr && state_->hasTime;
}

uint8_t JWPLC_NTPClass::status()
{
    return state_ != nullptr ? state_->status : NTP_OFF;
}

const char *JWPLC_NTPClass::statusString()
{
    switch (status())
    {
    case NTP_WAITING:
        return "ESPERANDO HORA";
    case NTP_SYNCED:
        return "EN HORA";
    case NTP_NO_ANSWER:
        return "SIN RESPUESTA";
    default:
        return "APAGADO";
    }
}

uint8_t JWPLC_NTPClass::hour()
{
    struct tm t;
    return localTm(state_, t) ? t.tm_hour : 0;
}

uint8_t JWPLC_NTPClass::minute()
{
    struct tm t;
    return localTm(state_, t) ? t.tm_min : 0;
}

uint8_t JWPLC_NTPClass::second()
{
    struct tm t;
    return localTm(state_, t) ? t.tm_sec : 0;
}

uint8_t JWPLC_NTPClass::day()
{
    struct tm t;
    return localTm(state_, t) ? t.tm_mday : 0;
}

uint8_t JWPLC_NTPClass::month()
{
    struct tm t;
    return localTm(state_, t) ? t.tm_mon + 1 : 0;
}

uint16_t JWPLC_NTPClass::year()
{
    struct tm t;
    return localTm(state_, t) ? t.tm_year + 1900 : 0;
}

uint8_t JWPLC_NTPClass::weekday()
{
    struct tm t;
    return localTm(state_, t) ? t.tm_wday + 1 : 0;
}

String JWPLC_NTPClass::timeString()
{
    struct tm t;
    if (!localTm(state_, t))
        return String("--:--:--");
    char b[32];
    snprintf(b, sizeof(b), "%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
    return String(b);
}

String JWPLC_NTPClass::dateString()
{
    struct tm t;
    if (!localTm(state_, t))
        return String("--/--/----");
    char b[32];
    snprintf(b, sizeof(b), "%02d/%02d/%04d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
    return String(b);
}

uint32_t JWPLC_NTPClass::epoch()
{
    JWPLC_NTPState *s = state_;
    if (s == nullptr || !s->hasTime)
        return 0;
    portENTER_CRITICAL(&s->mux);
    const uint32_t e = s->epochAtSync + (millis() - s->msAtSync) / 1000;
    portEXIT_CRITICAL(&s->mux);
    return e;
}

uint32_t JWPLC_NTPClass::localEpoch()
{
    const uint32_t e = epoch();
    return e == 0 ? 0 : (uint32_t)((int64_t)e + state_->offsetSec);
}

uint32_t JWPLC_NTPClass::syncCount()
{
    return state_ != nullptr ? state_->syncs : 0;
}

uint32_t JWPLC_NTPClass::msSinceSync()
{
    if (state_ == nullptr || !state_->hasTime)
        return 0;
    return millis() - state_->msAtSync;
}
