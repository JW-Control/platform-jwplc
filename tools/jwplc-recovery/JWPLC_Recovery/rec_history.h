// Historial de programas en la microSD (plan A21 §3.8). Solo para la placa: usa JWPLC_SD y la flash. La fecha de
// cada versión es la de la PC (fecha_pc_unix del editor): la recuperación no usa el RTC (factory mínima, A21).
//
//   /JWPLC/HIST/00017/firmware.bin  imagen de app0
//   /JWPLC/HIST/00017/proyecto.zip  proyecto de OpenPLC (si vino)
//   /JWPLC/HIST/00017/meta.json     datos legibles (versión, fecha, proyecto, SHA-256, metadatos del editor)
//   /JWPLC/HIST/00017/info.bin      lo mismo en binario fijo, para armar el índice rápido al arrancar
//
// Una subida se escribe en /JWPLC/HIST/tmp y se renombra al terminar bien. Se guardan las últimas 20 versiones;
// la que está en app0 no se borra.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <esp_partition.h>

#include <JWPLC_OtaRecord.h>

#include "rec_protocol.h"

// Mensajes por Serial: solo en el build de banco (-DJWREC_SERIAL_LOG). El build publicado no enlaza la UART.
#if defined(JWREC_SERIAL_LOG)
#define REC_LOGF(...) Serial.printf(__VA_ARGS__)
#else
#define REC_LOGF(...)                                                                                                  \
    do                                                                                                                 \
    {                                                                                                                  \
        if (false)                                                                                                     \
            Serial.printf(__VA_ARGS__);                                                                                \
    } while (0)
#endif

namespace jwrec
{

// Fecha civil de una marca «unix» (segundos desde 1970, sin zona: la convención del historial).
struct CivilTime
{
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
};
void civilFromUnix(uint32_t unix, CivilTime &out);

constexpr uint8_t HIST_MAX = 20;

// La cabecera de la imagen dice para qué chip es (bytes 12 y 13). Se mira antes de borrar app0: así un programa de la
// v2 enviado a una v3, o una microSD pasada de una a otra, no deja la placa sin programa.
inline bool imageIsForThisChip(const uint8_t *data, size_t len)
{
    return len >= 14 && (uint16_t)(data[12] | data[13] << 8) == CONFIG_IDF_FIRMWARE_CHIP_ID;
}
constexpr uint8_t HIST_NAME = 32;

constexpr uint8_t HFLAG_PROJECT = 0x01; // trae proyecto de OpenPLC
constexpr uint8_t HFLAG_USB = 0x02;     // respaldo de un programa subido por USB
constexpr uint8_t HFLAG_CURRENT = 0x04; // es el que está en app0 (solo en HIST_LISTA)
constexpr uint8_t HFLAG_OTA = 0x08;     // llegó por OTA: el nombre ya trae su versión ("Bombeo 1.2.0")

struct HistEntry
{
    uint32_t magic;
    uint16_t id;
    uint16_t version;
    uint32_t unix; // 0 = fecha desconocida
    uint32_t fwSize;
    uint32_t projSize;
    uint8_t flags;
    uint8_t fwSha[32];
    char project[HIST_NAME + 1];
};

class History
{
public:
    // Arma el índice desde la SD y reconoce cuál está en app0. Llamar una vez en setup().
    void begin();
    bool ready() const { return _ready; }

    bool begin(const Upload &up, const esp_partition_t *app0);
    bool write(uint8_t stream, const uint8_t *data, size_t len);
    bool commit(const Upload &up);
    void abort();

    uint8_t list(uint8_t from, uint8_t *out, size_t cap, size_t &len, uint8_t &total, uint8_t &count);
    uint8_t read(uint16_t id, uint8_t stream, uint32_t offset, uint8_t *out, size_t want, size_t &got,
                 uint32_t &total);
    uint8_t check(uint16_t id);
    uint8_t restore(uint16_t id, const esp_partition_t *app0);
    uint8_t remove(uint16_t id, const esp_partition_t *app0);
    // OTA (A22_8): comprueba /JWPLC/OTA/firmware.bin, respalda app0 y pasa el archivo al historial. No toca app0.
    uint8_t importOta(const jwota::Record &r, const esp_partition_t *app0, uint16_t &newId, uint16_t &prevId);

    // Para el menú de la placa (F1c): entradas de la más nueva a la más vieja.
    uint8_t count() const { return _count; }
    const HistEntry *entry(uint8_t newestFirst) const;
    uint16_t currentId() const { return _current; }

private:
    bool load(uint16_t id, HistEntry &e);
    bool backupApp0(const esp_partition_t *app0, const char *name = nullptr);
    void prune();
    void sortIndex();
    int find(uint16_t id) const;
    int findSha(const uint8_t sha[32]) const;
    uint16_t nextVersion(const char *project) const;
    bool writeEntryFiles(const char *dir, const HistEntry &e, const Upload *up, uint32_t ip);
    uint32_t nowUnix() const;

    bool _ready = false;
    HistEntry _index[HIST_MAX + 2];
    uint8_t _count = 0;
    uint16_t _nextId = 1;
    uint16_t _current = 0;
    bool _open = false;
    bool _hasProject = false;
    uint8_t _app0Sha[32] = {};
    bool _app0ShaKnown = false;
    uint32_t _pcUnix = 0; // fecha_pc_unix de la subida en curso
};

// Imagen de app0: largo y SHA-256 (sin la parte vacía de la partición). false si app0 no tiene imagen válida.
bool app0ImageSha(const esp_partition_t *app0, uint32_t &len, uint8_t sha[32]);

} // namespace jwrec
