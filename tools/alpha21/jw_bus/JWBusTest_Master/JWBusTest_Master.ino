/*
  JWBusTest_Master - Banco RTU vs JW-Bus v0 a 500 kbps (JW Control)

  Mide cuanto tarda un ciclo completo de E/S con 8 slots logicos
  (escribir salidas + leer entradas de todos) con Modbus RTU y con JW-Bus,
  sobre el mismo cable, transceptor y equipos.

  Configuracion en jwbus_test_common.h (igual en maestro y esclavos):
    TEST_PROTOCOL  PROTO_RTU | PROTO_JWBUS
    JWBUS_MODE     JWBUS_MODE_POLL | JWBUS_MODE_CHAIN
    TEST_PROFILE   PROFILE_EXPMIX | PROFILE_DIDO
    NUM_DEVICES    esclavos fisicos conectados

  Salida por USB (115200): un resumen cada 10 s y el final a los
  TEST_DURATION_S. "cycle" = tiempo de bus de un ciclo completo, sin contar
  las impresiones por USB.

  RTU por ciclo y slot: escritura (FC0F o FC10) si tiene salidas y lectura
  (FC02 o FC04) si tiene entradas. Mismo perfil que Alpha14 R3: ASYNC,
  gap 100 us, QUEUED, BULK, FIFO 9.

  JW-Bus v0 por ciclo: 1 trama OUT broadcast con las salidas de todos los
  slots y luego una respuesta IN por slot, consultada (POLL) o encadenada
  (CHAIN). Todos los slots responden, aunque no tengan entradas (estado).

  -DJWB_MASTER_ISR=1: el maestro usa la UART2 sin el driver (interrupcion
  propia para recibir, FIFO directo para enviar), ver jwbus_master_isr.h.

  -DJWB_TAREA=1|2 (JWC13): el ciclo del bus corre en una tarea propia (1 = nucleo de
  loop(), 2 = el otro nucleo) y duerme mientras espera respuestas; loop() queda para
  el runtime (TCP, pantalla, FRAM, SD). -DJWB_PERIODO_MS=N lo pone a ritmo fijo.
*/

#include "jwbus_test_common.h"
#include <JWPLC_RS485.h>
#if TEST_PROTOCOL == PROTO_RTU
#include <JWPLC_ModbusRTU.h>
#endif

// Maestro con UART2 propia (interrupcion + FIFO directo), ver jwbus_master_isr.h.
#ifndef JWB_MASTER_ISR
#define JWB_MASTER_ISR 0
#endif
#if JWB_MASTER_ISR
#if TEST_PROTOCOL == PROTO_RTU
#error "JWB_MASTER_ISR=1 es solo para JW-Bus (TEST_PROTOCOL=1)"
#endif
#include "jwbus_master_isr.h"
#endif

// JWC10: tarea del sistema JWPLC (E/S, RTC, Ethernet, DataLog, pantalla), que corre en el
// mismo nucleo que loop() con prioridad 2.
//   1 = la deja como esta y activa el perfilador H3E0B del core (duracion de cada parte)
//   2 = la baja a prioridad 0: con loop() en espera activa no vuelve a correr (solo banco)
#ifndef JWB_SISTEMA
#define JWB_SISTEMA 0
#endif

// JWC12: runtime completo del JWPLC en el maestro (Modbus TCP, pantalla, FRAM, microSD, sonda SPI), como Alpha14 R4.
// JWC7: el maestro corre dentro del runtime de OpenPLC (sketch_setup/sketch_loop, ver JWBusTest_OpenPLC/).
#ifndef JWB_OPENPLC
#define JWB_OPENPLC 0
#endif

#ifndef JWB_FULL
#define JWB_FULL 0
#endif
// JWB_WIFI=1 (24/12): eco UDP por WiFi en el nucleo 0 mientras corre el banco (TCP en el nucleo 0 + WiFi).
// Con JWB_OPENPLC lo arranca y lo reporta JWBusTest_OpenPLC/arduino_sketch.h.
#include "jwbus_wifi_carga.h"
#define JWB_WIFI_AQUI (JWB_WIFI && !JWB_OPENPLC)

#if JWB_FULL
#include "jwbus_full_runtime.h"
#endif
// JWC13: el bus en su propia tarea (necesita JWB_MASTER_ISR=1 para dormir mientras espera).
//   0 = en loop(), como hasta JWC12
//   1 = tarea en el nucleo de loop() (ARDUINO_RUNNING_CORE) con prioridad JWB_TAREA_PRIO, por encima de
//       jwplcSystemTask (2): la tarea del sistema ya no interrumpe un ciclo
//   2 = tarea en el otro nucleo: aparte de loop(), la tarea del sistema, la pantalla, la SD y TCP
// JWB_PERIODO_MS: 0 = ciclos seguidos; N = un ciclo cada N ms (como el RTU a 100 Hz del contrato de Alpha14),
// contando los periodos saltados (el ciclo no termino antes del siguiente tick de arranque).
#ifndef JWB_TAREA
#define JWB_TAREA 0
#endif
#ifndef JWB_TAREA_PRIO
#define JWB_TAREA_PRIO 3
#endif
#ifndef JWB_PERIODO_MS
#define JWB_PERIODO_MS 0
#endif
#if JWB_TAREA && !JWB_MASTER_ISR
#error "JWB_TAREA necesita JWB_MASTER_ISR=1 (la interrupcion despierta a la tarea del bus)"
#endif
#if JWB_PERIODO_MS && !JWB_TAREA
#error "JWB_PERIODO_MS necesita JWB_TAREA=1 o 2"
#endif
#if JWB_TAREA
static constexpr BaseType_t BUS_CORE = JWB_TAREA == 1 ? ARDUINO_RUNNING_CORE : (ARDUINO_RUNNING_CORE == 0 ? 1 : 0);
static volatile bool busRun = false, busStop = false, busDone = false, busBeginDone = false, busBeginOk = false;
static void busTask(void *);
#if JWB_PERIODO_MS
static uint32_t periodSkips = 0, startGapMaxUs = 0, startGapMinUs = 0xFFFFFFFF;
#endif
#endif

