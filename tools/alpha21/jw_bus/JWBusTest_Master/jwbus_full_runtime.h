// jwbus_full_runtime.h - JWC12: el maestro del banco con el runtime completo del JWPLC (JW Control, 16/12/2026).
//
// Misma carga que Alpha14 R4 (tools/modbus-tcp-benchmark/firmware/a14_final_full_runtime_expmix_master):
//   - servidor Modbus TCP (puerto 502, unidad 1, 1000 holding registers = 0x1000 + i); la PC lo carga con FC03 de
//     125 registros (pc/jwb_tcp_carga.py). El core lo atiende solo, antes y despues de cada loop();
//   - pantalla de usuario con 6 campos que cambian cada 100 ms (refresco por cambio, como Alpha14);
//   - FRAM: escribir, leer, comparar y restaurar 32 bytes cada 250 ms (no deja rastro);
//   - microSD: un registro de 32 bytes por segundo con JWPLCDataLog y verificacion de su estado cada 5 s;
//   - sonda del mutex SPI cada 100 ms (cuanto espera alguien que quiere el bus SPI);
//   - RTC, E/S (TCA6424) y botonera: los atiende la tarea del sistema, como en un programa normal.
// Como en Alpha14, cada vuelta de loop() hace como mucho un trabajo del runtime, ademas del ciclo del bus.
//
// Se activa con -DJWB_FULL=1 en el maestro. Con -DJWB_FULL_ESPERA_TCP=1 la medicion empieza cuando se conecta el
// cliente Modbus TCP de la PC, para que la ventana del bus y la de la carga TCP coincidan.
//
// JWC16 (-DJWB_FULL_CLIENTE=1): el maestro es CLIENTE Modbus TCP en vez de servidor. Con JWPLC_ModbusTCPClient sondea
// a un servidor en la PC (pc/jwb_tcp_servidor.py, IP JWB_CLI_IP) con FC03 de 125 registros, a ritmo fijo, en escalones
// de JWB_CLI_ESCALON_S segundos con los periodos de JWB_CLI_PERIODOS (ms). Mide el periodo real (arranque a arranque),
// los periodos saltados y la latencia de cada pedido (desde que se pide hasta que loop() ve la respuesta). Con
// JWB_FULL_ESPERA_TCP la medicion empieza con la primera respuesta correcta.
//
// JWC17 (tarea propia de Modbus TCP, feature/modbus-tcp-tarea):
//   -DJWB_TCP_TAREA=1           el servidor corre en su tarea (JWPLC_ModbusTCP.beginTask) y no antes/despues de loop()
//   -DJWB_TCP_TAREA_NUCLEO=0|1  nucleo de esa tarea (0 por defecto, junto al bus JW-Bus de prioridad 3)
//   -DJWB_TCP_TAREA_PRIO=N      prioridad (2 por defecto)
//   -DJWB_COHERENCIA=1|2        prueba de valores a medias: la PC escribe HR1000..1007 todos iguales (FC16) y lee
//                               HR1008..1015, que loop() escribe todos iguales registro por registro; loop() revisa
//                               HR1000..1007. 1 = con lockData(), 2 = sin candado (para ver el riesgo).
//   -DJWB_LOOP_BLOQUEO_MS=N     loop() pesado a proposito: cada JWB_LOOP_BLOQUEO_CADA_MS (200) se queda N ms ocupado.
//   -DJWB_FULL_CLIENTE=2        servidor Y cliente a la vez (uso real: un SCADA lee al JWPLC mientras el JWPLC lee un
//                               variador). El servidor atiende a la PC (con tarea si JWB_TCP_TAREA) y el cliente sondea
//                               pc/jwb_tcp_servidor.py como en JWC16. La medicion empieza cuando la PC se conecta al
//                               servidor y su servidor responde al cliente.
#pragma once

#include <JWPLC_Display.h>
#include <JWPLC_GlobalPeripherals.h>
#include <JWPLC_ModbusTCP.h>
#include <esp_freertos_hooks.h>
#if defined(JWPLC_BASIC_V3)
#include <JWPLC_TFT_Frame.h>
#endif

extern "C"
{
#include "jwplc_peripherals.h"
#include "jwplc_spi_bus.h"
}

#ifndef JWB_FULL_ESPERA_TCP
#define JWB_FULL_ESPERA_TCP 0
#endif
#ifndef JWB_TCP_TAREA
#define JWB_TCP_TAREA 0
#endif
#ifndef JWB_TCP_TAREA_NUCLEO
#define JWB_TCP_TAREA_NUCLEO 0
#endif
#ifndef JWB_TCP_TAREA_PRIO
#define JWB_TCP_TAREA_PRIO 2
#endif
#ifndef JWB_COHERENCIA
#define JWB_COHERENCIA 0
#endif
#ifndef JWB_LOOP_BLOQUEO_MS
#define JWB_LOOP_BLOQUEO_MS 0
#endif
#ifndef JWB_LOOP_BLOQUEO_CADA_MS
#define JWB_LOOP_BLOQUEO_CADA_MS 200
#endif
#ifndef JWB_FULL_CLIENTE
#define JWB_FULL_CLIENTE 0
#endif
#ifndef JWB_CLI_IP
#define JWB_CLI_IP 192, 168, 0, 4
#endif
#ifndef JWB_CLI_PERIODOS
#define JWB_CLI_PERIODOS 100, 20, 10, 5
#endif
#ifndef JWB_CLI_ESCALON_S
#define JWB_CLI_ESCALON_S 55
#endif

