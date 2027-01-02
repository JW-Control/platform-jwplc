// Driver del ADS1115 de la JWPLC Basic v3 (entradas analógicas aisladas) y objeto JWPLC_AI. Ver jwplc_analog.h.
#include "jwplc_hardware_config.h"
#include "jwplc_analog.h"

#include <Arduino.h>

#if defined(JWPLC_HAS_ADS1115) && JWPLC_HAS_ADS1115

#include "jwplc_i2c_bridge.h"
#include "jwplc_identity.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "nvs.h"

// Arduino.h redirige analogRead()/analogReadMilliVolts() a los wrappers de abajo; aquí se llaman las del ESP32.
#undef analogRead
#undef analogReadMilliVolts

namespace
{
    constexpr uint8_t  ADS_ADDR       = 0x48;
    constexpr uint8_t  REG_CONVERSION = 0x00;
    constexpr uint8_t  REG_CONFIG     = 0x01;
    // OS=1 (convertir), MODE=1 (una conversión), DR=101 (250 SPS, 4 ms), comparador apagado (COMP_QUE=11).
    // MUX (AINx contra GND) y PGA se agregan por canal.
    constexpr uint16_t CFG_BASE       = 0x8000u | (1u << 8) | (5u << 5) | 0x0003u;
    constexpr uint16_t CFG_SYNC       = 0x8000u | (1u << 8) | (7u << 5) | 0x0003u; // 860 SPS: 1,2 ms (1,3 como máximo)
    constexpr uint8_t  SLOTS          = 8;     // conversiones por ciclo de red, entre todas las entradas
    constexpr int32_t  LATE_US        = 500;   // un arranque más tarde que esto desafina el ciclo: se descarta
    constexpr uint32_t STALE_MS       = 1000;  // sin un ciclo bueno en este tiempo la lectura deja de valer
    constexpr uint16_t PGA_2048       = 2u;  // ±2,048 V: el que se usa (ver pgaDe)
    constexpr uint16_t PGA_1024       = 3u;  // ±1,024 V: ya no se usa (otra ganancia que la calibrada)
    constexpr uint32_t CONV_MS        = 5;   // 4 ms de conversión + margen
    constexpr uint32_t RETRY_MS       = 1000;
    constexpr uint8_t  MAX_FAILS      = 5;
    constexpr uint8_t  MAX_TAPS       = 32;
    constexpr uint8_t  TAPS[4]        = {1, 4, 16, 32};

    struct Canal
    {
        uint8_t  modo = AI_0_10V;
        uint8_t  filtro = AI_FILTER_LOW;
        bool     filtroFijo = false; // lo fijó el programa
        bool     shuntFijo = false;  // igual
        uint16_t shunt = 500;        // Ω redondeados: casar la tabla de corriente
        float    shuntOhm = 500.0f;  // Ω exactos (medidos con el multímetro o AI_SHUNT_250/500)
        float    escMin = 0.0f;
        float    escMax = 100.0f;
        // Promedio móvil en µV del borne.
        int32_t  muestras[MAX_TAPS] = {};
        uint8_t  pos = 0;
        uint8_t  llenas = 0;
        uint8_t  seguidas = 0;       // muestras desde el último cambio (hasta MAX_TAPS), para calibrar
        int64_t  suma = 0;
        volatile int32_t uv = 0;     // valor filtrado publicado (µV del borne)
        volatile bool valido = false;
    };

    Canal    g_ch[JWPLC_AI_CHANNELS];

    // Calibración: una tabla por canal y por tipo de señal. Dos blobs en la NVS: «fab» lo escribe JW Control antes de
    // vender el equipo y «ai» es del usuario. CONFIG solo toca el del usuario.
    constexpr uint8_t  CAL_VERSION = 1;
    struct CalStore
    {
        uint32_t version;
        JWPLC_AICalTable t[JWPLC_AI_CHANNELS][2];
    };
    CalStore g_cal = {}; // usuario
    CalStore g_fab = {}; // fábrica
    bool     g_calLoaded = false;
    portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

    bool     g_present = false;
    bool     g_probed = false;
    bool     g_converting = false;
    uint8_t  g_channel = 0;
    uint8_t  g_fails = 0;
    uint16_t g_convPga = PGA_2048;
    uint32_t g_convStartMs = 0;
    uint32_t g_lastProbeMs = 0;

    // Configuración de CONFIG y modo sincronizado con la red.
    constexpr uint8_t CFG_VERSION = 1;
    struct CfgStore
    {
        uint8_t        version;
        JWPLC_AIConfig c;
    };
    JWPLC_AIConfig g_cfg = {JWPLC_AI_MAINS_DEFAULT, {AI_FILTER_LOW, AI_FILTER_LOW, AI_FILTER_LOW, AI_FILTER_LOW}};
    // Shunt por entrada elegido en CONFIG. Clave propia «shunt»: «cfg» conserva su formato y lo ya guardado sigue valiendo.
    constexpr uint8_t SHUNT_VERSION = 1;
    struct ShuntStore
    {
        uint8_t version;
        float   ohm[JWPLC_AI_CHANNELS];
    };
    ShuntStore g_shunt = {SHUNT_VERSION, {500.0f, 500.0f, 500.0f, 500.0f}};

