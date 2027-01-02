/*
  Prueba_V3_Formatear (banco, JWPLC Basic v3)

  Prueba el formateo de CONFIG (función interna, no es API del sketch) sin mover salidas ni usar WiFi. BORRA LA TARJETA, y solo si se envía la letra F.
  Mientras formatea mide la vuelta más larga de loop(); al terminar guarda y relee un archivo.

  Líneas (115200):
    TARJETA | lista o no | falta formatear | MB | error
    FORMATO | OK o FALLA | segundos | vuelta más larga de loop() en us
    ARCHIVO | OK o FALLA             /prueba.txt escrito y leído después de formatear
*/
#include <JWPLC_GlobalPeripherals.h>
#include <JW_SD_Format.h> // interna del package: no usar en programas

static uint32_t g_inicioMs, g_previoUs, g_maxUs;
static bool g_formateando = false;

static void tarjeta()
{
    Serial.printf("TARJETA | %d | %d | %lu | %s\n", JWPLC_SD.isReady(), JWPLC_SD.needsFormat(),
                  (unsigned long)(JWPLC_SD.isReady() ? JWPLC_SD.cardSize() / 1048576 : 0), JWPLC_SD.lastErrorString());
}

static bool archivo()
{
    static const char TEXTO[] = "JWPLC v3";
    JWPLCFile f = JWPLC_SD.open("/prueba.txt", FILE_WRITE);
    if (!f) return false;
    f.print(TEXTO);
    f.close();
    f = JWPLC_SD.open("/prueba.txt", FILE_READ);
    if (!f) return false;
    const String leido = f.readString();
    f.close();
    return leido == TEXTO;
}

void setup()
{
    Serial.begin(115200);
    delay(5000);
    tarjeta();
    Serial.println("Envia F para BORRAR y formatear la microSD");
}

void loop()
{
    const uint32_t us = micros();
    if (g_formateando && us - g_previoUs > g_maxUs) g_maxUs = us - g_previoUs;
    g_previoUs = us;

    if (!g_formateando && Serial.available() && Serial.read() == 'F')
    {
        g_inicioMs = millis();
        g_maxUs = 0;
        g_formateando = JW_SDFormat::start(JWPLC_SD);
        Serial.println(g_formateando ? "Formateando: no quitar la tarjeta ni la energia" : "ERROR: no empezo");
        g_previoUs = micros();
    }
    if (g_formateando && !JW_SDFormat::running(JWPLC_SD))
    {
        g_formateando = false;
        Serial.printf("FORMATO | %s | %.1f | %lu\n", JW_SDFormat::ok(JWPLC_SD) ? "OK" : "FALLA",
                      (millis() - g_inicioMs) / 1000.0f, (unsigned long)g_maxUs);
        tarjeta();
        Serial.printf("ARCHIVO | %s\n", archivo() ? "OK" : "FALLA");
    }
}
