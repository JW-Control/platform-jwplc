// JWPLC_OTA: actualizar el programa por la red (WiFi o cable) sin detener el proceso mientras descarga.
//
//   #include <JWPLC_OTA.h>
//   #include <JWPLC_WiFi.h>        // solo si se usará WiFi
//
//   void setup()
//   {
//       JWPLC_WiFi.connect("MiRed", "MiClave");
//       JWPLC_Red.useAuto();
//       JWPLC_OTA.begin("Bombeo", "1.2.0", "https://servidor.com/bombeo/manifest-{placa}.txt");
//   }
//
//   void loop()
//   {
//       // El programa decide cuándo: aquí, con la bomba parada.
//       if (JWPLC_OTA.ready() && !bombaEnMarcha)
//           JWPLC_OTA.install();
//   }
//
// - Qué pasa: una tarea aparte busca el manifiesto cada 6 h, descarga la versión nueva a la microSD y comprueba su
//   SHA-256. install() reinicia en la recuperación, que guarda copia de la versión actual, instala la nueva y arranca
//   (~20 s con las salidas apagadas). Si la nueva no arranca, vuelve sola la anterior. No hace falta nadie delante.
// - Necesita microSD y la partición de recuperación (la del menú Partition Scheme por defecto).
// - {placa} en la dirección se cambia por v2 o v3: el mismo sketch sirve para las dos.
// - Un programa que se reinicia en sus primeros 30 s cuenta como «no arrancó».
// - HTTPS verifica el certificado (Let's Encrypt; otra CA: setCACert). HTTP sin cifrar solo se acepta con una IP de la
//   red local, o si el manifiesto va firmado y se puso la clave pública con setPublicKey().
// - Para publicar una versión: node tools/ota/publicar.mjs (ver README).
#pragma once

#include <Arduino.h>
#include <JWPLC_Red.h>

// Estado (status()).
const uint8_t OTA_OFF = 0;         // sin begin()
const uint8_t OTA_WAITING = 1;     // al día, o esperando la próxima búsqueda
const uint8_t OTA_CHECKING = 2;    // leyendo el manifiesto
const uint8_t OTA_AVAILABLE = 3;   // hay una versión nueva sin descargar
const uint8_t OTA_DOWNLOADING = 4; // descargando a la microSD
const uint8_t OTA_READY = 5;       // descargada y comprobada: falta install()
const uint8_t OTA_ERROR = 6;       // ver errorString()

// Error (lastError()).
const uint8_t OTA_ERROR_NONE = 0;
const uint8_t OTA_ERROR_NETWORK = 1;    // sin red o el servidor no responde
const uint8_t OTA_ERROR_SERVER = 2;     // el servidor respondió con error (404, 401...)
const uint8_t OTA_ERROR_TLS = 3;        // certificado no válido
const uint8_t OTA_ERROR_INSECURE = 4;   // HTTP sin cifrar fuera de la red local y sin firma
const uint8_t OTA_ERROR_MANIFEST = 5;   // manifiesto mal escrito
const uint8_t OTA_ERROR_SIGNATURE = 6;  // sin firma o firma que no es de la clave
const uint8_t OTA_ERROR_PROGRAM = 7;    // es de otro programa
const uint8_t OTA_ERROR_BOARD = 8;      // es para la otra placa
const uint8_t OTA_ERROR_SD = 9;         // sin microSD, llena o con falla
const uint8_t OTA_ERROR_CHECKSUM = 10;  // lo descargado no coincide con el manifiesto
const uint8_t OTA_ERROR_SIZE = 11;      // no cabe en la partición del programa
const uint8_t OTA_ERROR_RECOVERY = 12;  // sin recuperación, o una vieja que no sabe instalar
const uint8_t OTA_ERROR_VERSION = 13;   // versión que no es del tipo 1.2.0

// Cómo terminó la última instalación (lastInstall()).
const uint8_t OTA_INSTALL_NONE = 0;
const uint8_t OTA_INSTALL_TRIAL = 1;       // recién instalada: se confirma a los 30 s
const uint8_t OTA_INSTALL_OK = 2;
const uint8_t OTA_INSTALL_ROLLED_BACK = 3; // la nueva no arrancó: corre la anterior
const uint8_t OTA_INSTALL_FAILED = 4;      // no se instaló; el programa no se tocó

struct JWPLC_OTAState;

class JWPLC_OTAClass
{
public:
    // Nombre del programa (hasta 23 letras), su versión («1.2.0») y la dirección del manifiesto. Llamar una vez.
    bool begin(const char program[], const char version[], const char manifestUrl[]);

    // Se llaman antes de begin().
    void setToken(const char token[]);      // manda «Authorization: Bearer <token>» al servidor del manifiesto
    void setCACert(const char pem[]);       // CA propia del cliente (el texto debe seguir existiendo)
    void setPublicKey(const char pem[]);    // desde ahí solo se aceptan manifiestos firmados con esa clave
    void setInterval(uint32_t minutes);     // cada cuánto busca (5 min a 7 días; 360 por defecto; 0 = solo check())
    void setAutoDownload(bool on);          // descargar sola lo que encuentre (sí por defecto)

    void check();    // buscar ahora (no espera)
    void download(); // descargar ahora la versión encontrada (no espera)
    bool install();  // reinicia e instala. Si vuelve, es que no se pudo: ver errorString()

    bool available(); // hay una versión nueva, descargada o no
    bool ready();     // descargada y comprobada
    uint8_t progress(); // 0 a 100
    uint8_t status();
    const char *statusString();
    uint8_t lastError();
    const char *errorString();
    String newVersion();
    String notes();

    uint8_t lastInstall();
    String lastInstallVersion();

private:
    JWPLC_OTAState *st();
    JWPLC_OTAState *state_ = nullptr;
};

extern JWPLC_OTAClass JWPLC_OTA;
