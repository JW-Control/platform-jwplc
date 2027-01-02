// jwbus_master_isr.h - maestro JW-Bus con UART2 propia, sin el driver de Arduino/IDF
// (JW Control, 15/12/2026).
//
// En JWC3 (k5) el peor ciclo fue el maestro ~5 ms dentro de write()+flush() de la
// OUT: el driver espera el fin de la transmision con un semaforo de FreeRTOS y la
// tarea puede no volver a tiempo. Aqui:
//   - recepcion: una interrupcion vacia el FIFO de RX en un buffer circular en DRAM,
//     con la marca de tiempo de cada byte (ciclos de CPU);
//   - envio: la trama se escribe directo en el FIFO de TX y se espera en espera
//     activa a que la UART quede libre (sin semaforo ni cambio de tarea).
// El parser y la logica del ciclo siguen en loop(), como con el driver.
// Con JWB_TAREA (JWC13) la logica corre en una tarea propia: la interrupcion la despierta al llegar
// bytes (waiter) y la tarea duerme mientras espera (waitData), en vez de esperar en espera activa.
//
// JWB_TX_DORMIR (24/12, matriz nucleo x WiFi): en la tarea del bus, el envio tambien duerme. Se llena el
// FIFO de TX y la tarea espera la interrupcion TX_DONE (ultimo bit en el cable) en vez de girar en un bucle;
// asi la CPU queda libre durante la transmision (IDLE0 y las tareas WiFi de prioridad baja pueden correr).
// -DJWB_TX_DORMIR=0 vuelve a la espera activa para comparar. Sin tarea (loop) siempre es espera activa.
//
// Se activa con -DJWB_MASTER_ISR=1 en el maestro (solo JW-Bus). Los esclavos no cambian.
#pragma once

#ifndef JWB_RX_LOTE
#define JWB_RX_LOTE 1
#endif
// JWB_RX_UMBRAL=N (28/12): la UART avisa al juntar N bytes o tras JWB_RX_SILENCIO_BITS de silencio (TOUT), no
// por cada byte. Los bytes de un mismo aviso comparten marca de tiempo (la de la ISR). 0 = un aviso por byte.
#ifndef JWB_RX_UMBRAL
#define JWB_RX_UMBRAL 0
#endif
#ifndef JWB_RX_SILENCIO_BITS
#define JWB_RX_SILENCIO_BITS 10
#endif
#ifndef JWB_TX_DORMIR
#define JWB_TX_DORMIR 1
#endif

#include "driver/uart.h"
#include "esp_cpu.h"
#include "esp_intr_alloc.h"
#include "hal/uart_ll.h"
#include "soc/interrupts.h"

namespace jwmisr
{
static uart_dev_t *const HW = &UART2;
static intr_handle_t intrHandle = nullptr;

// Buffer circular: la interrupcion escribe 'head', loop() avanza 'tail'.
static constexpr uint32_t RING = 512; // potencia de 2
static DRAM_ATTR uint8_t ringB[RING];
static DRAM_ATTR uint32_t ringT[RING];
static DRAM_ATTR volatile uint32_t head = 0;
static volatile uint32_t tail = 0;

// Contadores (los escribe la interrupcion; loop() los lee al final).
static DRAM_ATTR uint32_t isrCalls = 0, isrSumCycles = 0, isrMaxCycles = 0;
static DRAM_ATTR uint32_t rxOverflows = 0, ringDrops = 0;
static uint32_t txWaitMaxUs = 0, txTimeouts = 0;
static uint32_t gapResetCycles = 0;
static TaskHandle_t waiter = nullptr; // tarea del bus a despertar (JWB_TAREA); nullptr = nadie
static DRAM_ATTR volatile bool txDone = false; // TX_DONE visto por la interrupcion (JWB_TX_DORMIR)
static DRAM_ATTR uint32_t txDoneIrqs = 0;
static DRAM_ATTR volatile uint32_t txDoneCc = 0; // JWB_BUS_FASES: ciclo de CPU en que la interrupcion vio TX_DONE
static DRAM_ATTR volatile uint32_t wakeAt = 1; // JWB_RX_LOTE: bytes en el buffer para despertar a la tarea
static DRAM_ATTR volatile bool txSleeping = false; // durmiendo en write(): solo TX_DONE despierta (no el eco propio)

static void IRAM_ATTR isr(void *)
{
    const uint32_t c0 = esp_cpu_get_cycle_count();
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
            uint32_t h = head;
            for (uint32_t i = 0; i < k; i++)
            {
                if (h - tail >= RING) { ringDrops++; continue; } // lleno: se pierde el byte
                ringB[h & (RING - 1)] = b[i];
                ringT[h & (RING - 1)] = cc;
                h++;
            }
            head = h;
            n = uart_ll_get_rxfifo_len(HW);
        }
        if (st & UART_INTR_TX_DONE)
        {
            uart_ll_disable_intr_mask(HW, UART_INTR_TX_DONE); // una sola por trama: write() la vuelve a armar
            txDone = true;
            txDoneCc = esp_cpu_get_cycle_count();
            txDoneIrqs++;
        }
        if (st & UART_INTR_RXFIFO_OVF)
        {
            rxOverflows++;
            uart_ll_rxfifo_rst(HW);
        }
        uart_ll_clr_intsts_mask(HW, st);
        st = uart_ll_get_intsts_mask(HW);
    }
    const uint32_t dc = esp_cpu_get_cycle_count() - c0;
    isrCalls++;
    isrSumCycles += dc;
    if (dc > isrMaxCycles) isrMaxCycles = dc;
    if (waiter && (txSleeping ? txDone : (head - tail >= wakeAt)))
    {
        BaseType_t woke = pdFALSE;
        vTaskNotifyGiveFromISR(waiter, &woke);
        if (woke) portYIELD_FROM_ISR();
    }
}

