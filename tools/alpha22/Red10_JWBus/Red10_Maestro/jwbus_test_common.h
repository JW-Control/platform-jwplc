// jwbus_test_common.h - Banco RTU vs JW-Bus v0 (JW Control)
// Copia IDENTICA en JWBusTest_Master/ y JWBusTest_Slave/. Si cambias algo
// aqui, cambialo en las dos carpetas y sube los dos sketches otra vez.
#pragma once
#include <Arduino.h>

// ================= Seleccion de prueba (igual en maestro y esclavos) =========
#define PROTO_RTU 0
#define PROTO_JWBUS 1
#ifndef TEST_PROTOCOL
#define TEST_PROTOCOL PROTO_JWBUS // PROTO_RTU o PROTO_JWBUS
#endif

#define JWBUS_MODE_POLL 0  // broadcast de salidas + consulta por modulo
#define JWBUS_MODE_CHAIN 1 // broadcast de salidas + respuestas encadenadas
#ifndef JWBUS_MODE
#define JWBUS_MODE JWBUS_MODE_POLL
#endif

#define PROFILE_EXPMIX 1 // 2DI+2DO+2AI+2AO, igual que Alpha14 R3 EXP-MIX
#define PROFILE_DIDO 2   // 8 modulos 8DI-8DO (entrada y salida por modulo)
#define PROFILE_EXPMIX_A 3 // 3DI+3DO+1AI+1AO, Alpha14 R3 patron A (EXPMIX es el patron B)
#ifndef TEST_PROFILE
#define TEST_PROFILE PROFILE_EXPMIX
#endif

// Equipos esclavo fisicos en el bus (1..8). Los 8 slots logicos se reparten
// alternados (slot i -> equipo i % NUM_DEVICES) para que cada respuesta del
// modo CHAIN incluya un cambio real de equipo cuando NUM_DEVICES >= 2.
#ifndef NUM_DEVICES
#define NUM_DEVICES 2
#endif

// JW-Bus: espera antes de cada transmision (maestro y esclavos) para que el
// transceptor del otro equipo suelte el bus. RTU ya la tiene implicita en su
// gap de fin de trama (100 us).
#ifndef JWB_TURNAROUND_US
#define JWB_TURNAROUND_US 0
#endif

// JW-Bus: umbral del FIFO de recepcion de la UART (bytes) y silencio maximo
// dentro de una trama antes de descartarla.
#ifndef JWB_RX_FIFO
#define JWB_RX_FIFO 1
#endif
#ifndef JWB_GAP_RESET_US
#define JWB_GAP_RESET_US 5000 // 200 cortaba tramas buenas: el ESP32 entrega a rafagas (14/12)
#endif

// JWC1: desglose del ciclo (maestro: tiempo de cada trama y lista de picos;
// esclavo: tiempo fuera de loop() y extra de cada envio). Apagado = banco normal.
#ifndef JWB_DESGLOSE
#define JWB_DESGLOSE 0
#endif
// JWC2: sin lineas PARCIAL del maestro ni periodicas del esclavo; el esclavo
// imprime su resumen cuando el bus queda en silencio (fin de la corrida).
#ifndef JWB_QUIET
#define JWB_QUIET 0
#endif

// JWC5: velocidad del bus (-DJWB_BAUD=1000000 o 2000000). 1 y 2 Mbps son divisores exactos del
// reloj APB de 80 MHz; 230400 no (Alpha14). El MAX13487E esta especificado a 500 kbps.
#ifndef JWB_BAUD
#define JWB_BAUD 500000UL
#endif
// Red de 10 PLC (02/01/2027): velocidad y número de equipos elegidos al arrancar, no al compilar.
static uint32_t TEST_BAUD = JWB_BAUD;
static uint32_t BYTE_US = 20; // 8N1 = 10 bits por byte (20 us a 500 kbps)
static inline void fijarBaud(uint32_t b) { TEST_BAUD = b; BYTE_US = 10000000UL / b; }