    bool ohmValido(float ohm)
    {
        return ohm >= 1.0f && ohm <= 60000.0f; // con NAN da false
    }
    volatile uint8_t g_mains = JWPLC_AI_MAINS_DEFAULT; // vigente
    bool             g_mainsFixed = false;             // lo fijó el programa
    TaskHandle_t       g_syncTask = nullptr;
    esp_timer_handle_t g_syncTimer = nullptr;
    uint8_t          g_syncRunning = AI_MAINS_FAST;    // red con la que corre el temporizador; AI_MAINS_FAST = parado
    volatile bool    g_syncOn = false;
    volatile bool    g_syncBusy = false;
    volatile bool    g_syncRestart = false;

    int8_t indice(uint16_t entrada)
    {
        if (jwplc_isAnalogPinValue(entrada))
            return (int8_t)(entrada & 0xFFu);
        if (entrada < JWPLC_AI_CHANNELS)
            return (int8_t)entrada;
        return -1;
    }

    // Siempre ±2,048 V (30/12, con el propietario): así la calibración de tensión vale tal cual para 4-20 mA con
    // cualquier shunt. Con ±1,024 V el ADS1115 tiene otra ganancia y otro desvío y habría que calibrar aparte. Con
    // 250 Ω, 20 mA dan 0,83 V en el ADC: ~13 600 cuentas, 1,5 µA por cuenta, de sobra.
    uint16_t pgaDe(const Canal &)
    {
        return PGA_2048;
    }

    void reiniciarFiltro(Canal &c)
    {
        c.pos = 0;
        c.llenas = 0;
        c.seguidas = 0;
        c.suma = 0;
    }

    // La bornera va al revés que el ADS1115 (medido borne por borne el 30/12): la primera entrada, AI0_0, es AIN3.
    // Solo aquí se usa el número del chip; canal, calibración, CONFIG, IDLE y API usan el de la entrada.
    constexpr uint8_t ainDe(uint8_t ch)
    {
        return (uint8_t)(JWPLC_AI_CHANNELS - 1u - ch);
    }

    bool startConversion(uint8_t ch, uint16_t base = CFG_BASE)
    {
        g_convPga = pgaDe(g_ch[ch]);
        const uint16_t cfg = base | (uint16_t)((4u + ainDe(ch)) << 12) | (uint16_t)(g_convPga << 9);
        const uint8_t data[2] = {(uint8_t)(cfg >> 8), (uint8_t)(cfg & 0xFF)};
        return jwplcI2C_writeRegs(ADS_ADDR, REG_CONFIG, 2, data) == 0;
    }

    bool readConversion(int16_t *raw)
    {
        uint8_t data[2] = {0, 0};
        if (jwplcI2C_readRegs(ADS_ADDR, REG_CONVERSION, 2, data) != 0)
            return false;
        *raw = (int16_t)(((uint16_t)data[0] << 8) | data[1]);
        return true;
    }

    // µV en el borne: LSB = FS/32768 en el ADC, por el divisor 100k/20k (×6).
    // ±2,048 V -> 375 µV/LSB; ±1,024 V -> 187,5 µV/LSB.
    // Conserva el signo: un desvío negativo del cero también se calibra. Lo publicado se limita a 0 en leerCanal().
    int32_t rawToMicroVolts(int32_t raw, uint16_t pga)
    {
        return (pga == PGA_1024) ? (raw * 375) / 2 : raw * 375;
    }

    void agregarMuestra(Canal &c, int32_t uv)
    {
        const uint8_t n = TAPS[c.filtro & 3];
        if (c.llenas >= n)
        {
            // Quitar la muestra más vieja de la ventana actual.
            const uint8_t vieja = (uint8_t)((c.pos + MAX_TAPS - n) % MAX_TAPS);
            c.suma -= c.muestras[vieja];
        }
        else
        {
            c.llenas++;
        }
        c.muestras[c.pos] = uv;
        c.suma += uv;
        c.pos = (uint8_t)((c.pos + 1) % MAX_TAPS);
        if (c.seguidas < MAX_TAPS)
            c.seguidas++;
        c.uv = (int32_t)(c.suma / c.llenas);
        c.valido = true;
    }

    void markAbsent()
    {
        g_present = false;
        g_converting = false;
        portENTER_CRITICAL(&g_mux);
        for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
        {
            g_ch[i].valido = false;
            reiniciarFiltro(g_ch[i]);
        }
        portEXIT_CRITICAL(&g_mux);
    }

    bool sirve(const JWPLC_AICalTable &t, uint8_t ch, uint8_t kind)
    {
        return jwplcAnalogCalCount(&t) >= JWPLC_AI_CAL_MIN_POINTS && (kind == JWPLC_AI_CAL_V || t.shunt == g_ch[ch].shunt);
    }