namespace jwfull
{
static constexpr uint32_t DISPLAY_PERIOD_MS = 100;
static constexpr uint32_t SPI_PROBE_PERIOD_MS = 100;
static constexpr uint32_t FRAM_PERIOD_MS = 250;
static constexpr uint32_t SD_APPEND_PERIOD_MS = 1000;
static constexpr uint32_t SD_VERIFY_PERIOD_MS = 5000;
static constexpr size_t FRAM_BYTES = 32;
static constexpr size_t SD_RECORD_BYTES = 32;
static const char SD_PATH[] = "/JWB12.LOG";
static constexpr uint16_t HOLDING_COUNT = 1024;
static constexpr uint16_t COH_PC = 1000;   // HR1000..1007: los escribe la PC (FC16), todos iguales
static constexpr uint16_t COH_LOOP = 1008; // HR1008..1015: los escribe loop(), todos iguales
static constexpr uint16_t COH_N = 8;

static uint16_t holding[HOLDING_COUNT];
static bool tcpReady = false, framReady = false, sdReady = false, displayReady = false, announced = false;
static bool measuring = !JWB_FULL_ESPERA_TCP;
static uint32_t framAddr = 0;
static uint8_t framBackup[FRAM_BYTES];
static JWPLCDataLog sdLog;
static uint32_t sdSeq = 0;

static uint32_t lastDisplayMs = 0, lastSpiMs = 0, lastFramMs = 0, lastSdMs = 0, lastSdVerifyMs = 0;
[[maybe_unused]] static uint32_t lastBlockMs = 0;
static bool tcpTask = false;
[[maybe_unused]] static uint16_t cohValue = 0;

struct Stats
{
    uint32_t displayUpdates, spiSamples, spiFails, spiOver1ms, spiMaxWaitUs;
    uint32_t framCycles, framFails, framMaxUs;
    uint32_t sdAppends, sdAppendFails, sdAppendMaxUs, sdVerifies, sdVerifyFails;
    uint32_t loopGapMaxUs, lastLoopUs;
    uint32_t cohChecks, cohTorn, cohWrites, cohLockFails, blocks;
} s = {};

#ifndef JWB_GAP_DIAG
#define JWB_GAP_DIAG 0
#endif
#if JWB_GAP_DIAG
// Diagnostico de huecos de loop(): a que trabajo de la vuelta anterior sigue cada hueco y cuanto no explica ese trabajo
// (lo que no explica = otra tarea se llevo la CPU o algo fuera de service(), p. ej. el PARCIAL por Serial).
// 29/12: ademas dice QUE tarea ocupo el nucleo del loop() en cada hueco: el tick (1 ms) anota la tarea que interrumpe.
namespace gap
{
struct Uso { TaskHandle_t tarea; uint16_t ms; };
static const uint8_t USO_N = 6;
static volatile Uso uso[USO_N] = {};
static volatile uint8_t usoN = 0;

static void IRAM_ATTR alTick()
{
    const TaskHandle_t t = xTaskGetCurrentTaskHandleForCore(ARDUINO_RUNNING_CORE);
    const uint8_t n = usoN;
    for (uint8_t i = 0; i < n; i++) if (uso[i].tarea == t) { uso[i].ms = uso[i].ms + 1; return; }
    if (n < USO_N) { uso[n].tarea = t; uso[n].ms = 1; usoN = n + 1; }
}

enum Job : uint8_t { J_NADA, J_PANTALLA, J_SPI, J_FRAM, J_SD, J_VERIF, J_BLOQUEO, J_N };
static const char *const NOMBRE[J_N] = {"nada", "pantalla", "spi", "fram", "sd", "verif", "bloqueo"};
static const uint32_t UMBRAL_US = 5000;
struct PorJob { uint32_t vueltas, durMax, huecos, huecoMax, sinExplicarMax; } pj[J_N] = {};
struct Top { uint32_t huecoUs, tMs, job, durUs, tickUs, printUs, sinExplicarUs; Uso uso[USO_N]; uint8_t usoN; } top[8] = {};
static uint32_t tickMax = 0, prevDur = 0, prevTick = 0, sinExplicarMax = 0;
static uint8_t prevJob = J_NADA;
static volatile uint32_t printUs = 0; // lo pone el .ino al imprimir PARCIAL
static uint32_t t0Ms = 0;
// Cuantas veces pasa cada tamano de hueco (24/12): el maximo solo no dice si es una vez o cada segundo.
static const uint32_t HIST_MS[] = {5, 10, 20, 50};
static uint32_t hist[4] = {}, vueltasTot = 0;

static void registrar(uint32_t huecoUs)
{
    vueltasTot++;
    for (uint8_t i = 0; i < 4; i++) if (huecoUs > HIST_MS[i] * 1000UL) hist[i]++;
    const uint32_t pr = printUs; printUs = 0;
    const uint32_t expl = prevDur + prevTick + pr;
    const uint32_t sinExpl = huecoUs > expl ? huecoUs - expl : 0;
    PorJob &j = pj[prevJob];
    if (huecoUs > j.huecoMax) j.huecoMax = huecoUs;
    if (sinExpl > j.sinExplicarMax) j.sinExplicarMax = sinExpl;
    if (sinExpl > sinExplicarMax) sinExplicarMax = sinExpl;
    if (huecoUs < UMBRAL_US) return;
    j.huecos++;
    uint8_t m = 0;
    for (uint8_t i = 1; i < 8; i++) if (top[i].huecoUs < top[m].huecoUs) m = i;
    if (huecoUs > top[m].huecoUs)
    {
        Top &t = top[m];
        t.huecoUs = huecoUs; t.tMs = millis() - t0Ms; t.job = prevJob; t.durUs = prevDur; t.tickUs = prevTick;
        t.printUs = pr; t.sinExplicarUs = sinExpl; t.usoN = usoN;
        for (uint8_t i = 0; i < t.usoN; i++) { t.uso[i].tarea = uso[i].tarea; t.uso[i].ms = uso[i].ms; }
    }
}

static void imprimir()
{
    Serial.printf("GAP | umbral=%luus | tick_cliente_max=%luus | sin_explicar_max=%luus\n", (unsigned long)UMBRAL_US,
                  (unsigned long)tickMax, (unsigned long)sinExplicarMax);
    Serial.printf("GAP | vueltas=%lu | huecos >5ms=%lu >10ms=%lu >20ms=%lu >50ms=%lu\n", (unsigned long)vueltasTot,
                  (unsigned long)hist[0], (unsigned long)hist[1], (unsigned long)hist[2], (unsigned long)hist[3]);
    for (uint8_t i = 0; i < J_N; i++)
        if (pj[i].vueltas || pj[i].huecos)
            Serial.printf("GAP | tras=%s vueltas=%lu dur_max=%luus huecos>umbral=%lu hueco_max=%luus sin_explicar_max=%luus\n",
                          NOMBRE[i], (unsigned long)pj[i].vueltas, (unsigned long)pj[i].durMax,
                          (unsigned long)pj[i].huecos, (unsigned long)pj[i].huecoMax, (unsigned long)pj[i].sinExplicarMax);
    for (uint8_t a = 0; a < 8; a++) // de mayor a menor
        for (uint8_t b = a + 1; b < 8; b++)
            if (top[b].huecoUs > top[a].huecoUs) { const Top x = top[a]; top[a] = top[b]; top[b] = x; }
    for (uint8_t i = 0; i < 8 && top[i].huecoUs; i++)
        Serial.printf("GAP | top%u hueco=%luus t=%lums tras=%s dur=%luus tick=%luus print=%luus sin_explicar=%luus\n", i + 1,
                      (unsigned long)top[i].huecoUs, (unsigned long)top[i].tMs, NOMBRE[top[i].job],
                      (unsigned long)top[i].durUs, (unsigned long)top[i].tickUs, (unsigned long)top[i].printUs,
                      (unsigned long)top[i].sinExplicarUs);
    for (uint8_t i = 0; i < 8 && top[i].huecoUs; i++)
    {
        Serial.printf("GAP | tareas%u hueco=%luus t=%lums |", i + 1, (unsigned long)top[i].huecoUs, (unsigned long)top[i].tMs);
        for (uint8_t k = 0; k < top[i].usoN; k++)
            Serial.printf(" %s=%ums", pcTaskGetName(top[i].uso[k].tarea), (unsigned)top[i].uso[k].ms);
        Serial.println();
    }
#if defined(JWPLC_BASIC_V3)
    JWPLC_FrameStats f = {};
    jwplcFrameStats(&f, false);
    Serial.printf("GAP | pantalla dma=%d rects=%lu enviados=%lu dibujados=%lu dmaErrors=%lu underflows=%lu maxBusUs=%lu maxCopyUs=%lu\n",
                  f.dma ? 1 : 0, (unsigned long)f.rects, (unsigned long)f.pixels, (unsigned long)f.drawn,
                  (unsigned long)f.dmaErrors, (unsigned long)f.underflows, (unsigned long)f.maxBusUs, (unsigned long)f.maxCopyUs);
#endif
}
} // namespace gap
#define GAP_JOB(J, CALL) do { const uint32_t g0 = micros(); CALL; gap::prevDur = micros() - g0; gap::prevJob = gap::J; \
    gap::pj[gap::J].vueltas++; if (gap::prevDur > gap::pj[gap::J].durMax) gap::pj[gap::J].durMax = gap::prevDur; } while (0)
