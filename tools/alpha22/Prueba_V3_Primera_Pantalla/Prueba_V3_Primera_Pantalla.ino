/*
  Prueba_V3_Primera_Pantalla (banco, JWPLC Basic v3)

  Mide cuándo termina de enviarse la primera pantalla IDLE tras encender. No mueve salidas ni usa WiFi.
  setup() dura 1,5 s a propósito: con el arranque anterior, mientras tanto solo se veían las líneas del marco.

  Una línea por arranque (115200), tiempos en ms desde que arranca el programa (no cuentan la ROM ni el cargador):
    setup    entrada a setup()
    ultimo   último envío a la TFT visto durante setup()
    px antes / px en setup / px despues   píxeles enviados antes de setup(), durante setup() y en los 2 s siguientes
  Pantalla completa a tiempo = «px despues» pequeño (solo cambios de indicadores), no decenas de miles.
*/
#include <JWPLC_TFT_Frame.h>

static uint32_t g_setupMs = 0, g_ultimoMs = 0, g_pxAntes = 0, g_pxSetup = 0;

static uint32_t pixeles()
{
    JWPLC_FrameStats s;
    jwplcFrameStats(&s, false);
    return s.pixels;
}

void setup()
{
    g_setupMs = millis();
    g_pxAntes = pixeles();
    Serial.begin(115200);
    uint32_t previo = g_pxAntes;
    g_ultimoMs = g_setupMs;
    while (millis() - g_setupMs < 1500)
    {
        const uint32_t p = pixeles();
        if (p != previo)
        {
            previo = p;
            g_ultimoMs = millis();
        }
        delay(1);
    }
    g_pxSetup = previo - g_pxAntes;
}

void loop()
{
    static bool informado = false;
    if (!informado && millis() - g_setupMs >= 3500)
    {
        informado = true;
        Serial.printf("PRIMERA | setup=%lu ms ultimo=%lu ms | px antes=%lu en setup=%lu despues=%lu\n",
                      (unsigned long)g_setupMs, (unsigned long)g_ultimoMs, (unsigned long)g_pxAntes, (unsigned long)g_pxSetup,
                      (unsigned long)(pixeles() - g_pxAntes - g_pxSetup));
    }
    delay(5);
}