// Tarea del bus: duerme hasta que llegue algo (o 1 tick, para revisar plazos). Si la interrupcion avisa
// entre la comprobacion y la espera, la notificacion queda pendiente y ulTaskNotifyTake vuelve enseguida.
static void waitData(uint32_t faltan = 1)
{
#if JWB_RX_LOTE
    // JWB_RX_LOTE (24/12): despierta cuando hay en el buffer los bytes que faltan para cerrar la trama, no por
    // cada byte (~25 000 veces/s a 500 kbps). La interrupcion sigue siendo por byte (marca de tiempo de cada uno).
    // wakeAt se fija ANTES de mirar el buffer: si los bytes llegan entre medio, la notificacion queda pendiente.
    if (faltan < 1) faltan = 1;
    wakeAt = faltan;
    if (head - tail < faltan) (void)ulTaskNotifyTake(pdTRUE, 1);
    wakeAt = UINT32_MAX;
#else
    (void)faltan;
    if (head != tail) return;
    (void)ulTaskNotifyTake(pdTRUE, 1);
#endif
}

// Copia hasta 'max' bytes recibidos (con su marca de tiempo en ciclos).
static size_t read(uint8_t *buf, uint32_t *ts, size_t max)
{
    const uint32_t h = head;
    uint32_t t = tail;
    size_t n = 0;
    while (t != h && n < max)
    {
        buf[n] = ringB[t & (RING - 1)];
        ts[n] = ringT[t & (RING - 1)];
        n++;
        t++;
    }
    tail = t;
    return n;
}

// Descarta lo recibido y no leido.
static void drop() { tail = head; }

// Escribe la trama en el FIFO de TX y espera a que salga el ultimo bit.
static void write(const uint8_t *p, size_t n)
{
#if JWB_TX_DORMIR
    const bool dormir = waiter != nullptr && xTaskGetCurrentTaskHandle() == waiter;
    if (dormir)
    {
        txDone = false;
        uart_ll_clr_intsts_mask(HW, UART_INTR_TX_DONE); // por si quedo marcada de la trama anterior
    }
#endif
    const uint32_t t0 = micros();
    size_t w = 0;
    while (w < n)
    {
        uint32_t room = uart_ll_get_txfifo_len(HW);
        if (!room) continue;
        if (room > n - w) room = n - w;
        uart_ll_write_txfifo(HW, p + w, room);
        w += room;
    }
    // No mirar 'idle' antes de que el ultimo byte pueda haber salido: justo tras
    // escribir el FIFO la UART todavia puede verse libre.
    const uint32_t wire = (uint32_t)n * BYTE_US;
    const uint32_t limit = wire + 2000;
    uint32_t dt;
#if JWB_TX_DORMIR
    if (dormir)
    {
        txSleeping = true;
        uart_ll_ena_intr_mask(HW, UART_INTR_TX_DONE);
        // Duerme hasta TX_DONE. El eco de la propia trama no despierta la tarea (txSleeping): queda en el
        // buffer y se lee despues, como antes. El tick de margen cubre una interrupcion perdida (cuenta como txTimeout).
        while (!txDone)
        {
            dt = micros() - t0;
            if (dt > limit) { txTimeouts++; break; }
            (void)ulTaskNotifyTake(pdTRUE, 1);
        }
        txSleeping = false;
        uart_ll_disable_intr_mask(HW, UART_INTR_TX_DONE);
        dt = micros() - t0;
        if (dt > txWaitMaxUs) txWaitMaxUs = dt;
        return;
    }
#endif
    while ((dt = micros() - t0) < wire - BYTE_US || !uart_ll_is_tx_idle(HW))
    {
        if (dt > limit) { txTimeouts++; break; }
    }
    if (dt > txWaitMaxUs) txWaitMaxUs = dt;
}

static bool begin(uint32_t baud)
{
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
#if JWB_RX_UMBRAL
    uart_ll_set_rxfifo_full_thr(HW, jwbRapido ? JWB_RX_UMBRAL : 1);
    uart_ll_set_rx_tout(HW, JWB_RX_SILENCIO_BITS);
    const uint32_t rxMask = UART_INTR_RXFIFO_FULL | UART_INTR_RXFIFO_TOUT | UART_INTR_RXFIFO_OVF;
#else
    uart_ll_set_rxfifo_full_thr(HW, 1); // una interrupcion por byte
    const uint32_t rxMask = UART_INTR_RXFIFO_FULL | UART_INTR_RXFIFO_OVF;
#endif
    if (esp_intr_alloc(ETS_UART2_INTR_SOURCE, ESP_INTR_FLAG_LEVEL3, isr, nullptr, &intrHandle) != ESP_OK) return false;
    uart_ll_ena_intr_mask(HW, rxMask);
    return true;
}

static void printCounters()
{
    const uint32_t calls = *(volatile uint32_t *)&isrCalls;
    const uint32_t mhz = getCpuFrequencyMhz();
    Serial.printf("MASTER-ISR isr prom=%.1fus max=%luus llamadas=%lu ovf=%lu ringDrops=%lu txEsperaMax=%luus txTimeout=%lu txDormir=%d txDone=%lu rxUmbral=%d crcTabla=%d\n",
                  calls ? (double)isrSumCycles / calls / mhz : 0.0, (unsigned long)(isrMaxCycles / mhz),
                  (unsigned long)calls, (unsigned long)rxOverflows, (unsigned long)ringDrops,
                  (unsigned long)txWaitMaxUs, (unsigned long)txTimeouts, JWB_TX_DORMIR, (unsigned long)txDoneIrqs, JWB_RX_UMBRAL, JWB_CRC_TABLA);
}
} // namespace jwmisr