#else
#define GAP_JOB(J, CALL) CALL
#endif

enum FieldId : uint8_t
{
    F_ROLE = 1,
    F_TCP_OK,
    F_BUS_OK,
    F_BUS_FAIL,
    F_SD,
    F_ETH
};
static const JWPLC_UIField FIELDS[] = {
    JWPLC_UITextField(F_ROLE, 8, 8, "Rol", 10),
    JWPLC_UIValueField(F_TCP_OK, 8, 42, "TCP OK", "", JWPLC_UIValueFormat(7, 0, false, false)),
    JWPLC_UIValueField(F_BUS_OK, 8, 76, "BUS OK", "", JWPLC_UIValueFormat(7, 0, false, false)),
    JWPLC_UIValueField(F_BUS_FAIL, 8, 110, "BUS FAIL", "", JWPLC_UIValueFormat(5, 0, false, false)),
    JWPLC_UIBoolField(F_SD, 165, 42, "SD", JWPLC_UIBoolText("FAIL", "OK")),
    JWPLC_UIBoolField(F_ETH, 165, 76, "ETH", JWPLC_UIBoolText("DOWN", "UP"))};

#if JWB_FULL_CLIENTE
// Cliente Modbus TCP a ritmo fijo (JWC16).
namespace cli
{
static constexpr uint16_t QTY = 125;
static constexpr uint32_t TIMEOUT_MS = 1000;
static constexpr uint16_t PERIODS_MS[] = {JWB_CLI_PERIODOS};
static constexpr uint8_t N_PERIODS = sizeof(PERIODS_MS) / sizeof(PERIODS_MS[0]);
static constexpr uint16_t BINS = 600; // 100 us por casilla, hasta 60 ms; la ultima acumula el resto
static uint16_t regs[QTY];
static uint8_t step = 0;
static bool active = false, stepsDone = false, inFlight = false;
static uint32_t stepStartMs = 0, nextUs = 0, issueUs = 0, lastIssueUs = 0, probeMs = 0;
struct StepStats
{
    uint32_t sent, ok, errors, timeouts, badData, skipped, late;
    uint32_t perN, perMinUs, perMaxUs;
    uint64_t perSumUs, latSumUs;
    uint32_t latMaxUs;
    uint32_t latHist[BINS + 1], perHist[BINS + 1];
} st = {};
static uint32_t totalOk = 0, totalErr = 0;

static void resetStep()
{
    memset(&st, 0, sizeof(st));
    st.perMinUs = UINT32_MAX;
    lastIssueUs = 0;
    nextUs = micros();
}
static void hist(uint32_t *h, uint32_t us) { const uint32_t b = us / 100U; h[b < BINS ? b : BINS]++; }
static uint32_t pct(const uint32_t *h, uint32_t n, double q)
{
    if (!n) return 0;
    const uint32_t target = (uint32_t)(q * n);
    uint32_t acc = 0;
    for (uint16_t i = 0; i <= BINS; i++)
    {
        acc += h[i];
        if (acc > target) return (uint32_t)(i + 1) * 100U;
    }
    return (uint32_t)(BINS + 1) * 100U;
}
static bool dataOk() { return regs[0] == 0x1000U && regs[QTY - 1] == (uint16_t)(0x1000U + QTY - 1U); }

static void printStep(uint32_t ms)
{
    const uint32_t p = PERIODS_MS[step];
    Serial.printf("CLIENTE | periodo=%ums | %lus | pedidos=%lu ok=%lu errores=%lu timeouts=%lu datos_mal=%lu | saltados=%lu tarde(>periodo/2)=%lu"
                  " | periodo_real prom=%.0fus min=%luus max=%luus desvio_p99=%luus | lat prom=%.0fus p95=%luus p99=%luus max=%luus\n",
                  (unsigned)p, (unsigned long)(ms / 1000U), (unsigned long)st.sent, (unsigned long)st.ok,
                  (unsigned long)st.errors, (unsigned long)st.timeouts, (unsigned long)st.badData, (unsigned long)st.skipped,
                  (unsigned long)st.late, st.perN ? (double)st.perSumUs / st.perN : 0.0,
                  (unsigned long)(st.perN ? st.perMinUs : 0), (unsigned long)st.perMaxUs, (unsigned long)pct(st.perHist, st.perN, 0.99),
                  st.ok ? (double)st.latSumUs / st.ok : 0.0, (unsigned long)pct(st.latHist, st.ok, 0.95),
                  (unsigned long)pct(st.latHist, st.ok, 0.99), (unsigned long)st.latMaxUs);
}

static void begin()
{
    IPAddress ip(JWB_CLI_IP);
    const bool ok = JWPLC_ModbusTCPClient.begin(ip, 1, 502);
    Serial.printf("CLIENTE | begin=%s servidor=%s:502 | periodos=", ok ? "SI" : "NO", ip.toString().c_str());
    for (uint8_t i = 0; i < N_PERIODS; i++) Serial.printf("%u%s", (unsigned)PERIODS_MS[i], i + 1 < N_PERIODS ? "," : "");
    Serial.printf("ms x %us\n", (unsigned)JWB_CLI_ESCALON_S);
}

// Antes de medir: un pedido de prueba cada 500 ms hasta la primera respuesta correcta.
static bool probe()
{
    JWPLC_ModbusTCPClient.task();
    if (JWPLC_ModbusTCPClient.done())
    {
        const bool good = JWPLC_ModbusTCPClient.succeeded() && dataOk();
        JWPLC_ModbusTCPClient.clearResult();
        if (good) return true;
    }
    const uint32_t now = millis();
    if (!JWPLC_ModbusTCPClient.busy() && now - probeMs >= 500)
    {
        probeMs = now;
        JWPLC_ModbusTCPClient.requestReadHoldingRegisters(0, QTY, regs, TIMEOUT_MS);
    }
    return false;
}

static void start()
{
    active = true;
    step = 0;
    stepStartMs = millis();
    JWPLC_ModbusTCPClient.resetStats();
    resetStep();
}

// En cada vuelta de loop(): atender el cliente, cerrar el pedido en vuelo y lanzar el siguiente a su hora.
static void tick()
{
    if (!active || stepsDone) return;
    JWPLC_ModbusTCPClient.task();
    if (inFlight && JWPLC_ModbusTCPClient.done())
    {
        const uint32_t lat = micros() - issueUs;
        inFlight = false;
        if (JWPLC_ModbusTCPClient.succeeded())
        {
            if (dataOk()) { st.ok++; totalOk++; st.latSumUs += lat; if (lat > st.latMaxUs) st.latMaxUs = lat; hist(st.latHist, lat); }
            else { st.badData++; totalErr++; }
        }
        else
        {
            st.errors++; totalErr++;
            if (JWPLC_ModbusTCPClient.result() == JWPLC_MODBUS_TCP_CLIENT_TIMEOUT) st.timeouts++;
        }
        JWPLC_ModbusTCPClient.clearResult();
    }
    const uint32_t nowMs = millis();
    if (nowMs - stepStartMs >= (uint32_t)JWB_CLI_ESCALON_S * 1000UL && !inFlight)
    {
        printStep(nowMs - stepStartMs);
        if (++step >= N_PERIODS) { stepsDone = true; return; }
        stepStartMs = nowMs;
        resetStep();
    }
    if (inFlight || JWPLC_ModbusTCPClient.busy()) return;
    const uint32_t now = micros();
    if ((int32_t)(now - nextUs) < 0) return;
    const uint32_t perUs = (uint32_t)PERIODS_MS[step] * 1000UL;
    const uint32_t lateUs = now - nextUs;
    const uint32_t missed = lateUs / perUs; // periodos enteros que no se pudieron lanzar
    st.skipped += missed;
    if (lateUs > perUs / 2) st.late++;
    nextUs += (missed + 1U) * perUs;
    if (lastIssueUs)
    {
        const uint32_t per = now - lastIssueUs;
        st.perN++; st.perSumUs += per; hist(st.perHist, per > perUs ? per - perUs : perUs - per);
        if (per < st.perMinUs) st.perMinUs = per;
        if (per > st.perMaxUs) st.perMaxUs = per;
    }
    lastIssueUs = now;
    issueUs = now;
    st.sent++;
    if (JWPLC_ModbusTCPClient.requestReadHoldingRegisters(0, QTY, regs, TIMEOUT_MS)) inFlight = true;
    else { st.errors++; totalErr++; }
}
} // namespace cli
#endif

