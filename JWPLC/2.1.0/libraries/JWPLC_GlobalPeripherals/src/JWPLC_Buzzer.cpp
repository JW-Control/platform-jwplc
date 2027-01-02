#include "JWPLC_Buzzer.h"

#include "jwplc_hardware_config.h"

#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

// =====================================================
// JWPLC_Buzzer: buzzer integrado sin delay() ni service()
// =====================================================
// Una nota sola usa la misma técnica que los ejemplos 16.Display_Tetris y
// 15.Display_FlappyBird: ledcWriteTone() fija la frecuencia y ledcWrite() el
// duty (volumen). El paso de nota lo da un esp_timer de una sola vez que se
// reprograma para el próximo cambio (fin de nota, corte o cambio de arpegio),
// así que no depende de que el sketch llame a nada en loop().
//
// Varias voces (hasta 4) llevan cada una su propio reloj de notas, medido
// desde el final de la nota anterior y no desde "ahora", para que no se
// desfasen entre sí. Lo que suena sale de dos formas:
//
//   Arpegio: la salida rota entre las notas presentes cada arpMs (20 ms).
//   Mezcla:  un gptimer a 16 kHz suma las ondas cuadradas de las voces y
//            escribe el duty de un PWM de 78,125 kHz y 10 bits directo en los
//            registros del LEDC. La bobina del buzzer filtra el PWM. La
//            interrupción solo corre mientras suena y se crea desde la tarea
//            del esp_timer (núcleo 0), así que su interrupción vive en el
//            núcleo 0 y no roba tiempo a loop().
//
// El GPIO se toma con LEDC en el primer uso (no en el arranque), para no
// configurar el pin si la aplicación nunca usa el buzzer.

JWPLC_BuzzerClass JWPLC_Buzzer;

#if JWPLC_HAS_BUZZER

#if !defined(JWSIM)
#define JWPLC_BUZZER_MIX_HW 1
#include "driver/gptimer.h"
#include "esp32-hal-ledc.h"
#include "esp32-hal-periman.h"
#include "hal/ledc_ll.h"
#include "soc/ledc_struct.h"
#include <math.h>
#elif defined(JWSIM_HAS_PWM_VOICES)
// El simulador del JWPLC IDE reproduce la mezcla con un oscilador por voz.
extern "C" void jwsim_pwm_voices(uint8_t pin, uint8_t count, const uint32_t *freqs, double level);
#endif

namespace
{
    constexpr uint8_t NV = JWPLC_BUZZER_VOICES;
    constexpr uint8_t PWM_RES_BITS = 8;
    constexpr uint32_t PWM_BASE_HZ = 2000;

    // Mezcla
    constexpr uint32_t MIX_SAMPLE_HZ = 16000;   // muestras por segundo
    constexpr uint32_t MIX_PWM_HZ = 78125;      // 80 MHz / 1024: inaudible, lo filtra la bobina
    constexpr uint8_t MIX_PWM_BITS = 10;
    constexpr uint32_t MIX_FULL = (1u << MIX_PWM_BITS) - 1u;

    struct Voice
    {
        const JWPLC_BuzzerNote *notes = nullptr;
        size_t count = 0;
        size_t index = 0;
        int64_t gateUs = 0; // fin del sonido de la nota en curso
        int64_t endUs = 0;  // fin de la nota en curso (incluye el corte)
        uint16_t freq = 0;  // lo que suena ahora (0 = callada)
        bool active = false;
    };

    struct State
    {
        SemaphoreHandle_t lock = nullptr;
        esp_timer_handle_t timer = nullptr;
        bool attached = false;

        uint8_t volume = 32;
        bool enabled = true;
        // De fábrica: mezcla en las dos placas (la prefirió Jeykco el 30/12 al oír
        // las muestras; medida en v2 y v3, en la v2 carga menos que el arpegio).
        JWPLC_BuzzerMode mode = JWPLC_BUZZER_MIX;
        uint8_t arpMs = 20;

        // Melodía (1 a 4 voces)
        Voice v[NV];
        bool melody = false;
        bool loop = false;
        uint16_t speed = 100;

        // tone()/beep()/chord(): tapa la melodía mientras dura
        bool fx = false;
        uint16_t fxFreq[NV] = {0, 0, 0, 0};
        int64_t fxEndUs = 0; // 0 = hasta stop()