// Acumulador simple (promedio y maximo) con histograma de 10 us para p50/p99.
struct JwbAcc
{
    static constexpr uint16_t BINS = 300; // 0..3 ms
    int64_t sum = 0;
    uint32_t n = 0;
    int32_t max = INT32_MIN;
    uint32_t hist[BINS] = {0};
    void add(int32_t v)
    {
        sum += v;
        n++;
        if (v > max) max = v;
        int32_t b = v < 0 ? 0 : v / 10;
        if (b >= BINS) b = BINS - 1;
        hist[b]++;
    }
    float avg() const { return n ? (float)sum / n : 0.0f; }
    int32_t pct(float p) const
    {
        const uint32_t target = (uint32_t)(n * p);
        uint32_t acc = 0;
        for (uint16_t b = 0; b < BINS; b++)
        {
            acc += hist[b];
            if (acc > target) return (b + 1) * 10;
        }
        return BINS * 10;
    }
};
static constexpr uint32_t TEST_SERIAL_CONFIG = SERIAL_8N1;
// Carga del banco (16/12): canales de los modulos AI y AO y numero de modulos (slots logicos).
// Por defecto, como Alpha14 R3: AI de 4 canales (FC04, 4 registros), AO de 2 (FC10, 2 registros), 8 modulos.
// DI y DO son siempre de 8. Con 16 modulos el patron de 8 se repite.
#ifndef JWB_AI_CH
#define JWB_AI_CH 4
#endif
#ifndef JWB_AO_CH
#define JWB_AO_CH 2
#endif
#ifndef JWB_NUM_SLOTS
#define JWB_NUM_SLOTS 8
#endif
static_assert(JWB_AI_CH >= 1 && JWB_AI_CH <= 8 && JWB_AO_CH >= 1 && JWB_AO_CH <= 8, "JWB_AI_CH/JWB_AO_CH: 1..8");
static_assert(JWB_NUM_SLOTS == 8 || JWB_NUM_SLOTS == 16, "JWB_NUM_SLOTS: 8 o 16");
static constexpr uint8_t NUM_SLOTS = JWB_NUM_SLOTS;
static constexpr uint8_t MAX_CH = JWB_AI_CH > JWB_AO_CH ? JWB_AI_CH : JWB_AO_CH;
static constexpr uint8_t SLOT_MEM = 2 * MAX_CH > 8 ? 2 * MAX_CH : 8; // bytes por slot
static constexpr uint8_t SLOT_REGS = SLOT_MEM / 2;                   // registros RTU por slot

enum SlotKind : uint8_t
{
    K_DI,
    K_DO,
    K_AI,
    K_AO,
    K_DIDO
};

struct SlotDef
{
    uint8_t device; // equipo fisico 0..NUM_DEVICES-1 (ID RTU = device + 1)
    SlotKind kind;
    uint8_t inLen;  // bytes que el slot devuelve
    uint8_t outLen; // bytes que el slot recibe
};

static inline SlotDef slotDef(uint8_t slot)
{
    SlotDef d;
    d.device = slot % NUM_DEVICES;
#if TEST_PROFILE == PROFILE_EXPMIX
    static const SlotKind order[8] = {K_DI, K_DO, K_AI, K_AO, K_DI, K_DO, K_AI, K_AO};
    d.kind = order[slot % 8];
#elif TEST_PROFILE == PROFILE_EXPMIX_A
    static const SlotKind order[8] = {K_DI, K_DO, K_AI, K_AO, K_DI, K_DO, K_DI, K_DO};
    d.kind = order[slot % 8];
#else
    d.kind = K_DIDO;
#endif
    switch (d.kind)
    {
    case K_DI: d.inLen = 1; d.outLen = 0; break;
    case K_DO: d.inLen = 0; d.outLen = 1; break;
    case K_AI: d.inLen = 2 * JWB_AI_CH; d.outLen = 0; break; // FC04 de JWB_AI_CH registros
    case K_AO: d.inLen = 0; d.outLen = 2 * JWB_AO_CH; break; // FC10 de JWB_AO_CH registros
    default:   d.inLen = 1; d.outLen = 1; break; // DIDO: entradas = eco de salidas
    }
    return d;
}