    // Tabla vigente. Si ninguna corresponde al shunt actual devuelve la que haya, para que CONFIG pueda avisarlo.
    const JWPLC_AICalTable &vigente(uint8_t ch, uint8_t kind)
    {
        const JWPLC_AICalTable &u = g_cal.t[ch][kind];
        const JWPLC_AICalTable &f = g_fab.t[ch][kind];
        if (sirve(u, ch, kind))
            return u;
        if (sirve(f, ch, kind))
            return f;
        return u.mask != 0 ? u : f;
    }

    // El shunt queda en paralelo con el divisor 100k/20k (120 kΩ al borne): con 500 Ω eso es -0,4 % de corriente.
    constexpr float DIVISOR_OHM = 120000.0f;
    float shuntEfectivo(int8_t i)
    {
        const float r = g_ch[i].shuntOhm > 0.0f ? g_ch[i].shuntOhm : 500.0f;
        return r * DIVISOR_OHM / (r + DIVISOR_OHM);
    }

    bool leerCanal(int8_t i, int32_t *uv)
    {
        if (i < 0 || i >= jwplcIdentityAnalogInputs() || !g_present || !g_ch[i].valido)
            return false;
        int32_t v = g_ch[i].uv;
        const uint8_t kind = g_ch[i].modo == AI_0_10V ? JWPLC_AI_CAL_V : JWPLC_AI_CAL_MA;
        JWPLC_AICalTable t;
        if (kind == JWPLC_AI_CAL_MA && sirve(vigente((uint8_t)i, kind), (uint8_t)i, kind))
        {
            // Tabla de corriente: da µA × shunt redondeado; se pasa a µV del borne con el shunt real en paralelo
            // con el divisor, que es lo que divide miliamperiosDe().
            jwplcAnalogCalGet((uint8_t)i, kind, &t);
            const int32_t c = jwplcAnalogCalApply(&t, kind, g_ch[i].shunt, v);
            v = (int32_t)lroundf((float)c * shuntEfectivo(i) / (float)g_ch[i].shunt);
        }
        else if (vigente((uint8_t)i, JWPLC_AI_CAL_V).mask != 0)
        {
            // Tensión, o corriente sin tabla propia: la calibración de tensión corrige el borne y la corriente sale
            // de dividir por el shunt (calibrar solo en voltios ya sirve para 4-20 mA si el shunt es conocido).
            jwplcAnalogCalGet((uint8_t)i, JWPLC_AI_CAL_V, &t);
            v = jwplcAnalogCalApply(&t, JWPLC_AI_CAL_V, 0, v);
        }
        *uv = v < 0 ? 0 : v;
        return true;
    }

    void leerBlob(nvs_handle_t h, const char *clave, CalStore *destino)
    {
        static CalStore leida; // fuera de la pila de la tarea del sistema
        size_t len = sizeof(leida);
        if (nvs_get_blob(h, clave, &leida, &len) != ESP_OK || len != sizeof(leida) || leida.version != CAL_VERSION)
            return;
        portENTER_CRITICAL(&g_mux);
        *destino = leida;
        portEXIT_CRITICAL(&g_mux);
    }

    // Con g_mux tomado.
    void ponerShunt(Canal &c, float ohm)
    {
        c.shuntOhm = ohm;
        c.shunt = (uint16_t)lroundf(ohm);
        reiniciarFiltro(c);
    }

    void aplicarConfig()
    {
        portENTER_CRITICAL(&g_mux);
        if (!g_mainsFixed)
            g_mains = g_cfg.mains;
        for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
            if (!g_ch[i].filtroFijo && g_ch[i].filtro != g_cfg.filter[i])
            {
                g_ch[i].filtro = g_cfg.filter[i];
                reiniciarFiltro(g_ch[i]);
            }
        for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
            if (!g_ch[i].shuntFijo && g_ch[i].shuntOhm != g_shunt.ohm[i])
                ponerShunt(g_ch[i], g_shunt.ohm[i]);
        portEXIT_CRITICAL(&g_mux);
    }

    bool configValida(const JWPLC_AIConfig &c)
    {
        bool ok = c.mains <= AI_MAINS_50HZ;
        for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
            ok = ok && c.filter[i] <= AI_FILTER_HIGH;
        return ok;
    }

    void cargarConfig()
    {
        nvs_handle_t h;
        if (nvs_open("jwai", NVS_READONLY, &h) == ESP_OK)
        {
            CfgStore s;
            size_t len = sizeof(s);
            if (nvs_get_blob(h, "cfg", &s, &len) == ESP_OK && len == sizeof(s) && s.version == CFG_VERSION && configValida(s.c))
                g_cfg = s.c;
            ShuntStore r;
            len = sizeof(r);
            if (nvs_get_blob(h, "shunt", &r, &len) == ESP_OK && len == sizeof(r) && r.version == SHUNT_VERSION)
                for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
                    if (ohmValido(r.ohm[i]))
                        g_shunt.ohm[i] = r.ohm[i];
            nvs_close(h);
        }
        aplicarConfig();
    }

