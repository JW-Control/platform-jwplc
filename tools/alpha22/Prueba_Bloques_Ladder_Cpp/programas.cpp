#include "programas.h"
#include "src/generated.hpp"
#include <JWPLC_Runtime.h>
#include <rt/RtEngine.h>
#include <new>

enum : uint8_t { P_MOTORES, P_ESTRELLA, P_BOMBAS, P_GRANDE, P_CALCULO, P_TOTAL };
static const char *NOMBRES[P_TOTAL] = {"MOTORES", "ESTRELLA", "BOMBAS", "GRANDE", "CALCULO"};

uint8_t programaCantidad() { return P_TOTAL; }
const char *programaNombre(uint8_t p) { return NOMBRES[p]; }
bool programaTiene(uint8_t p, uint8_t version) { return version != 0 || p != P_CALCULO; }

static float g_cuentas[4];

uint8_t programaEntradas(uint8_t p, uint32_t ms)
{
    const uint32_t f = ms % 1500;
    switch (p)
    {
    case P_MOTORES: // arranca uno a uno, térmico del 2, paro general
        return (f > 50 && f < 80 ? 1 : 0) | (f > 200 && f < 230 ? 2 : 0) | (f > 400 && f < 430 ? 4 : 0) |
               (f > 1200 && f < 1250 ? 8 : 0) | (f > 800 && f < 900 ? 32 : 0);
    case P_ESTRELLA: // marcha, y paro o térmico según la ronda
        return (f > 50 && f < 80 ? 1 : 0) | (f > 1200 && f < 1250 ? ((ms / 1500) & 1 ? 4 : 2) : 0);
    case P_BOMBAS: // pide agua cada 300 ms; de vez en cuando nivel muy bajo, térmico y borrado de la cuenta
        return (ms % 300 < 180 ? 1 : 0) | (f > 700 && f < 800 ? 2 : 0) | (f > 1000 && f < 1100 ? 4 : 0) |
               (ms % 4000 > 3900 ? 16 : 0);
    case P_GRANDE:
        return (f < 1200 ? 1 : 0) | (f > 1400 ? 2 : 0) | (f > 1000 && f < 1100 ? 4 : 0);
    default:
        for (uint8_t k = 0; k < 4; k++) g_cuentas[k] = (float)((ms * (k + 3)) % 26000);
        return 0;
    }
}

// ------------------------------------------------------------------------------------------------ bloques (Runtime)
static jwrt::Engine g_motor;
static jwrt::Program g_prog;

static uint8_t bloque(uint8_t tipo, uint8_t a, uint8_t b = jwrt::SRC_OPEN, uint8_t c = jwrt::SRC_OPEN,
                      uint8_t d = jwrt::SRC_OPEN, uint8_t neg = 0, int32_t p1 = 0)
{
    jwrt::Block &k = g_prog.blocks[g_prog.count];
    k.type = tipo;
    k.in[0] = a; k.in[1] = b; k.in[2] = c; k.in[3] = d;
    k.neg = neg;
    k.p1 = p1;
    return jwrt::SRC_B + g_prog.count++;
}

