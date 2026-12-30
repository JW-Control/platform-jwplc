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

// JWC4: 1 = el esclavo JW-Bus se atiende con una interrupcion propia de la UART
// (jwbus_slave_isr.h), sin el driver de Arduino/IDF. 0 = loop() + JWPLC_RS485.
#ifndef JWB_ISR
#define JWB_ISR 0
#endif

// 1 = el número de equipo se recibe por el puerto serie en vez de MY_DEVICE (jwb_varios.sh, varios esclavos).
// Solo con el esclavo por interrupción.
#ifndef JWB_DEV_SERIE
#define JWB_DEV_SERIE 0
#endif
#if JWB_DEV_SERIE && !JWB_ISR
#error "JWB_DEV_SERIE=1 necesita JWB_ISR=1"
#endif

#include "jwbus_test_common.h"
#include <JWPLC_RS485.h>
#if TEST_PROTOCOL == PROTO_RTU
#include <JWPLC_ModbusRTU.h>
#endif

static uint8_t slotMem[NUM_SLOTS][SLOT_MEM];

#if TEST_PROTOCOL == PROTO_RTU
// Mapa RTU: slot k usa coils/DI k*8..k*8+7 y registros k*SLOT_REGS.. (SLOT_REGS = 4 por defecto).
// Coils y Discrete Inputs comparten buffer; Holding e Input Registers
// tambien. Asi la lectura devuelve lo ultimo escrito (eco) o el patron.
static uint8_t rtuBits[NUM_SLOTS];
static uint16_t rtuRegs[NUM_SLOTS * SLOT_REGS];
#else
static JwbParser parser;
static uint8_t lastSeq = 0;
// Ciclo (seq) del ultimo OUT aplicado por slot. El estado de la IN dice si las
// salidas de ESTE ciclo llegaron; asi una IN reenviada por rescate lo informa
// bien (antes se borraba al enviar y el reenvio decia que no llego, 15/12).
static uint8_t outSeqOf[NUM_SLOTS];
static bool outValid[NUM_SLOTS];
static uint8_t turnIdx = NUM_SLOTS; // modo CHAIN: slot al que le toca responder
static uint32_t txFrames = 0, rxOut = 0, rxPoll = 0;

// JWC6: fallas simuladas para medir el rescate. Cada JWB_FALLA_CADA OUT, el
// equipo JWB_FALLA_EQUIPO hace como si no hubiera recibido el OUT (tipo 1) o
// manda su primera IN del ciclo con el CRC malo (tipo 2). 0 = sin fallas.
#ifndef JWB_FALLA_CADA
#define JWB_FALLA_CADA 0
#endif
#ifndef JWB_FALLA_TIPO
#define JWB_FALLA_TIPO 1
#endif
#ifndef JWB_FALLA_EQUIPO
#define JWB_FALLA_EQUIPO 1
#endif
static constexpr bool FALLAS_AQUI = JWB_FALLA_CADA > 0 && MY_DEVICE == JWB_FALLA_EQUIPO;
static uint32_t fallas = 0;
static bool corruptNext = false;
static uint32_t lastFrameMs = 0;

#if JWB_ISR
#include "jwbus_slave_isr.h"
#elif JWB_TRAMA == 1
#error "JWB_TRAMA=1 (trama v1, JWC3) solo esta en el esclavo por interrupcion: compilar con -DJWB_ISR=1"
#endif

#if JWB_DESGLOSE
// JWC1: extra de cada envio (write()+flush() menos el cable) y tiempo fuera de
// loop() (lo que el ESP32 hace entre dos vueltas: tareas, interrupciones).
static JwbAcc accTx, accOutLoop;
static uint32_t outLoopOver1ms = 0, outLoopOver5ms = 0;
#endif