    // Tarea del modo sincronizado. El temporizador la despierta 8 veces por ciclo de red: lee la conversión anterior y arranca
    // la siguiente. Lo que tiene que caer a tiempo es el arranque; si se atrasa o se pierde uno, ese ciclo no cuenta y queda
    // el último valor bueno.
    void syncTask(void *)
    {
        int32_t  suma[JWPLC_AI_CHANNELS] = {};
        uint8_t  cuenta[JWPLC_AI_CHANNELS] = {};
        bool     malo[JWPLC_AI_CHANNELS] = {};
        uint32_t bueno[JWPLC_AI_CHANNELS] = {};
        uint8_t  slot = 0;
        int8_t   pendiente = -1;
        int64_t  inicio = 0;
        for (;;)
        {
            const uint32_t avisos = ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            g_syncBusy = true;
            const uint8_t canales = jwplcIdentityAnalogInputs();
            if (!g_syncOn || !g_present || canales == 0)
            {
                pendiente = -1;
                g_syncBusy = false;
                continue;
            }
            if (g_syncRestart)
            {
                g_syncRestart = false;
                pendiente = -1;
                slot = SLOTS;
                for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
                {
                    malo[i] = true;
                    bueno[i] = millis();
                }
            }
            if (pendiente >= 0)
            {
                int16_t raw = 0;
                if (readConversion(&raw))
                {
                    g_fails = 0;
                    suma[pendiente] += raw;
                    cuenta[pendiente]++;
                }
                else
                {
                    malo[pendiente] = true;
                    g_fails++;
                }
                pendiente = -1;
            }
            if (avisos > 1)
            {
                // Se perdió al menos un arranque: el ciclo entero se descarta.
                for (uint8_t i = 0; i < canales; ++i)
                    malo[i] = true;
                slot = SLOTS;
            }
            if (slot >= SLOTS)
            {
                const uint32_t ahora = millis();
                portENTER_CRITICAL(&g_mux);
                for (uint8_t i = 0; i < canales; ++i)
                {
                    if (!malo[i] && cuenta[i] == SLOTS / canales)
                    {
                        agregarMuestra(g_ch[i], rawToMicroVolts(suma[i], PGA_2048) / cuenta[i]);
                        bueno[i] = ahora;
                    }
                    else if ((uint32_t)(ahora - bueno[i]) > STALE_MS)
                    {
                        g_ch[i].valido = false;
                        reiniciarFiltro(g_ch[i]);
                    }
                    suma[i] = 0;
                    cuenta[i] = 0;
                    malo[i] = false;
                }
                portEXIT_CRITICAL(&g_mux);
                slot = 0;
            }

            const uint8_t ch = (uint8_t)(slot % canales);
            const int64_t t = esp_timer_get_time();
            if (slot == 0)
                inicio = t;
            if (startConversion(ch, CFG_SYNC))
            {
                pendiente = (int8_t)ch;
                const int64_t debido = inicio + (int64_t)slot * (g_syncRunning == AI_MAINS_50HZ ? 2500 : 2083);
                const int64_t tarde = esp_timer_get_time() - debido;
                if (tarde > LATE_US + 300 || t - debido < -LATE_US) // 300: lo que dura la orden por I2C
                    malo[ch] = true;
            }
            else
            {
                malo[ch] = true;
                g_fails++;
            }
            slot++;
            if (g_fails >= MAX_FAILS)
                markAbsent();
            g_syncBusy = false;
        }
    }

    void syncStop()
    {
        if (g_syncRunning == AI_MAINS_FAST)
            return;
        g_syncOn = false;
        esp_timer_stop(g_syncTimer);
        g_syncRunning = AI_MAINS_FAST;
    }

    // true si el modo sincronizado quedó andando.
    bool syncStart(uint8_t red)
    {
        if (g_syncRunning == red)
            return true;
        syncStop();
        if (g_syncTask == nullptr &&
            xTaskCreatePinnedToCore(syncTask, "jwplcAI", 3072, nullptr, 4, &g_syncTask, 0) != pdPASS)
        {
            g_syncTask = nullptr;
            return false;
        }
        if (g_syncTimer == nullptr)
        {
            esp_timer_create_args_t a = {};
            a.callback = [](void *) { xTaskNotifyGive(g_syncTask); };
            a.name = "jwplcAI";
            if (esp_timer_create(&a, &g_syncTimer) != ESP_OK)
            {
                g_syncTimer = nullptr;
                return false;
            }
        }
        portENTER_CRITICAL(&g_mux);
        for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
            reiniciarFiltro(g_ch[i]);
        portEXIT_CRITICAL(&g_mux);
        g_converting = false;
        g_syncRestart = true;
        g_syncRunning = red;
        g_syncOn = true;
        if (esp_timer_start_periodic(g_syncTimer, red == AI_MAINS_50HZ ? 2500 : 2083) != ESP_OK)
        {
            g_syncOn = false;
            g_syncRunning = AI_MAINS_FAST;
            return false;
        }
        return true;
    }

