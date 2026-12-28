// arduino_sketch.h - JWC7: maestro JW-Bus dentro del runtime de OpenPLC (solo banco)
//
// El Baremetal.ino del OpenPLC Editor incluye "ext/arduino_sketch.h" si defines.h trae USE_ARDUINO_SKETCH, y llama
// sketch_setup() al final de setup() y sketch_loop() en cada scan. pc/jwb_openplc.sh copia este archivo y el maestro
// del banco (JWBusTest_Master) a src/ext/ de un proyecto ya compilado por el editor y lo vuelve a compilar.
//
// El bus corre como en el cierre (CHAIN, trama v1, maestro y esclavos por interrupcion, tarea propia en el nucleo 0,
// prioridad 3); el scan de OpenPLC sigue en loop() (nucleo 1). sketch_loop() imprime las lineas PARCIAL/FINAL del
// banco y, ademas, una linea OPENPLC con el periodo real del scan (cada cuanto se llama sketch_loop), para ver si el
// bus le quita tiempo al programa.
//
// Requisitos del proyecto: sin modulos en el Backplane y sin Modbus por Serial2 (RS-485): la UART2 es del bus.
// No es codigo de producto: la integracion real del JW-Bus va por el Backplane (JWB6).

#pragma once

#ifndef TEST_PROTOCOL
#define TEST_PROTOCOL 1
#endif
#ifndef JWBUS_MODE
#define JWBUS_MODE 1
#endif
#ifndef TEST_PROFILE
#define TEST_PROFILE 1
#endif
#ifndef NUM_DEVICES
#define NUM_DEVICES 2
#endif
#ifndef JWB_MASTER_ISR
#define JWB_MASTER_ISR 1
#endif
#ifndef JWB_TRAMA
#define JWB_TRAMA 1
#endif
#ifndef JWB_TAREA
#define JWB_TAREA 2
#endif
#ifndef TEST_DURATION_S
#define TEST_DURATION_S 300
#endif
#define JWB_OPENPLC 1

// El maestro del banco tal cual, con setup()/loop() renombrados.
#define setup jwb_master_setup
#define loop jwb_master_loop
#include "jwbus_master_main.h"
#undef setup
#undef loop


// JWB_WIFI=1: carga WiFi en paralelo (matriz nucleo 0/1 x WiFi, 24/12), en jwbus_wifi_carga.h.
#include "jwbus_wifi_carga.h"

// JWB_OP_TCP=1 (24/12): servidor Modbus TCP como lo usa un programa real, con el motor por defecto (ASYNC = tarea
// propia en el nucleo 1, prioridad 3, sondeo de la libreria). 125 holding registers = 0x1000 + i, los que espera
// pc/jwb_tcp_robustez.py. Los contadores del scan vuelven a cero cuando se conecta el cliente de la PC, para que la
// ventana del scan sea la de la carga TCP. El proyecto de OpenPLC no debe tener su propio servidor Modbus TCP.
#ifndef JWB_OP_TCP
#define JWB_OP_TCP 0
#endif
// Puerto del servidor del banco: el runtime de OpenPLC (JWPLC Edition) ya atiende Modbus TCP en el 502 con la red
// activa (debug/discovery del editor), asi que el banco usa otro.
#ifndef JWB_OP_TCP_PORT
#define JWB_OP_TCP_PORT 1502
#endif
#if JWB_OP_TCP
#include <JWPLC_ModbusTCP.h>
namespace jwoptcp
{
static uint16_t holding[125];
static bool ready = false, announced = false, connected = false;

static void begin()
{
    for (uint16_t i = 0; i < 125; i++) holding[i] = (uint16_t)(0x1000U + i);
    JWPLC_ModbusTCP.holding(0, holding);
    ready = JWPLC_ModbusTCP.beginServer(1, JWB_OP_TCP_PORT);
    Serial.printf("JWB_OP_TCP | servidor=%s puerto=%d motor=%s sondeo=%lu us\n", ready ? "SI" : "NO", JWB_OP_TCP_PORT,
                  JWPLC_ModbusTCP.motor() == ASYNC ? "ASYNC" : "SYNC",
                  (unsigned long)JWPLC_MODBUS_TCP_TASK_HOT_POLL_US);
}

// true la primera vez que hay cliente conectado (para reiniciar la ventana del scan).
static bool service()
{
    if (!announced && JWPLC_ModbusTCP.serverReady())
    {
        announced = true;
        Serial.print("JWB_OP_TCP listo IP=");
        Serial.println(JWPLC_Ethernet.localIP());
    }
    if (!connected && JWPLC_ModbusTCP.clientConnected())
    {
        connected = true;
        JWPLC_ModbusTCP.resetStats();
        Serial.println("JWB_OP_TCP cliente conectado: empieza la ventana del scan");
        return true;
    }
    return false;
}

static void report()
{
    const JWPLCModbusTCPStats st = JWPLC_ModbusTCP.stats();
    Serial.printf("OPENPLC TCP | ok=%lu rx=%lu excepciones=%lu protocolo=%lu timeouts=%lu bus_lock=%lu data_lock=%lu"
                  " conexiones=%lu\n",
                  (unsigned long)st.requestsOk, (unsigned long)st.rxFrames, (unsigned long)st.exceptionsSent,
                  (unsigned long)st.protocolErrors, (unsigned long)st.frameTimeouts, (unsigned long)st.busLockTimeouts,
                  (unsigned long)st.dataLockTimeouts, (unsigned long)st.clientConnections);
}
} // namespace jwoptcp
#endif