static inline void maxU32(uint32_t v, uint32_t &m)
{
    if (v > m) m = v;
}

static bool sdOk() { return JWPLCSD::isEnabled() && JWPLCSD::isCardPresent() && JWPLCSD::isReady(); }

static bool framWrite(const uint8_t *data, size_t len)
{
    if (!JWPLC_FRAM.writeEnable(true)) return false;
    const bool ok = JWPLC_FRAM.write(framAddr, data, len);
    return JWPLC_FRAM.writeEnable(false) && ok;
}

static void begin()
{
#if JWB_FULL_CLIENTE == 1
    cli::begin();
    tcpReady = JWPLC_ModbusTCPClient.configured();
#else
    for (uint16_t i = 0; i < HOLDING_COUNT; i++) holding[i] = (uint16_t)(0x1000U + i);
    for (uint16_t i = 0; i < 2 * COH_N; i++) holding[COH_PC + i] = 0;
    JWPLC_ModbusTCP.setHoldingRegisters(holding, HOLDING_COUNT);
    JWPLC_ModbusTCP.motor(SYNC);   // el banco elige nucleo/prioridad (o sin tarea) a mano
    tcpReady = JWPLC_ModbusTCP.beginServer(1, 502);
#if JWB_TCP_TAREA
    tcpTask = tcpReady && JWPLC_ModbusTCP.beginTask(JWB_TCP_TAREA_NUCLEO, JWB_TCP_TAREA_PRIO);
#endif
#if JWB_FULL_CLIENTE == 2
    cli::begin();
    tcpReady = tcpReady && JWPLC_ModbusTCPClient.configured();
#endif
#endif

    const uint32_t framSize = JWPLC_FRAM.size();
    framReady = framSize >= FRAM_BYTES + 32U;
    if (framReady)
    {
        framAddr = framSize - 64U;
        framReady = JWPLC_FRAM.read(framAddr, framBackup, sizeof(framBackup));
    }

    sdReady = sdOk();
    if (sdReady && JWPLC_SD.exists(SD_PATH)) sdReady = JWPLC_SD.remove(SD_PATH);
    if (sdReady)
    {
        const JW_SDDataLogConfig cfg(4096U, 512U, 5000UL); // como Alpha14
        sdReady = sdLog.begin(JWPLC_SD, SD_PATH, cfg);
    }

    JWPLC_Display.setIdleWakeMode(IDLE_WAKE_DISABLED);
    JWPLC_Display.setIdleReturnMode(IDLE_RETURN_DISABLED);
    JWPLC_Display.setUserRefreshMode(USER_REFRESH_ON_DEMAND);
    JWPLC_Display.setUserRefreshPeriodMs(DISPLAY_PERIOD_MS);
    displayReady = JWPLC_Display.setFields(FIELDS, sizeof(FIELDS) / sizeof(FIELDS[0]));
    if (displayReady)
    {
        JWPLC_Display.setText(F_ROLE, "MAESTRO");
        JWPLC_Display.enterUserUI();
    }

    Serial.printf("JWB_FULL | tcp=%s fram=%s sd=%s pantalla=%s | espera_tcp=%d\n", tcpReady ? "SI" : "NO",
                  framReady ? "SI" : "NO", sdReady ? "SI" : "NO", displayReady ? "SI" : "NO", JWB_FULL_ESPERA_TCP);
    Serial.printf("JWC17 | tcp_tarea=%s nucleo=%d prio=%d | coherencia=%d | loop_bloqueo=%d ms cada %d ms\n",
                  tcpTask ? "SI" : "NO", JWB_TCP_TAREA_NUCLEO, JWB_TCP_TAREA_PRIO, JWB_COHERENCIA, JWB_LOOP_BLOQUEO_MS,
                  JWB_LOOP_BLOQUEO_CADA_MS);
}