    void cargarCalibracion()
    {
        g_calLoaded = true;
        nvs_handle_t h;
        if (nvs_open("jwcal", NVS_READONLY, &h) != ESP_OK)
            return; // nunca se calibró
        leerBlob(h, "fab", &g_fab);
        leerBlob(h, "ai", &g_cal);
        nvs_close(h);
    }

    float miliamperiosDe(int8_t i, int32_t uv)
    {
        return (uv / 1000.0f) / shuntEfectivo(i); // mV / Ω = mA
    }

    // Escala S7 según el modo: 0..27648 = 0..10 V, 0..20 mA o 4..20 mA.
    long s7De(int8_t i, int32_t uv)
    {
        float s7 = 0.0f;
        switch (g_ch[i].modo)
        {
        case AI_0_20MA:
            s7 = miliamperiosDe(i, uv) * 27648.0f / 20.0f;
            break;
        case AI_4_20MA:
            s7 = (miliamperiosDe(i, uv) - 4.0f) * 27648.0f / 16.0f;
            if (s7 < -4864.0f)
                s7 = -4864.0f;  // tope inferior del S7 en 4–20 mA
            break;
        default:
            s7 = (uv / 1000.0f) * 27648.0f / 10000.0f;
            break;
        }
        if (s7 > 32767.0f)
            s7 = 32767.0f;
        return lroundf(s7);
    }
}

extern "C" bool jwplcAnalogCalSample(uint8_t ch, int32_t *uv, int32_t *peakToPeak)
{
    if (ch >= JWPLC_AI_CHANNELS || !g_present)
        return false;
    int64_t suma = 0;
    int32_t lo = INT32_MAX, hi = INT32_MIN;
    portENTER_CRITICAL(&g_mux);
    const bool llena = g_ch[ch].seguidas >= MAX_TAPS;
    for (uint8_t k = 0; k < MAX_TAPS; ++k)
    {
        const int32_t v = g_ch[ch].muestras[k];
        suma += v;
        if (v < lo)
            lo = v;
        if (v > hi)
            hi = v;
    }
    portEXIT_CRITICAL(&g_mux);
    if (!llena)
        return false;
    *uv = (int32_t)(suma / MAX_TAPS);
    *peakToPeak = hi - lo;
    return true;
}

extern "C" void jwplcAnalogCalGet(uint8_t ch, uint8_t kind, JWPLC_AICalTable *out)
{
    if (ch >= JWPLC_AI_CHANNELS || kind > JWPLC_AI_CAL_MA)
    {
        *out = JWPLC_AICalTable{};
        return;
    }
    portENTER_CRITICAL(&g_mux);
    *out = vigente(ch, kind);
    portEXIT_CRITICAL(&g_mux);
}

extern "C" bool jwplcAnalogCalSave(uint8_t ch, uint8_t kind, const JWPLC_AICalTable *table)
{
    if (ch >= JWPLC_AI_CHANNELS || kind > JWPLC_AI_CAL_MA)
        return false;
    if (table->mask != 0 && jwplcAnalogCalCount(table) < JWPLC_AI_CAL_MIN_POINTS)
        return false;
    static CalStore nueva; // la llama solo CONFIG
    portENTER_CRITICAL(&g_mux);
    nueva = g_cal;
    portEXIT_CRITICAL(&g_mux);
    nueva.version = CAL_VERSION;
    nueva.t[ch][kind] = *table;
    nvs_handle_t h;
    if (nvs_open("jwcal", NVS_READWRITE, &h) != ESP_OK)
        return false;
    const bool ok = nvs_set_blob(h, "ai", &nueva, sizeof(nueva)) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (!ok)
        return false;
    portENTER_CRITICAL(&g_mux);
    g_cal = nueva;
    portEXIT_CRITICAL(&g_mux);
    return true;
}

extern "C" bool jwplcAnalogCalIsFactory(uint8_t ch, uint8_t kind)
{
    return jwplcAnalogCalHasFactory(ch, kind) && &vigente(ch, kind) == &g_fab.t[ch][kind];
}

extern "C" bool jwplcAnalogCalHasFactory(uint8_t ch, uint8_t kind)
{
    return ch < JWPLC_AI_CHANNELS && kind <= JWPLC_AI_CAL_MA && g_fab.t[ch][kind].mask != 0;
}