static void bloquesIniciar(uint8_t p)
{
    using namespace jwrt;
    const uint8_t I = SRC_I, Q = SRC_Q; // SRC_I + 0 = I1; SRC_Q + 0 = Q1 (valor de la vuelta anterior)
    clearProgram(g_prog, "Comparacion");
    switch (p)
    {
    case P_MOTORES:
        for (uint8_t k = 0; k < 3; k++)
        {
            const uint8_t o = bloque(BT_OR, I + k, Q + k);
            g_prog.q[k] = bloque(BT_AND, o, I + 3, I + 4 + k, SRC_OPEN, 0b110);
        }
        g_prog.q[3] = bloque(BT_OR, I + 4, I + 5, I + 6);
        break;
    case P_ESTRELLA:
    {
        const uint8_t o = bloque(BT_OR, I, Q);
        const uint8_t linea = bloque(BT_AND, o, I + 1, I + 2, SRC_OPEN, 0b110);
        const uint8_t t1 = bloque(BT_TON, linea, SRC_OPEN, SRC_OPEN, SRC_OPEN, 0, 20); // centésimas de segundo
        const uint8_t estrella = bloque(BT_AND, linea, t1, Q + 2, SRC_OPEN, 0b110);
        const uint8_t t2 = bloque(BT_TON, t1, SRC_OPEN, SRC_OPEN, SRC_OPEN, 0, 5);
        g_prog.q[0] = linea;
        g_prog.q[1] = estrella;
        g_prog.q[2] = bloque(BT_AND, linea, t2, estrella, SRC_OPEN, 0b100);
        break;
    }
    case P_BOMBAS:
    {
        const uint8_t turno = bloque(BT_IMP, I);
        const uint8_t o1 = bloque(BT_OR, turno, I + 1, I + 3);
        g_prog.q[0] = bloque(BT_AND, I, o1, I + 2, SRC_OPEN, 0b100);
        const uint8_t o2 = bloque(BT_OR, turno, I + 1, I + 2, SRC_OPEN, 0b001);
        g_prog.q[1] = bloque(BT_AND, I, o2, I + 3, SRC_OPEN, 0b100);
        g_prog.q[2] = bloque(BT_CTUD, I + 4, I, SRC_OPEN, SRC_OPEN, 0, 10);
        break;
    }
    case P_GRANDE:
    {
        uint8_t previo = SRC_HI;
        for (uint8_t c = 0; c < 16; c++)
        {
            const uint8_t a = bloque(BT_AND, I, previo);
            const uint8_t t = bloque(BT_TON, a, SRC_OPEN, SRC_OPEN, SRC_OPEN, 0, 5);
            const uint8_t s = bloque(BT_SR, t, I + 1);
            previo = bloque(BT_XOR, s, I + 2);
        }
        g_prog.q[0] = previo;
        break;
    }
    default:
        break;
    }
    g_motor.load(g_prog);
}

// ------------------------------------------------------------------------------------------------ Ladder (OpenPLC)
static strucpp::Configuration_CONFIG0 g_plc;

static void ladderIniciar(uint8_t p)
{
    using namespace strucpp;
    switch (p)
    {
    case P_MOTORES: new (&g_plc.INST_MOTORES) Program_MOTORES(); break;
    case P_ESTRELLA: new (&g_plc.INST_ESTRELLA) Program_ESTRELLA(); break;
    case P_BOMBAS: new (&g_plc.INST_BOMBAS) Program_BOMBAS(); break;
    case P_GRANDE: new (&g_plc.INST_GRANDE) Program_GRANDE(); break;
    default: new (&g_plc.INST_CALCULO) Program_CALCULO(); break;
    }
}

template <typename T> static inline void ladderEntradas(T &p, uint8_t in)
{
    p.I1 = (bool)(in & 1); p.I2 = (bool)(in & 2); p.I3 = (bool)(in & 4); p.I4 = (bool)(in & 8);
    p.I5 = (bool)(in & 16); p.I6 = (bool)(in & 32); p.I7 = (bool)(in & 64); p.I8 = (bool)(in & 128);
}

static uint32_t aBits(float v)
{
    uint32_t u;
    memcpy(&u, &v, sizeof(u));
    return u;
}

static uint32_t ladder(uint8_t p, uint8_t in, uint32_t ms)
{
    using namespace strucpp;
    __CURRENT_TIME_NS = (int64_t)ms * 1000000LL;
    switch (p)
    {
    case P_MOTORES:
    {
        auto &x = g_plc.INST_MOTORES;
        ladderEntradas(x, in);
        x.run();
        return (x.Q1 ? 1 : 0) | (x.Q2 ? 2 : 0) | (x.Q3 ? 4 : 0) | (x.Q4 ? 8 : 0);
    }
    case P_ESTRELLA:
    {
        auto &x = g_plc.INST_ESTRELLA;
        ladderEntradas(x, in);
        x.run();
        return (x.Q1 ? 1 : 0) | (x.Q2 ? 2 : 0) | (x.Q3 ? 4 : 0);
    }
    case P_BOMBAS:
    {
        auto &x = g_plc.INST_BOMBAS;
        ladderEntradas(x, in);
        x.run();
        return (x.Q1 ? 1 : 0) | (x.Q2 ? 2 : 0) | (x.Q3 ? 4 : 0);
    }
    case P_GRANDE:
    {
        auto &x = g_plc.INST_GRANDE;
        ladderEntradas(x, in);
        x.run();
        return x.X16 ? 1 : 0;
    }
    default:
    {
        auto &x = g_plc.INST_CALCULO;
        x.CTA1 = g_cuentas[0]; x.CTA2 = g_cuentas[1]; x.CTA3 = g_cuentas[2]; x.CTA4 = g_cuentas[3];
        x.run();
        return aBits((float)x.PROM);
    }
    }
}

