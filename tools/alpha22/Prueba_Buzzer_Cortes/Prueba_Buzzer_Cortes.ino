/*
  Prueba_Buzzer_Cortes (banco, JWPLC Basic v3)

  Dice si la mezcla del buzzer se corta mientras se guarda en la microSD o se escribe un ajuste en la flash (NVS).
  La mezcla cambia el sonido 16 000 veces por segundo desde una interrupcion del nucleo 0. Aqui corre otra interrupcion
  igual (mismo temporizador, ritmo y nucleo) que anota cuanto paso desde la anterior: lo que la retrasa a ella tambien
  retrasa al sonido. Es una medida indirecta; al oido se confirma aparte.

  Suena muy bajo (VOLUMEN de 255). No mueve salidas. Usa solo /p_buz.bin y el espacio NVS «p_buzzer», y los borra al final.
  WiFi: con prueba_wifi_cred.h junto al sketch (git lo ignora). Solo en placas con la antena puesta. Dura ~45 s.

  Lineas:
    CORTES | caso | suena | muestras % de las esperadas | hueco maximo us | huecos >0,25 ms | >1 ms | >5 ms | trabajos hechos | fallas
  Lo normal entre muestras es 62 us. Un hueco de mas de unos 5 ms se puede oir como un corte.
*/
#include <Preferences.h>
#include <driver/gptimer.h>
#include <esp_cpu.h>
#if __has_include("prueba_wifi_cred.h")
#include "prueba_wifi_cred.h"
#endif
#if defined(PRUEBA_WIFI_RED)
#include <JWPLC_WiFi.h>
#include <WiFi.h>
#endif
#ifndef VOLUMEN
#define VOLUMEN 1
#endif

static const uint32_t CASO_MS = 8000, TAM = 65536;
static const char *const CASOS[] = {"MEZCLA", "MICROSD", "FLASH", "LAS_DOS"};

struct Sonda { uint32_t previo, max, n, mas025, mas1, mas5; bool lista; };
static DRAM_ATTR volatile Sonda g_sonda = {};
static gptimer_handle_t g_timer = nullptr;
static esp_err_t g_error = ESP_FAIL;
static volatile bool g_creada = false;
static uint32_t g_mhz = 240;
static DRAM_ATTR uint32_t g_c025, g_c1, g_c5;

static bool IRAM_ATTR alSonar(gptimer_handle_t, const gptimer_alarm_event_data_t *, void *)
{
    const uint32_t ahora = esp_cpu_get_cycle_count();
    if (g_sonda.lista)
    {
        const uint32_t d = ahora - g_sonda.previo;
        if (d > g_sonda.max) g_sonda.max = d;
        if (d > g_c025) g_sonda.mas025 = g_sonda.mas025 + 1;
        if (d > g_c1) g_sonda.mas1 = g_sonda.mas1 + 1;
        if (d > g_c5) g_sonda.mas5 = g_sonda.mas5 + 1;
        g_sonda.n = g_sonda.n + 1;
    }
    g_sonda.previo = ahora;
    g_sonda.lista = true;
    return false;
}

// Tarea del nucleo 0: la interrupcion queda en el nucleo donde se registra, como la de la mezcla. No se usa la tarea ipc0
// porque su pila no alcanza para crear el temporizador y la placa se reinicia.
static void crearSonda(void *)
{
    gptimer_config_t cfg = {};
    cfg.clk_src = GPTIMER_CLK_SRC_DEFAULT;
    cfg.direction = GPTIMER_COUNT_UP;
    cfg.resolution_hz = 16000000;
    g_error = gptimer_new_timer(&cfg, &g_timer);
    if (g_error != ESP_OK)
    {
        g_creada = true;
        vTaskDelete(nullptr);
    }
    gptimer_event_callbacks_t cbs = {};
    cbs.on_alarm = &alSonar;
    gptimer_register_event_callbacks(g_timer, &cbs, nullptr);
    gptimer_alarm_config_t alarma = {};
    alarma.alarm_count = 1000;
    alarma.flags.auto_reload_on_alarm = true;
    gptimer_set_alarm_action(g_timer, &alarma);
    gptimer_enable(g_timer);
    g_error = gptimer_start(g_timer);
    g_creada = true;
    vTaskDelete(nullptr);
}