// Contenido inicial de la memoria de cada slot (lo que leen DI/AI puros).
static inline uint8_t initialPattern(uint8_t slot, uint8_t j)
{
    return (uint8_t)(0x30 + slot * 16 + j);
}

// Salidas que el maestro escribe en el ciclo 'seq'.
static inline uint8_t outputPattern(uint32_t seq, uint8_t slot, uint8_t j)
{
    return (uint8_t)(seq * 7 + slot * 16 + j);
}

// ================= JW-Bus v0: trama =========================================
// [0]=0xA5 [1]=tipo [2]=addr [3]=len [4..4+len-1]=payload [crcLo][crcHi]
// CRC16 Modbus (0xA001) sobre bytes 1..3+len. Tamano total = 6 + len.
static constexpr uint8_t JWB_SOF = 0xA5;
static constexpr uint8_t JWB_OUT = 0x10;  // addr 0: seq + salidas de todos los slots
static constexpr uint8_t JWB_POLL = 0x20; // addr = slot+1, len 0
static constexpr uint8_t JWB_IN = 0x21;   // addr = slot+1: seq, status, entradas
static constexpr uint8_t JWB_MAX_PAYLOAD = 96;

// JWB_CRC_TABLA=1 (28/12): CRC-16/MODBUS por tabla de 256 entradas (512 B en DRAM) en vez de bit a bit.
#ifndef JWB_CRC_TABLA
#define JWB_CRC_TABLA 0
#endif
#if JWB_CRC_TABLA
struct JwbCrcTabla
{
    uint16_t t[256];
    constexpr JwbCrcTabla() : t()
    {
        for (int i = 0; i < 256; i++)
        {
            uint16_t c = (uint16_t)i;
            for (int b = 0; b < 8; b++) c = (c & 1) ? (uint16_t)((c >> 1) ^ 0xA001) : (uint16_t)(c >> 1);
            t[i] = c;
        }
    }
};
static DRAM_ATTR const JwbCrcTabla jwbCrcTabla;
static bool jwbRapido = false; // red de 10: se elige por caso
#endif