        // Salida de una nota (tone/arpegio)
        bool toneOn = false;
        uint16_t toneFreq = 0;
        uint8_t arpIdx = 0;
        int64_t arpNextUs = 0;

        // Salida de mezcla
        bool mixOn = false;
        bool mixWanted = false;
        uint16_t mixKey[NV] = {0, 0, 0, 0};
        uint8_t mixKeyVol = 0;
        bool mixKeyLead = false;
        bool sounding = false;
    };

    State g;
    portMUX_TYPE g_createMux = portMUX_INITIALIZER_UNLOCKED;

    void onTimer(void *);

#if JWPLC_BUZZER_MIX_HW
    // Datos que lee la interrupción: en DRAM, sin flotantes ni flash.
    struct MixIsr
    {
        volatile uint32_t inc[NV];
        volatile uint32_t amp[NV];
        uint32_t phase[NV];
        volatile uint8_t group;
        volatile uint8_t channel;
    };
    DRAM_ATTR MixIsr g_mix = {};
    gptimer_handle_t g_mixTimer = nullptr;

    bool IRAM_ATTR mixIsr(gptimer_handle_t, const gptimer_alarm_event_data_t *, void *)
    {
        uint32_t s = 0;
        for (uint8_t i = 0; i < NV; i++)
        {
            g_mix.phase[i] += g_mix.inc[i];
            if (g_mix.phase[i] & 0x80000000u)
                s += g_mix.amp[i];
        }
        if (s > MIX_FULL)
            s = MIX_FULL;

        const ledc_mode_t grp = (ledc_mode_t)g_mix.group;
        const ledc_channel_t ch = (ledc_channel_t)g_mix.channel;
        volatile auto &reg = LEDC.channel_group[grp].channel[ch];
#if CONFIG_IDF_TARGET_ESP32
        // En el ESP32 no se toca el duty mientras se aplica el anterior (un
        // periodo de 12,8 us); a 16 kHz casi nunca pasa: se salta la muestra.
        if (reg.conf1.duty_start)
            return false;
#endif
        reg.duty.duty = s << 4;
        reg.conf1.duty_start = 1;
#if SOC_LEDC_SUPPORT_HS_MODE
        if (grp == LEDC_LOW_SPEED_MODE)
#endif
            reg.conf0.low_speed_update = 1;
        return false;
    }
#endif

    // Crea el mutex y el timer una sola vez (seguro ante dos tareas a la vez).
    bool ensureCreated()
    {
        if (g.lock != nullptr && g.timer != nullptr)
            return true;

        SemaphoreHandle_t lock = xSemaphoreCreateMutex();
        if (lock == nullptr)
            return false;

        bool created = false;
        portENTER_CRITICAL(&g_createMux);
        if (g.lock == nullptr)
        {
            g.lock = lock;
            created = true;
        }
        portEXIT_CRITICAL(&g_createMux);
        if (!created)
            vSemaphoreDelete(lock);

        xSemaphoreTake(g.lock, portMAX_DELAY);
        if (g.timer == nullptr)
        {
            esp_timer_create_args_t args = {};
            args.callback = &onTimer;
            args.arg = nullptr;
            args.dispatch_method = ESP_TIMER_TASK;
            args.name = "jwplc_buzzer";
            esp_timer_create(&args, &g.timer);
        }
        xSemaphoreGive(g.lock);
        return g.timer != nullptr;
    }

    void ensureAttached()
    {
        if (g.attached)
            return;
        pinMode(JWPLC_BUZZER_PIN, OUTPUT);
        digitalWrite(JWPLC_BUZZER_PIN, LOW);
        ledcAttach(JWPLC_BUZZER_PIN, PWM_BASE_HZ, PWM_RES_BITS);
        ledcWrite(JWPLC_BUZZER_PIN, 0);
        g.attached = true;
    }