#if JWB_SISTEMA == 1
#include "jwplc_h3e0b_profile.h"
extern "C" bool jwplcH3E0BProfilerEnabled(void) { return true; }
static void printSistema()
{
    JWPLCH3E0BStats h;
    jwplcH3E0BSnapshot(&h);
    const struct { const char *name; const JWPLCH3E0BStageStats &s; } parts[] = {
        {"activa", h.system_active}, {"E/S", h.system_io}, {"RTC", h.system_rtc},
        {"Ethernet", h.system_ethernet}, {"DataLog", h.system_datalog}, {"pantalla", h.system_display}};
    for (const auto &p : parts)
        Serial.printf("SISTEMA | %-8s | llamadas=%lu prom=%luus max=%luus\n", p.name, (unsigned long)p.s.calls,
                      (unsigned long)(p.s.calls ? p.s.total_us / p.s.calls : 0), (unsigned long)p.s.max_us);
}
#elif JWB_SISTEMA == 2
UBaseType_t getJWPLCSystemTaskPriority(void) { return 0; }
#endif

#ifndef TEST_DURATION_S
#define TEST_DURATION_S 300
#endif
static constexpr uint32_t REPLY_TIMEOUT_US = 3000;  // POLL o RTU: espera de respuesta
#ifndef CHAIN_SLOT_TIMEOUT_US
#define CHAIN_SLOT_TIMEOUT_US 3000 // CHAIN: espera antes de consultar a mano (1500 chocaba con picos del ESP32, 14/12)
#endif

// ---------------- Estadisticas ----------------
static constexpr uint32_t HIST_BIN_US = 10;
static constexpr uint32_t HIST_BINS = 5000; // 0..50 ms
static uint32_t hist[HIST_BINS];
struct Stats
{
    uint32_t cycles = 0, cyclesOk = 0;
    uint64_t sumUs = 0;
    uint32_t maxUs = 0, minUs = 0xFFFFFFFF;
    uint32_t timeouts = 0, verifyFails = 0, recoveries = 0, seqFails = 0;
} st;

static void addSample(uint32_t us)
{
    st.cycles++;
    st.sumUs += us;
    if (us > st.maxUs) st.maxUs = us;
    if (us < st.minUs) st.minUs = us;
    uint32_t b = us / HIST_BIN_US;
    if (b >= HIST_BINS) b = HIST_BINS - 1;
    hist[b]++;
}

static uint32_t percentile(float p)
{
    const uint32_t target = (uint32_t)(st.cycles * p);
    uint32_t acc = 0;
    for (uint32_t b = 0; b < HIST_BINS; b++)
    {
        acc += hist[b];
        if (acc > target) return (b + 1) * HIST_BIN_US;
    }
    return HIST_BINS * HIST_BIN_US;
}

static void printStats(const char *tag, uint32_t elapsedMs)
{
    const float avg = st.cycles ? (float)st.sumUs / st.cycles : 0;
    Serial.printf("%s | %s | %s | dev=%d | t=%lus | cycles=%lu ok=%lu | avg=%.0fus p95=%luus p99=%luus min=%luus max=%luus"
                  " | ciclos/s(bus)=%.1f | timeouts=%lu verify=%lu seq=%lu recov=%lu",
                  tag, protocolName(), profileName(), NUM_DEVICES, (unsigned long)(elapsedMs / 1000),
                  (unsigned long)st.cycles, (unsigned long)st.cyclesOk, avg,
                  (unsigned long)percentile(0.95f), (unsigned long)percentile(0.99f),
                  (unsigned long)(st.cycles ? st.minUs : 0), (unsigned long)st.maxUs,
                  avg > 0 ? 1e6f / avg : 0.0f,
                  (unsigned long)st.timeouts, (unsigned long)st.verifyFails,
                  (unsigned long)st.seqFails, (unsigned long)st.recoveries);
#if TEST_PROTOCOL == PROTO_JWBUS
    extern JwbParserT parser;
    Serial.printf(" | crc=%lu gapResets=%lu", (unsigned long)parser.crcErrors, (unsigned long)parser.gapResets);
#endif
    Serial.println();
}

static uint32_t seq = 0;
static uint8_t outBuf[NUM_SLOTS][SLOT_MEM];