// true cuando la medicion corre. Con JWB_FULL_ESPERA_TCP, espera al cliente TCP de la PC.
static bool gate()
{
#if JWB_FULL_CLIENTE == 1
    if (!announced && JWPLC_Ethernet.isReady() && JWPLC_Ethernet.linkUp() && (uint32_t)JWPLC_Ethernet.localIP() != 0)
    {
        announced = true;
        Serial.print("JWB_FULL listo IP=");
        Serial.println(JWPLC_Ethernet.localIP());
    }
    if (!measuring)
    {
        if (!announced || !cli::probe()) return false;
        measuring = true;
        cli::start();
        Serial.println("JWB_FULL servidor TCP de la PC responde: empieza la medicion");
    }
    return measuring;
#endif
    if (!announced && JWPLC_ModbusTCP.serverReady())
    {
        announced = true;
        Serial.print("JWB_FULL listo IP=");
        Serial.println(JWPLC_Ethernet.localIP());
    }
#if JWB_FULL_CLIENTE == 2
    // Los dos lados listos: la PC conectada al servidor y el servidor de la PC respondiendo al cliente.
    if (!measuring && announced && JWPLC_ModbusTCP.clientConnected() && cli::probe())
    {
        measuring = true;
        JWPLC_ModbusTCP.resetStats();
        cli::start();
        Serial.println("JWB_FULL cliente de la PC conectado y servidor de la PC responde: empieza la medicion");
    }
#else
    if (!measuring && JWPLC_ModbusTCP.clientConnected())
    {
        measuring = true;
        JWPLC_ModbusTCP.resetStats();
        Serial.println("JWB_FULL cliente TCP conectado: empieza la medicion");
    }
#endif
    return measuring;
}

