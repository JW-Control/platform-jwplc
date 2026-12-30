/*
  Prueba_Runtime_800 (banco, JWPLC Basic v3, sin WiFi y sin cables)

  El Runtime real con un programa de 800 bloques guardado en la FRAM: OJO, reemplaza el programa del Runtime.
  100 celdas de 8 bloques: generador -> contador remanente -> Y -> temporizador -> memoria remanente -> O exclusiva -> O -> negación.

  Comprueba, y escribe por Serial (115200):
    GUARDADO  el programa va a la FRAM y vuelve igual, en las dos copias; ms que tarda
    ARRANQUE  begin() carga los 800 bloques y sigue contando desde donde quedó (reiniciar para verlo)
    SCAN      us por vuelta (promedio y máximo) y ms máximos entre vueltas, también mientras se guarda un parámetro en RUN
  Termina con «RUNTIME800 | OK» o «RUNTIME800 | FALLA».
*/
#include <JWPLC_Runtime.h>
#include <rt/RtCore.h>

using namespace jwrt;

static bool g_ok = true;

static void check(bool ok, const char *que)
{
    Serial.printf("%s | %s\n", que, ok ? "OK" : "FALLA");
    g_ok = g_ok && ok;
}

static void armar(Program &p)
{
    clearProgram(p, "Prueba 800");
    for (uint16_t c = 0; c < 100; c++)
    {
        const uint16_t b = p.count, s = SRC_B + b;
        const uint16_t previo = c % 10 ? s - 1 : SRC_LO; // cadenas de 10 celdas
        for (uint8_t t : {BT_GEN, BT_CTUD, BT_AND, BT_TON, BT_SR, BT_XOR, BT_OR, BT_NOT}) addBlock(p, t);
        Block *k = &p.blocks[b];
        k[0].in[0] = SRC_HI; k[0].p1 = k[0].p2 = 20 + c % 7;
        k[1].in[1] = s; k[1].p1 = 5; k[1].flags |= BF_RETAIN;
        k[2].in[0] = s; k[2].in[1] = s + 1;
        k[3].in[0] = s + 2; k[3].p1 = 5;
        k[4].in[0] = s + 3; k[4].in[1] = SRC_I; k[4].flags |= BF_RETAIN;
        k[5].in[0] = s + 4; k[5].in[1] = SRC_I + 1;
        k[6].in[0] = s + 5; k[6].in[1] = previo; k[6].neg = 0b10;
        k[7].in[0] = s + 6;
        if (c < NUM_Q) p.m[c] = s + 7; // marcas, para no mover las salidas
    }
}

static void esperar(uint32_t seq)
{
    while (!done(seq)) delay(1);
}

void setup()
{
    Serial.begin(115200);
    delay(2000);
    Program *a = (Program *)bigAlloc(sizeof(Program)), *b = (Program *)bigAlloc(sizeof(Program));
    armar(*a);
    Store s;
    check(s.begin(), "FRAM");
    if (!s.loadProgram(*b) || memcmp(a, b, sizeof(Program)) != 0)
    {
        for (uint8_t copia = 0; copia < 2; copia++)
        {
            const uint32_t t = millis();
            const bool ok = s.saveProgram(*a);
            Serial.printf("GUARDADO | %u bytes de %u | %lu ms\n", (unsigned)encodeProgram(*a, nullptr, 0), (unsigned)Store::programCapacity(), (unsigned long)(millis() - t));
            memset(b, 0, sizeof(Program));
            check(ok && s.loadProgram(*b) && memcmp(a, b, sizeof(Program)) == 0, copia ? "COPIA 2" : "COPIA 1");
        }
        s.clearRetained();
    }
    free(a);
    free(b);

    check(JWPLC_Runtime.begin(), "BEGIN");
    check(JWPLC_Runtime.blockCount() == 800, "800 BLOQUES");
    JWPLC_Runtime.run();
    delay(300);
    Serial.printf("ARRANQUE | cuenta B02 %ld | cuenta B794 %ld | RAM interna libre %u\n", (long)JWPLC_Runtime.counter(2), (long)JWPLC_Runtime.counter(794), (unsigned)ESP.getFreeHeap());
}

void loop()
{
    static uint8_t paso = 0;
    if (paso > 2) { delay(100); return; }
    // Paso 0: ciclo libre. Paso 1: guardando un parámetro en RUN cada 500 ms. Paso 2: ciclo fijo de 5 ms.
    JWPLC_Runtime.setCycle(paso == 2 ? 5 : 0);
    delay(50);
    const uint32_t vueltas0 = core.scanCount;
    core.scanUsMax = 0;
    core.scanGapUsMax = 0;
    uint32_t guardados = 0;
    const uint32_t inicio = millis();
    uint32_t seq = 0;
    while (millis() - inicio < 4000)
    {
        if (paso == 1 && millis() - inicio >= guardados * 500)
        {
            if (seq) { esperar(seq); g_ok = g_ok && core.result == RESULT_OK; }
            CommandArgs a = {};
            a.block = 795; // B796, un temporizador
            a.p1 = 5 + guardados++ % 2;
            seq = post(CMD_SET_PARAM, a);
        }
        delay(1);
    }
    const uint32_t hueco = core.scanGapUsMax;
    Serial.printf("SCAN | %s | prom %lu us | max %lu us | entre vueltas max %.1f ms | guardados %lu | vueltas por s %lu\n", paso == 2 ? "FIJO 5 ms" : paso ? "GUARDANDO" : "LIBRE",
                  (unsigned long)core.scanUsAvg, (unsigned long)core.scanUsMax, hueco / 1000.0f, (unsigned long)guardados, (unsigned long)((core.scanCount - vueltas0) / 4));
    if (hueco > 20000) g_ok = false; // tope de JW Control: 20 ms
    if (++paso == 3) Serial.printf("RUNTIME800 | %s | cuenta B02 %ld\n", g_ok ? "OK" : "FALLA", (long)JWPLC_Runtime.counter(2));
}