#if JWB_DESGLOSE && TEST_PROTOCOL == PROTO_JWBUS
// JWC1. "extra" = tiempo medido menos el tiempo de los bytes en el cable.
//  OUT: write()+flush() del broadcast menos su cable (costo de transmitir).
//  slot k: desde el evento anterior (fin del OUT o IN anterior recibida) hasta
//  tener la IN del slot k, menos el cable de esa IN (y del POLL si lo hubo).
//  En CHAIN es la reaccion del equipo (slot 1) o el salto entre tramas.
static JwbAcc accOut, accSlot[NUM_SLOTS];
static int32_t curOut, curSlot[NUM_SLOTS];
static uint32_t worstDt = 0;
static int32_t worstOut, worstSlot[NUM_SLOTS];
static constexpr uint32_t SPIKE_US = 8000;
static constexpr uint8_t MAX_SPIKES = 24;
struct Spike
{
    uint32_t tMs, dt, sincePrintMs;
    uint8_t slot; // slot con el mayor extra
    int32_t extra;
    bool recov;
};
static Spike spikes[MAX_SPIKES];
static uint32_t nSpikes = 0;

static void printDesglose()
{
    Serial.printf("DESGLOSE | OUT | extra prom=%.0fus p50=%ldus p99=%ldus max=%ldus\n",
                  accOut.avg(), (long)accOut.pct(0.5f), (long)accOut.pct(0.99f), (long)accOut.max);
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
    {
        const bool hop = s > 0 && slotDef(s).device != slotDef(s - 1).device;
#if JWBUS_MODE == JWBUS_MODE_CHAIN
        const char *kind = s == 0 ? "reaccion-OUT" : (hop ? "salto-equipo" : "mismo-equipo");
#else
        const char *kind = "consulta"; // POLL: POLL del maestro + reaccion del esclavo
#endif
        Serial.printf("DESGLOSE | slot %u dev%u %s | extra prom=%.0fus p50=%ldus p99=%ldus max=%ldus\n",
                      s + 1, slotDef(s).device, kind,
                      accSlot[s].avg(), (long)accSlot[s].pct(0.5f), (long)accSlot[s].pct(0.99f), (long)accSlot[s].max);
    }
    Serial.printf("DESGLOSE | peor ciclo %luus | OUT %ld", (unsigned long)worstDt, (long)worstOut);
    for (uint8_t s = 0; s < NUM_SLOTS; s++) Serial.printf(" s%u %ld", s + 1, (long)worstSlot[s]);
    Serial.println();
    Serial.printf("PICOS | >%lums: %lu\n", (unsigned long)(SPIKE_US / 1000), (unsigned long)nSpikes);
    for (uint32_t i = 0; i < nSpikes && i < MAX_SPIKES; i++)
        Serial.printf("PICO | t=%lums dt=%luus desde_print=%lums slot=%u extra=%ldus recov=%d\n",
                      (unsigned long)spikes[i].tMs, (unsigned long)spikes[i].dt, (unsigned long)spikes[i].sincePrintMs,
                      spikes[i].slot + 1, (long)spikes[i].extra, spikes[i].recov ? 1 : 0);
}
#endif


static void prepareOutputs()
{
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
        for (uint8_t j = 0; j < SLOT_MEM; j++)
            outBuf[s][j] = outputPattern(seq, s, j);
}

// Lo que el slot debe devolver: eco de las salidas de este ciclo si tiene
// salidas (DIDO), o su patron inicial si es solo entrada (DI, AI).
static bool verifyInputs(uint8_t s, const uint8_t *in, uint8_t len)
{
    const SlotDef d = slotDef(s);
    for (uint8_t j = 0; j < len; j++)
    {
        const uint8_t expect = d.outLen ? outBuf[s][j] : initialPattern(s, j);
        if (in[j] != expect) return false;
    }
    return true;
}

#if TEST_PROTOCOL == PROTO_RTU
// =============================== RTU ========================================
// JWB_RTU_FASES=1 (28/12, v3 vs v2): mide dentro de la espera de cada respuesta RTU el tiempo que el bucle NO
// corrio (otra tarea lo desalojo: hueco entre el fin de un task() y el inicio del siguiente) y el tiempo dentro de
// task(). Asi se separa "la CPU estaba en otra cosa" de "la UART/la libreria tardo".
#ifndef JWB_RTU_FASES
#define JWB_RTU_FASES 0
#endif
#if JWB_RTU_FASES
static uint32_t rfTrans = 0, rfTaskMaxUs = 0;
static uint32_t rfRobadoMaxUs = 0, rfRobadoEventos = 0;
static uint64_t rfEsperaTot64 = 0, rfTaskTot64 = 0, rfRobadoTot64 = 0;
static void printRtuFases(uint32_t ciclos)
{
    const double c = ciclos ? (double)ciclos : 1.0, t = rfTrans ? (double)rfTrans : 1.0;
    Serial.printf("RTU-FASES | trans=%lu | espera prom=%.1fus | dentro de task() prom=%.1fus/trans max=%luus"
                  " | robado (desalojo >%dus) total=%.1fms eventos=%lu max=%luus | por ciclo: espera=%.1fus task=%.1fus robado=%.1fus\n",
                  (unsigned long)rfTrans, rfEsperaTot64 / t, rfTaskTot64 / t, (unsigned long)rfTaskMaxUs,
                  20, rfRobadoTot64 / 1000.0, (unsigned long)rfRobadoEventos, (unsigned long)rfRobadoMaxUs,
                  rfEsperaTot64 / c, rfTaskTot64 / c, rfRobadoTot64 / c);
}
#endif