extern "C" bool jwplcAnalogCalSetFactory(void)
{
    static CalStore nueva;
    bool hay = false;
    portENTER_CRITICAL(&g_mux);
    for (uint8_t c = 0; c < JWPLC_AI_CHANNELS; ++c)
        for (uint8_t k = 0; k < 2; ++k)
        {
            hay = hay || g_cal.t[c][k].mask != 0;
            nueva.t[c][k] = g_cal.t[c][k].mask != 0 ? g_cal.t[c][k] : g_fab.t[c][k];
        }
    portEXIT_CRITICAL(&g_mux);
    nueva.version = CAL_VERSION;
    if (!hay)
        return false;
    nvs_handle_t h;
    if (nvs_open("jwcal", NVS_READWRITE, &h) != ESP_OK)
        return false;
    bool ok = nvs_set_blob(h, "fab", &nueva, sizeof(nueva)) == ESP_OK && nvs_commit(h) == ESP_OK;
    if (ok)
    {
        portENTER_CRITICAL(&g_mux);
        g_fab = nueva;
        portEXIT_CRITICAL(&g_mux);
        // Si faltara energía aquí, la del usuario queda igual a la de fábrica: no se pierde nada.
        ok = nvs_erase_key(h, "ai") == ESP_OK && nvs_commit(h) == ESP_OK;
        if (ok)
        {
            portENTER_CRITICAL(&g_mux);
            g_cal = CalStore{};
            portEXIT_CRITICAL(&g_mux);
        }
    }
    nvs_close(h);
    return ok;
}

extern "C" bool jwplcAnalogCalGetStored(uint8_t ch, uint8_t kind, bool factory, JWPLC_AICalTable *out)
{
    *out = JWPLC_AICalTable{};
    if (ch >= JWPLC_AI_CHANNELS || kind > JWPLC_AI_CAL_MA)
        return false;
    if (!g_calLoaded)
        cargarCalibracion();
    portENTER_CRITICAL(&g_mux);
    *out = factory ? g_fab.t[ch][kind] : g_cal.t[ch][kind];
    portEXIT_CRITICAL(&g_mux);
    return out->mask != 0;
}

extern "C" bool jwplcAnalogCalWriteFactory(uint8_t ch, uint8_t kind, const JWPLC_AICalTable *table)
{
    if (ch >= JWPLC_AI_CHANNELS || kind > JWPLC_AI_CAL_MA || jwplcAnalogCalCount(table) < JWPLC_AI_CAL_MIN_POINTS)
        return false;
    if (!g_calLoaded)
        cargarCalibracion();
    static CalStore nueva;
    portENTER_CRITICAL(&g_mux);
    nueva = g_fab;
    portEXIT_CRITICAL(&g_mux);
    nueva.version = CAL_VERSION;
    nueva.t[ch][kind] = *table;
    nvs_handle_t h;
    if (nvs_open("jwcal", NVS_READWRITE, &h) != ESP_OK)
        return false;
    const bool ok = nvs_set_blob(h, "fab", &nueva, sizeof(nueva)) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (ok)
    {
        portENTER_CRITICAL(&g_mux);
        g_fab = nueva;
        portEXIT_CRITICAL(&g_mux);
    }
    return ok;
}

extern "C" int32_t jwplcAnalogCalApply(const JWPLC_AICalTable *t, uint8_t kind, uint16_t shunt, int32_t uv)
{
    if (jwplcAnalogCalCount(t) < JWPLC_AI_CAL_MIN_POINTS || (kind == JWPLC_AI_CAL_MA && t->shunt != shunt))
        return uv;
    // Todo en µV del borne: mV × 1000, o µA × Ω.
    const int64_t k = kind == JWPLC_AI_CAL_MA ? shunt : 1000;
    int8_t a = -1, b = -1; // tramo: los dos puntos que encierran la medida, o los dos últimos del lado por el que se sale
    for (uint8_t i = 0; i < JWPLC_AI_CAL_POINTS; ++i)
    {
        if ((t->mask & (1u << i)) == 0)
            continue;
        if (b >= 0 && uv <= t->raw[b])
            break;
        a = b;
        b = (int8_t)i;
    }
    if (a < 0)
    {
        // La medida cae antes del segundo punto.
        a = b;
        b = -1;
        for (uint8_t i = (uint8_t)(a + 1); i < JWPLC_AI_CAL_POINTS && b < 0; ++i)
            if (t->mask & (1u << i))
                b = (int8_t)i;
    }
    const int64_t dRaw = (int64_t)t->raw[b] - t->raw[a];
    if (dRaw <= 0)
        return uv;
    return (int32_t)(t->real[a] * k + ((int64_t)uv - t->raw[a]) * ((int64_t)(t->real[b] - t->real[a]) * k) / dRaw);
}

extern "C" uint16_t jwplcAnalogShunt(uint8_t ch)
{
    return ch < JWPLC_AI_CHANNELS ? g_ch[ch].shunt : 0;
}