static void probeSpi()
{
    s.spiSamples++;
    const uint32_t t0 = micros();
    const bool got = jwplcSPI_acquire(50);
    const uint32_t w = micros() - t0;
    maxU32(w, s.spiMaxWaitUs);
    if (!got) { s.spiFails++; return; }
    if (w > 1000UL) s.spiOver1ms++;
    jwplcSPI_release();
}

static void framCycle()
{
    s.framCycles++;
    const uint32_t t0 = micros();
    uint8_t pat[FRAM_BYTES], back[FRAM_BYTES];
    for (size_t i = 0; i < FRAM_BYTES; i++) pat[i] = (uint8_t)(0x5AU ^ (uint8_t)i ^ (uint8_t)s.framCycles);
    bool ok = framReady && framWrite(pat, sizeof(pat));
    if (ok) ok = JWPLC_FRAM.read(framAddr, back, sizeof(back)) && memcmp(pat, back, sizeof(pat)) == 0;
    const bool restored = framReady && framWrite(framBackup, sizeof(framBackup)); // no deja el patron
    if (!(ok && restored)) s.framFails++;
    maxU32(micros() - t0, s.framMaxUs);
}

static void sdAppend()
{
    s.sdAppends++;
    const uint32_t t0 = micros();
    uint8_t rec[SD_RECORD_BYTES];
    sdSeq++;
    const uint32_t now = millis();
    rec[0] = 'J'; rec[1] = 'W'; rec[2] = 'B'; rec[3] = '1';
    for (uint8_t i = 0; i < 4; i++) { rec[4 + i] = (uint8_t)(sdSeq >> (24 - 8 * i)); rec[8 + i] = (uint8_t)(now >> (24 - 8 * i)); }
    for (size_t i = 12; i < SD_RECORD_BYTES; i++) rec[i] = (uint8_t)(0xC3U ^ (uint8_t)i ^ (uint8_t)sdSeq);
    const bool ok = sdReady && sdLog.isActive() && sdOk() && sdLog.write(rec, sizeof(rec)) == sizeof(rec);
    if (!ok) s.sdAppendFails++;
    maxU32(micros() - t0, s.sdAppendMaxUs);
}

