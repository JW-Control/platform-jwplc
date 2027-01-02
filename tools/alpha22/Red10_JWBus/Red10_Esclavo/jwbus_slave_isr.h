// jwbus_slave_isr.h - JWC4: esclavo JW-Bus atendido por una interrupcion propia
// de la UART2, sin el driver de Arduino/IDF (JW Control, 15/12/2026).
//
// Con el driver, cada trama pasa por interrupcion -> ringbuffer -> FreeRTOS ->
// loop() -> parser -> write()+flush(): ~260 us de reaccion al OUT y ~165 us de
// hueco entre placas (JWC1). Aqui la interrupcion lee el FIFO byte a byte, arma
// la trama y, si le toca responder, escribe la IN directo en el FIFO de TX en
// la misma interrupcion. El codigo de la interrupcion y lo que toca estan en
// IRAM/DRAM para no depender de la cache de la flash.
//
// Se activa con -DJWB_ISR=1 en el esclavo (solo JW-Bus). El protocolo y la
// logica son los mismos que en JWBusTest_Slave.ino (CHAIN, POLL, rescate con
// seq, estado por ciclo y fallas simuladas). El maestro no cambia.
#pragma once

#include "driver/uart.h"
#include "esp_cpu.h"
#include "esp_intr_alloc.h"
#include "hal/uart_ll.h"
#include "soc/interrupts.h"