// ------------------------------------------------------------------------------------------------ C++ directo
struct Tempo // retardo a la conexión
{
    uint32_t desde;
    bool antes;
    bool operator()(bool en, uint32_t ms, uint32_t espera)
    {
        if (en && !antes) desde = ms;
        antes = en;
        return en && ms - desde >= espera;
    }
};
static bool q1, q2, q3, turno, antesPide;
static uint16_t cuenta;
static Tempo t1, t2, tg[16];
static bool sg[16];

static void cppIniciar()
{
    q1 = q2 = q3 = turno = antesPide = false;
    cuenta = 0;
    t1 = t2 = Tempo{};
    memset(tg, 0, sizeof(tg));
    memset(sg, 0, sizeof(sg));
}

static uint32_t cpp(uint8_t p, uint8_t in, uint32_t ms)
{
    const bool i1 = in & 1, i2 = in & 2, i3 = in & 4, i4 = in & 8, i5 = in & 16, i6 = in & 32, i7 = in & 64;
    switch (p)
    {
    case P_MOTORES:
        q1 = (i1 || q1) && !i4 && !i5;
        q2 = (i2 || q2) && !i4 && !i6;
        q3 = (i3 || q3) && !i4 && !i7;
        return (q1 ? 1 : 0) | (q2 ? 2 : 0) | (q3 ? 4 : 0) | (i5 || i6 || i7 ? 8 : 0);
    case P_ESTRELLA:
    {
        q1 = (i1 || q1) && !i2 && !i3;
        const bool paso = t1(q1, ms, 200);
        q2 = q1 && !paso && !q3;
        q3 = t2(paso, ms, 50) && q1 && !q2;
        return (q1 ? 1 : 0) | (q2 ? 2 : 0) | (q3 ? 4 : 0);
    }
    case P_BOMBAS:
    {
        const bool arranca = i1 && !antesPide;
        antesPide = i1;
        if (arranca) turno = !turno;
        q1 = i1 && (turno || i2 || i4) && !i3;
        q2 = i1 && (!turno || i2 || i3) && !i4;
        if (i5) cuenta = 0;
        else if (arranca && cuenta < 10) cuenta++;
        return (q1 ? 1 : 0) | (q2 ? 2 : 0) | (cuenta >= 10 ? 4 : 0);
    }
    case P_GRANDE:
    {
        bool previo = true;
        for (uint8_t c = 0; c < 16; c++)
        {
            const bool t = tg[c](i1 && previo, ms, 50);
            sg[c] = !i2 && (t || sg[c]);
            previo = sg[c] != i3;
        }
        return previo ? 1 : 0;
    }
    default:
    {
        float suma = 0;
        float pv[4];
        for (uint8_t k = 0; k < 4; k++) pv[k] = g_cuentas[k] * 0.0061f - 20.0f;
        suma = (pv[0] + pv[1]) + (pv[2] + pv[3]);
        return aBits(suma * 0.25f);
    }
    }
}

// ------------------------------------------------------------------------------------------------
void programaIniciar(uint8_t p)
{
    bloquesIniciar(p);
    ladderIniciar(p);
    cppIniciar();
}

uint32_t programaCorrer(uint8_t p, uint8_t version, uint8_t in, uint32_t ms)
{
    if (version == 1) return ladder(p, in, ms);
    if (version == 2) return cpp(p, in, ms);
    static const jwrt::ClockNow reloj = {false, 0, 0};
    g_motor.scan(in, ms, reloj);
    return g_motor.outputs();
}

// En CALCULO el compilador une la multiplicación y la suma en una sola instrucción (madd.s) en C++ y en Ladder no:
// el último decimal del float cambia (hasta 0,00002) sin que haya error. Por eso se compara con tolerancia.
bool programaIguales(uint8_t p, uint32_t a, uint32_t b)
{
    if (p != P_CALCULO) return a == b;
    float x, y;
    memcpy(&x, &a, sizeof(x));
    memcpy(&y, &b, sizeof(y));
    return fabsf(x - y) <= 0.001f; // un NaN da falso y cuenta como diferencia
}