static inline uint16_t jwbCrc16(const uint8_t *p, size_t n)
{
    uint16_t crc = 0xFFFF;
#if JWB_CRC_TABLA
    if (jwbRapido)
    {
    while (n--) crc = (uint16_t)((crc >> 8) ^ jwbCrcTabla.t[(crc ^ *p++) & 0xFF]);
    return crc;
    }
#endif
    while (n--)
    {
        crc ^= *p++;
        for (uint8_t b = 0; b < 8; b++)
            crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
    return crc;
}

// Arma una trama en 'buf' y devuelve su tamano.
static inline size_t jwbBuild(uint8_t *buf, uint8_t type, uint8_t addr,
                              const uint8_t *payload, uint8_t len)
{
    buf[0] = JWB_SOF;
    buf[1] = type;
    buf[2] = addr;
    buf[3] = len;
    if (len) memcpy(&buf[4], payload, len);
    const uint16_t crc = jwbCrc16(&buf[1], 3 + len);
    buf[4 + len] = (uint8_t)(crc & 0xFF);
    buf[5 + len] = (uint8_t)(crc >> 8);
    return 6 + len;
}

// Parser incremental. feed() devuelve true cuando hay una trama valida en
// type/addr/len/payload. Se resincroniza con SOF y descarta tramas a medias
// si pasan mas de gapResetUs sin bytes.
struct JwbParser
{
    uint8_t buf[6 + JWB_MAX_PAYLOAD];
    uint16_t n = 0;
    uint32_t lastByteUs = 0;
    uint32_t crcErrors = 0;
    uint32_t gapResets = 0;
    uint8_t type = 0, addr = 0, len = 0;
    const uint8_t *payload = nullptr;

    void reset() { n = 0; }
    // Bytes que faltan, como minimo, para cerrar la trama en curso (la tarea del bus duerme hasta tenerlos).
    uint16_t faltan() const { return n < 4 ? 4 - n : (uint16_t)(6 + buf[3]) - n; }

    bool feed(uint8_t c, uint32_t nowUs, uint32_t gapResetUs = JWB_GAP_RESET_US)
    {
        if (n && (uint32_t)(nowUs - lastByteUs) > gapResetUs)
        {
            n = 0;
            gapResets++;
        }
        lastByteUs = nowUs;
        if (n == 0 && c != JWB_SOF) return false;
        buf[n++] = c;
        if (n == 4 && buf[3] > JWB_MAX_PAYLOAD) { n = 0; return false; }
        if (n >= 4 && n == (uint16_t)(6 + buf[3]))
        {
            const uint8_t l = buf[3];
            const uint16_t crc = jwbCrc16(&buf[1], 3 + l);
            const bool ok = buf[4 + l] == (uint8_t)(crc & 0xFF) && buf[5 + l] == (uint8_t)(crc >> 8);
            n = 0;
            if (!ok) { crcErrors++; return false; }
            type = buf[1]; addr = buf[2]; len = l; payload = &buf[4];
            return true;
        }
        return false;
    }
};

// Offset de las salidas de 'slot' dentro del payload de JWB_OUT (despues del seq).
static inline uint8_t jwbOutOffset(uint8_t slot)
{
    uint8_t off = 1;
    for (uint8_t i = 0; i < slot; i++) off += slotDef(i).outLen;
    return off;
}

// ================= JWC3: trama v1 corta (JWB_TRAMA=1) =======================
// El primer byte es una direccion Modbus reservada (248-255): ningun equipo
// Modbus la atiende, asi la trama puede compartir el par con sensores (plan
// §6.4). El largo no viaja: sale de la tabla de slots, igual en todos los equipos.
//   OUT : F8 | seq | salidas de todos los slots en orden | CRC
//   IN  : F9 | slot (1..127) + bit7 = salidas de este ciclo recibidas | entradas | CRC
//   POLL: FA | slot | seq | CRC   (consulta y rescate)
// CRC16 Modbus sobre toda la trama, como en Modbus RTU. Sobrecarga: IN 4 B
// (v0: 8), OUT 3 B + seq (v0: 6 + seq), POLL 5 B (v0: 6-7).
#ifndef JWB_TRAMA
#define JWB_TRAMA 0
#endif
static constexpr uint8_t JWB1_OUT = 0xF8;
static constexpr uint8_t JWB1_IN = 0xF9;
static constexpr uint8_t JWB1_POLL = 0xFA;

static inline uint8_t jwb1OutBytes() // seq + salidas de todos los slots
{
    return jwbOutOffset(NUM_SLOTS);
}

// buf = first | body | CRC (sobre first + body). Devuelve el tamano.
static inline size_t jwb1Build(uint8_t *buf, uint8_t first, const uint8_t *body, uint8_t n)
{
    buf[0] = first;
    if (n) memcpy(&buf[1], body, n);
    const uint16_t crc = jwbCrc16(buf, 1 + n);
    buf[1 + n] = (uint8_t)(crc & 0xFF);
    buf[2 + n] = (uint8_t)(crc >> 8);
    return 3 + n;
}

// Parser v1 con la misma salida que JwbParser: type (JWB_OUT/JWB_IN/JWB_POLL),
// addr (0 en OUT, slot+1 en IN/POLL), len y payload. OUT: payload = seq +
// salidas (igual que v0). IN: payload = entradas y 'status' = bit7. POLL:
// payload[0] = seq, len 1.
struct JwbParser1
{
    uint8_t buf[4 + JWB_MAX_PAYLOAD];
    uint16_t n = 0, need = 0;
    uint32_t lastByteUs = 0;
    uint32_t crcErrors = 0;
    uint32_t gapResets = 0;
    uint8_t type = 0, addr = 0, len = 0, status = 0;
    const uint8_t *payload = nullptr;

    void reset() { n = 0; }
    // Bytes que faltan, como minimo, para cerrar la trama en curso (la tarea del bus duerme hasta tenerlos):
    // sin trama, 2 (inicio + slot, que dice el largo); con el largo conocido, lo que resta.
    uint16_t faltan() const
    {
        if (n == 0) return 2;
        if (need == 0) return n < 2 ? 2 - n : 1;
        return need > n ? need - n : 1;
    }

    bool feed(uint8_t c, uint32_t nowUs, uint32_t gapResetUs = JWB_GAP_RESET_US)
    {
        if (n && (uint32_t)(nowUs - lastByteUs) > gapResetUs)
        {
            n = 0;
            gapResets++;
        }
        lastByteUs = nowUs;
        if (n == 0)
        {
            if (c == JWB1_OUT) need = 3 + jwb1OutBytes();
            else if (c == JWB1_POLL) need = 5;
            else if (c == JWB1_IN) need = 0; // se sabe con el byte de slot
            else return false;
            buf[n++] = c;
            return false;
        }
        buf[n++] = c;
        if (n == 2 && buf[0] == JWB1_IN)
        {
            const uint8_t slot = c & 0x7F;
            if (slot < 1 || slot > NUM_SLOTS) { n = 0; return false; }
            need = 4 + slotDef(slot - 1).inLen;
        }
        if (need == 0 || n < need) return false;
        const uint16_t crc = jwbCrc16(buf, need - 2);
        const bool ok = buf[need - 2] == (uint8_t)(crc & 0xFF) && buf[need - 1] == (uint8_t)(crc >> 8);
        n = 0;
        if (!ok) { crcErrors++; return false; }
        if (buf[0] == JWB1_OUT) { type = JWB_OUT; addr = 0; payload = &buf[1]; len = need - 3; status = 0; }
        else if (buf[0] == JWB1_IN) { type = JWB_IN; addr = buf[1] & 0x7F; status = buf[1] >> 7; payload = &buf[2]; len = need - 4; }
        else { type = JWB_POLL; addr = buf[1]; payload = &buf[2]; len = 1; status = 0; }
        return true;
    }
};

#if JWB_TRAMA == 1
using JwbParserT = JwbParser1;
#else
using JwbParserT = JwbParser;
#endif

static inline const char *protocolName()
{
#if TEST_PROTOCOL == PROTO_RTU
    return "RTU";
#elif JWBUS_MODE == JWBUS_MODE_CHAIN
    return "JWBUS-CHAIN";
#else
    return "JWBUS-POLL";
#endif
}

static inline const char *profileName()
{
    static char name[64];
#if TEST_PROFILE == PROFILE_DIDO
    snprintf(name, sizeof(name), "%ux DIDO 8DI-8DO", (unsigned)NUM_SLOTS);
#else
    const unsigned k = NUM_SLOTS / 8;
    if (TEST_PROFILE == PROFILE_EXPMIX_A)
        snprintf(name, sizeof(name), "EXPMIX-A %uDI+%uDO+%uAI+%uAO AI%u AO%u", 3 * k, 3 * k, k, k, JWB_AI_CH, JWB_AO_CH);
    else
        snprintf(name, sizeof(name), "EXPMIX %uDI+%uDO+%uAI+%uAO AI%u AO%u", 2 * k, 2 * k, 2 * k, 2 * k, JWB_AI_CH, JWB_AO_CH);
#endif
    return name;
}
