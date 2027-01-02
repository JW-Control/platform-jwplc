/*
  01.OTA_Servidor_Propio

  Qué hace:
  - Marcha y paro de una bomba (I0.0 marcha, Q0.0 bomba).
  - Busca una versión nueva de este programa en un servidor, la descarga a la
    microSD sin detener la bomba y, cuando la bomba está parada, la instala.
  - Si la versión nueva no arranca, el equipo vuelve solo a la anterior.

  Antes de subir:
  - microSD puesta y Partition Scheme con recuperación (el de fábrica).
  - Poner en SERVIDOR la dirección del manifiesto. {placa} se cambia por v2 o v3.

  Cómo publicar una versión:
  1. Cambiar VERSION (por ejemplo a 1.1.0) y compilar: Programa > Exportar binario.
  2. node tools/ota/publicar.mjs --bin <archivo.bin> --program Bombeo --version 1.1.0 --out <carpeta>
  3. Copiar la carpeta al servidor web. Para probar en la PC:
     node tools/ota/publicar.mjs --servir <carpeta>

  Qué mirar:
  - Monitor serie a 115200: BUSCANDO, DESCARGANDO, LISTA PARA INSTALAR.
  - En la TFT, durante la instalación: "ACTUALIZANDO". Tarda unos 20 s.

  Para WiFi: agregar #include <JWPLC_WiFi.h>, conectar la red y llamar
  JWPLC_Red.useAuto(): el resto del sketch no cambia.
*/

#include <JWPLC_OTA.h>

const char VERSION[] = "1.0.0";
const char SERVIDOR[] = "http://192.168.1.10:8080/manifest-{placa}.txt";

uint8_t estadoAntes = OTA_OFF;

void setup()
{
    Serial.begin(115200);
    Serial.print("Bombeo ");
    Serial.println(VERSION);
    if (JWPLC_OTA.lastInstall() == OTA_INSTALL_ROLLED_BACK)
    {
        Serial.print("La version no arranco, se volvio a la anterior: ");
        Serial.println(JWPLC_OTA.lastInstallVersion());
    }
    JWPLC_Red.useEthernet();
    JWPLC_OTA.setInterval(5); // cada 5 minutos, para probar; en planta basta con horas
    JWPLC_OTA.begin("Bombeo", VERSION, SERVIDOR);
}

void loop()
{
    const bool bomba = digitalRead(I0_0);
    digitalWrite(Q0_0, bomba);

    if (JWPLC_OTA.status() != estadoAntes)
    {
        estadoAntes = JWPLC_OTA.status();
        Serial.print("OTA: ");
        Serial.print(JWPLC_OTA.statusString());
        Serial.print(" ");
        Serial.println(JWPLC_OTA.newVersion());
    }

    // El programa decide cuándo: solo con la bomba parada.
    if (JWPLC_OTA.ready() && !bomba)
        JWPLC_OTA.install();
}
