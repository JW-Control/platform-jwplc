/*
  Prueba_Ciclo_Fijo (banco, JWPLC Basic v3)

  Comprueba si loop() cumple un ciclo fijo (JWPLC_Cycle.setMinimum) con todo funcionando a la vez, y cuanto se pasa.
  No mueve salidas. Tres casos de CASO_MS cada uno: libre (0), 5 ms y 10 ms. Total: unos 5 minutos y medio.

  Trabaja todo el tiempo:
    logica con 8 temporizadores e I0_x, FRAM (32 B cada 100 ms), DataLog en la microSD (cada 100 ms), 8 valores en
    pantalla cada 250 ms, maestro RS-485 (una lectura cada 50 ms; sin esclavo da tiempo agotado) y servidor Modbus TCP
    en el 502 (consultarlo desde la PC). Cada 3 s cambia de vista: IDLE, USER pagina 0, USER pagina 1 y CONFIG.
  WiFi: con prueba_wifi_cred.h junto al sketch (git lo ignora; PRUEBA_WIFI_RED y PRUEBA_WIFI_CLAVE) queda conectada
  durante toda la prueba. Solo en placas con la antena puesta.

  Dos medidas, en us:
    TRABAJO  lo que tarda el codigo de loop(), sin la espera del ciclo
    VUELTA   de un comienzo de loop() al siguiente: es el tiempo de ciclo que ve el programa
  Lineas:
    FIJO  | ciclo | medida | prom | p99 | p99.9 | max | vueltas | >5 ms | >10 ms | >20 ms
    VISTA | ciclo | vuelta maxima en cada vista
    ESTADO| errores de FRAM y microSD, RTU, Ethernet, WiFi
  «>5 ms» y «>10 ms» llevan 0,1 ms de margen: el reloj del ciclo es de 1 ms.
*/
#if __has_include("prueba_wifi_cred.h")
#include "prueba_wifi_cred.h"
#endif
#include <JWPLC_ModbusTCP.h>
#if defined(PRUEBA_WIFI_RED)
#include <JWPLC_WiFi.h>
#include <WiFi.h>
#endif

#ifndef CASO_MS
#define CASO_MS 100000UL
#endif

static const uint16_t CICLOS[] = {0, 5, 10};
static const uint8_t NUM_CASOS = sizeof(CICLOS) / sizeof(CICLOS[0]);
static const char *const VISTAS[4] = {"IDLE", "USER_p0", "USER_p1", "CONFIG"};

#define CAMPO(id, y, nombre, pagina) \
    JWPLC_UIValueField(id, 20, y, nombre, "", JWPLC_UIValueFormat(6, 1, false, false), pagina)
static const JWPLC_UIField FIELDS[] = {
    CAMPO(1, 30, "A1", 0), CAMPO(2, 70, "A2", 0), CAMPO(3, 110, "A3", 0), CAMPO(4, 150, "A4", 0),
    CAMPO(5, 30, "B1", 1), CAMPO(6, 70, "B2", 1), CAMPO(7, 110, "B3", 1), CAMPO(8, 150, "B4", 1)};

// Tramos de 1/8 de octava: error menor a 13 %, sin guardar cada vuelta.
struct Medida
{
    uint32_t hist[256], n, max, mas5, mas10, mas20;
    uint64_t suma;

