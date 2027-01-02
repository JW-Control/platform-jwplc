// Persistencia del Runtime: FRAM (programa A/B, configuración, retentivos y
// eventos) y microSD (biblioteca de programas y exportación de eventos).
//
// Todas las funciones usan el bus SPI: se llaman solo desde la tarea del
// Runtime, nunca desde los callbacks de pantalla.
//
// Mapa de FRAM en modo Runtime:
//
//            v3 (32 KiB)                          v2 (8 KiB)
//   0x0000   configuración, 2 copias (64 B c/u)   igual
//   0x0100   remanentes, 2 copias (1920 B c/u)    programa A (0x0100) y B (0x0700), 1536 B c/u
//   0x0D00                                        remanentes (384 B)
//   0x1100   módulos vinculados (7 x 16 B + CRC)  igual
//   0x1180   configuración de esclavo             igual
//   0x1200   reservado: marcas M/AM y textos      libre
//   0x1E00   historial de JWPLC_Display           igual
//   0x2000   programa A (12 KiB)                  -
//   0x5000   programa B (12 KiB)                  -
#pragma once

#include "RtProgram.h"

namespace jwrt
{

static const uint8_t START_STOP = 0;
static const uint8_t START_RUN = 1;
static const uint8_t START_LAST = 2;

struct Config
{
    uint32_t magic;
    uint32_t seq;        // aumenta en cada escritura (la copia más nueva gana)
    uint8_t slot;        // ranura del programa activo (0 = A, 1 = B)
    uint8_t startMode;   // START_*
    uint8_t lastRun;     // 1 si estaba en RUN al apagar
    uint8_t pinEnabled;  // 1 = pide PIN para Admin
    uint16_t pin;        // 0000..9999
    uint8_t idleMinutes; // vuelta a la pantalla RUN sin teclas (0 = nunca)
    uint8_t busBaud;     // bus de expansión: 0 = 115200 (fábrica), 1..5 = código 0..4
    uint8_t busFrame;    // 0 = 8N1, 1 = 8E1, 2 = 8O1
    uint8_t cycleMs;     // ciclo fijo en ms (1..100); 0 = libre: cada scan empieza al terminar el anterior
    uint8_t reserved[18];
    uint32_t crc;
};

// Eventos (16 bytes).
enum EventCode : uint8_t
{
    EV_NONE = 0,
    EV_POWER_ON,
    EV_RUN,
    EV_STOP,
    EV_PROGRAM_SAVED,
    EV_ALARM_ON,
    EV_ALARM_OFF,
    EV_SD_LOADED,
    EV_SD_SAVED,
    EV_PIN_FAIL,
    EV_PARAM,
    EV_RETAIN_RESTORED,
    EV_PROGRAM_ERASED,
    EV_CLOCK_SET,
    EV_X_ADDED,     // arg = módulo
    EV_X_REMOVED,
    EV_X_OFFLINE,
    EV_X_ONLINE,
    EV_X_WRONG,     // otro equipo en el ID del módulo
    EV_COUNT,
    EV_OTHER = 0xFF, // evento del sketch o del HMI (código propio en Event.other)
};

// Los eventos van al historial común de JWPLC_Display (JWPLC_UI_EventLog):
// RAM 64, FRAM 16 en 0x1E00 y copia a /EVENTOS.CSV. El Runtime anota con
// códigos RT_EVENT_BASE + EventCode; el encendido es el 100 del sistema.
static const uint16_t RT_EVENT_BASE = 400;

struct Event
{
    uint8_t code;
    uint16_t arg;     // bloque, salida o severidad
    uint8_t year;     // desde 2000 (0 = sin hora)
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
    uint32_t uptimeS; // segundos desde el arranque (si no hay hora)
    uint16_t other;   // código del historial si code == EV_OTHER
};

const char *eventText(uint8_t code);
// Texto de un evento leído del historial (también los del sketch/HMI).
const char *eventText(const Event &e);

// Módulo de expansión vinculado (16 bytes). Módulo n = posición n - 1.
static const uint8_t XL_USED = 0x01;
static const uint8_t XL_LOCKED = 0x02; // configuración fija desde el sketch del esclavo

struct XLink
{
    uint8_t flags;      // XL_*
    uint8_t id;         // ID Modbus 1..246
    uint8_t product;
    uint8_t io;         // DI en el nibble alto, DO en el bajo (8/8 = 0x88)
    uint8_t safeValue;  // estado seguro: bit n = Q(n+1) ON
    uint8_t safeHold;   // bit n = Q(n+1) mantiene
    uint8_t watchdog;   // x 100 ms
    uint8_t firmware;   // mayor en el nibble alto, menor en el bajo
    uint32_t uid;       // UID del esclavo (CRC de su MAC)
    uint32_t reserved;
};

// Remanentes: solo los bloques marcados. mask dice cuáles y value[] trae sus valores en orden; detrás va el CRC.
#if defined(JWPLC_BASIC_V3)
static const uint16_t RETAIN_BYTES = 1920;
#else
static const uint16_t RETAIN_BYTES = 384;
#endif
static const uint16_t RETAIN_MAX = (RETAIN_BYTES - 4 - MAX_BLOCKS / 8 - 4) / 4 < MAX_BLOCKS
                                       ? (RETAIN_BYTES - 4 - MAX_BLOCKS / 8 - 4) / 4
                                       : MAX_BLOCKS;
struct Retained
{
    uint32_t seq;
    uint8_t mask[MAX_BLOCKS / 8];
    uint32_t value[RETAIN_MAX + 1];
};
static_assert(sizeof(Retained) <= RETAIN_BYTES, "los remanentes no entran en su zona");

class Store
{
public:
    // Se llama entre trozos de una escritura larga: la tarea corre ahí su scan para no atrasarse.
    void (*between)() = nullptr;
    bool begin(); // lee configuración; false si la FRAM no responde
    bool framOk() const { return _framOk; }

    Config &config() { return _cfg; }
    bool saveConfig();

    bool loadProgram(Program &p);         // ranura activa
    bool saveProgram(const Program &p);   // escribe la otra ranura y la activa

    static size_t programCapacity(); // bytes por programa

    bool loadRetained(Retained &r);
    bool saveRetained(Retained &r); // completa seq y CRC
    void clearRetained();

    bool loadLinks(XLink links[NUM_X]);
    bool saveLinks(const XLink links[NUM_X]);

    void addEvent(uint8_t code, uint16_t arg);
    uint8_t eventCount() const;
    // i = 0 es el más reciente.
    bool event(uint8_t i, Event &out) const;
    void clearEvents();

    // microSD
    bool sdReady();
    bool sdSave(const Program &p, char path[], size_t size);
    uint8_t sdList(char names[][NAME_LEN + 4], uint8_t max);
    bool sdLoad(const char file[], Program &p);
    bool sdExportEvents(char path[], size_t size);

private:
    bool readConfigCopy(uint32_t addr, Config &c);
    bool readImage(uint32_t addr, Program &p);
    bool writeLong(uint32_t addr, const uint8_t *data, size_t len);
    bool readLong(uint32_t addr, uint8_t *data, size_t len);
    bool buffer();
    void startEvents();

    Config _cfg;
    bool _framOk = false;
    uint8_t *_buf = nullptr; // imagen con su cabecera
    uint32_t _retainSeq = 0;
};

} // namespace jwrt