static bool rtuWait()
{
#if JWB_RTU_FASES
    const uint32_t w0 = micros();
    uint32_t finPrev = w0;
#endif
    while (!JWPLC_ModbusRTU.masterDone())
    {
#if JWB_RTU_FASES
        const uint32_t a = micros();
        const uint32_t hueco = a - finPrev;
        if (hueco > 20) { rfRobadoTot64 += hueco; rfRobadoEventos++; if (hueco > rfRobadoMaxUs) rfRobadoMaxUs = hueco; }
        JWPLC_ModbusRTU.task();
        finPrev = micros();
        const uint32_t dt = finPrev - a;
        rfTaskTot64 += dt; if (dt > rfTaskMaxUs) rfTaskMaxUs = dt;
#else
        JWPLC_ModbusRTU.task();
#endif
#if JWB_FULL
        // Como el maestro RTU cooperativo de Alpha14 R4: el servidor TCP se atiende mientras se espera
        // cada respuesta, no solo entre ciclos (el core lo atiende antes y despues de cada loop()).
        JWPLC_ModbusTCP.task();
#endif
    }
#if JWB_RTU_FASES
    rfTrans++; rfEsperaTot64 += (uint32_t)(micros() - w0);
#endif
    const bool ok = JWPLC_ModbusRTU.masterSucceeded();
    JWPLC_ModbusRTU.clearMasterResult();
    if (!ok) st.timeouts++;
    return ok;
}

static bool runCycle()
{
    bool allOk = true;
    const uint32_t tmoMs = (REPLY_TIMEOUT_US + 999) / 1000;
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
    {
        const SlotDef d = slotDef(s);
        const uint8_t id = d.device + 1;
        uint16_t regs[SLOT_REGS];

        if (d.outLen)
        {
            bool ok;
            if (d.kind == K_AO)
            {
                const uint8_t nRegs = d.outLen / 2; // JWB_AO_CH registros (Alpha14 R3: 2)
                for (uint8_t ch = 0; ch < nRegs; ch++)
                    regs[ch] = (uint16_t)((outBuf[s][2 * ch] << 8) | outBuf[s][2 * ch + 1]);
                ok = JWPLC_ModbusRTU.requestWriteMultipleRegisters(id, s * SLOT_REGS, nRegs, regs, tmoMs);
            }
            else
            {
                ok = JWPLC_ModbusRTU.requestWriteMultipleCoils(id, s * 8, 8, outBuf[s], tmoMs);
            }
            allOk &= ok && rtuWait();
        }

        if (d.inLen)
        {
            uint8_t in[SLOT_MEM];
            bool ok;
            if (d.kind == K_AI)
            {
                const uint8_t nRegs = d.inLen / 2; // JWB_AI_CH registros (Alpha14 R3: 4)
                ok = JWPLC_ModbusRTU.requestReadInputRegisters(id, s * SLOT_REGS, nRegs, regs, tmoMs) && rtuWait();
                for (uint8_t ch = 0; ch < nRegs; ch++)
                {
                    in[2 * ch] = (uint8_t)(regs[ch] >> 8);
                    in[2 * ch + 1] = (uint8_t)(regs[ch] & 0xFF);
                }
            }
            else
            {
                ok = JWPLC_ModbusRTU.requestReadDiscreteInputs(id, s * 8, 8, in, tmoMs) && rtuWait();
            }
            if (ok && !verifyInputs(s, in, d.inLen)) { st.verifyFails++; ok = false; }
            allOk &= ok;
        }
    }
    return allOk;
}

#else
// ============================== JW-Bus ======================================
JwbParserT parser;

// Tiempo en el cable de cada trama segun el formato (JWB_TRAMA).
#if JWB_TRAMA == 1
static constexpr uint32_t WIRE_IN_OVH = 4, WIRE_OUT_OVH = 3, WIRE_POLL = 5;
#else
static constexpr uint32_t WIRE_IN_OVH = 8, WIRE_OUT_OVH = 6, WIRE_POLL = 6;
#endif

