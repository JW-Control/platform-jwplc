#include "irregular.h"
#include "AnchoEngine.h"
#include <esp_cpu.h>
#include <JWPLC_Runtime.h>
#include <rt/RtEngine.h>

using namespace jwrt;

// MIXTO: como un programa real; reparto de tipos fijo y 6 de cada 10 bloques siguen al anterior.
// CADENA: lo peor para agrupar; cada bloque depende del anterior y es de otro tipo, así ningún grupo pasa de un bloque.
enum : uint8_t { P_MIXTO, P_CADENA, P_TOTAL };
static const char *PROGRAMAS[P_TOTAL] = {"MIXTO", "CADENA"};
static const uint16_t IRREGULARES[] = {64, 256, 800};
static const char *MOTORES[2] = {"BLOQUES", "BLOQUES_ANTES"};

extern Engine g_interna;
extern jwancho::Engine g_antes;
static Program *g_pn;
static jwancho::Program *g_pv;

static uint32_t g_semilla;
static uint32_t azar(uint32_t n) // siempre el mismo programa
{
    g_semilla = g_semilla * 1664525UL + 1013904223UL;
    return (g_semilla >> 8) % n;
}

static uint8_t tipoMixto()
{
    static const struct { uint8_t tipo, peso; } R[] = {
        {BT_AND, 24}, {BT_OR, 18}, {BT_SR, 11}, {BT_TON, 10}, {BT_NOT, 6}, {BT_CTUD, 5}, {BT_NAND, 4}, {BT_NOR, 4},
        {BT_XOR, 4}, {BT_TOF, 4}, {BT_EDGE_UP, 3}, {BT_TP, 2}, {BT_TONR, 2}, {BT_EDGE_DN, 1}, {BT_IMP, 1}, {BT_GEN, 1}};
    int r = azar(100);
    for (const auto &x : R)
        if ((r -= x.peso) < 0) return x.tipo;
    return BT_AND;
}

static void armar(uint8_t programa, uint16_t n)
{
    static const uint8_t ROTAR[] = {BT_OR, BT_TON, BT_XOR, BT_CTUD, BT_NAND, BT_TOF, BT_SR, BT_EDGE_UP};
    g_semilla = 20261230UL + n;
    memset(g_pn, 0, sizeof(*g_pn));
    memset(g_pv, 0, sizeof(*g_pv));
    g_pn->count = g_pv->count = n;
    for (uint16_t i = 0; i < n; i++)
    {
        Block &b = g_pn->blocks[i];
        b.type = programa == P_CADENA ? ROTAR[i % sizeof(ROTAR)] : tipoMixto();
        const TypeInfo *info = typeInfo(b.type);
        uint8_t pines = info->pins;
        if (info->minPins < pines || b.type <= BT_NOR) pines = 2 + (azar(4) == 0 ? 1 + azar(2) : 0);
        for (uint8_t k = 0; k < pines && k < MAX_PINS; k++)
        {
            const uint32_t r = azar(10);
            uint16_t s;
            if (k == 0 && i > 0 && (programa == P_CADENA || r < 6)) s = SRC_B + i - 1;
            else if (r < 5 && i > 0) s = SRC_B + (i > 60 ? i - 1 - azar(60) : azar(i));
            else if (r == 5) s = SRC_M + azar(8);
            else if (r == 6 && programa == P_MIXTO) s = SRC_B + azar(n); // a veces cierra un lazo
            else s = SRC_I + azar(6);
            b.in[k] = s;
            if (azar(6) == 0) b.neg |= 1 << k;
        }
        b.p1 = b.type == BT_CTUD ? 1 + azar(6) : 1 + azar(20); // cuenta, o centésimas de segundo
        b.p2 = 1 + azar(20);

        jwancho::Block &v = g_pv->blocks[i];
        v.type = b.type;
        v.neg = b.neg;
        v.p1 = b.p1;
        v.p2 = b.p2;
        memcpy(v.in, b.in, sizeof(v.in));
    }
    for (uint8_t o = 0; o < 8; o++)
    {
        g_pn->q[o] = g_pv->q[o] = SRC_B + n - 1 - o * 3;
        g_pn->m[o] = g_pv->m[o] = SRC_B + azar(n);
    }
}

// Columnas y grupos que forma el motor: grupo = bloques del mismo tipo en la misma columna.
static void contar(uint16_t &columnas, uint16_t &grupos)
{
    static uint16_t orden[MAX_BLOCKS], col[MAX_BLOCKS];
    static uint8_t estado[MAX_BLOCKS];
    const uint16_t n = evalOrder(*g_pn, orden, estado);
    memset(col, 0, sizeof(col));
    columnas = grupos = 0;
    for (uint16_t i = 0; i < n; i++)
    {
        uint16_t c = 1;
        for (uint16_t s : g_pn->blocks[orden[i]].in)
            if (srcIsBlock(s) && col[srcBlock(s)] >= c) c = col[srcBlock(s)] + 1;
        col[orden[i]] = c;
        if (c > columnas) columnas = c;
        bool nuevo = true;
        for (uint16_t j = 0; j < i && nuevo; j++)
            nuevo = col[orden[j]] != c || g_pn->blocks[orden[j]].type != g_pn->blocks[orden[i]].type;
        if (nuevo) grupos++;
    }
}