extern "C" void jwplcAnalogTick(void)
{
    const uint32_t now = millis();

    // Variante de fábrica (jwplc_identity): sin AI no se habla con el ADS1115; con 2 AI solo se convierten AI0_0 y AI0_1.
    // Sin identidad grabada vale 4, como hasta ahora.
    const uint8_t canales = jwplcIdentityAnalogInputs();
    if (canales == 0)
        return;

    if (!g_calLoaded)
    {
        cargarCalibracion();
        cargarConfig();
    }

    if (!g_present)
    {
        syncStop();
        if (g_syncBusy)
            return;
        if (g_probed && (uint32_t)(now - g_lastProbeMs) < RETRY_MS)
            return;
        g_probed = true;
        g_lastProbeMs = now;
        if (jwplcI2C_probe(ADS_ADDR) != 0)
            return;
        g_present = true;
        g_fails = 0;
        g_channel = 0;
    }

    // Con 60 o 50 Hz convierte syncTask; aquí solo se arranca, se para y se cambia de red.
    const uint8_t red = g_mains;
    if (red != AI_MAINS_FAST)
    {
        if (g_converting && (uint32_t)(now - g_convStartMs) < CONV_MS)
            return;
        if (syncStart(red))
            return;
    }
    else if (g_syncRunning != AI_MAINS_FAST)
    {
        syncStop();
        portENTER_CRITICAL(&g_mux);
        for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
            reiniciarFiltro(g_ch[i]);
        portEXIT_CRITICAL(&g_mux);
    }
    if (g_syncBusy)
        return;

    if (g_converting)
    {
        if ((uint32_t)(now - g_convStartMs) < CONV_MS)
            return;
        int16_t raw = 0;
        if (readConversion(&raw))
        {
            g_fails = 0;
            const int32_t uv = rawToMicroVolts(raw, g_convPga);
            portENTER_CRITICAL(&g_mux);
            agregarMuestra(g_ch[g_channel], uv);
            portEXIT_CRITICAL(&g_mux);
        }
        else if (++g_fails >= MAX_FAILS)
        {
            markAbsent();
            return;
        }
        g_converting = false;
        g_channel = (uint8_t)((g_channel + 1) % canales);
    }

    if (g_channel >= canales)
        g_channel = 0;
    if (startConversion(g_channel))
    {
        g_converting = true;
        g_convStartMs = now;
    }
    else if (++g_fails >= MAX_FAILS)
    {
        markAbsent();
    }
}

// =====================================================
// JWPLC_AI
// =====================================================

JWPLC_AIClass JWPLC_AI;

void JWPLC_AIClass::mode(uint16_t entrada, uint8_t m)
{
    const int8_t i = indice(entrada);
    if (i < 0 || m > AI_4_20MA)
        return;
    portENTER_CRITICAL(&g_mux);
    if (g_ch[i].modo != m)
    {
        g_ch[i].modo = m;
        reiniciarFiltro(g_ch[i]);  // puede cambiar el PGA: no mezclar muestras
    }
    portEXIT_CRITICAL(&g_mux);
}

uint8_t JWPLC_AIClass::mode(uint16_t entrada)
{
    const int8_t i = indice(entrada);
    return i < 0 ? AI_0_10V : g_ch[i].modo;
}

void JWPLC_AIClass::shunt(uint16_t entrada, float ohm)
{
    const int8_t i = indice(entrada);
    if (i < 0 || !ohmValido(ohm))
        return;
    portENTER_CRITICAL(&g_mux);
    g_ch[i].shuntFijo = true;
    ponerShunt(g_ch[i], ohm);
    portEXIT_CRITICAL(&g_mux);
}

float JWPLC_AIClass::shunt(uint16_t entrada)
{
    const int8_t i = indice(entrada);
    return i < 0 ? 0.0f : g_ch[i].shuntOhm;
}

void JWPLC_AIClass::filter(uint16_t entrada, uint8_t f)
{
    const int8_t i = indice(entrada);
    if (i < 0 || f > AI_FILTER_HIGH)
        return;
    portENTER_CRITICAL(&g_mux);
    g_ch[i].filtro = f;
    g_ch[i].filtroFijo = true;
    reiniciarFiltro(g_ch[i]);
    portEXIT_CRITICAL(&g_mux);
}

uint8_t JWPLC_AIClass::filter(uint16_t entrada)
{
    const int8_t i = indice(entrada);
    return i < 0 ? AI_FILTER_LOW : g_ch[i].filtro;
}

void JWPLC_AIClass::mains(uint8_t red)
{
    if (red > AI_MAINS_50HZ)
        return;
    portENTER_CRITICAL(&g_mux);
    g_mainsFixed = true;
    g_mains = red;
    portEXIT_CRITICAL(&g_mux);
}

uint8_t JWPLC_AIClass::mains()
{
    return g_mains;
}

extern "C" void jwplcAnalogConfigGet(JWPLC_AIConfig *out)
{
    *out = g_cfg;
}

extern "C" bool jwplcAnalogConfigSave(const JWPLC_AIConfig *cfg)
{
    if (!configValida(*cfg))
        return false;
    CfgStore s = {CFG_VERSION, *cfg};
    nvs_handle_t h;
    if (nvs_open("jwai", NVS_READWRITE, &h) != ESP_OK)
        return false;
    const bool ok = nvs_set_blob(h, "cfg", &s, sizeof(s)) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (!ok)
        return false;
    g_cfg = *cfg;
    aplicarConfig();
    return true;
}

