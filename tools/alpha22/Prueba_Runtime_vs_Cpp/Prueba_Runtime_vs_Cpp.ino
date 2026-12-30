/*
  Prueba_Runtime_vs_Cpp (banco, JWPLC Basic v2 y v3)

  El mismo programa en el motor del Runtime (bloques) y escrito directamente en C++. No mueve salidas.
  Celda de 4 bloques: AND(I1, celda anterior) -> TON 0,05 s -> SR(S, R = I2) -> XOR(SR, I3). Se repite hasta 64 bloques,
  el maximo del Runtime actual. Las dos versiones reciben las mismas entradas y se comparan en cada vuelta: «dif» debe ser 0.

  prom = promedio por vuelta en us; bloque = promedio dividido entre los bloques. Incluye menos de 0,1 us de medir.
*/
#include <JWPLC_Runtime.h>
#include <rt/RtEngine.h>
#include <esp_cpu.h>

static jwrt::Engine g_motor;
static jwrt::Program g_prog;

struct Celda { bool activo; bool ton; bool sr; bool q; uint32_t desde; };
static Celda g_celdas[16];

static void armar(uint8_t celdas)
{
    using namespace jwrt;
    clearProgram(g_prog, "Comparacion");
    for (uint8_t c = 0; c < celdas; c++)
    {
        const uint8_t b = c * 4;
        Block *k = &g_prog.blocks[b];
        k[0].type = BT_AND; k[0].in[0] = SRC_I; k[0].in[1] = c ? (uint8_t)(SRC_B + b - 1) : SRC_HI;
        k[1].type = BT_TON; k[1].in[0] = SRC_B + b; k[1].p1 = 5; // centesimas de segundo
        k[2].type = BT_SR;  k[2].in[0] = SRC_B + b + 1; k[2].in[1] = SRC_I + 1;
        k[3].type = BT_XOR; k[3].in[0] = SRC_B + b + 2; k[3].in[1] = SRC_I + 2;
    }
    g_prog.count = celdas * 4;
    g_prog.q[0] = SRC_B + celdas * 4 - 1;
    g_motor.load(g_prog);
    memset(g_celdas, 0, sizeof(g_celdas));
}

static bool __attribute__((noinline)) directo(uint8_t celdas, uint8_t in, uint32_t ms)
{
    bool previo = true;
    for (uint8_t i = 0; i < celdas; i++)
    {
        Celda &c = g_celdas[i];
        const bool en = (in & 1) && previo;
        if (en && !c.activo) c.desde = ms;
        c.activo = en;
        c.ton = en && ms - c.desde >= 50;
        if (in & 2) c.sr = false; else if (c.ton) c.sr = true;
        c.q = c.sr != (bool)(in & 4);
        previo = c.q;
    }
    return previo;
}

static void medir(uint8_t celdas)
{
    armar(celdas);
    const jwrt::ClockNow reloj = {false, 0, 0};
    uint64_t cR = 0, cC = 0;
    uint32_t n = 0, dif = 0, cambios = 0;
    bool antes = false;
    const uint32_t t0 = millis();
    while (millis() - t0 < 3000)
    {
        const uint32_t ms = millis();
        const uint32_t fase = (ms - t0) % 1500;
        const uint8_t in = (fase < 1200 ? 1 : 0) | (fase > 1400 ? 2 : 0) | (fase > 1000 && fase < 1100 ? 4 : 0);
        const uint32_t a = esp_cpu_get_cycle_count();
        g_motor.scan(in, ms, reloj);
        const uint32_t b = esp_cpu_get_cycle_count();
        const bool q = directo(celdas, in, ms);
        const uint32_t c = esp_cpu_get_cycle_count();
        cR += b - a;
        cC += c - b;
        n++;
        if (q != (bool)(g_motor.outputs() & 1)) dif++;
        if (q != antes) { cambios++; antes = q; }
    }
    const float mhz = ESP.getCpuFreqMHz();
    const float r = cR / mhz / n, d = cC / mhz / n;
    Serial.printf("COMPARA | bloques=%u | Runtime prom=%.2f us bloque=%.3f | C++ prom=%.2f us bloque=%.3f | x%.1f | vueltas=%lu dif=%lu cambios=%lu\n",
                  celdas * 4, r, r / (celdas * 4), d, d / (celdas * 4), r / d, (unsigned long)n, (unsigned long)dif,
                  (unsigned long)cambios);
}

void setup()
{
    Serial.begin(115200);
    delay(3000);
}

void loop()
{
    // Cada medida dura 3 s sin ceder; delay() entre ellas para no llegar a los 5 s del vigilante de loop().
    medir(4);
    delay(20);
    medir(8);
    delay(20);
    medir(16);
    Serial.println("COMPARA | FIN");
}