// JWB_BUS_FASES=1 (28/12, v3 a 4-5 Mbps): reparte cada ciclo limpio (sin rescates) del JW-Bus en 5 fases,
// con el contador de ciclos de la CPU y la marca de tiempo que la interrupcion pone a cada byte recibido:
//   armar    inicio de runCycle() -> la OUT entra al FIFO (armar salidas, CRC, limpiar RX)
//   out      FIFO -> TX_DONE (ultimo bit en el cable); "extra" = lo que excede al cable de la OUT
//   vuelta   TX_DONE -> primer byte de la primera IN, menos 1 byte de cable: reaccion del esclavo
//            (su ISR, CRC, armar la IN), giro de los transceptores y latencia de la ISR del maestro
//   ins      primer byte de la primera IN -> ultimo byte de la ultima IN; "extra" = huecos entre las IN
//   cierre   ultimo byte de la ultima IN -> fin de runCycle() (despertar la tarea, parser, verificar)
// Las marcas de la ISR son "byte leido del FIFO", no "byte en el cable": incluyen su latencia (~1-2 us).
#ifndef JWB_BUS_FASES
#define JWB_BUS_FASES 0
#endif
#if JWB_BUS_FASES && TEST_PROTOCOL == PROTO_JWBUS
#if !JWB_MASTER_ISR || !JWB_TX_DORMIR || JWB_TRAMA != 1 || JWBUS_MODE != JWBUS_MODE_CHAIN
#error "JWB_BUS_FASES necesita JWB_MASTER_ISR=1, JWB_TX_DORMIR=1, JWB_TRAMA=1 y CHAIN"
#endif
static uint32_t bfA, bfB, bfD, bfE, bfW, bfOutBytes;
static uint32_t bfFirstInSlot = 0xFF;
struct BfAcc
{
    uint64_t sum = 0;
    uint32_t max = 0, min = UINT32_MAX;
    void add(uint32_t v) { sum += v; if (v > max) max = v; if (v < min) min = v; }
};
static BfAcc bfArmar, bfOut, bfVuelta, bfIns, bfCierre, bfDespertar, bfProcesar, bfTotal;
static uint32_t bfSinDormir = 0; // ciclos en que la ultima IN ya estaba en el buffer al mirar (no hubo que despertar)
static uint32_t bfCiclos = 0, bfDescartados = 0;
static void printBusFases()
{
    const double mhz = getCpuFrequencyMhz();
    const double bit = 1e6 / TEST_BAUD; // us por bit
    const double byteUs = 10 * bit;
    uint32_t inBytes = 0;
    for (uint8_t s = 0; s < NUM_SLOTS; s++) inBytes += WIRE_IN_OVH + slotDef(s).inLen;
    const double outWire = bfOutBytes * byteUs, inWire = (inBytes - 1) * byteUs; // ins: del 1.er al ultimo byte
    const uint32_t n = bfCiclos ? bfCiclos : 1;
    auto us = [&](const BfAcc &a) { return a.sum / (double)n / mhz; };
    Serial.printf("BUS-FASES | %lu bps | ciclos medidos=%lu descartados=%lu | OUT %lu B, IN %lu B (cable %.1f + %.1f us)\n",
                  (unsigned long)TEST_BAUD, (unsigned long)bfCiclos, (unsigned long)bfDescartados,
                  (unsigned long)bfOutBytes, (unsigned long)inBytes, outWire, inWire + byteUs);
    auto line = [&](const char *nom, const BfAcc &a, double cable) {
        Serial.printf("BUS-FASES | %-7s prom=%7.2fus min=%7.2f max=%8.2f | cable=%6.2f extra=%6.2fus\n", nom, us(a),
                      a.min / mhz, a.max / mhz, cable, us(a) - cable);
    };
    line("armar", bfArmar, 0);
    line("out", bfOut, outWire);
    line("vuelta", bfVuelta, byteUs);
    line("ins", bfIns, inWire);
    line("cierre", bfCierre, 0);
    line(" desp.", bfDespertar, 0);
    line(" proc.", bfProcesar, 0);
    Serial.printf("BUS-FASES | cierre = desp. (ultimo byte -> la tarea vuelve a correr) + proc. (de ahi al fin del ciclo) | sin dormir=%lu\n",
                  (unsigned long)bfSinDormir);
    line("total", bfTotal, outWire + byteUs + inWire);
}
#endif

static void sendFrame(uint8_t type, uint8_t addr, const uint8_t *p, uint8_t len)
{
    uint8_t frame[6 + JWB_MAX_PAYLOAD];
#if JWB_TRAMA == 1
    // v1: OUT = F8|seq+salidas|CRC; POLL = FA|slot|seq|CRC (siempre con seq).
    size_t n;
    if (type == JWB_OUT)
    {
        n = jwb1Build(frame, JWB1_OUT, p, len);
    }
    else
    {
        const uint8_t body[2] = {addr, (uint8_t)seq};
        n = jwb1Build(frame, JWB1_POLL, body, 2);
    }
#else
    const size_t n = jwbBuild(frame, type, addr, p, len);
#endif
    if (JWB_TURNAROUND_US) delayMicroseconds(JWB_TURNAROUND_US);
#if JWB_BUS_FASES && TEST_PROTOCOL == PROTO_JWBUS
    if (type == JWB_OUT) { bfOutBytes = n; bfB = esp_cpu_get_cycle_count(); }
#endif
#if JWB_MASTER_ISR
    jwmisr::write(frame, n); // FIFO directo; en tarea duerme hasta TX_DONE (JWB_TX_DORMIR)
#else
    JWPLC_RS485.write(frame, n); // bloqueante hasta el ultimo bit
#endif
}

// Lote de recepcion persistente: si un lote trae el final de una respuesta y
// el inicio de la siguiente (CHAIN), los bytes que sobran quedan para la
// proxima llamada a waitIn() en vez de perderse.
static uint8_t rxBuf[64];
static size_t rxPos = 0, rxLen = 0;
#if JWB_MASTER_ISR
static uint32_t rxTs[sizeof(rxBuf)]; // marca de cada byte, en ciclos de CPU
#else
static uint32_t rxBatchUs = 0;
#endif

static void dropRx()
{
#if JWB_MASTER_ISR
    jwmisr::drop();
#endif
    rxPos = rxLen = 0;
    parser.reset();
}

// Respuestas IN del ciclo en curso. Se guarda toda IN que llega, aunque sea de
// un slot posterior al que se espera: en CHAIN, si se pierde la IN del slot k,
// las de k+1.. siguen llegando y no hay que volver a pedirlas (antes del 15/12
// se descartaban y una trama perdida obligaba a rescatar todos los slots
// siguientes, ~3 ms cada uno).
static bool gotIn[NUM_SLOTS], okIn[NUM_SLOTS];
static uint32_t arriveUs[NUM_SLOTS];

