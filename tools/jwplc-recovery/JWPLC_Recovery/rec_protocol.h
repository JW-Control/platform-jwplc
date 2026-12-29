// Protocolo de JWPLC_Recovery sobre Modbus TCP (plan A21 §3.2 y §3.8).
// C++ puro: no conoce el W5500, la flash ni la SD; los pide a Platform. Se prueba en la PC con g++
// (tests/rec_protocol_host_test.cpp). Todos los números van en big-endian, como en Modbus.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "rec_sha256.h"

namespace jwrec
{

constexpr uint8_t PROTO_VERSION = 1;
constexpr uint8_t MODE_RECOVERY = 1;

constexpr uint8_t FC_BEGIN = 0x64;
constexpr uint8_t FC_BLOCK = 0x65;
constexpr uint8_t FC_END = 0x66;
constexpr uint8_t FC_STATUS = 0x67;
constexpr uint8_t FC_CANCEL = 0x68;
constexpr uint8_t FC_HIST_LIST = 0x69;
constexpr uint8_t FC_HIST_READ = 0x6A;
constexpr uint8_t FC_HIST_RESTORE = 0x6B;
constexpr uint8_t FC_HIST_DELETE = 0x6C;
constexpr uint8_t FC_BOOT_APP = 0x6D;
constexpr uint8_t FC_AUTH = 0x6E; // A21 C4: PIN de la placa para HIST_* (fc, largo, dígitos ASCII)

constexpr size_t MAX_BLOCK = 240;     // datos por BLOQUE: la PDU entera cabe en 253 bytes
constexpr size_t MAX_META = 2048;     // metadatos JSON del editor
constexpr size_t MAX_PDU = 253;
constexpr uint32_t SESSION_TIMEOUT_MS = 30000;
constexpr uint32_t CONFIRM_TIMEOUT_MS = 60000;
constexpr uint32_t RESTART_DELAY_MS = 600;
constexpr uint32_t AUTH_TTL_MS = 300000;   // el permiso dura 5 min sin usar el historial
constexpr uint8_t AUTH_MAX_FAILS = 5;      // PIN equivocado 5 veces seguidas...
constexpr uint32_t AUTH_LOCK_MS = 60000;   // ...bloquea AUTH 1 min
constexpr size_t PIN_MAX = 6;

constexpr uint8_t FLAG_HISTORY = 0x01;

enum Status : uint8_t
{
    ST_OK = 0,
    ST_NEED_OK = 1,
    ST_BUSY = 2,
    ST_REJECTED = 3,
    ST_SIZE = 4,
    ST_FORMAT = 5,
    ST_OFFSET = 6,
    ST_SHA = 7,
    ST_FLASH = 8,
    ST_SD = 9,
    ST_NO_SESSION = 10,
    ST_NOT_FOUND = 11,
    ST_IMAGE = 12,
    ST_AUTH = 13,   // falta el PIN (o caducó): mandar AUTH y repetir
    ST_PIN = 14,    // PIN equivocado
    ST_LOCKED = 15, // demasiados intentos: esperar (AUTH devuelve los segundos)
};

enum Phase : uint8_t
{
    PH_IDLE = 0,
    PH_WAIT_OK = 1,
    PH_RECEIVING = 2,
    PH_VERIFYING = 3,
    PH_DONE = 4,
    PH_ERROR = 5,
    PH_RESTORING = 6,
    PH_PREPARING = 7,
};

enum StreamId : uint8_t
{
    STREAM_META = 0,
    STREAM_FW = 1,
    STREAM_PROJECT = 2,
};

enum App0State : uint8_t
{
    APP0_EMPTY = 0,
    APP0_VALID = 1,
    APP0_ABORTED = 2,
};

// Lo que el editor declaró en INICIO, más los metadatos ya recibidos.
struct Upload
{
    uint32_t ip = 0;
    uint8_t flags = 0;
    uint32_t fwSize = 0;
    uint8_t fwSha[32] = {};
    uint32_t projSize = 0;
    uint8_t projSha[32] = {};
    uint16_t metaSize = 0;
    const uint8_t *meta = nullptr; // metaSize bytes, válidos hasta el fin de la sesión
};

// Lo que el protocolo pide a la placa. Las operaciones largas (copias, borrados) bloquean: el protocolo solo las
// llama desde tick(), en fase PH_PREPARING o PH_RESTORING, nunca al responder una trama.
class Platform
{
public:
    virtual ~Platform() = default;
    virtual uint32_t millis() = 0;

    virtual uint32_t app0Capacity() = 0;
    virtual uint8_t app0State() = 0;
    virtual bool fwBegin(uint32_t size) = 0;
    // Primer bloque, antes de escribir: false si el programa es para otro chip (v2 = ESP32, v3 = ESP32-S3).
    virtual bool fwAccepts(const uint8_t *, size_t) { return true; }
    virtual bool fwWrite(const uint8_t *data, size_t len) = 0;
    virtual bool fwEnd() = 0; // cierra y valida la imagen
    virtual void fwAbort() = 0;
    virtual bool bootApp0() = 0;
    virtual void restartIn(uint32_t ms) = 0;