namespace jwopenplc
{
static uint32_t opLastUs = 0, opPrintMs = 0;
static uint32_t n = 0, minUs = UINT32_MAX, maxUs = 0, over = 0, totN = 0, totMax = 0, totOver = 0;
static uint64_t sumUs = 0, totSum = 0;
// Scans fuera de +-2 ms y +-5 ms del objetivo (24/12): dice si el jitter es de unos pocos scans o de todos.
static uint32_t f2 = 0, f5 = 0, totF2 = 0, totF5 = 0;

static void print(const char *tag, uint32_t cnt, uint64_t sum, uint32_t mn, uint32_t mx, uint32_t ov, uint32_t a2,
                  uint32_t a5)
{
    // scan_cycle (us) lo define Baremetal.ino a partir de common_ticktime__ del programa.
    Serial.printf("OPENPLC %s | scan objetivo=%lu us | scans=%lu prom=%lu us min=%lu us max=%lu us | tarde(>1,5x)=%lu"
                  " | fuera+-2ms=%lu fuera+-5ms=%lu\n",
                  tag, (unsigned long)scan_cycle, (unsigned long)cnt, cnt ? (unsigned long)(sum / cnt) : 0UL,
                  cnt ? (unsigned long)mn : 0UL, (unsigned long)mx, (unsigned long)ov, (unsigned long)a2,
                  (unsigned long)a5);
}
} // namespace jwopenplc

// JWB_SIN_BUS=1: referencia sin bus. No arranca el maestro; solo mide el scan de OpenPLC durante TEST_DURATION_S y
// termina con una linea FINAL (la que espera jwb_capture.py).
#ifndef JWB_SIN_BUS
#define JWB_SIN_BUS 0
#endif
#if JWB_SIN_BUS
static bool opRun = false, opFin = false;
static uint32_t opStartMs = 0;
#define JWB_OP_MIDIENDO (opRun && !opFin)
#else
#define JWB_OP_MIDIENDO (busRun && !finished)
#endif

void sketch_setup()
{
#if JWB_WIFI
    jwwifi::begin();
#endif
#if JWB_OP_TCP
    jwoptcp::begin();
#endif
#if JWB_SIN_BUS
    Serial.begin(115200);
    Serial.printf("JWBusTest MASTER | SIN BUS (solo runtime OpenPLC) | %d s\n", TEST_DURATION_S);
    opStartMs = millis();
    opRun = true;
#else
    jwb_master_setup();
#endif
    jwopenplc::opPrintMs = millis();
}

void sketch_loop()
{
    using namespace jwopenplc;
#if JWB_OP_TCP
    if (jwoptcp::service())
    {
        // La ventana del scan empieza con la carga TCP (la del bus sigue desde su arranque).
        n = totN = 0; sumUs = totSum = 0; minUs = UINT32_MAX; maxUs = totMax = 0;
        over = totOver = 0; f2 = f5 = totF2 = totF5 = 0; opLastUs = 0;
    }
#endif
    const uint32_t now = micros();
    if (opLastUs && JWB_OP_MIDIENDO)
    {
        const uint32_t d = now - opLastUs;
        n++;
        totN++;
        sumUs += d;
        totSum += d;
        if (d < minUs) minUs = d;
        if (d > maxUs) maxUs = d;
        if (d > totMax) totMax = d;
        const uint32_t dev = d > scan_cycle ? d - scan_cycle : scan_cycle - d;
        if (dev > 2000) { f2++; totF2++; }
        if (dev > 5000) { f5++; totF5++; }
        if (d > scan_cycle + scan_cycle / 2)
        {
            over++;
            totOver++;
        }
    }
    opLastUs = now;

#if JWB_SIN_BUS
    const uint32_t ms = millis();
    if (!opFin && ms - opStartMs >= (uint32_t)TEST_DURATION_S * 1000UL)
    {
        opFin = true;
        print("FINAL", totN, totSum, 0, totMax, totOver, totF2, totF5);
#if JWB_OP_TCP
        jwoptcp::report();
#endif
#if JWB_WIFI
        jwwifi::report(true);
#endif
        Serial.println("FINAL | SIN BUS");
    }
    else if (!opFin && ms - opPrintMs >= 10000)
#else
    const bool wasFinished = finished;
    jwb_master_loop();
    const uint32_t ms = millis();
    if (!wasFinished && finished)
    {
        print("FINAL", totN, totSum, 0, totMax, totOver, totF2, totF5);
#if JWB_OP_TCP
        jwoptcp::report();
#endif
#if JWB_WIFI
        jwwifi::report(true);
#endif
    }
    else if (!finished && ms - opPrintMs >= 10000)
#endif
    {
        opPrintMs = ms;
        if (!JWB_QUIET) print("PARCIAL", n, sumUs, minUs, maxUs, over, f2, f5);
        n = 0;
        sumUs = 0;
        minUs = UINT32_MAX;
        maxUs = 0;
        over = 0;
        f2 = 0;
        f5 = 0;
    }
#if JWB_WIFI
    jwwifi::report(false);
#endif
}