static void sendIn(uint8_t slot)
{
    const SlotDef d = slotDef(slot);
    uint8_t p[2 + SLOT_MEM];
    p[0] = lastSeq;
    p[1] = (outValid[slot] && outSeqOf[slot] == lastSeq) ? 0x01 : 0x00;
    memcpy(&p[2], slotMem[slot], d.inLen);
    uint8_t frame[6 + 2 + SLOT_MEM];
    const size_t n = jwbBuild(frame, JWB_IN, slot + 1, p, 2 + d.inLen);
    if (corruptNext)
    {
        frame[n - 1] ^= 0xFF; // CRC malo: nadie la acepta
        corruptNext = false;
        fallas++;
    }
    if (JWB_TURNAROUND_US) delayMicroseconds(JWB_TURNAROUND_US);
#if JWB_DESGLOSE
    const uint32_t t0 = micros();
#endif
    JWPLC_RS485.write(frame, n); // bloqueante: retorna cuando salio el ultimo byte
#if JWB_DESGLOSE
    accTx.add((int32_t)(micros() - t0) - (int32_t)(n * BYTE_US));
#endif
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
        if (FALLAS_AQUI && rxOut % (JWB_FALLA_CADA ? JWB_FALLA_CADA : 1) == 0)
        {
            if (JWB_FALLA_TIPO == 1)
            {
                fallas++;
                return; // como si el OUT no hubiera llegado
            }
            corruptNext = true;
        }
        lastSeq = f.payload[0];
        for (uint8_t s = 0; s < NUM_SLOTS; s++)
        {
            const SlotDef d = slotDef(s);
            if (d.device != MY_DEVICE || d.outLen == 0) continue;
            const uint8_t off = jwbOutOffset(s);
            if (off + d.outLen <= f.len)
            {
                memcpy(slotMem[s], &f.payload[off], d.outLen);
                outSeqOf[s] = lastSeq;
                outValid[s] = true;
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
#if JWBUS_MODE == JWBUS_MODE_CHAIN
        // POLL de rescate con seq: si no coincide, este equipo perdio el OUT del
        // ciclo (sus salidas no se aplicaron: el estado lo dice). Toma el seq y
        // vuelve a la cadena para no obligar a rescatar sus slots siguientes.
        bool missedOut = false;
        if (f.len >= 1 && f.payload[0] != lastSeq)
        {
            lastSeq = f.payload[0];
            missedOut = true;
        }
#endif
        sendIn(s);
#if JWBUS_MODE == JWBUS_MODE_CHAIN
        // Recuperacion: el maestro consulto este slot a mano; la cadena sigue.
        if (missedOut || turnIdx <= s) { turnIdx = s + 1; serveChainTurns(); }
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
        for (uint8_t ch = 0; ch < SLOT_REGS; ch++)
            rtuRegs[s * SLOT_REGS + ch] = (uint16_t)((slotMem[s][2 * ch] << 8) | slotMem[s][2 * ch + 1]);
    }
    JWPLC_ModbusRTU.setCoils(rtuBits, NUM_SLOTS * 8);
    JWPLC_ModbusRTU.setDiscreteInputs(rtuBits, NUM_SLOTS * 8);
    JWPLC_ModbusRTU.setHoldingRegisters(rtuRegs, NUM_SLOTS * SLOT_REGS);
    JWPLC_ModbusRTU.setInputRegisters(rtuRegs, NUM_SLOTS * SLOT_REGS);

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
#elif JWB_ISR
    if (!jwisr::begin(TEST_BAUD))
    {
        Serial.println("JWB_ISR begin FAIL");
        return;
    }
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

#if TEST_PROTOCOL != PROTO_RTU
static void printSlave()
{
    Serial.printf("SLAVE rxOut=%lu rxPoll=%lu tx=%lu crcErr=%lu gapResets=%lu fallas=%lu\n",
                  (unsigned long)rxOut, (unsigned long)rxPoll, (unsigned long)txFrames,
                  (unsigned long)parser.crcErrors, (unsigned long)parser.gapResets, (unsigned long)fallas);
}
#endif

#if JWB_DEV_SERIE
// «D<n>» + salto de línea: fija el número de equipo y responde «DEV=<n>».
static void leerEquipo()
{
    static int num = -1;
    while (Serial.available())
    {
        const char c = Serial.read();
        if (c == 'D') num = 0;
        else if (num >= 0 && c >= '0' && c <= '9') num = num * 10 + (c - '0');
        else if (c == '\n' && num >= 0)
        {
            jwisr::setDevice((uint8_t)num);
            Serial.printf("DEV=%d\n", num);
            num = -1;
        }
        else num = -1;
    }
}
#endif

void loop()
{
#if JWB_DEV_SERIE
    leerEquipo();
#endif
#if TEST_PROTOCOL == PROTO_RTU
    JWPLC_ModbusRTU.task();
#elif JWB_ISR
    jwisr::service(); // todo el bus va en la interrupcion; aqui solo se imprime
    delay(1);
#else
#if JWB_DESGLOSE
    static uint32_t loopEndUs = 0;
    const uint32_t loopStartUs = micros();
    if (loopEndUs && rxOut) // solo con el bus en marcha
    {
        const uint32_t outUs = loopStartUs - loopEndUs;
        accOutLoop.add((int32_t)outUs);
        if (outUs > 1000) outLoopOver1ms++;
        if (outUs > 5000) outLoopOver5ms++;
    }
#endif
    uint8_t rx[64];
    const size_t n = JWPLC_RS485.readAvailable(rx, sizeof(rx));
    const uint32_t now = micros();
    for (size_t i = 0; i < n; i++)
        if (parser.feed(rx[i], now)) { lastFrameMs = millis(); onFrame(parser); }

    // Resumen al quedar el bus en silencio 2 s (fin de la corrida del maestro).
    static bool idleReported = false;
    if (rxOut && millis() - lastFrameMs >= 2000)
    {
        if (!idleReported)
        {
            idleReported = true;
            printSlave();
#if JWB_DESGLOSE
            Serial.printf("DESGLOSE_ESCLAVO dev%d", MY_DEVICE);
            if (accTx.n)
                Serial.printf(" | tx extra prom=%.0fus p50=%ldus p99=%ldus max=%ldus", accTx.avg(),
                              (long)accTx.pct(0.5f), (long)accTx.pct(0.99f), (long)accTx.max);
            else
                Serial.print(" | sin envios");
            Serial.printf(" | fuera de loop prom=%.1fus p99=%ldus max=%ldus >1ms=%lu >5ms=%lu\n",
                          accOutLoop.avg(), (long)accOutLoop.pct(0.99f), (long)accOutLoop.max,
                          (unsigned long)outLoopOver1ms, (unsigned long)outLoopOver5ms);
#endif
        }
    }
    else
    {
        idleReported = false;
    }

    static uint32_t lastPrintMs = 0;
    if (!JWB_QUIET && millis() - lastPrintMs >= 10000)
    {
        lastPrintMs = millis();
        printSlave();
    }
#if JWB_DESGLOSE
    loopEndUs = micros();
#endif
#endif
}