static uint32_t correr(uint8_t motor, uint8_t in, uint32_t ms)
{
    const uint32_t t = esp_cpu_get_cycle_count();
    if (motor == 0) g_interna.scan(in, ms, {false, 0, 0});
    else g_antes.scan(in, ms, {false, 0, 0});
    return esp_cpu_get_cycle_count() - t;
}

bool irregularPaso(uint8_t in, uint32_t ms)
{
    // Fases de cada programa: 0 = los dos juntos, comparando bloque por bloque; 1 y 2 = cada motor solo;
    // 3 y 4 = cada motor solo y con las interrupciones cerradas: el peor caso del propio motor.
    static const uint16_t DURA[] = {2000, 3000, 3000, 1000, 1000};
    static uint8_t programa = 0, t = 0, fase = 0;
    static bool armado = false;
    static uint32_t desde, vueltas, min, max, dif, cambios;
    static uint64_t suma;
    static float r[2][4];
    static uint16_t columnas, grupos;
    static uint32_t movidos[(MAX_BLOCKS + 31) / 32], antes[(MAX_BLOCKS + 31) / 32];

    if (programa == P_TOTAL) return false;
    const uint16_t n = IRREGULARES[t];
    if (!armado)
    {
        if (!g_pn) g_pn = (Program *)bigAlloc(sizeof(Program));
        if (!g_pv) g_pv = (jwancho::Program *)bigAlloc(sizeof(jwancho::Program));
        if (!g_pn || !g_pv) { Serial.println("ERROR: sin memoria"); programa = P_TOTAL; return false; }
        armar(programa, n);
        contar(columnas, grupos);
        g_antes.load(*g_pv);
        if (!g_interna.load(*g_pn)) { Serial.println("ERROR: sin memoria interna"); programa = P_TOTAL; return false; }
        memset(movidos, 0, sizeof(movidos));
        memset(antes, 0, sizeof(antes));
        dif = cambios = 0;
        fase = 0;
        armado = true;
        desde = 0;
    }
    if (desde == 0)
    {
        desde = ms;
        vueltas = max = 0;
        suma = 0;
        min = UINT32_MAX;
    }

    if (fase == 0)
    {
        correr(0, in, ms);
        correr(1, in, ms);
        for (uint16_t i = 0; i < n; i++)
        {
            const bool v = g_interna.blockOut(i);
            if (v != g_antes.blockOut(i) || g_interna.count(i) != g_antes.count(i)) dif++;
            const uint32_t bit = 1UL << (i % 32);
            if (v != ((antes[i / 32] & bit) != 0))
            {
                antes[i / 32] ^= bit;
                movidos[i / 32] |= bit;
                cambios++;
            }
        }
    }
    else
    {
        const uint8_t motor = (fase - 1) % 2;
        if (fase >= 3) noInterrupts();
        const uint32_t c = correr(motor, in, ms);
        if (fase >= 3) interrupts();
        suma += c;
        if (c < min) min = c;
        if (c > max) max = c;
    }
    vueltas++;
    if (ms - desde < DURA[fase]) return true;

    const float mhz = ESP.getCpuFreqMHz();
    if (fase == 0)
    {
        uint16_t activos = 0;
        for (uint32_t m : movidos) activos += __builtin_popcount(m);
        Serial.printf("IRREGULAR | %s | %u | columnas %u | grupos %u | activos %u | cambios por vuelta %.2f | dif %lu\n",
                      PROGRAMAS[programa], n, columnas, grupos, activos, (float)cambios / vueltas, (unsigned long)dif);
    }
    else if (fase < 3)
    {
        r[fase - 1][0] = min / mhz;
        r[fase - 1][1] = suma / mhz / vueltas;
        r[fase - 1][2] = max / mhz;
    }
    else r[fase - 3][3] = max / mhz;
    desde = 0;
    if (++fase < 5) return true;

    for (uint8_t m = 0; m < 2; m++)
        Serial.printf("IRREGULAR | %s | %u | %s | %.2f | %.2f | %.1f | %.2f | %.3f\n", PROGRAMAS[programa], n, MOTORES[m],
                      r[m][0], r[m][1], r[m][2], r[m][3], r[m][1] / n);
    armado = false;
    if (++t == 3) { t = 0; programa++; }
    if (programa == P_TOTAL) Serial.println("IRREGULAR | FIN");
    return true;
}