static void sdVerify()
{
    s.sdVerifies++;
    const JW_SDDataLogStatus st = sdLog.status();
    if (!(sdReady && st.active && sdOk() && st.failedCommits == 0 && st.lastError == JW_SD_OK)) s.sdVerifyFails++;
}

#if JWB_COHERENCIA
// Pausa corta entre registros: agranda la ventana en la que una peticion TCP podria entrar a medias.
static inline void cohPause() { delayMicroseconds(5); }

static bool cohLock()
{
#if JWB_COHERENCIA == 1
    if (!JWPLC_ModbusTCP.lockData(50)) { s.cohLockFails++; return false; }
#endif
    return true;
}

static void cohUnlock()
{
#if JWB_COHERENCIA == 1
    JWPLC_ModbusTCP.unlockData();
#endif
}

// En cada vuelta: revisa el bloque que escribe la PC y reescribe el propio con un valor nuevo.
static void coherence()
{
    if (!cohLock()) return;
    const uint16_t first = holding[COH_PC];
    bool torn = false;
    for (uint16_t i = 1; i < COH_N; i++)
    {
        cohPause();
        if (holding[COH_PC + i] != first) torn = true;
    }
    cohUnlock();
    s.cohChecks++;
    if (torn) s.cohTorn++;

    if (!cohLock()) return;
    cohValue++;
    for (uint16_t i = 0; i < COH_N; i++)
    {
        holding[COH_LOOP + i] = cohValue;
        cohPause();
    }
    cohUnlock();
    s.cohWrites++;
}
#endif

// Despues de cada ciclo del bus: como en Alpha14, como mucho un trabajo del runtime por vuelta.
static void service(uint32_t busOk, uint32_t busFail)
{
#if JWB_GAP_DIAG
    // Con el diagnostico, el hueco se mide de entrada a entrada (incluye el tick del cliente de la vuelta anterior).
    const uint32_t nowUs = micros();
    if (!gap::t0Ms) { gap::t0Ms = millis(); esp_register_freertos_tick_hook_for_cpu(gap::alTick, ARDUINO_RUNNING_CORE); }
    if (s.lastLoopUs) { const uint32_t h = nowUs - s.lastLoopUs; maxU32(h, s.loopGapMaxUs); gap::registrar(h); }
    gap::usoN = 0;
    s.lastLoopUs = nowUs;
    gap::prevJob = gap::J_NADA; gap::prevDur = 0;
#if JWB_FULL_CLIENTE
    { const uint32_t g0 = micros(); cli::tick(); gap::prevTick = micros() - g0; if (gap::prevTick > gap::tickMax) gap::tickMax = gap::prevTick; }
#endif
#else
#if JWB_FULL_CLIENTE
    cli::tick(); // en cada vuelta, antes del trabajo del runtime
#endif
    const uint32_t nowUs = micros();
    if (s.lastLoopUs) maxU32(nowUs - s.lastLoopUs, s.loopGapMaxUs);
    s.lastLoopUs = nowUs;
#endif

    const uint32_t now = millis();
#if JWB_COHERENCIA
    coherence();
#endif
#if JWB_LOOP_BLOQUEO_MS
    // Programa pesado a proposito: ocupa la CPU sin ceder (como un calculo largo o una libreria bloqueante).
    if (now - lastBlockMs >= JWB_LOOP_BLOQUEO_CADA_MS)
    {
        lastBlockMs = now;
        s.blocks++;
        const uint32_t t0 = micros();
        while (micros() - t0 < (uint32_t)JWB_LOOP_BLOQUEO_MS * 1000UL) { }
        s.lastLoopUs = micros(); // el hueco medido es el del resto del runtime, no el bloqueo pedido
        return;
    }
#endif
    if (displayReady && now - lastDisplayMs >= DISPLAY_PERIOD_MS)
    {
#if JWB_GAP_DIAG
        const uint32_t g0 = micros();
#endif
        lastDisplayMs = now;
        s.displayUpdates++;
#if JWB_FULL_CLIENTE == 1
        JWPLC_Display.setValue(F_TCP_OK, cli::totalOk);
#else
        JWPLC_Display.setValue(F_TCP_OK, JWPLC_ModbusTCP.stats().requestsOk);
#endif
        JWPLC_Display.setValue(F_BUS_OK, busOk);
        JWPLC_Display.setValue(F_BUS_FAIL, busFail);
        JWPLC_Display.setBool(F_SD, sdOk());
        JWPLC_Display.setBool(F_ETH, JWPLC_Ethernet.isReady() && JWPLC_Ethernet.linkUp());
#if JWB_GAP_DIAG
        gap::prevDur = micros() - g0; gap::prevJob = gap::J_PANTALLA; gap::pj[gap::J_PANTALLA].vueltas++;
        if (gap::prevDur > gap::pj[gap::J_PANTALLA].durMax) gap::pj[gap::J_PANTALLA].durMax = gap::prevDur;
#endif
        return;
    }
    if (now - lastSpiMs >= SPI_PROBE_PERIOD_MS) { lastSpiMs = now; GAP_JOB(J_SPI, probeSpi()); return; }
    if (now - lastFramMs >= FRAM_PERIOD_MS) { lastFramMs = now; GAP_JOB(J_FRAM, framCycle()); return; }
    if (now - lastSdMs >= SD_APPEND_PERIOD_MS) { lastSdMs = now; GAP_JOB(J_SD, sdAppend()); return; }
    if (now - lastSdVerifyMs >= SD_VERIFY_PERIOD_MS) { lastSdVerifyMs = now; GAP_JOB(J_VERIF, sdVerify()); return; }
}

