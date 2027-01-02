// Motor del Runtime: evalúa el programa una vez por scan.
//
// - Orden de evaluación topológico, calculado al cargar. Un lazo (salida que vuelve a una entrada anterior) lee el valor
//   del scan anterior, como en el LOGO!, en vez de prohibirse. Q y M usadas como fuente también dan el valor anterior.
// - Velocidad: al cargar, el programa se traduce a una lista de operaciones ya resueltas (de dónde lee, si va negada, su
//   tiempo en ms). Los bloques se ordenan por columna (cada uno después de sus fuentes) y, dentro de la columna, por
//   tipo: como no dependen entre sí, cada grupo se resuelve de corrido sin mirar el tipo de cada bloque.
// - Tabla de valores: dos bytes por fuente, el valor y su contrario; una entrada negada es solo otra posición.
// - Una sola reserva de memoria, al primer load(); nada se reserva después.
#pragma once

#include "RtProgram.h"

namespace jwrt
{

struct ClockNow
{
    bool valid;
    uint8_t weekday; // 0 = lunes .. 6 = domingo
    uint16_t minute; // minuto del día 0..1439
};

class Engine
{
public:
    // Copia el programa, calcula el orden y pone el estado en cero (los
    // retentivos se restauran después con setRetained()).
    // Devuelve false si no hay memoria.
    bool load(const Program &p);
    const Program &program() const { return *_p; } // solo después de load()
    uint16_t blockCount() const { return _count; }

    // Reserva las tablas de cada scan: RAM interna (lo normal) o PSRAM. load() la llama si hace falta.
    bool begin(bool psram = false);
    static size_t memoryBytes() { return sizeof(Data); } // sin contar la copia del programa

    void reset();
    void scan(uint8_t inputs, uint32_t nowMs, const ClockNow &clock);

    // Módulos de expansión: entradas leídas antes del scan (fuera de línea = 0)
    // y salidas calculadas en el scan.
    void setRemoteInputs(uint8_t module, uint8_t bits) 
    {
        if (module < NUM_X && bits != _xi[module])
        {
            _xi[module] = bits;
            if (_d)
            {
                spread(SRC_XI + module * X_IO, bits);
            }
        }
    }
    uint8_t remoteInputs(uint8_t module) const { return module < NUM_X ? _xi[module] : 0; }
    uint8_t remoteOutputs(uint8_t module) const { return module < NUM_X ? _xq[module] : 0; }
    // Salida o del programa (0..7 = Q1..Q8, 8.. = 1.Q1..).
    bool outputValue(uint8_t o) const;

    bool blockOut(uint16_t b) const { return b < _count && _d->val[(SRC_B + b) * 2]; }
    bool pinValue(uint16_t b, uint8_t pin) const;
    bool sourceValue(uint16_t src) const { return _d && src < SRC_B + MAX_BLOCKS && _d->val[src * 2]; }
    uint8_t outputs() const { return _q; }
    uint8_t markers() const { return _m; }
    uint8_t inputs() const { return _in; }

    // Valores para mostrar: tiempo transcurrido (ms) y cuenta.
    uint32_t elapsedMs(uint16_t b, uint32_t nowMs) const;
    int32_t count(uint16_t b) const { return b < _count ? _d->cnt[b] : 0; }

    // Retentivos: un valor de 32 bits por bloque (estado, acumulado o cuenta).
    bool retainedDirty() const { return _retDirty; }
    void clearRetainedDirty() { _retDirty = false; }
    uint32_t retained(uint16_t b) const;
    void setRetained(uint16_t b, uint32_t value);

    // Avisos: el bloque b es un ALARM con En = 1. alarmSeq() cambia cuando alguno se activa o se apaga.
    bool alarm(uint16_t b) const { return blockOut(b) && _p->blocks[b].type == BT_ALARM; }
    uint32_t alarmSeq() const { return _alarmSeq; }

    // Parámetro de un bloque cambiado en marcha (menú Parámetros).
    void setParam(uint16_t b, int32_t p1, int32_t p2, uint8_t aux);

private:
    // Operaciones con camino rápido; las demás pasan por evalBlock().
    enum OpCode : uint8_t
    {
        OP_AND2 = 0,
        OP_AND4,
        OP_NAND2,
        OP_NAND4,
        OP_OR2,
        OP_OR4,
        OP_NOR2,
        OP_NOR4,
        OP_XOR,
        OP_COPY, // NOT, AND u OR de una entrada: la negación ya va en la posición
        OP_SR,
        OP_SR_RETAIN,
        OP_TON,
        OP_OTHER,
    };
    struct Op
    {
        uint16_t b;            // bloque
        uint16_t in[MAX_PINS]; // posición en val: fuente * 2 + negada
    };
    struct Run // grupo de operaciones iguales y seguidas
    {
        uint8_t code;
        uint16_t n;
    };
    struct Link // salida conectada: 0..7 = Q, 8..15 = M, 16.. = módulos
    {
        uint8_t target;
        uint16_t at;
    };
    struct Data
    {
        uint8_t val[(SRC_B + MAX_BLOCKS) * 2]; // [fuente * 2] = valor, [+ 1] = contrario; los bloques desde SRC_B
        Op ops[MAX_BLOCKS];
        Run runs[MAX_BLOCKS];
        uint32_t t1[MAX_BLOCKS]; // p1 y p2 en ms
        uint32_t t2[MAX_BLOCKS];
        uint32_t t0[MAX_BLOCKS];
        uint32_t acc[MAX_BLOCKS];
        int32_t cnt[MAX_BLOCKS];
        bool timing[MAX_BLOCKS];
        uint8_t prevIn[MAX_BLOCKS]; // valor de la entrada con flanco en el scan anterior
    };

    void put(uint16_t src, bool v) { *(uint16_t *)&_d->val[src * 2] = v ? 0x0001 : 0x0100; }
    // Entrada k del bloque, con su negación. openValue es el neutro del bloque (1 en AND, 0 en OR) para que una entrada
    // libre no cambie el resultado.
    uint16_t pinAt(const Block &blk, uint8_t k, bool openValue) const
    {
        const uint16_t s = blk.in[k];
        return s == SRC_OPEN ? (openValue ? SRC_HI : SRC_LO) * 2 : (uint16_t)(s * 2 + ((blk.neg >> k) & 1));
    }
    bool pin(const Block &blk, uint8_t k, bool openValue) const { return _d->val[pinAt(blk, k, openValue)]; }
    void spread(uint16_t first, uint8_t bits)
    {
        for (uint8_t i = 0; i < 8; i++)
        {
            put(first + i, (bits >> i) & 1);
        }
    }
    void evalBlock(uint16_t b, uint32_t nowMs, const ClockNow &clock);
    void compile();
    uint8_t makeOp(uint16_t b, Op &op) const;
    void setTimes(uint16_t b);
    void addLink(uint8_t target, uint16_t src, uint8_t neg);

    Data *_d = nullptr;    // tablas de cada scan
    Program *_p = nullptr; // copia del programa: PSRAM si hay
    uint16_t _count = 0;
    uint16_t _runCount = 0;
    Link _links[NUM_Q + NUM_M + NUM_X * X_IO];
    uint8_t _linkCount = 0;

    uint8_t _in = 0;
    uint8_t _q = 0;
    uint8_t _m = 0;
    uint8_t _xi[NUM_X] = {0};
    uint8_t _xq[NUM_X] = {0};
    uint32_t _alarmSeq = 0;
    bool _retDirty = false;
};

} // namespace jwrt