    // ---------------------------------------------------------------- mezcla

#if JWPLC_BUZZER_MIX_HW
    // Solo desde la tarea del esp_timer (núcleo 0): la interrupción del
    // gptimer queda en el núcleo donde se registra.
    bool mixStart()
    {
        if (g.mixOn)
            return true;
        ensureAttached();
        ledc_channel_handle_t *bus = (ledc_channel_handle_t *)perimanGetPinBus(JWPLC_BUZZER_PIN, ESP32_BUS_TYPE_LEDC);
        if (bus == nullptr)
            return false;
        if (ledcChangeFrequency(JWPLC_BUZZER_PIN, MIX_PWM_HZ, MIX_PWM_BITS) == 0)
            return false;
        ledcWrite(JWPLC_BUZZER_PIN, 0); // deja num/cycle/scale del duty como los quiere el ISR
        g_mix.group = bus->channel / SOC_LEDC_CHANNEL_NUM;
        g_mix.channel = bus->channel % SOC_LEDC_CHANNEL_NUM;

        if (g_mixTimer == nullptr)
        {
            gptimer_config_t cfg = {};
            cfg.clk_src = GPTIMER_CLK_SRC_DEFAULT;
            cfg.direction = GPTIMER_COUNT_UP;
            cfg.resolution_hz = 16000000; // 80 MHz / 5
            if (gptimer_new_timer(&cfg, &g_mixTimer) != ESP_OK)
            {
                g_mixTimer = nullptr;
                return false;
            }
            gptimer_event_callbacks_t cbs = {};
            cbs.on_alarm = &mixIsr;
            gptimer_register_event_callbacks(g_mixTimer, &cbs, nullptr);
            gptimer_alarm_config_t alarm = {};
            alarm.alarm_count = 16000000 / MIX_SAMPLE_HZ;
            alarm.reload_count = 0;
            alarm.flags.auto_reload_on_alarm = true;
            gptimer_set_alarm_action(g_mixTimer, &alarm);
            gptimer_enable(g_mixTimer);
        }
        gptimer_set_raw_count(g_mixTimer, 0);
        gptimer_start(g_mixTimer);
        g.mixOn = true;
        g.toneOn = false;
        g.toneFreq = 0;
        return true;
    }

    void mixStop()
    {
        if (!g.mixOn)
            return;
        gptimer_stop(g_mixTimer);
        for (uint8_t i = 0; i < NV; i++)
        {
            g_mix.amp[i] = 0;
            g_mix.inc[i] = 0;
        }
        ledcWrite(JWPLC_BUZZER_PIN, 0);
        g.mixOn = false;
        for (uint8_t i = 0; i < NV; i++)
            g.mixKey[i] = 0;
    }

    // Ecualización para el buzzer magnético (QMB-09B-03: 74 a 77 dB entre 200 Hz
    // y 2 kHz, con picos en ~560 Hz, ~950 Hz y 2,7 kHz). Ganancia Q8 (256 = 1):
    // baja las notas que caen en un pico y sube un poco las graves, que el
    // buzzer apenas mueve. Sin flotantes: se usa fuera de la interrupción.
    uint32_t eqGain(uint16_t f)
    {
        if (f < 200)
            return 360;
        if (f < 260)
            return 300;
        if (f >= 500 && f <= 630)
            return 180; // pico de ~560 Hz
        if (f >= 850 && f <= 1060)
            return 180; // pico de ~950 Hz
        if (f >= 2200)
            return 130; // resonancia de 2,7 kHz
        return 256;
    }