// Antes de FINAL (la captura de la PC corta en FINAL).
static void print(uint32_t elapsedMs, uint32_t cycles)
{
    if (sdReady) (void)sdLog.commit();
#if JWB_FULL_CLIENTE
    if (!cli::stepsDone) cli::printStep(millis() - cli::stepStartMs); // escalon cortado por TEST_DURATION_S
    const JWPLCModbusTCPClientStats &c = JWPLC_ModbusTCPClient.stats();
    Serial.printf("RUNTIME | cliente ok=%lu errores=%lu | lib: conexiones=%lu tx=%lu rx=%lu ok=%lu excepciones=%lu timeouts=%lu transporte=%lu protocolo=%lu bus_lock=%lu\n",
                  (unsigned long)cli::totalOk, (unsigned long)cli::totalErr, (unsigned long)c.connections,
                  (unsigned long)c.txFrames, (unsigned long)c.rxFrames, (unsigned long)c.requestsOk, (unsigned long)c.exceptions,
                  (unsigned long)c.timeouts, (unsigned long)c.transportErrors, (unsigned long)c.protocolErrors,
                  (unsigned long)c.busLockTimeouts);
#endif
    const JWPLCModbusTCPStats &t = JWPLC_ModbusTCP.stats();
    const JW_SDDataLogStatus st = sdLog.status();
    const double periodUs = cycles ? (double)elapsedMs * 1000.0 / cycles : 0.0;
    Serial.printf("RUNTIME | periodo_real=%.0fus ciclos/s(real)=%.1f | loop_gap_max=%luus\n", periodUs,
                  elapsedMs ? cycles * 1000.0 / elapsedMs : 0.0, (unsigned long)s.loopGapMaxUs);
    Serial.printf("RUNTIME | tcp ok=%lu rx=%lu excepciones=%lu protocolo=%lu timeouts=%lu bus_lock=%lu conexiones=%lu\n",
                  (unsigned long)t.requestsOk, (unsigned long)t.rxFrames, (unsigned long)t.exceptionsSent,
                  (unsigned long)t.protocolErrors, (unsigned long)t.frameTimeouts, (unsigned long)t.busLockTimeouts,
                  (unsigned long)t.clientConnections);
    Serial.printf("RUNTIME | fram ciclos=%lu fallas=%lu max=%luus | sd registros=%lu fallas=%lu max=%luus verif=%lu/%lu commits=%lu fallidos=%lu\n",
                  (unsigned long)s.framCycles, (unsigned long)s.framFails, (unsigned long)s.framMaxUs,
                  (unsigned long)s.sdAppends, (unsigned long)s.sdAppendFails, (unsigned long)s.sdAppendMaxUs,
                  (unsigned long)(s.sdVerifies - s.sdVerifyFails), (unsigned long)s.sdVerifies,
                  (unsigned long)st.commitCount, (unsigned long)st.failedCommits);
    Serial.printf("JWC17 | tcp_tarea=%s data_lock_timeouts=%lu | coherencia revisiones=%lu desgarros=%lu escrituras=%lu candado_fallas=%lu | bloqueos=%lu\n",
                  tcpTask ? "SI" : "NO", (unsigned long)t.dataLockTimeouts, (unsigned long)s.cohChecks,
                  (unsigned long)s.cohTorn, (unsigned long)s.cohWrites, (unsigned long)s.cohLockFails,
                  (unsigned long)s.blocks);
    Serial.printf("RUNTIME | spi muestras=%lu fallas=%lu >1ms=%lu espera_max=%luus | pantalla actualizaciones=%lu | eth=%s sd=%s\n",
                  (unsigned long)s.spiSamples, (unsigned long)s.spiFails, (unsigned long)s.spiOver1ms,
                  (unsigned long)s.spiMaxWaitUs, (unsigned long)s.displayUpdates,
                  JWPLC_Ethernet.isReady() && JWPLC_Ethernet.linkUp() ? "UP" : "DOWN", sdOk() ? "OK" : "FAIL");
#if JWB_GAP_DIAG
    gap::imprimir();
#endif
}
} // namespace jwfull
