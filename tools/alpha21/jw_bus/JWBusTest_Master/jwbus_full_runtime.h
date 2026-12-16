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
// JWC17 (tarea propia de Modbus TCP, feature/modbus-tcp-tarea):
//   -DJWB_TCP_TAREA=1           el servidor corre en su tarea (JWPLC_ModbusTCP.beginTask) y no antes/despues de loop()
//   -DJWB_TCP_TAREA_NUCLEO=0|1  nucleo de esa tarea (0 por defecto, junto al bus JW-Bus de prioridad 3)
//   -DJWB_TCP_TAREA_PRIO=N      prioridad (2 por defecto)
//   -DJWB_COHERENCIA=1|2        prueba de valores a medias: la PC escribe HR1000..1007 todos iguales (FC16) y lee
//                               HR1008..1015, que loop() escribe todos iguales registro por registro; loop() revisa
//                               HR1000..1007. 1 = con lockData(), 2 = sin candado (para ver el riesgo).
//   -DJWB_LOOP_BLOQUEO_MS=N     loop() pesado a proposito: cada JWB_LOOP_BLOQUEO_CADA_MS (200) se queda N ms ocupado.
#pragma once

#include <JWPLC_Display.h>
#include <JWPLC_GlobalPeripherals.h>
#include <JWPLC_ModbusTCP.h>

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
    for (uint16_t i = 0; i < HOLDING_COUNT; i++) holding[i] = (uint16_t)(0x1000U + i);
    for (uint16_t i = 0; i < 2 * COH_N; i++) holding[COH_PC + i] = 0;
    JWPLC_ModbusTCP.setHoldingRegisters(holding, HOLDING_COUNT);
    tcpReady = JWPLC_ModbusTCP.beginServer(1, 502);
#if JWB_TCP_TAREA
    tcpTask = tcpReady && JWPLC_ModbusTCP.beginTask(JWB_TCP_TAREA_NUCLEO, JWB_TCP_TAREA_PRIO);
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
    if (!announced && JWPLC_ModbusTCP.serverReady())
    {
        announced = true;
        Serial.print("JWB_FULL listo IP=");
        Serial.println(JWPLC_Ethernet.localIP());
    }
    if (!measuring && JWPLC_ModbusTCP.clientConnected())
    {
        measuring = true;
        JWPLC_ModbusTCP.resetStats();
        Serial.println("JWB_FULL cliente TCP conectado: empieza la medicion");
    }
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
    const uint32_t nowUs = micros();
    if (s.lastLoopUs) maxU32(nowUs - s.lastLoopUs, s.loopGapMaxUs);
    s.lastLoopUs = nowUs;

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
        lastDisplayMs = now;
        s.displayUpdates++;
        JWPLC_Display.setValue(F_TCP_OK, JWPLC_ModbusTCP.stats().requestsOk);
        JWPLC_Display.setValue(F_BUS_OK, busOk);
        JWPLC_Display.setValue(F_BUS_FAIL, busFail);
        JWPLC_Display.setBool(F_SD, sdOk());
        JWPLC_Display.setBool(F_ETH, JWPLC_Ethernet.isReady() && JWPLC_Ethernet.linkUp());
        return;
    }
    if (now - lastSpiMs >= SPI_PROBE_PERIOD_MS) { lastSpiMs = now; probeSpi(); return; }
    if (now - lastFramMs >= FRAM_PERIOD_MS) { lastFramMs = now; framCycle(); return; }
    if (now - lastSdMs >= SD_APPEND_PERIOD_MS) { lastSdMs = now; sdAppend(); return; }
    if (now - lastSdVerifyMs >= SD_VERIFY_PERIOD_MS) { lastSdVerifyMs = now; sdVerify(); return; }
}

// Antes de FINAL (la captura de la PC corta en FINAL).
static void print(uint32_t elapsedMs, uint32_t cycles)
{
    if (sdReady) (void)sdLog.commit();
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
}
} // namespace jwfull