    void sumar(uint32_t us)
    {
        uint8_t t = (uint8_t)us;
        if (us >= 8)
        {
            const uint8_t e = 31 - __builtin_clz(us);
            t = (uint8_t)((e - 2) * 8 + ((us >> (e - 3)) & 7));
        }
        hist[t]++;
        n++;
        suma += us;
        if (us > max) max = us;
        if (us > 5100) mas5++;
        if (us > 10100) mas10++;
        if (us > 20100) mas20++;
    }
    uint32_t percentil(uint32_t porMil) const
    {
        const uint64_t meta = ((uint64_t)n * porMil + 999) / 1000;
        uint64_t van = 0;
        for (uint16_t t = 0; t < 256; t++)
        {
            van += hist[t];
            if (van < meta) continue;
            const uint8_t e = t / 8 + 2;
            const uint32_t techo = t < 8 ? t : ((uint32_t)(8 + t % 8 + 1) << (e - 3)) - 1;
            return techo < max ? techo : max;
        }
        return max;
    }
};
static Medida g_trabajo, g_ciclo;
static uint32_t g_vistaMax[4];
static uint8_t g_caso = 0, g_vista = 0;
static uint32_t g_casoMs, g_previoUs, g_framErr, g_sdErr, g_rtuOk, g_rtuMal;
static bool g_asentado = false, g_fin = false; // el primer segundo de cada caso no cuenta
static JWPLCDataLog g_log;
static bool g_logListo = false;
static uint16_t g_rtu[8], g_tcp[8];
static volatile bool g_logica;

static void limpiar()
{
    memset(&g_trabajo, 0, sizeof(g_trabajo));
    memset(&g_ciclo, 0, sizeof(g_ciclo));
    memset(g_vistaMax, 0, sizeof(g_vistaMax));
    g_framErr = g_sdErr = g_rtuOk = g_rtuMal = 0;
}

static void empezarCaso()
{
    JWPLC_Cycle.setMinimum(CICLOS[g_caso]);
    limpiar();
    g_asentado = false;
    g_casoMs = millis();
    g_previoUs = micros();
}

static void linea(const char *que, const Medida &m)
{
    Serial.printf("FIJO | %u ms | %s | prom=%.1f | p99=%lu | p99.9=%lu | max=%lu | vueltas=%lu | >5=%lu | >10=%lu | >20=%lu\n",
                  CICLOS[g_caso], que, (double)m.suma / (m.n ? m.n : 1), (unsigned long)m.percentil(990),
                  (unsigned long)m.percentil(999), (unsigned long)m.max, (unsigned long)m.n, (unsigned long)m.mas5,
                  (unsigned long)m.mas10, (unsigned long)m.mas20);
}

static void informe()
{
    linea("TRABAJO", g_trabajo);
    linea("VUELTA", g_ciclo);
    Serial.printf("VISTA | %u ms", CICLOS[g_caso]);
    for (uint8_t i = 0; i < 4; i++) Serial.printf(" | %s=%lu", VISTAS[i], (unsigned long)g_vistaMax[i]);
    int wifi = -1;
#if defined(PRUEBA_WIFI_RED)
    wifi = WiFi.status() == WL_CONNECTED;
#endif
    Serial.printf("\nESTADO | %u ms | framErr=%lu | sdErr=%lu | sd=%d | rtu=%lu/%lu | eth=%d | wifi=%d\n", CICLOS[g_caso],
                  (unsigned long)g_framErr, (unsigned long)g_sdErr, g_logListo, (unsigned long)g_rtuOk,
                  (unsigned long)g_rtuMal, JWPLC_Ethernet.isReady(), wifi);
}

static void logica(uint32_t ms)
{
    static uint32_t desde[8];
    static bool sal[8];
    const uint8_t in = JWPLC_IO.inputs();
    bool previo = true;
    for (uint8_t i = 0; i < 8; i++)
    {
        const bool en = previo && ((in >> i) & 1 || (i & 1));
        if (!en) desde[i] = ms;
        sal[i] = en && ms - desde[i] >= 100u * (i + 1);
        previo = sal[i] || !(i & 1);
    }
    g_logica = sal[7];
}

static void cambiarVista()
{
    g_vista = (g_vista + 1) % 4;
    switch (g_vista)
    {
    case 0: JWPLC_Display.goIdle(); break;
    case 1: JWPLC_Display.setUserPage(0); JWPLC_Display.enterUserUI(); break;
    case 2: JWPLC_Display.setUserPage(1); break;
    default: JWPLC_Display.enterSystem(); break;
    }
}

