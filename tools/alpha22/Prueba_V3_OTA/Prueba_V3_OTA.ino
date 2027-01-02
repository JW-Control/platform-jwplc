/*
  Prueba_V3_OTA (banco): pruebas en placa de docs/v2.1.0-alpha.22/A22_8_OTA_MICROSD_20261229.md, sin botonera.

  Igual que el ejemplo 01.OTA_Servidor_Propio, pero NO toca ninguna salida ni depende de I0.0: instala solo, 5 s
  después de tener la versión lista. Necesita microSD y la partición con recuperación (la de fábrica).

  Al compilar (-D...):
    PRUEBA_VER=1.1.0           versión de este programa
    PRUEBA_HOST=192.168.0.10   IP de la PC con «node tools/ota/publicar.mjs --servir <carpeta>»
    PRUEBA_PUERTO=8080
    PRUEBA_FALLA=1             abort() en setup(): debe volver sola la versión anterior
    PRUEBA_WIFI=1              solo WiFi; red en prueba_wifi_cred.h (no va al repo)
    PRUEBA_FIRMA=1             solo acepta manifiestos firmados; clave pública en prueba_ota_clave.h (no va al repo)

  Por el puerto serie: b = buscar ahora, ? = estado. Cada segundo imprime VIVO: el hueco entre dos VIVO, medido en la
  PC (pc/registro_serie.py), es el tiempo con el programa detenido.
*/
#include <JWPLC_OTA.h>

#ifndef PRUEBA_VER
#define PRUEBA_VER 1.0.0
#endif
#ifndef PRUEBA_HOST
#define PRUEBA_HOST 192.168.1.10
#endif
#ifndef PRUEBA_PUERTO
#define PRUEBA_PUERTO 8080
#endif
#ifndef PRUEBA_FALLA
#define PRUEBA_FALLA 0
#endif
#ifndef PRUEBA_WIFI
#define PRUEBA_WIFI 0
#endif
#ifndef PRUEBA_FIRMA
#define PRUEBA_FIRMA 0
#endif

#if PRUEBA_WIFI
#include <JWPLC_WiFi.h>
#include "prueba_wifi_cred.h"
#endif
#if PRUEBA_FIRMA
#include "prueba_ota_clave.h"
#endif

#define TEXTO_(x) #x
#define TEXTO(x) TEXTO_(x)

const char VERSION[] = TEXTO(PRUEBA_VER);
const char SERVIDOR[] = "http://" TEXTO(PRUEBA_HOST) ":" TEXTO(PRUEBA_PUERTO) "/manifest-{placa}.txt";
const char *const INSTALACION[] = {"NINGUNA", "EN PRUEBA", "BIEN", "VOLVIO LA ANTERIOR", "NO SE INSTALO"};

uint8_t estadoAntes = 255;
uint8_t instalacionAntes = 255;
uint32_t listaDesde = 0;
uint32_t ultimoVivo = 0;
bool buscada = false;

void estado()
{
    const uint8_t n = JWPLC_OTA.lastInstall();
    Serial.printf("ESTADO | version=%s ota=%s error=%s nueva=%s avance=%u%% | ultima instalacion=%s %s | ip=%s\n", VERSION,
                  JWPLC_OTA.statusString(), JWPLC_OTA.errorString(), JWPLC_OTA.newVersion().c_str(),
                  (unsigned)JWPLC_OTA.progress(), n < 5 ? INSTALACION[n] : "?", JWPLC_OTA.lastInstallVersion().c_str(),
                  JWPLC_Red.localIP().toString().c_str());
}

void setup()
{
    Serial.begin(115200);
    delay(1500); // que la PC alcance a reabrir el puerto USB
    Serial.printf("\nARRANQUE | version=%s reset=%d falla=%d wifi=%d firma=%d servidor=%s\n", VERSION, (int)esp_reset_reason(),
                  PRUEBA_FALLA, PRUEBA_WIFI, PRUEBA_FIRMA, SERVIDOR);
#if PRUEBA_FALLA
    Serial.println("ARRANQUE | abort() a proposito");
    Serial.flush();
    delay(200);
    abort();
#endif
#if PRUEBA_WIFI
    JWPLC_WiFi.connect(PRUEBA_WIFI_SSID, PRUEBA_WIFI_PASS);
    JWPLC_Red.useWiFi();
#else
    JWPLC_Red.useEthernet();
#endif
#if PRUEBA_FIRMA
    JWPLC_OTA.setPublicKey(PRUEBA_CLAVE_PUBLICA);
#endif
    JWPLC_OTA.setInterval(5);
    JWPLC_OTA.begin("Prueba OTA", VERSION, SERVIDOR);
}

void loop()
{
    const uint32_t ahora = millis();

    if (JWPLC_OTA.status() != estadoAntes || JWPLC_OTA.lastInstall() != instalacionAntes)
    {
        estadoAntes = JWPLC_OTA.status();
        instalacionAntes = JWPLC_OTA.lastInstall();
        estado();
    }
    if (ahora - ultimoVivo >= 1000)
    {
        ultimoVivo = ahora;
        Serial.printf("VIVO | version=%s t=%lus ota=%s %u%%\n", VERSION, (unsigned long)(ahora / 1000), JWPLC_OTA.statusString(),
                      (unsigned)JWPLC_OTA.progress());
    }
    if (!buscada && JWPLC_Red.isReady())
    {
        buscada = true;
        Serial.printf("RED | lista ip=%s\n", JWPLC_Red.localIP().toString().c_str());
        JWPLC_OTA.check();
    }
    if (Serial.available())
    {
        const int c = Serial.read();
        if (c == 'b')
            JWPLC_OTA.check();
        else if (c == '?')
            estado();
    }

    if (!JWPLC_OTA.ready())
        listaDesde = 0;
    else if (listaDesde == 0)
        listaDesde = ahora | 1;
    else if (ahora - listaDesde >= 5000)
    {
        Serial.printf("INSTALAR | %s -> %s\n", VERSION, JWPLC_OTA.newVersion().c_str());
        Serial.flush();
        listaDesde = 0;
        if (!JWPLC_OTA.install())
            estado();
    }
}