// Espera la IN del slot 'want' (0..7) guardando las demas que lleguen.
// En CHAIN (quietRestart = true) el plazo se reinicia con cada IN de otro slot:
// solo vence con el bus en silencio, para no consultar a mano encima de la cadena.
static bool waitSlot(uint8_t want, uint32_t timeoutUs, bool quietRestart)
{
    uint32_t t0 = micros();
    while (!gotIn[want])
    {
        if (rxPos >= rxLen)
        {
            // El plazo se mira ANTES de leer: si la tarea estuvo sin CPU mas que el plazo,
            // lo que llego mientras tanto se procesa antes de rendirse (m4, 15/12: sin esto
            // se rescataba un slot cuya IN ya estaba en el buffer).
            const bool expired = (uint32_t)(micros() - t0) >= timeoutUs;
#if JWB_MASTER_ISR
            rxLen = jwmisr::read(rxBuf, rxTs, sizeof(rxBuf));
#else
            rxLen = JWPLC_RS485.readAvailable(rxBuf, sizeof(rxBuf));
            rxBatchUs = micros();
#endif
            rxPos = 0;
            if (!rxLen)
            {
                if (expired) break;
#if JWB_TAREA
                jwmisr::waitData(parser.faltan()); // duerme hasta tener los bytes que cierran la trama (o 1 tick)
#if JWB_BUS_FASES
                bfW = esp_cpu_get_cycle_count(); // ultima vez que la tarea volvio a correr
#endif
#endif
                continue;
            }
        }
        while (rxPos < rxLen && !gotIn[want])
        {
#if JWB_MASTER_ISR
#if JWB_BUS_FASES
            const uint32_t bfTs = rxTs[rxPos];
            if (parser.n == 0 && rxBuf[rxPos] == JWB1_IN) bfD = bfTs; // inicio de una IN (se queda con la del slot 1)
#endif
            const bool frameOk = parser.feed(rxBuf[rxPos], rxTs[rxPos], jwmisr::gapResetCycles);
            rxPos++;
#if JWB_BUS_FASES
            if (frameOk && parser.type == JWB_IN)
            {
                if (parser.addr == 1) bfFirstInSlot = bfD;
                if (parser.addr == NUM_SLOTS) bfE = bfTs;
            }
#endif
#else
            const bool frameOk = parser.feed(rxBuf[rxPos++], rxBatchUs);
#endif
            if (!frameOk) continue;
            if (parser.type != JWB_IN) continue; // eco propio de OUT/POLL
            if (parser.addr < 1 || parser.addr > NUM_SLOTS) continue;
            const uint8_t s = parser.addr - 1;
            if (gotIn[s]) continue; // repetida
            const SlotDef d = slotDef(s);
            bool ok = true;
#if JWB_TRAMA == 1
            // v1: sin seq en la IN; el bit de estado dice si llegaron las salidas de este ciclo.
            if (parser.len != d.inLen) ok = false;
            else if (d.outLen && !parser.status) { st.verifyFails++; ok = false; }
            else if (!verifyInputs(s, parser.payload, d.inLen)) { st.verifyFails++; ok = false; }
#else
            if (parser.len != 2 + d.inLen) ok = false;
            else if (parser.payload[0] != (uint8_t)seq) { st.seqFails++; ok = false; }
            else if (d.outLen && !(parser.payload[1] & 0x01)) { st.verifyFails++; ok = false; }
            else if (!verifyInputs(s, &parser.payload[2], d.inLen)) { st.verifyFails++; ok = false; }
#endif
            gotIn[s] = true;
            okIn[s] = ok;
            arriveUs[s] = micros();
            if (quietRestart && s != want) t0 = micros();
        }
    }
    if (!gotIn[want]) arriveUs[want] = micros();
    return gotIn[want];
}

static bool runCycle()
{
    // 1) Broadcast de salidas: seq + salidas de cada slot en orden.
    uint8_t p[JWB_MAX_PAYLOAD];
    uint8_t len = 0;
    p[len++] = (uint8_t)seq;
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
    {
        const SlotDef d = slotDef(s);
        memcpy(&p[len], outBuf[s], d.outLen);
        len += d.outLen;
    }
#if JWB_BUS_FASES && TEST_PROTOCOL == PROTO_JWBUS
    bfA = esp_cpu_get_cycle_count();
    bfFirstInSlot = 0xFF; bfE = 0; bfW = 0;
    const uint32_t recov0 = st.recoveries;
#endif
    dropRx(); // lo que quede del ciclo anterior ya no sirve
#if JWB_DESGLOSE
    uint32_t tMark = micros();
#endif
    sendFrame(JWB_OUT, 0, p, len);
#if JWB_DESGLOSE
    const uint32_t tNow = micros();
    curOut = (int32_t)(tNow - tMark) - (int32_t)((WIRE_OUT_OVH + len) * BYTE_US);
    tMark = tNow;
#endif

    memset(gotIn, 0, sizeof(gotIn));
    memset(okIn, 0, sizeof(okIn));
    bool allOk = true;
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
    {
        uint32_t wireUs = (WIRE_IN_OVH + slotDef(s).inLen) * BYTE_US;
#if JWBUS_MODE == JWBUS_MODE_CHAIN
        // 2b) Respuestas encadenadas; si un slot falta con el bus en silencio, se
        // consulta a mano. El POLL de rescate lleva seq: el esclavo que perdio el
        // OUT lo detecta y vuelve a la cadena con sus slots siguientes.
        if (!waitSlot(s, CHAIN_SLOT_TIMEOUT_US, true))
        {
            st.recoveries++;
            const uint8_t seq8 = (uint8_t)seq;
            sendFrame(JWB_POLL, s + 1, &seq8, 1);
            if (!waitSlot(s, REPLY_TIMEOUT_US, false)) st.timeouts++;
            wireUs += (WIRE_POLL + (JWB_TRAMA == 1 ? 0 : 1)) * BYTE_US;
        }
#else
        // 2a) Consulta slot por slot.
        sendFrame(JWB_POLL, s + 1, nullptr, 0);
        if (!waitSlot(s, REPLY_TIMEOUT_US, false)) st.timeouts++;
        wireUs += WIRE_POLL * BYTE_US;
#endif
#if JWB_DESGLOSE
        // Desde el evento anterior (fin del OUT o llegada de la IN anterior).
        curSlot[s] = (int32_t)(arriveUs[s] - tMark) - (int32_t)wireUs;
        tMark = arriveUs[s];
#else
        (void)wireUs;
#endif
        allOk &= gotIn[s] && okIn[s];
    }
#if JWB_BUS_FASES && TEST_PROTOCOL == PROTO_JWBUS
    {
        const uint32_t F = esp_cpu_get_cycle_count();
        const uint32_t C = jwmisr::txDoneCc, D = bfFirstInSlot, E = bfE;
        // Solo ciclos limpios y con el orden esperado A < B < C < D < E < F (resta sin signo en 32 bits).
        const bool ordenOk = (uint32_t)(C - bfB) < (uint32_t)(F - bfB) && (uint32_t)(D - C) < (uint32_t)(F - C) &&
                             (uint32_t)(E - D) < (uint32_t)(F - D);
        if (allOk && st.recoveries == recov0 && D != 0xFF && E && ordenOk)
        {
            bfArmar.add(bfB - bfA);
            bfOut.add(C - bfB);
            bfVuelta.add(D - C);
            bfIns.add(E - D);
            bfCierre.add(F - E);
            const uint32_t W = bfW;
            if ((uint32_t)(W - E) < (uint32_t)(F - E)) { bfDespertar.add(W - E); bfProcesar.add(F - W); }
            else { bfDespertar.add(0); bfProcesar.add(F - E); bfSinDormir++; }
            bfTotal.add(F - bfA);
            bfCiclos++;
        }
        else
            bfDescartados++;
    }
#endif
    return allOk;
}
#endif

