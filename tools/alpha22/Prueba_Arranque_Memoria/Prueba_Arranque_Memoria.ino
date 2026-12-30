/*
  Prueba_Arranque_Memoria (v2 y v3): cuánto tarda en arrancar el programa y cuánta memoria le queda.

  La prueba se reinicia sola 10 veces (esp_restart, PROVOCADO: no es una falla) y guarda los tiempos en la memoria
  que sobrevive al reinicio. Al final los muestra juntos, para no perder líneas mientras el USB vuelve a conectarse.
    setup = desde que arranca la aplicación hasta la primera línea de setup() (no incluye el bootloader)
    loop  = desde que arranca la aplicación hasta la primera vuelta de loop()
  Después mide digitalRead() de I0_0. No mueve salidas, no usa red ni WiFi. Repite el resumen cada 5 s.
*/
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <esp_system.h>

static const uint32_t MARCA = 0x4A574132;
static const uint8_t ARRANQUES = 10;
RTC_NOINIT_ATTR static uint32_t g_marca, g_n, g_setup[ARRANQUES], g_loop[ARRANQUES];
static uint32_t g_us = 0;
static bool g_primera = true, g_medir = false;

void setup()
{
    g_us = (uint32_t)esp_timer_get_time();
    if (esp_reset_reason() != ESP_RST_SW || g_marca != MARCA || g_n >= ARRANQUES) { g_marca = MARCA; g_n = 0; }
    Serial.begin(115200);
}

static void resumen(const char *nombre, const uint32_t *v)
{
    uint32_t mn = UINT32_MAX, mx = 0, suma = 0;
    for (uint8_t i = 0; i < ARRANQUES; i++) { suma += v[i]; if (v[i] < mn) mn = v[i]; if (v[i] > mx) mx = v[i]; }
    Serial.printf("ARRANQUE | %s | n=%u | prom=%.1f ms | min=%.1f | max=%.1f\n", nombre, ARRANQUES,
                  suma / 1000.0f / ARRANQUES, mn / 1000.0f, mx / 1000.0f);
}

void loop()
{
    if (g_primera)
    {
        const uint32_t us = (uint32_t)esp_timer_get_time();
        g_primera = false;
        g_setup[g_n] = g_us;
        g_loop[g_n] = us;
        g_n++;
        delay(3000);
        if (g_n < ARRANQUES) esp_restart(); // provocado por la prueba
        g_medir = true;
    }
    if (!g_medir) return;

    const uint32_t interna = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    resumen("setup", g_setup);
    resumen("loop", g_loop);
    Serial.printf("MEMORIA | RAM interna libre=%u | bloque mayor=%u | minimo=%u | PSRAM total=%u | libre=%u\n",
                  (unsigned)heap_caps_get_free_size(interna), (unsigned)heap_caps_get_largest_free_block(interna),
                  (unsigned)heap_caps_get_minimum_free_size(interna), (unsigned)ESP.getPsramSize(),
                  (unsigned)ESP.getFreePsram());
    Serial.printf("MEMORIA | flash=%u | programa=%u | hueco OTA=%u\n", (unsigned)ESP.getFlashChipSize(),
                  (unsigned)ESP.getSketchSize(), (unsigned)ESP.getFreeSketchSpace());

    uint32_t suma = 0, mx = 0, unos = 0;
    for (uint16_t i = 0; i < 1000; i++)
    {
        const uint32_t t = micros();
        unos += digitalRead(I0_0);
        const uint32_t d = micros() - t;
        suma += d;
        if (d > mx) mx = d;
        if ((i % 50) == 0) delay(1);
    }
    Serial.printf("ENTRADA | digitalRead(I0_0) | prom=%.2f us | max=%u | unos=%u/1000\n", suma / 1000.0f,
                  (unsigned)mx, (unsigned)unos);
    Serial.println("ARRANQUE | FIN");
    delay(5000);
}