    // Amplitud por voz: la misma fundamental que tone() con ese volumen
    // (onda de duty v/1024), sin pasarse del 100 % al sumar las voces.
    // lead = freqs[0] es la voz 1 de una melodía (la melodía): suena más fuerte
    // que el acompañamiento para que no se pierda entre las otras voces.
    void mixSet(const uint16_t *freqs, uint8_t n, bool lead)
    {
        bool same = g.mixKeyVol == g.volume && g.mixKeyLead == lead;
        for (uint8_t i = 0; i < NV; i++)
            same = same && g.mixKey[i] == (i < n ? freqs[i] : 0);
        if (same)
            return;
        g.mixKeyVol = g.volume;
        g.mixKeyLead = lead;
        for (uint8_t i = 0; i < NV; i++)
            g.mixKey[i] = i < n ? freqs[i] : 0;

        const float a = sinf((float)M_PI * (float)(g.volume > 255 ? 255 : g.volume) / 1024.0f) * (float)MIX_FULL;
        const uint32_t amp = (uint32_t)(a + 0.5f);
        uint32_t per[NV] = {0, 0, 0, 0};
        uint32_t sum = 0;
        // Dos voces con la misma nota sumarían el doble de fuerza: cuenta una sola.
        uint8_t distintas = 0;
        for (uint8_t i = 0; i < n && i < NV; i++)
        {
            bool repetida = false;
            for (uint8_t j = 0; j < i; j++)
                repetida = repetida || freqs[j] == freqs[i];
            if (!repetida)
                distintas++;
        }
        // Compensa cuántas notas suenan juntas para que una nota sola no se oiga
        // mucho más débil que un acorde de 4 (ni el acorde, de golpe, más fuerte).
        static const uint16_t POR_NOTAS[NV + 1] = {256, 440, 315, 256, 230};
        const uint32_t k = POR_NOTAS[distintas > NV ? NV : distintas];
        for (uint8_t i = 0; i < n && i < NV; i++)
        {
            bool repetida = false;
            for (uint8_t j = 0; j < i; j++)
                repetida = repetida || freqs[j] == freqs[i];
            per[i] = repetida ? 0 : (((amp * eqGain(freqs[i])) >> 8) * k) >> 8;
            sum += per[i];
        }
        // Melodía al frente: con acompañamiento, la voz 1 pesa el triple que cada
        // nota del fondo (+9,5 dB) y el total no cambia.
        if (lead && distintas >= 2 && per[0] > 0)
        {
            const uint32_t antes = sum;
            sum += 2 * per[0];
            per[0] *= 3;
            for (uint8_t i = 0; i < NV; i++)
                per[i] = (uint32_t)(((uint64_t)per[i] * antes) / sum);
            sum = antes;
        }
        if (sum > MIX_FULL) // la suma no pasa del 100 %: se escalan todas igual
            for (uint8_t i = 0; i < NV; i++)
                per[i] = (per[i] * MIX_FULL) / sum;
        for (uint8_t i = 0; i < NV; i++)
        {
            if (i < n && freqs[i] > 0)
            {
                g_mix.inc[i] = (uint32_t)(((uint64_t)freqs[i] << 32) / MIX_SAMPLE_HZ);
                g_mix.amp[i] = per[i];
            }
            else
            {
                g_mix.amp[i] = 0;
                g_mix.inc[i] = 0;
            }
        }
    }
#else
    void mixStop()
    {
#if defined(JWSIM_HAS_PWM_VOICES)
        if (g.mixOn)
            jwsim_pwm_voices(JWPLC_BUZZER_PIN, 0, nullptr, 0.0);
#endif
        g.mixOn = false;
        for (uint8_t i = 0; i < NV; i++)
            g.mixKey[i] = 0;
    }
#endif

    // ---------------------------------------------------------------- una nota

    void toneOff()
    {
        if (g.attached && g.toneOn)
            ledcWrite(JWPLC_BUZZER_PIN, 0);
        g.toneOn = false;
        g.toneFreq = 0;
    }

    void toneOut(uint16_t freq)
    {
        if (freq == 0 || !g.enabled || g.volume == 0)
        {
            toneOff();
            return;
        }
        if (g.toneOn && g.toneFreq == freq)
            return;
        ensureAttached();
        ledcWriteTone(JWPLC_BUZZER_PIN, freq); // fija la frecuencia (duty 50 %)
        ledcWrite(JWPLC_BUZZER_PIN, g.volume); // y el duty = volumen
        g.toneOn = true;
        g.toneFreq = freq;
    }

    void allOff()
    {
        mixStop();
        toneOff();
        g.sounding = false;
    }

    // ---------------------------------------------------------------- voces

    uint32_t scaledUs(uint16_t durMs)
    {
        uint32_t dur = ((uint32_t)durMs * 100UL) / (g.speed ? g.speed : 100);
        if (dur < 20)
            dur = 20;
        return dur * 1000UL;
    }

    // Arranca la nota v.index en t0 (fin de la nota anterior).
    void startNote(Voice &v, int64_t t0)
    {
        const JWPLC_BuzzerNote &n = v.notes[v.index];
        const uint32_t dur = scaledUs(n.durMs);
        v.endUs = t0 + dur;
        if (n.freq == 0)
        {
            v.freq = 0;
            v.gateUs = t0;
        }
        else
        {
            v.freq = n.freq;
            v.gateUs = t0 + (int64_t)((dur * 9UL) / 10UL);
        }
    }