static Preferences g_nvs;
static uint8_t *g_datos = nullptr;

static bool guardarSd()
{
    JWPLCFile f = JWPLC_SD.open("/p_buz.bin", FILE_WRITE);
    const bool ok = f && f.write(g_datos, TAM) == TAM;
    f.close();
    return ok;
}

void setup()
{
    Serial.begin(115200);
    delay(3000);
#if defined(PRUEBA_WIFI_RED)
    JWPLC_WiFi.connect(PRUEBA_WIFI_RED, PRUEBA_WIFI_CLAVE);
    for (uint8_t i = 0; i < 100 && WiFi.status() != WL_CONNECTED; i++) delay(200);
#endif
    g_datos = (uint8_t *)ps_malloc(TAM);
    if (g_datos) memset(g_datos, 0x5A, TAM);
    const bool nvs = g_nvs.begin("p_buzzer", false);
    g_mhz = getCpuFrequencyMhz();
    g_c025 = 250 * g_mhz;
    g_c1 = 1000 * g_mhz;
    g_c5 = 5000 * g_mhz;
    if (xTaskCreatePinnedToCore(crearSonda, "sonda", 4096, nullptr, 5, nullptr, 0) == pdPASS)
        while (!g_creada) delay(1);
    int wifi = -1;
#if defined(PRUEBA_WIFI_RED)
    wifi = WiFi.status() == WL_CONNECTED;
#endif
    Serial.printf("CORTES | INICIO | sonda=%s microSD=%d nvs=%d ram=%d wifi=%d\n", esp_err_to_name(g_error), JWPLC_SD.isReady(),
                  nvs, g_datos != nullptr, wifi);
    if (g_error != ESP_OK || !nvs || !g_datos || !JWPLC_SD.isReady()) return;

    JWPLC_Buzzer.setVolume(VOLUMEN);
    JWPLC_Buzzer.setMode(JWPLC_BUZZER_MIX);
    uint32_t valor = 0;
    for (uint8_t caso = 0; caso < 4; caso++)
    {
        JWPLC_Buzzer.chord(CASO_MS + 3000, 262, 330, 392, 523);
        delay(500);
        g_sonda.lista = false;
        g_sonda.max = g_sonda.n = g_sonda.mas025 = g_sonda.mas1 = g_sonda.mas5 = 0;
        uint32_t trabajos = 0, fallas = 0;
        const uint32_t t0 = micros();
        while (micros() - t0 < CASO_MS * 1000UL)
        {
            if ((caso & 1) && !JWPLC_SD.writesPending())
            {
                trabajos++;
                if (!guardarSd()) fallas++;
            }
            if (caso & 2)
            {
                trabajos++;
                if (g_nvs.putUInt("v", ++valor) == 0) fallas++;
            }
            delay(50);
        }
        const uint32_t us = micros() - t0, n = g_sonda.n, peor = g_sonda.max;
        const uint32_t a = g_sonda.mas025, b = g_sonda.mas1, c = g_sonda.mas5;
        Serial.printf("CORTES | %s | %d | %.2f | %lu | %lu | %lu | %lu | %lu | %lu\n", CASOS[caso], JWPLC_Buzzer.isBusy(),
                      100.0 * n / (us / 62.5), (unsigned long)(peor / g_mhz), (unsigned long)a, (unsigned long)b,
                      (unsigned long)c, (unsigned long)trabajos, (unsigned long)fallas);
        JWPLC_Buzzer.stop();
        delay(300);
    }
    gptimer_stop(g_timer);
    while (JWPLC_SD.writesPending()) delay(10);
    JWPLC_SD.remove("/p_buz.bin");
    g_nvs.clear();
    g_nvs.end();
    Serial.println("CORTES | FIN");
}

void loop() { delay(100); }
