// Pedido de instalación por OTA: lo escribe el programa (JWPLC_OTA) y lo cumple la recuperación (doc A22_8).
//
// El programa descarga la versión nueva a /JWPLC/OTA/firmware.bin de la microSD, la verifica, guarda este registro en
// la NVS (espacio "jwrec", clave "ota") y reinicia en la recuperación. El registro es lo único que comparten: su
// formato no se cambia sin subir OTA_RECORD_MAGIC. C++ puro, sin Arduino: se prueba en la PC.
#pragma once

#include <stdint.h>

#define JWPLC_OTA_NVS_NAMESPACE "jwrec"
#define JWPLC_OTA_NVS_KEY "ota"
#define JWPLC_OTA_DIR "/JWPLC/OTA"
#define JWPLC_OTA_FILE "/JWPLC/OTA/firmware.bin"
// Texto que lleva dentro la recuperación que sabe instalar por OTA. El programa lo busca antes de reiniciar: una
// recuperación vieja mostraría su lista y el equipo se quedaría ahí, parado, sin nadie delante.
#define JWPLC_OTA_RECOVERY_MARK "JWREC-CAP-OTA1"

namespace jwota
{

constexpr uint32_t OTA_RECORD_MAGIC = 0x4A574F31; // "JWO1"

enum Stage : uint8_t
{
    STAGE_NONE = 0,
    STAGE_REQUESTED = 1,   // el programa pidió instalar; app0 está intacto
    STAGE_INSTALLING = 2,  // la recuperación está escribiendo app0
    STAGE_TRIAL = 3,       // app0 escrito; falta que el programa nuevo se confirme
    STAGE_DONE = 4,        // el programa nuevo arrancó y se confirmó
    STAGE_ROLLED_BACK = 5, // no arrancó o no se pudo escribir: volvió la versión anterior
    STAGE_FAILED = 6,      // se rechazó sin tocar app0
    STAGE_STUCK = 7,       // no quedó ningún programa válido: el equipo espera en recuperación
    STAGE_RETURNING = 8,   // la recuperación está reponiendo la versión anterior
};

struct Record
{
    uint32_t magic;
    uint8_t stage;
    uint8_t tries;  // intentos de la etapa actual (cortes de energía incluidos)
    uint8_t reason; // Status de rec_protocol.h (0 = sin error)
    uint8_t boot;   // 1 = falta arrancar app0 (por si la energía se corta justo antes)
    uint16_t newId; // versiones del historial de la microSD
    uint16_t prevId;
    uint32_t size;
    uint32_t date;  // fecha de publicación en segundos unix (0 = desconocida)
    uint8_t sha[32];
    char name[33];     // "Bombeo 1.2.0", como se verá en la lista de la recuperación
    char prevName[33]; // nombre de la versión que está corriendo, para su copia
    char version[16];  // "1.2.0"
};

} // namespace jwota