    void startVoices(int64_t t0)
    {
        for (uint8_t i = 0; i < NV; i++)
        {
            Voice &v = g.v[i];
            v.active = v.notes != nullptr && v.count > 0;
            v.index = 0;
            v.freq = 0;
            v.endUs = t0;
            if (v.active)
                startNote(v, t0);
        }
    }

    // Avanza las voces hasta "now" (sin perder notas si el timer se atrasó).
    void advanceVoices(int64_t now)
    {
        if (!g.melody)
            return;
        for (int guard = 0; guard < 4; guard++)
        {
            bool any = false;
            int64_t songEnd = 0;
            for (uint8_t i = 0; i < NV; i++)
            {
                Voice &v = g.v[i];
                if (v.notes == nullptr || v.count == 0)
                    continue;
                while (v.active)
                {
                    if (v.freq != 0 && now >= v.gateUs)
                        v.freq = 0;
                    if (now < v.endUs)
                        break;
                    v.index++;
                    if (v.index >= v.count)
                    {
                        v.active = false;
                        v.freq = 0;
                        break;
                    }
                    startNote(v, v.endUs);
                }
                any = any || v.active;
                if (v.endUs > songEnd)
                    songEnd = v.endUs;
            }
            if (any)
                return;
            if (!g.loop)
            {
                g.melody = false;
                return;
            }
            // Bucle: todas las voces vuelven a empezar cuando acaba la más larga.
            startVoices(songEnd);
        }
    }

    // ---------------------------------------------------------------- salida

    // Recalcula qué suena y programa el próximo cambio. Con el mutex tomado.
    void update(bool fromTimer)
    {
        const int64_t now = esp_timer_get_time();
        esp_timer_stop(g.timer);

        if (g.fx && g.fxEndUs != 0 && now + 200 >= g.fxEndUs)
            g.fx = false;
        advanceVoices(now + 200);

        uint16_t freqs[NV];
        uint8_t n = 0;
        bool lead = false; // freqs[0] = melodía (voz 1)
        (void)lead;
        if (g.fx)
        {
            for (uint8_t i = 0; i < NV; i++)
                if (g.fxFreq[i] != 0)
                    freqs[n++] = g.fxFreq[i];
        }
        else if (g.melody)
        {
            for (uint8_t i = 0; i < NV; i++)
                if (g.v[i].active && g.v[i].freq != 0)
                    freqs[n++] = g.v[i].freq;
            lead = g.v[0].active && g.v[0].freq != 0;
        }
        if (!g.enabled || g.volume == 0)
            n = 0;

        int64_t next = 0;
        auto earliest = [&](int64_t t)
        {
            if (t > 0 && (next == 0 || t < next))
                next = t;
        };

        // ¿Mezcla? Con dos o más notas, y también con una sola si es de una melodía:
        // así la melodía no cambia de timbre ni de fuerza al pasar de acorde a nota
        // sola (tone() es un pulso angosto, mucho más rico en armónicos que la
        // cuadrada de la mezcla). tone()/beep() sueltos siguen saliendo como siempre.
        // En los silencios de la melodía la mezcla sigue encendida con todo en 0
        // (no se reconfigura el LEDC en cada nota).
        bool useMix = g.mode == JWPLC_BUZZER_MIX && (n >= 2 || (g.melody && !g.fx));
        if (n == 0 && !g.mixOn)
            useMix = false;
#if !JWPLC_BUZZER_MIX_HW && !defined(JWSIM_HAS_PWM_VOICES)
        useMix = false; // simulador sin mezcla: arpegio
#endif

        if (useMix)
        {
#if JWPLC_BUZZER_MIX_HW
            if (!g.mixOn)
            {
                if (fromTimer)
                {
                    toneOff();
                    if (!mixStart())
                        useMix = false; // sin gptimer libre: arpegio
                }
                else
                {
                    // La interrupción se crea desde el núcleo 0: lo hace el
                    // esp_timer enseguida; mientras, suena la primera nota.
                    g.mixWanted = true;
                    earliest(now + 50);
                }
            }
            if (g.mixOn)
                mixSet(freqs, n, lead);
#elif defined(JWSIM_HAS_PWM_VOICES)
            toneOff();
            bool same = g.mixOn && g.mixKeyVol == g.volume;
            for (uint8_t i = 0; i < NV; i++)
                same = same && g.mixKey[i] == (i < n ? freqs[i] : 0);
            if (!same)
            {
                uint32_t f[NV];
                for (uint8_t i = 0; i < NV; i++)
                {
                    f[i] = i < n ? freqs[i] : 0;
                    g.mixKey[i] = (uint16_t)f[i];
                }
                g.mixKeyVol = g.volume;
                jwsim_pwm_voices(JWPLC_BUZZER_PIN, n, f, (double)g.volume / 1024.0);
            }
            g.mixOn = true;
#endif
        }
        if (!useMix || !g.mixOn)
        {
            if (g.mixOn)
                mixStop();
            if (n == 0)
            {
                toneOff();
            }
            else if (n == 1)
            {
                toneOut(freqs[0]);
            }
            else
            {
                if (now + 200 >= g.arpNextUs || g.arpNextUs == 0)
                {
                    g.arpIdx = (uint8_t)((g.arpIdx + 1) % n);
                    g.arpNextUs = now + (int64_t)g.arpMs * 1000;
                }
                toneOut(freqs[g.arpIdx % n]);
                earliest(g.arpNextUs);
            }
        }
        if (n < 2)
            g.arpNextUs = 0;
        g.sounding = n > 0;

        // Próximo cambio de las voces o del efecto.
        if (g.fx && g.fxEndUs != 0)
            earliest(g.fxEndUs);
        if (g.melody)
        {
            for (uint8_t i = 0; i < NV; i++)
            {
                const Voice &v = g.v[i];
                if (!v.active)
                    continue;
                earliest(v.freq != 0 ? v.gateUs : v.endUs);
            }
        }

        if (next != 0)
        {
            int64_t us = next - now;
            if (us < 50)
                us = 50;
            esp_timer_start_once(g.timer, (uint64_t)us);
        }
        else if (!g.fx && !g.melody)
        {
            allOff();
        }
    }