namespace jwisr
{
static uart_dev_t *const HW = &UART2;
static intr_handle_t intrHandle = nullptr;

// Tablas de slots copiadas a DRAM (slotDef() usa una tabla en flash).
static DRAM_ATTR uint8_t mine[NUM_SLOTS];
static DRAM_ATTR uint8_t inLen[NUM_SLOTS];
static DRAM_ATTR uint8_t outLen[NUM_SLOTS];
static DRAM_ATTR uint8_t outOff[NUM_SLOTS];
static DRAM_ATTR uint8_t outBytes = 0; // v1: seq + salidas de todos los slots
static DRAM_ATTR uint8_t mem[NUM_SLOTS][SLOT_MEM];
static DRAM_ATTR uint8_t outSeqOf[NUM_SLOTS];
static DRAM_ATTR uint8_t outValid[NUM_SLOTS];
static DRAM_ATTR uint8_t lastSeq = 0;
static DRAM_ATTR uint8_t turnIdx = NUM_SLOTS;
static DRAM_ATTR bool corruptNext = false;
static DRAM_ATTR uint32_t gapResetCycles = 0;

// Parser
static DRAM_ATTR uint8_t pbuf[6 + JWB_MAX_PAYLOAD];
static DRAM_ATTR uint16_t pn = 0;
static DRAM_ATTR uint32_t lastByteCc = 0;

// Contadores: solo los escribe la interrupcion; loop() los lee entre vueltas
// (lecturas de 32 bits alineadas, sin cache del compilador entre llamadas).
static DRAM_ATTR uint32_t rxFrames = 0, rxOut = 0, rxPoll = 0, txFrames = 0;
static DRAM_ATTR uint32_t crcErrors = 0, gapResets = 0, rxOverflows = 0, txNoRoom = 0, fallas = 0;
static DRAM_ATTR uint32_t isrCalls = 0, isrMaxCycles = 0;
static DRAM_ATTR uint64_t isrSumCycles = 0;
// JWB_BUS_FASES (28/12): desde que la ISR entra con el ultimo byte de la OUT hasta dejar todas las IN en el FIFO de TX.
static DRAM_ATTR uint32_t isrC0 = 0, respN = 0, respMax = 0, respPrimeraMax = 0;
static DRAM_ATTR uint64_t respSum = 0, respPrimeraSum = 0;
static DRAM_ATTR bool respPrimera = false;

static IRAM_ATTR uint16_t crc16(const uint8_t *p, uint8_t n)
{
    uint16_t crc = 0xFFFF;
#if JWB_CRC_TABLA
    while (n--) crc = (uint16_t)((crc >> 8) ^ jwbCrcTabla.t[(crc ^ *p++) & 0xFF]);
    return crc;
#endif
    while (n--)
    {
        crc ^= *p++;
        for (uint8_t b = 0; b < 8; b++)
            crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
    return crc;
}

// Arma la IN del slot s y la deja en el FIFO de TX (128 B; una IN ocupa <= 16 B).
static IRAM_ATTR void sendIn(uint8_t s)
{
    uint8_t f[6 + 2 + SLOT_MEM];
    const bool outOk = outValid[s] && outSeqOf[s] == lastSeq;
#if JWB_TRAMA == 1
    // v1: F9 | slot + bit7 estado | entradas | CRC (sobre toda la trama)
    f[0] = JWB1_IN;
    f[1] = (uint8_t)((s + 1) | (outOk ? 0x80 : 0x00));
    for (uint8_t j = 0; j < inLen[s]; j++) f[2 + j] = mem[s][j];
    const uint8_t body = 2 + inLen[s];
    const uint16_t crc = crc16(f, body);
    f[body] = (uint8_t)(crc & 0xFF);
    f[body + 1] = (uint8_t)(crc >> 8);
    const uint8_t n = body + 2;
#else
    const uint8_t len = 2 + inLen[s];
    f[0] = JWB_SOF;
    f[1] = JWB_IN;
    f[2] = s + 1;
    f[3] = len;
    f[4] = lastSeq;
    f[5] = outOk ? 0x01 : 0x00;
    for (uint8_t j = 0; j < inLen[s]; j++) f[6 + j] = mem[s][j];
    const uint16_t crc = crc16(&f[1], 3 + len);
    f[4 + len] = (uint8_t)(crc & 0xFF);
    f[5 + len] = (uint8_t)(crc >> 8);
    const uint8_t n = 6 + len;
#endif
    if (corruptNext)
    {
        f[n - 1] ^= 0xFF; // falla simulada: CRC malo
        corruptNext = false;
        fallas++;
    }
    if (uart_ll_get_txfifo_len(HW) >= n)
    {
        uart_ll_write_txfifo(HW, f, n);
        txFrames++;
        if (respPrimera)
        {
            // primera IN del ciclo en el FIFO: desde aqui la UART ya transmite
            const uint32_t d = esp_cpu_get_cycle_count() - isrC0;
            respPrimeraSum += d;
            if (d > respPrimeraMax) respPrimeraMax = d;
            respPrimera = false;
        }
    }
    else
    {
        txNoRoom++;
    }
}

#if JWBUS_MODE == JWBUS_MODE_CHAIN
static IRAM_ATTR void serveChainTurns()
{
    while (turnIdx < NUM_SLOTS && mine[turnIdx])
    {
        sendIn(turnIdx);
        turnIdx++;
    }
}
#endif

static IRAM_ATTR void onFrame(uint8_t type, uint8_t addr, uint8_t len, const uint8_t *payload)
{
    rxFrames++;
    if (type == JWB_OUT && addr == 0 && len >= 1)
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
        lastSeq = payload[0];
        for (uint8_t s = 0; s < NUM_SLOTS; s++)
        {
            if (!mine[s] || outLen[s] == 0) continue;
            if (outOff[s] + outLen[s] <= len)
            {
                for (uint8_t j = 0; j < outLen[s]; j++) mem[s][j] = payload[outOff[s] + j];
                outSeqOf[s] = lastSeq;
                outValid[s] = 1;
            }
        }
#if JWBUS_MODE == JWBUS_MODE_CHAIN
        turnIdx = 0;
        respPrimera = true;
        serveChainTurns();
        respPrimera = false;
        {
            const uint32_t d = esp_cpu_get_cycle_count() - isrC0;
            respSum += d;
            respN++;
            if (d > respMax) respMax = d;
        }
#endif
        return;
    }

    if (type == JWB_POLL && addr >= 1 && addr <= NUM_SLOTS)
    {
        const uint8_t s = addr - 1;
        if (!mine[s]) return;
        rxPoll++;
#if JWBUS_MODE == JWBUS_MODE_CHAIN
        bool missedOut = false;
        if (len >= 1 && payload[0] != lastSeq)
        {
            lastSeq = payload[0];
            missedOut = true;
        }
#endif
        sendIn(s);
#if JWBUS_MODE == JWBUS_MODE_CHAIN
        if (missedOut || turnIdx <= s)
        {
            turnIdx = s + 1;
            serveChainTurns();
        }
#endif
        return;
    }

#if JWBUS_MODE == JWBUS_MODE_CHAIN
    // IN de otro equipo (o eco propio, que no coincide con el turno).
    if (type == JWB_IN && turnIdx < NUM_SLOTS && addr == turnIdx + 1)
    {
        turnIdx++;
        serveChainTurns();
    }
#endif
}

#if JWB_TRAMA == 1
// Parser v1: el largo sale de la tabla de slots (ver JwbParser1).
static DRAM_ATTR uint16_t pneed = 0;
static IRAM_ATTR void feed(uint8_t c, uint32_t cc)
{
    if (pn && (uint32_t)(cc - lastByteCc) > gapResetCycles)
    {
        pn = 0;
        gapResets++;
    }
    lastByteCc = cc;
    if (pn == 0)
    {
        if (c == JWB1_OUT) pneed = 3 + outBytes;
        else if (c == JWB1_POLL) pneed = 5;
        else if (c == JWB1_IN) pneed = 0;
        else return;
        pbuf[pn++] = c;
        return;
    }
    pbuf[pn++] = c;
    if (pn == 2 && pbuf[0] == JWB1_IN)
    {
        const uint8_t slot = c & 0x7F;
        if (slot < 1 || slot > NUM_SLOTS)
        {
            pn = 0;
            return;
        }
        pneed = 4 + inLen[slot - 1];
    }
    if (pneed == 0 || pn < pneed) return;
    const uint16_t crc = crc16(pbuf, pneed - 2);
    pn = 0;
    if (pbuf[pneed - 2] != (uint8_t)(crc & 0xFF) || pbuf[pneed - 1] != (uint8_t)(crc >> 8))
    {
        crcErrors++;
        return;
    }
    if (pbuf[0] == JWB1_OUT) onFrame(JWB_OUT, 0, pneed - 3, &pbuf[1]);
    else if (pbuf[0] == JWB1_IN) onFrame(JWB_IN, pbuf[1] & 0x7F, pneed - 4, &pbuf[2]);
    else onFrame(JWB_POLL, pbuf[1], 1, &pbuf[2]);
}
#else
static IRAM_ATTR void feed(uint8_t c, uint32_t cc)
{
    if (pn && (uint32_t)(cc - lastByteCc) > gapResetCycles)
    {
        pn = 0;
        gapResets++;
    }
    lastByteCc = cc;
    if (pn == 0 && c != JWB_SOF) return;
    pbuf[pn++] = c;
    if (pn == 4 && pbuf[3] > JWB_MAX_PAYLOAD)
    {
        pn = 0;
        return;
    }
    if (pn >= 4 && pn == (uint16_t)(6 + pbuf[3]))
    {
        const uint8_t l = pbuf[3];
        const uint16_t crc = crc16(&pbuf[1], 3 + l);
        pn = 0;
        if (pbuf[4 + l] != (uint8_t)(crc & 0xFF) || pbuf[5 + l] != (uint8_t)(crc >> 8))
        {
            crcErrors++;
            return;
        }
        onFrame(pbuf[1], pbuf[2], l, &pbuf[4]);
    }
}
#endif

static void IRAM_ATTR isr(void *)
{
    const uint32_t c0 = esp_cpu_get_cycle_count();
    isrC0 = c0;
    uint32_t st = uart_ll_get_intsts_mask(HW);
    while (st)
    {
        uint32_t n = uart_ll_get_rxfifo_len(HW);
        while (n)
        {
            uint8_t b[16];
            const uint32_t k = n < sizeof(b) ? n : sizeof(b);
            uart_ll_read_rxfifo(HW, b, k);
            const uint32_t cc = esp_cpu_get_cycle_count();
            for (uint32_t i = 0; i < k; i++) feed(b[i], cc);
            n = uart_ll_get_rxfifo_len(HW);
        }
        if (st & UART_INTR_RXFIFO_OVF)
        {
            rxOverflows++;
            uart_ll_rxfifo_rst(HW);
            pn = 0;
        }
        uart_ll_clr_intsts_mask(HW, st);
        st = uart_ll_get_intsts_mask(HW);
    }
    const uint32_t dc = esp_cpu_get_cycle_count() - c0;
    isrCalls++;
    isrSumCycles += dc;
    if (dc > isrMaxCycles) isrMaxCycles = dc;
}

// Configura UART2 (pines del RS-485 del JWPLC) sin instalar el driver y
// engancha la interrupcion. No usar JWPLC_RS485 en el mismo sketch.
static bool begin(uint32_t baud)
{
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
    {
        const SlotDef d = slotDef(s);
        mine[s] = !JWB_DEV_SERIE && d.device == MY_DEVICE;
        inLen[s] = d.inLen;
        outLen[s] = d.outLen;
        outOff[s] = jwbOutOffset(s);
        outBytes = jwbOutOffset(NUM_SLOTS);
        for (uint8_t j = 0; j < SLOT_MEM; j++) mem[s][j] = initialPattern(s, j);
    }
    gapResetCycles = (uint32_t)JWB_GAP_RESET_US * getCpuFrequencyMhz();

    uart_config_t cfg = {};
    cfg.baud_rate = (int)baud;
    cfg.data_bits = UART_DATA_8_BITS;
    cfg.parity = UART_PARITY_DISABLE;
    cfg.stop_bits = UART_STOP_BITS_1;
    cfg.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    cfg.source_clk = UART_SCLK_APB; // por encima de 250 kbps, reloj APB (Alpha14 H1C/H1D)
    if (uart_param_config(UART_NUM_2, &cfg) != ESP_OK) return false;
    if (uart_set_pin(UART_NUM_2, JWPLC_RS485_TX_PIN, JWPLC_RS485_RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE) != ESP_OK)
        return false;

    uart_ll_disable_intr_mask(HW, UART_LL_INTR_MASK);
    uart_ll_clr_intsts_mask(HW, UART_LL_INTR_MASK);
    uart_ll_rxfifo_rst(HW);
    uart_ll_txfifo_rst(HW);
    uart_ll_set_rxfifo_full_thr(HW, 1); // una interrupcion por byte
    if (esp_intr_alloc(ETS_UART2_INTR_SOURCE, ESP_INTR_FLAG_LEVEL3, isr, nullptr, &intrHandle) != ESP_OK) return false;
    uart_ll_ena_intr_mask(HW, UART_INTR_RXFIFO_FULL | UART_INTR_RXFIFO_OVF);
    return true;
}

// JWB_DEV_SERIE: un mismo binario para todos los esclavos; el número de equipo llega por el puerto serie («D3»).
// Sin número, o con uno >= NUM_DEVICES, el equipo escucha el bus y no transmite.
static void setDevice(uint8_t dev)
{
    for (uint8_t s = 0; s < NUM_SLOTS; s++) mine[s] = slotDef(s).device == dev;
}

static void printCounters()
{
    const uint32_t mhz = getCpuFrequencyMhz();
    const uint32_t calls = isrCalls;
    Serial.printf("SLAVE-ISR rxOut=%lu rxPoll=%lu tx=%lu crcErr=%lu gapResets=%lu fallas=%lu ovf=%lu txNoRoom=%lu"
                  " | isr prom=%.1fus max=%luus llamadas=%lu\n",
                  (unsigned long)rxOut, (unsigned long)rxPoll, (unsigned long)txFrames, (unsigned long)crcErrors,
                  (unsigned long)gapResets, (unsigned long)fallas, (unsigned long)rxOverflows, (unsigned long)txNoRoom,
                  calls ? (double)isrSumCycles / calls / mhz : 0.0, (unsigned long)(isrMaxCycles / mhz),
                  (unsigned long)calls);
    if (respN)
        Serial.printf("SLAVE-FASES | OUT completa -> 1.a IN en FIFO prom=%.2fus max=%.2fus | -> todas las IN en FIFO prom=%.2fus max=%.2fus | n=%lu\n",
                      (double)respPrimeraSum / respN / mhz, (double)respPrimeraMax / mhz, (double)respSum / respN / mhz,
                      (double)respMax / mhz, (unsigned long)respN);
}

// Llamar desde loop(): solo imprime. Resumen al quedar el bus 2 s en silencio.
static void service()
{
    static uint32_t lastFrames = 0, lastChangeMs = 0, lastPrintMs = 0;
    static bool idleReported = false;
    const uint32_t now = millis();
    const uint32_t f = *(volatile uint32_t *)&rxFrames;
    if (f != lastFrames)
    {
        lastFrames = f;
        lastChangeMs = now;
        idleReported = false;
    }
    else if (f && !idleReported && now - lastChangeMs >= 2000)
    {
        idleReported = true;
        printCounters();
    }
    if (!JWB_QUIET && now - lastPrintMs >= 10000)
    {
        lastPrintMs = now;
        printCounters();
    }
}
} // namespace jwisr
