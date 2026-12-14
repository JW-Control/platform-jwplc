/*
  JWBusTest_Slave - Banco RTU vs JW-Bus v0 a 500 kbps (JW Control)

  Equipo esclavo. Atiende los slots logicos cuyo device == MY_DEVICE
  (ver slotDef() en jwbus_test_common.h). Con NUM_DEVICES = 2:
  equipo 0 -> slots 1,3,5,7 ; equipo 1 -> slots 2,4,6,8.

  Antes de subir:
  1. MY_DEVICE distinto en cada esclavo (0, 1, ...).
  2. TEST_PROTOCOL, JWBUS_MODE, TEST_PROFILE y NUM_DEVICES iguales en
     maestro y esclavos (estan en jwbus_test_common.h).

  Memoria de cada slot (8 bytes) arranca con initialPattern(). Las salidas
  que manda el maestro se guardan ahi y las entradas se leen de ahi, asi
  un slot 8DI-8DO devuelve el eco de sus salidas en el mismo ciclo, con
  RTU y con JW-Bus por igual.
*/

#ifndef MY_DEVICE
#define MY_DEVICE 0
#endif

#include "jwbus_test_common.h"
#include <JWPLC_RS485.h>
#if TEST_PROTOCOL == PROTO_RTU
#include <JWPLC_ModbusRTU.h>
#endif

static uint8_t slotMem[NUM_SLOTS][SLOT_MEM];

#if TEST_PROTOCOL == PROTO_RTU
// Mapa RTU: slot k usa coils/DI k*8..k*8+7 y registros k*4..k*4+3.
// Coils y Discrete Inputs comparten buffer; Holding e Input Registers
// tambien. Asi la lectura devuelve lo ultimo escrito (eco) o el patron.
static uint8_t rtuBits[NUM_SLOTS];
static uint16_t rtuRegs[NUM_SLOTS * 4];
#else
static JwbParser parser;
static uint8_t lastSeq = 0;
static bool outReceived[NUM_SLOTS];
static uint8_t turnIdx = NUM_SLOTS; // modo CHAIN: slot al que le toca responder
static uint32_t txFrames = 0, rxOut = 0, rxPoll = 0;

static void sendIn(uint8_t slot)
{
    const SlotDef d = slotDef(slot);
    uint8_t p[2 + SLOT_MEM];
    p[0] = lastSeq;
    p[1] = outReceived[slot] ? 0x01 : 0x00;
    memcpy(&p[2], slotMem[slot], d.inLen);
    uint8_t frame[6 + 2 + SLOT_MEM];
    const size_t n = jwbBuild(frame, JWB_IN, slot + 1, p, 2 + d.inLen);
    if (JWB_TURNAROUND_US) delayMicroseconds(JWB_TURNAROUND_US);
    JWPLC_RS485.write(frame, n); // bloqueante: retorna cuando salio el ultimo byte
    outReceived[slot] = false;
    txFrames++;
}

#if JWBUS_MODE == JWBUS_MODE_CHAIN
static void serveChainTurns()
{
    while (turnIdx < NUM_SLOTS && slotDef(turnIdx).device == MY_DEVICE)
    {
        sendIn(turnIdx);
        turnIdx++;
    }
}
#endif

static void onFrame(const JwbParser &f)
{
    if (f.type == JWB_OUT && f.addr == 0 && f.len >= 1)
    {
        rxOut++;
        lastSeq = f.payload[0];
        for (uint8_t s = 0; s < NUM_SLOTS; s++)
        {
            const SlotDef d = slotDef(s);
            if (d.device != MY_DEVICE || d.outLen == 0) continue;
            const uint8_t off = jwbOutOffset(s);
            if (off + d.outLen <= f.len)
            {
                memcpy(slotMem[s], &f.payload[off], d.outLen);
                outReceived[s] = true;
            }
        }
        // Aqui un modulo real congelaria entradas y aplicaria salidas (SYNC).
#if JWBUS_MODE == JWBUS_MODE_CHAIN
        turnIdx = 0;
        serveChainTurns();
#endif
        return;
    }

    if (f.type == JWB_POLL && f.addr >= 1 && f.addr <= NUM_SLOTS)
    {
        const uint8_t s = f.addr - 1;
        if (slotDef(s).device != MY_DEVICE) return;
        rxPoll++;
        sendIn(s);
#if JWBUS_MODE == JWBUS_MODE_CHAIN
        // Recuperacion: el maestro consulto este slot a mano; la cadena sigue.
        if (turnIdx <= s) { turnIdx = s + 1; serveChainTurns(); }
#endif
        return;
    }

#if JWBUS_MODE == JWBUS_MODE_CHAIN
    // Respuesta de otro equipo (o eco propio, que se ignora porque su addr
    // ya no coincide con el turno actual).
    if (f.type == JWB_IN && turnIdx < NUM_SLOTS && f.addr == turnIdx + 1)
    {
        turnIdx++;
        serveChainTurns();
    }
#endif
}
#endif

