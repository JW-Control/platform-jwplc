#include "programas.h"
#include "AnchoEngine.h"
#include "src/generated.hpp"
#include <JWPLC_Runtime.h>
#include <rt/RtEngine.h>

const uint16_t TAMANOS[] = {32, 64, 128, 256, 400, 512, 800};
const uint8_t TAMANOS_TOTAL = sizeof(TAMANOS) / sizeof(TAMANOS[0]);
static constexpr uint16_t CELDAS = 200;
static constexpr uint8_t MARCHA[4] = {0, 3, 4, 5}; // I1, I4, I5, I6: cada grupo de 16 celdas arranca con la suya

// ------------------------------------------------------------------------------------------------ bloques
jwrt::Engine g_interna; // irregular.cpp usa estos mismos dos motores
static jwrt::Engine g_psram;
static bool g_hayPsram = false;
jwancho::Engine g_antes; // el motor de antes (bloque por bloque), ensanchado a 800 para comparar

namespace jwancho
{
uint32_t timeMs(int32_t value, uint8_t base) { return jwrt::timeMs(value, base); }
}

template <class Program, class Block, typename Fuente>
static void armar(Program &p, uint16_t bloques, Fuente I, Fuente B, Fuente alto)
{
    memset(&p, 0, sizeof(p));
    for (uint16_t c = 0; c < bloques / 4; c++)
    {
        const uint16_t b = c * 4;
        Block *k = &p.blocks[b];
        k[0].type = jwrt::BT_AND; k[0].in[0] = I + MARCHA[(c >> 4) % 4]; k[0].in[1] = c % 16 ? (Fuente)(B + b - 1) : alto;
        k[1].type = jwrt::BT_TON; k[1].in[0] = B + b; k[1].p1 = 5; // centésimas de segundo
        k[2].type = jwrt::BT_SR;  k[2].in[0] = B + b + 1; k[2].in[1] = I + 1;
        k[3].type = jwrt::BT_XOR; k[3].in[0] = B + b + 2; k[3].in[1] = I + 2;
    }
    p.count = bloques;
}

template <class Motor> static uint32_t correrBloques(Motor &m, uint16_t base, uint16_t bloques, uint8_t in, uint32_t ms)
{
    m.scan(in, ms, {false, 0, 0});
    uint32_t r = 0;
    const uint16_t celdas = bloques / 4;
    for (uint16_t c = 16, k = 0; c - 16 < celdas; c += 16, k++)
        r |= (uint32_t)m.sourceValue(base + (c < celdas ? c : celdas) * 4 - 1) << k;
    return r;
}

// ------------------------------------------------------------------------------------------------ Ladder
static strucpp::Configuration_CONFIG0 g_plc;

static void ladderIniciar(uint8_t t)
{
    using namespace strucpp;
    switch (t)
    {
#include "src/casos.inc"
    }
}

template <typename T> static inline void ladderEntradas(T &p, uint8_t in)
{
    p.I1 = (bool)(in & 1); p.I2 = (bool)(in & 2); p.I3 = (bool)(in & 4); p.I4 = (bool)(in & 8);
    p.I5 = (bool)(in & 16); p.I6 = (bool)(in & 32); p.I7 = (bool)(in & 64); p.I8 = (bool)(in & 128);
}

static uint32_t ladder(uint8_t t, uint8_t in, uint32_t ms)
{
    strucpp::__CURRENT_TIME_NS = (int64_t)ms * 1000000LL;
    uint32_t r = 0, *fin = &r;
#define PASO(x) ladderEntradas(x, in)
    switch (t)
    {
#include "src/casos.inc"
    }
#undef PASO
    return r;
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
static Tempo g_t[CELDAS];
static bool g_s[CELDAS];

static uint32_t cpp(uint16_t bloques, uint8_t in, uint32_t ms)
{
    const bool para = in & 2, invierte = in & 4;
    const uint16_t celdas = bloques / 4;
    uint32_t r = 0;
    for (uint16_t g = 0, c = 0; c < celdas; g++)
    {
        const bool marcha = (in >> MARCHA[g % 4]) & 1;
        const uint16_t hasta = c + 16 < celdas ? c + 16 : celdas;
        bool previo = true;
        for (; c < hasta; c++)
        {
            const bool t = g_t[c](marcha && previo, ms, 50);
            g_s[c] = !para && (t || g_s[c]);
            previo = g_s[c] != invierte;
        }
        r |= (uint32_t)previo << g;
    }
    return r;
}

// ------------------------------------------------------------------------------------------------
bool versionHay(uint8_t version, uint8_t t)
{
    if (version == V_BLOQUES_PSRAM) return g_hayPsram;
    return true;
}

void programaIniciar(uint8_t t)
{
    if (!g_hayPsram) g_hayPsram = psramFound() && g_psram.begin(true);
    static jwancho::Program *antes = (jwancho::Program *)jwrt::bigAlloc(sizeof(jwancho::Program));
    static jwrt::Program *nuevo = (jwrt::Program *)jwrt::bigAlloc(sizeof(jwrt::Program));
    if (antes == nullptr || nuevo == nullptr) { Serial.println("ERROR: sin memoria"); return; }
    armar<jwancho::Program, jwancho::Block, uint16_t>(*antes, TAMANOS[t], jwancho::SRC_I, jwancho::SRC_B, jwancho::SRC_HI);
    armar<jwrt::Program, jwrt::Block, uint16_t>(*nuevo, TAMANOS[t], jwrt::SRC_I, jwrt::SRC_B, jwrt::SRC_HI);
    g_antes.load(*antes);
    if (!g_interna.load(*nuevo)) Serial.println("ERROR: sin memoria interna");
    if (g_hayPsram) g_psram.load(*nuevo);
    ladderIniciar(t);
    memset(g_t, 0, sizeof(g_t));
    memset(g_s, 0, sizeof(g_s));
}

uint32_t programaCorrer(uint8_t t, uint8_t version, uint8_t in, uint32_t ms)
{
    switch (version)
    {
    case V_BLOQUES: return correrBloques(g_interna, jwrt::SRC_B, TAMANOS[t], in, ms);
    case V_BLOQUES_PSRAM: return correrBloques(g_psram, jwrt::SRC_B, TAMANOS[t], in, ms);
    case V_LADDER: return ladder(t, in, ms);
    case V_CPP: return cpp(TAMANOS[t], in, ms);
    default: return correrBloques(g_antes, jwancho::SRC_B, TAMANOS[t], in, ms);
    }
}

// ESP32-S3: la PSRAM y la flash se ven entre 0x3C000000 y 0x3DFFFFFF; la RAM interna, desde 0x3FC88000.
static bool enInterna(const void *p) { return (uintptr_t)p >= 0x3F000000UL; }

void programaMemoria()
{
    Serial.printf("MEMORIA | BLOQUES interna %u B | BLOQUES_PSRAM %s | BLOQUES_ANTES %s %u B | LADDER %s %u B (los 7) | CPP %s %u B\n",
                  (unsigned)jwrt::Engine::memoryBytes(), g_hayPsram ? "PSRAM" : "no hay", enInterna(&g_antes) ? "interna" : "PSRAM",
                  (unsigned)sizeof(g_antes), enInterna(&g_plc) ? "interna" : "PSRAM", (unsigned)sizeof(g_plc),
                  enInterna(g_t) ? "interna" : "PSRAM", (unsigned)(sizeof(g_t) + sizeof(g_s)));
}