static uint32_t startMs = 0, lastPrintMs = 0;
static bool finished = false;

void setup()
{
    Serial.begin(115200);
    delay(1500);

#if TEST_PROTOCOL == PROTO_RTU
    JWPLC_ModbusRTU.motor(ASYNC);
    JWPLC_ModbusRTU.setFrameGapUs(100);
    JWPLC_ModbusRTU.setQueuedTxEnabled(true);
    JWPLC_ModbusRTU.setBulkRxEnabled(true);
    if (!JWPLC_ModbusRTU.begin(247, TEST_BAUD, TEST_SERIAL_CONFIG))
    {
        Serial.println("RTU begin FAIL");
        finished = true;
        return;
    }
    JWPLC_RS485.serial().setRxFIFOFull(9); // FIFO maestro 9 (Alpha14)
#elif JWB_TAREA
    // La UART y su interrupcion se abren desde la tarea del bus: esp_intr_alloc la deja en el nucleo que la pide.
    xTaskCreatePinnedToCore(busTask, "jwbus", 6144, nullptr, JWB_TAREA_PRIO, nullptr, BUS_CORE);
    while (!busBeginDone) delay(1);
    if (!busBeginOk)
    {
        Serial.println("JWB_MASTER_ISR begin FAIL (tarea del bus)");
        finished = true;
        return;
    }
#elif JWB_MASTER_ISR
    if (!jwmisr::begin(TEST_BAUD))
    {
        Serial.println("JWB_MASTER_ISR begin FAIL");
        finished = true;
        return;
    }
#else
    if (!JWPLC_RS485.begin(TEST_BAUD, TEST_SERIAL_CONFIG))
    {
        Serial.println("RS485 begin FAIL");
        finished = true;
        return;
    }
    JWPLC_RS485.serial().setRxFIFOFull(JWB_RX_FIFO);
    JWPLC_RS485.serial().setRxTimeout(1);
#endif

    Serial.printf("JWBusTest MASTER | %s | %s | %lu baud | NUM_DEVICES=%d | %d s\n",
                  protocolName(), profileName(), (unsigned long)TEST_BAUD, NUM_DEVICES, TEST_DURATION_S);
#if JWB_MASTER_ISR
    Serial.println("Maestro por interrupcion (JWB_MASTER_ISR=1)");
#endif
#if JWB_TAREA
    Serial.printf("TAREA | bus en tarea propia: nucleo %d prioridad %d (loop en nucleo %d) | periodo=%d ms\n", (int)BUS_CORE,
                  JWB_TAREA_PRIO, ARDUINO_RUNNING_CORE, JWB_PERIODO_MS);
#endif
#if JWB_SISTEMA
    Serial.printf("JWC10: JWB_SISTEMA=%d (1 = perfilador de la tarea del sistema, 2 = tarea del sistema detenida)\n", JWB_SISTEMA);
#endif
#if JWB_FULL
    jwfull::begin();
#endif
#if JWB_WIFI_AQUI
    jwwifi::begin();
#endif
    delay(500); // deja arrancar a los esclavos
    startMs = lastPrintMs = millis();
}