    void onTimer(void *)
    {
        if (g.lock == nullptr)
            return;
        xSemaphoreTake(g.lock, portMAX_DELAY);
        g.mixWanted = false;
        update(true);
        xSemaphoreGive(g.lock);
    }

    bool lock()
    {
        if (!ensureCreated())
            return false;
        xSemaphoreTake(g.lock, portMAX_DELAY);
        return true;
    }

    void unlock()
    {
        xSemaphoreGive(g.lock);
    }

    void startFx(const uint16_t *freqs, uint8_t n, uint16_t durMs)
    {
        g.fx = true;
        for (uint8_t i = 0; i < NV; i++)
            g.fxFreq[i] = i < n ? freqs[i] : 0;
        g.fxEndUs = durMs > 0 ? esp_timer_get_time() + (int64_t)durMs * 1000 : 0;
        g.arpIdx = 0;
        g.arpNextUs = 0;
        update(false);
    }
}

void JWPLC_BuzzerClass::setVolume(uint8_t level)
{
    if (!lock())
        return;
    g.volume = level;
    if (g.toneOn)
    {
        if (level == 0 || !g.enabled)
            toneOff();
        else
            ledcWrite(JWPLC_BUZZER_PIN, level);
    }
    if (g.fx || g.melody)
        update(false);
    unlock();
}

uint8_t JWPLC_BuzzerClass::volume() const
{
    return g.volume;
}

void JWPLC_BuzzerClass::setEnabled(bool enabled)
{
    if (!lock())
        return;
    g.enabled = enabled;
    if (!enabled)
        allOff();
    if (g.fx || g.melody)
        update(false);
    unlock();
}

bool JWPLC_BuzzerClass::enabled() const
{
    return g.enabled;
}

void JWPLC_BuzzerClass::setMode(JWPLC_BuzzerMode mode)
{
    if (!lock())
        return;
    g.mode = mode == JWPLC_BUZZER_MIX ? JWPLC_BUZZER_MIX : JWPLC_BUZZER_ARPEGGIO;
    if (g.fx || g.melody)
        update(false);
    unlock();
}

JWPLC_BuzzerMode JWPLC_BuzzerClass::mode() const
{
    return g.mode;
}

void JWPLC_BuzzerClass::setArpeggioMs(uint8_t ms)
{
    if (ms < 10)
        ms = 10;
    if (ms > 60)
        ms = 60;
    g.arpMs = ms;
}

