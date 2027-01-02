/*
  Prueba_V3_Primera_Pantalla (banco, JWPLC Basic v3)

  Comprueba que la pantalla sigue en negro durante setup() y que la IDLE sale completa al terminarlo. No mueve salidas ni
  usa WiFi. setup() dura 1,5 s a propósito.

  Una línea por arranque (115200), tiempos en ms desde que arranca el programa (no cuentan la ROM ni el cargador):
    setup      entrada a setup() y fin de setup()
    px         píxeles enviados a la TFT antes de setup(), durante setup() y en los 2 s siguientes
    completa   cuánto después de terminar setup() se había enviado el 95 % de esos píxeles
  Lo esperado: «durante» en 0 y «completa» de pocas decenas de ms.
*/
#include <JWPLC_TFT_Frame.h>

static uint32_t g_iniMs = 0, g_finMs = 0, g_pxAntes = 0, g_pxFin = 0;

static constexpr uint8_t MUESTRAS = 100;
static uint32_t g_ms[MUESTRAS], g_px[MUESTRAS];
static uint8_t g_n = 0;

static uint32_t pixeles()
{
    JWPLC_FrameStats s;
    jwplcFrameStats(&s, false);
    return s.pixels;
}

void setup()
{
    g_iniMs = millis();
    g_pxAntes = pixeles();
    Serial.begin(115200);
    delay(1500);
    g_pxFin = pixeles();
    g_finMs = millis();
}

void loop()
{
    static bool informado = false;
    static uint32_t previo = g_pxFin;

    if (!informado)
    {
        const uint32_t p = pixeles();
        if (p != previo && g_n < MUESTRAS)
        {
            previo = p;
            g_ms[g_n] = millis() - g_finMs;
            g_px[g_n] = p - g_pxFin;
            g_n++;
        }
    }

    if (!informado && millis() - g_finMs >= 2000)
    {
        informado = true;
        const uint32_t total = pixeles() - g_pxFin;
        uint32_t completa = 0;
        for (uint8_t i = 0; i < g_n; i++)
        {
            if ((uint64_t)g_px[i] * 100 >= (uint64_t)total * 95)
            {
                completa = g_ms[i];
                break;
            }
        }
        Serial.printf("PRIMERA | setup=%lu a %lu ms | px antes=%lu durante=%lu despues=%lu | completa=%lu ms tras setup\n",
                      (unsigned long)g_iniMs, (unsigned long)g_finMs, (unsigned long)g_pxAntes,
                      (unsigned long)(g_pxFin - g_pxAntes), (unsigned long)total, (unsigned long)completa);
    }
    delay(1);
}