    // Permiso de un solo uso guardado por el programa (F2). Sin permiso se pide OK en la placa.
    virtual bool takePermit(uint32_t ip, uint32_t fwSize, const uint8_t sha[32]) = 0;
    virtual void askConfirm(uint32_t ip, bool restore, uint16_t id, uint32_t size) = 0;
    virtual void endConfirm() = 0;

    // Historial en la microSD (F1b). Un historial que falla no detiene la subida.
    virtual bool histReady() = 0;
    virtual bool histBegin(const Upload &up) = 0; // respalda app0 si hace falta y abre la carpeta temporal
    virtual bool histWrite(uint8_t stream, const uint8_t *data, size_t len) = 0;
    virtual bool histCommit(const Upload &up) = 0;
    virtual void histAbort() = 0;
    // Entradas desde `from`, empaquetadas para HIST_LISTA. Devuelve un Status.
    virtual uint8_t histList(uint8_t from, uint8_t *out, size_t cap, size_t &len, uint8_t &total, uint8_t &count) = 0;
    virtual uint8_t histRead(uint16_t id, uint8_t stream, uint32_t offset, uint8_t *out, size_t want, size_t &got,
                             uint32_t &total) = 0;
    virtual uint8_t histCheck(uint16_t id) = 0;
    virtual uint8_t histRestore(uint16_t id) = 0; // copia a app0 y valida; no arranca
    virtual uint8_t histDelete(uint16_t id) = 0;

    virtual void onChange() = 0; // la pantalla vuelve a leer el estado

    // PIN de administrador de la placa (A21 C4). Con el PIN de fábrica el historial no lo pide.
    virtual bool pinRequired() { return false; }
    virtual bool checkPin(const char *pin)
    {
        (void)pin;
        return true;
    }
};

class Protocol
{
public:
    explicit Protocol(Platform &platform) : _p(platform) {}

    // Atiende una PDU (sin MBAP). Devuelve el largo de la respuesta en `resp` (>= 2), o 0 si no hay respuesta.
    // web: el pedido viene de la página web (A22-7). Con PIN propio, subir, restaurar y salir piden el PIN y no hace
    // falta OK en la placa. Con el PIN de fábrica, subir y restaurar piden OK en la placa.
    size_t handle(const uint8_t *req, size_t len, uint32_t ip, uint8_t *resp, size_t cap, bool web = false);
    // Tiempos y operaciones largas. Llamar en cada vuelta del loop.
    void tick();

    // Respuesta de la botonera a askConfirm().
    void confirm(bool accepted);
    // Restaurar desde el menú de la placa (ya confirmado allí).
    uint8_t restoreLocal(uint16_t id);

    // El operador leyó el error en la pantalla.
    void clearError()
    {
        if (_phase == PH_ERROR)
            reset();
    }

    Phase phase() const { return _phase; }
    uint8_t reason() const { return _reason; }
    uint32_t fwDone() const { return _next[STREAM_FW]; }
    uint32_t fwTotal() const { return _up.fwSize; }
    uint32_t owner() const { return _up.ip; }
    bool historyActive() const { return _hist; }
    // Hay una subida o restauración en curso (también esperando OK en la placa).
    bool busy() const;

private:
    enum Pending : uint8_t
    {
        PEND_NONE = 0,
        PEND_UPLOAD,
        PEND_RESTORE,
    };

    size_t onBegin(const uint8_t *req, size_t len, uint32_t ip, uint8_t *resp, bool web);
    size_t onBlock(const uint8_t *req, size_t len, uint32_t ip, uint8_t *resp);
    size_t onEnd(uint32_t ip, uint8_t *resp);
    size_t onStatus(uint8_t *resp);
    size_t onCancel(uint32_t ip, uint8_t *resp);
    size_t onHistList(const uint8_t *req, size_t len, uint8_t *resp, size_t cap);
    size_t onHistRead(const uint8_t *req, size_t len, uint8_t *resp, size_t cap);
    size_t onHistRestore(const uint8_t *req, size_t len, uint32_t ip, uint8_t *resp, bool web);
    size_t onHistDelete(const uint8_t *req, size_t len, uint8_t *resp);
    size_t onBootApp(uint8_t *resp);
    size_t onAuth(const uint8_t *req, size_t len, uint32_t ip, uint8_t *resp);
    bool authorized(uint32_t ip);

    bool sessionOwner(uint32_t ip) const;
    void accept();
    void fail(uint8_t reason);
    void reset();
    void setPhase(Phase ph);

    Platform &_p;
    Phase _phase = PH_IDLE;
    uint8_t _reason = ST_OK;
    Pending _pending = PEND_NONE;
    Upload _up;
    uint16_t _restoreId = 0;
    uint32_t _next[3] = {0, 0, 0};
    uint8_t _meta[MAX_META];
    Sha256 _fwSha;
    Sha256 _projSha;
    bool _hist = false;
    bool _fwOpen = false; // fwBegin() hecho y sin cerrar
    uint32_t _lastMs = 0;
    uint32_t _confirmMs = 0;
    uint32_t _authIp = 0;       // IP con permiso para HIST_* (0 = nadie)
    uint32_t _authMs = 0;       // último uso del permiso
    uint8_t _authFails = 0;
    uint32_t _authLockMs = 0;   // inicio del bloqueo (con _authFails >= AUTH_MAX_FAILS)
};

// Lectura y escritura big-endian.
inline uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
inline uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
inline void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}
inline void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

} // namespace jwrec