uint8_t JWPLC_BuzzerClass::arpeggioMs() const
{
    return g.arpMs;
}

bool JWPLC_BuzzerClass::tone(uint16_t freq, uint16_t durMs)
{
    if (!lock())
        return false;
    startFx(&freq, 1, durMs);
    unlock();
    return true;
}

bool JWPLC_BuzzerClass::beep(uint16_t durMs, uint16_t freq)
{
    return tone(freq, durMs == 0 ? 60 : durMs);
}

bool JWPLC_BuzzerClass::chord(uint16_t durMs, uint16_t freq1, uint16_t freq2, uint16_t freq3, uint16_t freq4)
{
    const uint16_t f[NV] = {freq1, freq2, freq3, freq4};
    if (!lock())
        return false;
    startFx(f, NV, durMs);
    unlock();
    return true;
}

bool JWPLC_BuzzerClass::play(const JWPLC_BuzzerNote *notes, size_t count, bool loop, uint16_t speedPercent)
{
    const JWPLC_BuzzerNote *v[NV] = {notes, nullptr, nullptr, nullptr};
    const size_t n[NV] = {count, 0, 0, 0};
    return playVoices(v, n, loop, speedPercent);
}

bool JWPLC_BuzzerClass::playVoices(const JWPLC_BuzzerNote *const voices[JWPLC_BUZZER_VOICES],
                                   const size_t counts[JWPLC_BUZZER_VOICES], bool loop, uint16_t speedPercent)
{
    bool any = false;
    for (uint8_t i = 0; i < NV; i++)
        any = any || (voices[i] != nullptr && counts[i] > 0);
    if (!any)
        return false;
    if (!lock())
        return false;
    for (uint8_t i = 0; i < NV; i++)
    {
        g.v[i] = Voice();
        g.v[i].notes = voices[i];
        g.v[i].count = voices[i] != nullptr ? counts[i] : 0;
    }
    g.loop = loop;
    g.speed = speedPercent == 0 ? 100 : speedPercent;
    g.melody = true;
    g.fx = false; // como antes: play() corta el tone() en curso
    g.arpIdx = 0;
    g.arpNextUs = 0;
    startVoices(esp_timer_get_time());
    update(false);
    unlock();
    return true;
}

void JWPLC_BuzzerClass::stop()
{
    if (!lock())
        return;
    esp_timer_stop(g.timer);
    g.melody = false;
    g.fx = false;
    allOff();
    unlock();
}

bool JWPLC_BuzzerClass::isPlaying() const
{
    return g.melody;
}

bool JWPLC_BuzzerClass::isBusy() const
{
    return g.fx || g.melody;
}

#else // !JWPLC_HAS_BUZZER: variante sin buzzer, la API compila y no hace nada.

void JWPLC_BuzzerClass::setVolume(uint8_t) {}
uint8_t JWPLC_BuzzerClass::volume() const { return 0; }
void JWPLC_BuzzerClass::setEnabled(bool) {}
bool JWPLC_BuzzerClass::enabled() const { return false; }
void JWPLC_BuzzerClass::setMode(JWPLC_BuzzerMode) {}
JWPLC_BuzzerMode JWPLC_BuzzerClass::mode() const { return JWPLC_BUZZER_ARPEGGIO; }
void JWPLC_BuzzerClass::setArpeggioMs(uint8_t) {}
uint8_t JWPLC_BuzzerClass::arpeggioMs() const { return 0; }
bool JWPLC_BuzzerClass::tone(uint16_t, uint16_t) { return false; }
bool JWPLC_BuzzerClass::beep(uint16_t, uint16_t) { return false; }
bool JWPLC_BuzzerClass::chord(uint16_t, uint16_t, uint16_t, uint16_t, uint16_t) { return false; }
bool JWPLC_BuzzerClass::play(const JWPLC_BuzzerNote *, size_t, bool, uint16_t) { return false; }
bool JWPLC_BuzzerClass::playVoices(const JWPLC_BuzzerNote *const[JWPLC_BUZZER_VOICES], const size_t[JWPLC_BUZZER_VOICES], bool, uint16_t) { return false; }
void JWPLC_BuzzerClass::stop() {}
bool JWPLC_BuzzerClass::isPlaying() const { return false; }
bool JWPLC_BuzzerClass::isBusy() const { return false; }

#endif