void setup()
{
    Serial.begin(115200);
    delay(300);

    for (uint8_t s = 0; s < NUM_SLOTS; s++)
        for (uint8_t j = 0; j < SLOT_MEM; j++)
            slotMem[s][j] = initialPattern(s, j);

#if TEST_PROTOCOL == PROTO_RTU
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
    {
        rtuBits[s] = slotMem[s][0];
        for (uint8_t ch = 0; ch < 4; ch++)
            rtuRegs[s * 4 + ch] = (uint16_t)((slotMem[s][2 * ch] << 8) | slotMem[s][2 * ch + 1]);
    }
    JWPLC_ModbusRTU.setCoils(rtuBits, NUM_SLOTS * 8);
    JWPLC_ModbusRTU.setDiscreteInputs(rtuBits, NUM_SLOTS * 8);
    JWPLC_ModbusRTU.setHoldingRegisters(rtuRegs, NUM_SLOTS * 4);
    JWPLC_ModbusRTU.setInputRegisters(rtuRegs, NUM_SLOTS * 4);

    // Perfil validado en Alpha14 (R3 EXP-MIX): ASYNC, gap 100 us, QUEUED,
    // BULK RX y framing STRUCTURAL en el esclavo.
    JWPLC_ModbusRTU.motor(ASYNC);
    JWPLC_ModbusRTU.setFrameGapUs(100);
    JWPLC_ModbusRTU.setQueuedTxEnabled(true);
    JWPLC_ModbusRTU.setBulkRxEnabled(true);
    JWPLC_ModbusRTU.setEarlyServerDispatchEnabled(true);
    if (!JWPLC_ModbusRTU.begin(MY_DEVICE + 1, TEST_BAUD, TEST_SERIAL_CONFIG))
    {
        Serial.println("RTU begin FAIL");
        return;
    }
    JWPLC_RS485.serial().setRxFIFOFull(8); // FIFO esclavo 8 (Alpha14)
#else
    if (!JWPLC_RS485.begin(TEST_BAUD, TEST_SERIAL_CONFIG))
    {
        Serial.println("RS485 begin FAIL");
        return;
    }
    // Latencia minima de recepcion: interrupcion por cada byte y timeout de 1 simbolo.
    JWPLC_RS485.serial().setRxFIFOFull(JWB_RX_FIFO);
    JWPLC_RS485.serial().setRxTimeout(1);
#endif

    Serial.printf("JWBusTest SLAVE | device=%d | %s | %s | %lu baud | NUM_DEVICES=%d\n",
                  MY_DEVICE, protocolName(), profileName(), (unsigned long)TEST_BAUD, NUM_DEVICES);
}

void loop()
{
#if TEST_PROTOCOL == PROTO_RTU
    JWPLC_ModbusRTU.task();
#else
    uint8_t rx[64];
    const size_t n = JWPLC_RS485.readAvailable(rx, sizeof(rx));
    const uint32_t now = micros();
    for (size_t i = 0; i < n; i++)
        if (parser.feed(rx[i], now)) onFrame(parser);

    static uint32_t lastPrintMs = 0;
    if (millis() - lastPrintMs >= 10000)
    {
        lastPrintMs = millis();
        Serial.printf("SLAVE rxOut=%lu rxPoll=%lu tx=%lu crcErr=%lu gapResets=%lu\n",
                      (unsigned long)rxOut, (unsigned long)rxPoll, (unsigned long)txFrames,
                      (unsigned long)parser.crcErrors, (unsigned long)parser.gapResets);
    }
#endif
}