static void trabajo(uint32_t ms)
{
    static uint32_t tFram, tSd, tTft, tVista, tRtu;
    if (ms - tFram >= 100)
    {
        tFram = ms;
        uint8_t b[32];
        const bool ok = JWPLC_FRAM.read(0x1000, b, sizeof(b)) && JWPLC_FRAM.writeEnable(true) &&
                        JWPLC_FRAM.write(0x1000, b, sizeof(b));
        if (!ok) g_framErr++;
    }
    if (ms - tSd >= 100)
    {
        tSd = ms;
        char texto[48];
        snprintf(texto, sizeof(texto), "%lu;%u;%u", (unsigned long)ms, JWPLC_IO.inputs(), (unsigned)g_logica);
        if (!g_logListo || g_log.writeLine(texto) == 0) g_sdErr++;
    }
    if (ms - tTft >= 250)
    {
        tTft = ms;
        for (uint8_t i = 1; i <= 8; i++) JWPLC_Display.setValue(i, (float)((ms / 250 * 37 + i * 101) % 9999) / 10.0f);
    }
    if (ms - tVista >= 3000)
    {
        tVista = ms;
        cambiarVista();
    }
    JWPLC_ModbusRTU.task();
    if (JWPLC_ModbusRTU.master.done())
    {
        if (JWPLC_ModbusRTU.master.succeeded()) g_rtuOk++; else g_rtuMal++;
        JWPLC_ModbusRTU.master.clearResult();
    }
    if (!JWPLC_ModbusRTU.master.busy() && ms - tRtu >= 50)
    {
        tRtu = ms;
        JWPLC_ModbusRTU.master.readHoldingRegisters(2, 0, 8, g_rtu, 40);
    }
    g_tcp[0]++;
}

void setup()
{
    Serial.begin(115200);
    JWPLC_Display.setIdleWakeMode(IDLE_WAKE_DISABLED);
    JWPLC_Display.setIdleReturnMode(IDLE_RETURN_DISABLED);
    JWPLC_Display.setUserRefreshMode(USER_REFRESH_ON_DEMAND);
    if (!JWPLC_Display.setFields(FIELDS, sizeof(FIELDS) / sizeof(FIELDS[0]))) Serial.println("ERROR: setFields");
#if defined(PRUEBA_WIFI_RED)
    JWPLC_WiFi.connect(PRUEBA_WIFI_RED, PRUEBA_WIFI_CLAVE);
#endif
    delay(8000); // DHCP, montaje de la microSD y primer dibujo quedan fuera de la medida
    g_logListo = g_log.begin(JWPLC_SD, "/fijo.csv");
    if (!JWPLC_ModbusRTU.begin(247, 115200, SERIAL_8N1)) Serial.printf("ERROR: RTU %s\n", JWPLC_ModbusRTU.lastErrorString());
    JWPLC_ModbusTCP.setHoldingRegisters(g_tcp, 8);
    JWPLC_ModbusTCP.beginServer(1, 502);
    Serial.println("Prueba_Ciclo_Fijo");
    empezarCaso();
}

void loop()
{
    if (g_fin) { delay(100); return; }

    const uint32_t us = micros();
    const uint32_t d = us - g_previoUs;
    g_previoUs = us;
    g_ciclo.sumar(d);
    if (d > g_vistaMax[g_vista]) g_vistaMax[g_vista] = d;

    const uint32_t ms = millis();
    logica(ms);
    trabajo(ms);

    if (!g_asentado && ms - g_casoMs >= 1000)
    {
        g_asentado = true;
        limpiar();
        g_casoMs = ms;
    }
    else if (g_asentado && ms - g_casoMs >= CASO_MS)
    {
        informe();
        if (++g_caso < NUM_CASOS) empezarCaso();
        else
        {
            g_fin = true;
            JWPLC_Cycle.setMinimum(0);
            Serial.println("FIJO | FIN");
        }
        return;
    }
    g_trabajo.sumar(micros() - us);
}
