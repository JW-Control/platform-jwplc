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
*/

#include "jwbus_test_common.h"
#include <JWPLC_RS485.h>
#if TEST_PROTOCOL == PROTO_RTU
#include <JWPLC_ModbusRTU.h>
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
    extern JwbParser parser;
    Serial.printf(" | crc=%lu gapResets=%lu", (unsigned long)parser.crcErrors, (unsigned long)parser.gapResets);
#endif
    Serial.println();
}

static uint32_t seq = 0;
static uint8_t outBuf[NUM_SLOTS][SLOT_MEM];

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
static bool rtuWait()
{
    while (!JWPLC_ModbusRTU.masterDone()) JWPLC_ModbusRTU.task();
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
        uint16_t regs[4];

        if (d.outLen)
        {
            bool ok;
            if (d.kind == K_AO)
            {
                const uint8_t nRegs = d.outLen / 2; // 2 registros, como Alpha14 R3
                for (uint8_t ch = 0; ch < nRegs; ch++)
                    regs[ch] = (uint16_t)((outBuf[s][2 * ch] << 8) | outBuf[s][2 * ch + 1]);
                ok = JWPLC_ModbusRTU.requestWriteMultipleRegisters(id, s * 4, nRegs, regs, tmoMs);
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
                ok = JWPLC_ModbusRTU.requestReadInputRegisters(id, s * 4, 4, regs, tmoMs) && rtuWait();
                for (uint8_t ch = 0; ch < 4; ch++)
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
JwbParser parser;

static void sendFrame(uint8_t type, uint8_t addr, const uint8_t *p, uint8_t len)
{
    uint8_t frame[6 + JWB_MAX_PAYLOAD];
    const size_t n = jwbBuild(frame, type, addr, p, len);
    if (JWB_TURNAROUND_US) delayMicroseconds(JWB_TURNAROUND_US);
    JWPLC_RS485.write(frame, n); // bloqueante hasta el ultimo bit
}

// Lote de recepcion persistente: si un lote trae el final de una respuesta y
// el inicio de la siguiente (CHAIN), los bytes que sobran quedan para la
// proxima llamada a waitIn() en vez de perderse.
static uint8_t rxBuf[64];
static size_t rxPos = 0, rxLen = 0;
static uint32_t rxBatchUs = 0;

static void dropRx()
{
    rxPos = rxLen = 0;
    parser.reset();
}

// Espera una trama IN del slot 'want' (o cualquiera si want = 0xFF).
// Devuelve el addr recibido o 0 si vence el tiempo.
static uint8_t waitIn(uint8_t want, uint32_t timeoutUs, bool &ok)
{
    const uint32_t t0 = micros();
    while (rxPos < rxLen || (uint32_t)(micros() - t0) < timeoutUs)
    {
        if (rxPos >= rxLen)
        {
            rxLen = JWPLC_RS485.readAvailable(rxBuf, sizeof(rxBuf));
            rxPos = 0;
            rxBatchUs = micros();
        }
        while (rxPos < rxLen)
        {
            if (!parser.feed(rxBuf[rxPos++], rxBatchUs)) continue;
            if (parser.type != JWB_IN) continue; // eco propio de OUT/POLL
            if (want != 0xFF && parser.addr != want) continue;
            const uint8_t s = parser.addr - 1;
            const SlotDef d = slotDef(s);
            ok = true;
            if (parser.len != 2 + d.inLen) ok = false;
            else if (parser.payload[0] != (uint8_t)seq) { st.seqFails++; ok = false; }
            else if (d.outLen && !(parser.payload[1] & 0x01)) { st.verifyFails++; ok = false; }
            else if (!verifyInputs(s, &parser.payload[2], d.inLen)) { st.verifyFails++; ok = false; }
            return parser.addr;
        }
    }
    st.timeouts++;
    ok = false;
    return 0;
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
    dropRx(); // lo que quede del ciclo anterior ya no sirve
    sendFrame(JWB_OUT, 0, p, len);

    bool allOk = true;
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
    {
        bool ok = false;
#if JWBUS_MODE == JWBUS_MODE_CHAIN
        // 2b) Respuestas encadenadas; si un slot no llega, se consulta a mano.
        if (waitIn(s + 1, CHAIN_SLOT_TIMEOUT_US, ok) == 0)
        {
            st.timeouts--; // no es timeout todavia: se intenta recuperar
            st.recoveries++;
            sendFrame(JWB_POLL, s + 1, nullptr, 0);
            waitIn(s + 1, REPLY_TIMEOUT_US, ok);
        }
#else
        // 2a) Consulta slot por slot.
        sendFrame(JWB_POLL, s + 1, nullptr, 0);
        waitIn(s + 1, REPLY_TIMEOUT_US, ok);
#endif
        allOk &= ok;
    }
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
    delay(500); // deja arrancar a los esclavos
    startMs = lastPrintMs = millis();
}

void loop()
{
    if (finished) return;

    seq++;
    prepareOutputs();
    const uint32_t t0 = micros();
    const bool ok = runCycle();
    const uint32_t dt = micros() - t0;
    addSample(dt);
    if (ok) st.cyclesOk++;

    const uint32_t now = millis();
    if (now - lastPrintMs >= 10000)
    {
        lastPrintMs = now;
        printStats("PARCIAL", now - startMs);
    }
    if (now - startMs >= (uint32_t)TEST_DURATION_S * 1000UL)
    {
        printStats("FINAL", now - startMs);
        finished = true;
    }
}