// Un ciclo del bus y sus estadisticas. En loop() (JWB_TAREA=0) o en la tarea del bus.
static void busCycle()
{
    seq++;
    prepareOutputs();
#if JWB_DESGLOSE && TEST_PROTOCOL == PROTO_JWBUS
    const uint32_t recovBefore = st.recoveries;
#endif
    const uint32_t t0 = micros();
    const bool ok = runCycle();
    const uint32_t dt = micros() - t0;
    addSample(dt);
    if (ok) st.cyclesOk++;
#if JWB_DESGLOSE && TEST_PROTOCOL == PROTO_JWBUS
    const uint32_t now = millis();
    accOut.add(curOut);
    uint8_t wSlot = 0;
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
    {
        accSlot[s].add(curSlot[s]);
        if (curSlot[s] > curSlot[wSlot]) wSlot = s;
    }
    if (dt > worstDt)
    {
        worstDt = dt;
        worstOut = curOut;
        memcpy(worstSlot, curSlot, sizeof(worstSlot));
    }
    if (dt > SPIKE_US)
    {
        if (nSpikes < MAX_SPIKES)
            spikes[nSpikes] = {now - startMs, dt, now - lastPrintMs, wSlot, curSlot[wSlot], st.recoveries != recovBefore};
        nSpikes++;
    }
#endif
}

#if JWB_TAREA
// Tarea del bus (JWC13): abre la UART en su nucleo, espera la orden de loop() y hace ciclos hasta busStop.
// No imprime nada: las impresiones por USB bloquean y las hace loop().
static void busTask(void *)
{
    busBeginOk = jwmisr::begin(TEST_BAUD);
    jwmisr::waiter = xTaskGetCurrentTaskHandle();
    busBeginDone = true;
    if (!busBeginOk) vTaskDelete(nullptr);
    while (!busRun) vTaskDelay(1);
#if JWB_PERIODO_MS
    TickType_t last = xTaskGetTickCount();
    uint32_t prevStartUs = 0;
#endif
    while (!busStop)
    {
#if JWB_PERIODO_MS
        const uint32_t startUs = micros();
        if (prevStartUs)
        {
            const uint32_t g = startUs - prevStartUs;
            if (g > startGapMaxUs) startGapMaxUs = g;
            if (g < startGapMinUs) startGapMinUs = g;
        }
        prevStartUs = startUs;
#endif
        busCycle();
#if JWB_PERIODO_MS
        // Si el ciclo se paso del siguiente arranque, ese periodo se salta (no se recuperan ciclos en rafaga).
        if (xTaskDelayUntil(&last, pdMS_TO_TICKS(JWB_PERIODO_MS)) == pdFALSE)
        {
            periodSkips++;
            last = xTaskGetTickCount();
        }
#endif
    }
    busDone = true;
    vTaskDelete(nullptr);
}
#endif

void loop()
{
    if (finished) return;
#if JWB_WIFI_AQUI
    jwwifi::report(false); // antes de la espera del cliente TCP: el script lee de aqui la IP WiFi
#endif
#if JWB_FULL
    if (!jwfull::gate()) // con JWB_FULL_ESPERA_TCP, la ventana empieza con el cliente TCP
    {
        startMs = lastPrintMs = millis();
        return;
    }
#endif

#if JWB_TAREA
    // loop() queda para el runtime; el bus corre en su tarea.
    if (!busRun)
    {
        startMs = lastPrintMs = millis();
        busRun = true;
    }
#if JWB_FULL
    jwfull::service(st.cyclesOk, st.cycles - st.cyclesOk);
#elif !JWB_OPENPLC
    delay(1); // con JWB_OPENPLC este loop() lo llama cada scan del runtime: no se frena
#endif
#else
    busCycle();
#if JWB_FULL
    jwfull::service(st.cyclesOk, st.cycles - st.cyclesOk); // un trabajo del runtime por vuelta, como Alpha14
#endif
#endif

    const uint32_t now = millis();
    if (!JWB_QUIET && now - lastPrintMs >= 10000)
    {
        lastPrintMs = now;
#if JWB_FULL && JWB_GAP_DIAG
        const uint32_t gp0 = micros();
        printStats("PARCIAL", now - startMs);
        jwfull::gap::printUs = micros() - gp0;
#else
        printStats("PARCIAL", now - startMs);
#endif
    }
    if (now - startMs >= (uint32_t)TEST_DURATION_S * 1000UL)
    {
#if JWB_TAREA
        busStop = true;
        while (!busDone) delay(1);
#endif
#if JWB_DESGLOSE && TEST_PROTOCOL == PROTO_JWBUS
        printDesglose(); // antes de FINAL: la captura de PC corta en FINAL
#endif
#if JWB_MASTER_ISR
        jwmisr::printCounters();
#endif
#if JWB_PERIODO_MS
        Serial.printf("PERIODO | objetivo=%dms ciclos=%lu saltados=%lu (%.3f %%) | arranque a arranque min=%luus max=%luus\n",
                      JWB_PERIODO_MS, (unsigned long)st.cycles, (unsigned long)periodSkips,
                      st.cycles ? 100.0 * periodSkips / st.cycles : 0.0, (unsigned long)startGapMinUs,
                      (unsigned long)startGapMaxUs);
#endif
#if JWB_SISTEMA == 1
        printSistema();
#endif
#if JWB_RTU_FASES && TEST_PROTOCOL == PROTO_RTU
        printRtuFases(st.cycles);
#endif
#if JWB_BUS_FASES && TEST_PROTOCOL == PROTO_JWBUS
        printBusFases();
#endif
#if JWB_FULL
        jwfull::print(now - startMs, st.cycles);
#endif
#if JWB_WIFI_AQUI
        jwwifi::report(true);
#endif
        printStats("FINAL", now - startMs);
        finished = true;
    }
}
