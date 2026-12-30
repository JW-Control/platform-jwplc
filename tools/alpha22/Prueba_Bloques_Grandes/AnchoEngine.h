// Motor anterior del Runtime (125f34b7), solo para comparar tiempos; viene de rt/RtEngine.h: no editar.
// Motor del Runtime: evalúa el programa una vez por scan.
//
// - Orden de evaluación topológico, calculado al cargar. Un lazo (salida que
//   vuelve a una entrada anterior) lee el valor del scan anterior, como en el
//   LOGO!, en vez de prohibirse.
// - Q y M usadas como fuente también dan el valor del scan anterior.
// - Sin memoria dinámica: todo el estado está en arreglos fijos.
// - Velocidad: todas las fuentes (constantes, I, Q, M, módulos y bloques) están en una sola tabla indexada por el byte de
//   la fuente, así leer una entrada es una lectura de memoria. De Q, M y módulos solo se recorren las salidas conectadas.
#pragma once

#include "AnchoProgram.h"

namespace jwancho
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
    void load(const Program &p);
    const Program &program() const { return _p; }

    void reset();
    void scan(uint8_t inputs, uint32_t nowMs, const ClockNow &clock);

    // Módulos de expansión: entradas leídas antes del scan (fuera de línea = 0)
    // y salidas calculadas en el scan.
    void setRemoteInputs(uint8_t module, uint8_t bits) 
    {
        if (module < NUM_X && bits != _xi[module])
        {
            _xi[module] = bits;
            spread(SRC_XI + module * X_IO, bits);
        }
    }
    uint8_t remoteInputs(uint8_t module) const { return module < NUM_X ? _xi[module] : 0; }
    uint8_t remoteOutputs(uint8_t module) const { return module < NUM_X ? _xq[module] : 0; }
    // Salida o del programa (0..7 = Q1..Q8, 8.. = 1.Q1..).
    bool outputValue(uint8_t o) const;

    bool blockOut(uint16_t b) const { return b < _p.count && _val[SRC_B + b]; }
    bool pinValue(uint16_t b, uint8_t pin) const;
    bool sourceValue(uint16_t src) const;
    uint8_t outputs() const { return _q; }
    uint8_t markers() const { return _m; }
    uint8_t inputs() const { return _in; }

    // Valores para mostrar: tiempo transcurrido (ms) y cuenta.
    uint32_t elapsedMs(uint16_t b, uint32_t nowMs) const;
    int32_t count(uint16_t b) const { return b < MAX_BLOCKS ? _cnt[b] : 0; }

    // Retentivos: un valor de 32 bits por bloque (estado, acumulado o cuenta).
    bool retainedDirty() const { return _retDirty; }
    void clearRetainedDirty() { _retDirty = false; }
    uint32_t retained(uint16_t b) const;
    void setRetained(uint16_t b, uint32_t value);

    // Avisos activos (bloques ALARM con En = 1): bit i = bloque i.
    uint64_t alarms() const { return _alarms; }

    // Parámetro de un bloque cambiado en marcha (menú Parámetros).
    void setParam(uint16_t b, int32_t p1, int32_t p2, uint8_t aux);

private:
    // Entrada k del bloque, con su negación. openValue es el neutro del bloque (1 en AND, 0 en OR) para que una entrada
    // libre no cambie el resultado.
    bool pin(const Block &blk, uint8_t k, bool openValue) const
    {
        const uint16_t s = blk.in[k];
        return s == SRC_OPEN ? openValue : (bool)(_val[s] ^ ((blk.neg >> k) & 1));
    }
    void spread(uint16_t first, uint8_t bits)
    {
        for (uint8_t i = 0; i < 8; i++)
        {
            _val[first + i] = (bits >> i) & 1;
        }
    }
    void evalBlock(uint16_t b, uint32_t nowMs, const ClockNow &clock);
    void buildOrder();
    void addLink(uint8_t target, uint16_t src, uint8_t neg);
    void visit(uint16_t b, uint8_t state[]);

    Program _p;
    uint16_t _order[MAX_BLOCKS];
    uint16_t _orderCount = 0;

    uint8_t _val[SRC_B + MAX_BLOCKS]; // valor de cada fuente (0 o 1); los bloques desde SRC_B

    struct Link // salida conectada: 0..7 = Q, 8..15 = M, 16.. = módulos
    {
        uint8_t target;
        uint16_t src;
        uint8_t neg;
    };
    Link _links[NUM_Q + NUM_M + NUM_X * X_IO];
    uint8_t _linkCount = 0;

    uint8_t _prevIn[MAX_BLOCKS]; // bit k = valor de la entrada k en el scan anterior
    uint32_t _t0[MAX_BLOCKS];
    uint32_t _acc[MAX_BLOCKS];
    int32_t _cnt[MAX_BLOCKS];
    bool _timing[MAX_BLOCKS];

    uint8_t _in = 0;
    uint8_t _q = 0;
    uint8_t _m = 0;
    uint8_t _xi[NUM_X] = {0};
    uint8_t _xq[NUM_X] = {0};
    uint64_t _alarms = 0;
    bool _retDirty = false;
};

} // namespace jwancho