extern "C" bool jwplcAnalogShuntFixed(uint8_t channel)
{
    return channel < JWPLC_AI_CHANNELS && g_ch[channel].shuntFijo;
}

extern "C" bool jwplcAnalogShuntSave(uint8_t channel, float ohm)
{
    if (channel >= JWPLC_AI_CHANNELS || !ohmValido(ohm))
        return false;
    ShuntStore s = g_shunt;
    s.ohm[channel] = ohm;
    nvs_handle_t h;
    if (nvs_open("jwai", NVS_READWRITE, &h) != ESP_OK)
        return false;
    const bool ok = nvs_set_blob(h, "shunt", &s, sizeof(s)) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    if (!ok)
        return false;
    g_shunt = s;
    aplicarConfig();
    return true;
}

extern "C" float jwplcAnalogShuntMilliamps(uint8_t channel, int32_t uv)
{
    if (channel >= JWPLC_AI_CHANNELS)
        return 0.0f;
    if (vigente(channel, JWPLC_AI_CAL_V).mask != 0)
    {
        JWPLC_AICalTable t;
        jwplcAnalogCalGet(channel, JWPLC_AI_CAL_V, &t);
        uv = jwplcAnalogCalApply(&t, JWPLC_AI_CAL_V, 0, uv);
    }
    return miliamperiosDe((int8_t)channel, uv < 0 ? 0 : uv);
}

extern "C" bool jwplcAnalogMainsFixed(void)
{
    return g_mainsFixed;
}

extern "C" bool jwplcAnalogFilterFixed(uint8_t channel)
{
    return channel < JWPLC_AI_CHANNELS && g_ch[channel].filtroFijo;
}

void JWPLC_AIClass::scale(uint16_t entrada, float minimo, float maximo)
{
    const int8_t i = indice(entrada);
    if (i < 0)
        return;
    g_ch[i].escMin = minimo;
    g_ch[i].escMax = maximo;
}

long JWPLC_AIClass::read(uint16_t entrada)
{
    const int8_t i = indice(entrada);
    int32_t uv = 0;
    return leerCanal(i, &uv) ? s7De(i, uv) : 0;
}

float JWPLC_AIClass::value(uint16_t entrada)
{
    const int8_t i = indice(entrada);
    int32_t uv = 0;
    if (!leerCanal(i, &uv))
        return g_ch[i < 0 ? 0 : i].escMin;
    const float p = s7De(i, uv) / 27648.0f;
    return g_ch[i].escMin + p * (g_ch[i].escMax - g_ch[i].escMin);
}

float JWPLC_AIClass::volts(uint16_t entrada)
{
    return millivolts(entrada) / 1000.0f;
}

long JWPLC_AIClass::millivolts(uint16_t entrada)
{
    int32_t uv = 0;
    return leerCanal(indice(entrada), &uv) ? (uv + 500) / 1000 : 0;
}

float JWPLC_AIClass::milliamps(uint16_t entrada)
{
    const int8_t i = indice(entrada);
    int32_t uv = 0;
    return leerCanal(i, &uv) ? miliamperiosDe(i, uv) : 0.0f;
}

uint8_t JWPLC_AIClass::fault(uint16_t entrada)
{
    const int8_t i = indice(entrada);
    int32_t uv = 0;
    if (!leerCanal(i, &uv))
        return AI_NO_MODULE;
    if (g_ch[i].modo == AI_0_10V)
        return (uv >= 12000000) ? AI_OVERRANGE : AI_OK;
    const float ma = miliamperiosDe(i, uv);
    if (g_ch[i].modo == AI_4_20MA && ma < 3.8f)
        return AI_OPEN_LOOP;
    return (ma > 20.5f) ? AI_OVERRANGE : AI_OK;
}

bool JWPLC_AIClass::present()
{
    return g_present && jwplcIdentityAnalogInputs() > 0;
}

bool JWPLC_AIClass::calibrated(uint16_t entrada)
{
    const int8_t i = indice(entrada);
    if (i < 0)
        return false;
    const uint8_t kind = g_ch[i].modo == AI_0_10V ? JWPLC_AI_CAL_V : JWPLC_AI_CAL_MA;
    return sirve(vigente((uint8_t)i, kind), (uint8_t)i, kind);
}

extern "C" void jwplcLoopYieldHook(void); // leer una AI cuenta como esperar (vigilante, main.cpp)

extern "C" uint16_t jwplc_analogRead(uint16_t pin)
{
    jwplcLoopYieldHook();
    if (jwplc_isAnalogPinValue(pin))
    {
        const long v = JWPLC_AI.read(pin);
        return (uint16_t)(v < 0 ? 0 : v);
    }
    return analogRead((uint8_t)pin);
}

extern "C" uint32_t jwplc_analogReadMilliVolts(uint16_t pin)
{
    jwplcLoopYieldHook();
    if (jwplc_isAnalogPinValue(pin))
        return (uint32_t)JWPLC_AI.millivolts(pin);
    return analogReadMilliVolts((uint8_t)pin);
}

#endif // JWPLC_HAS_ADS1115
