/*
  Prueba_Ciclo_Perifericos (banco, JWPLC Basic v2 y v3)

  Mide cuanto dura la vuelta de loop() agregando un periferico a la vez, y al final todos juntos.
  No mueve salidas. Cada caso dura CASO_MS e imprime una linea «CICLO |».

  0 BASE      logica con 8 temporizadores e I0_x        (Ethernet y pantalla en reposo, de fabrica)
  1 FRAM      ademas relee y reescribe 32 B cada 100 ms (los mismos datos)
  2 MICROSD   ademas guarda una linea cada 100 ms en un DataLog
  3 PANTALLA  ademas pagina USER con un valor que cambia y cambio de pagina cada 3 s
  4 RTU       ademas maestro RS-485: una lectura cada 50 ms (sin esclavo tambien sirve: da tiempo agotado)
  5 TCP       ademas servidor Modbus TCP; consultarlo desde la PC para cargarlo
  6 TODO      1 a 5 a la vez

  WiFi: compilar con -DPRUEBA_WIFI_RED="\"red\"" -DPRUEBA_WIFI_CLAVE="\"clave\"" agrega el caso 7.
  Tambien se puede crear prueba_wifi_cred.h junto al sketch con esos dos #define: git lo ignora y la clave no sale en la
  linea de compilacion.
  Solo en placas con la antena puesta.

  Columnas: prom, p99 y p99.9 (cota superior del tramo), max en us; >1 >5 >10 >20 = vueltas mas largas que esos ms.
*/
#if __has_include("prueba_wifi_cred.h")
#include "prueba_wifi_cred.h"
#endif
#include <JWPLC_ModbusTCP.h>
#if defined(PRUEBA_WIFI_RED)
#include <JWPLC_WiFi.h>
#endif

#ifndef CASO_MS
#define CASO_MS 20000UL
#endif

enum Uso : uint8_t { U_FRAM = 1, U_SD = 2, U_TFT = 4, U_RTU = 8, U_TCP = 16, U_WIFI = 32 };
struct Caso { const char *nombre; uint8_t usa; };
static const Caso CASOS[] = {
    {"BASE", 0}, {"FRAM", U_FRAM}, {"MICROSD", U_SD}, {"PANTALLA", U_TFT}, {"RTU", U_RTU},
    {"TCP", U_TCP}, {"TODO", U_FRAM | U_SD | U_TFT | U_RTU | U_TCP},
#if defined(PRUEBA_WIFI_RED)
    {"WIFI", U_WIFI},
#endif
};
static const uint8_t NUM_CASOS = sizeof(CASOS) / sizeof(CASOS[0]);

static const JWPLC_UIField FIELDS[] = {
    JWPLC_UIValueField(1, 20, 45, "Vuelta", "", JWPLC_UIValueFormat(6, 0, false, false), 0),
    JWPLC_UIValueField(2, 20, 45, "Segundos", "", JWPLC_UIValueFormat(6, 0, false, false), 1)};

// Tramos de 1/8 de octava: error menor a 13 %, sin guardar cada vuelta.
static uint32_t g_hist[256];
static uint32_t g_vueltas, g_max, g_mas1, g_mas5, g_mas10, g_mas20;
static uint64_t g_suma;

static uint8_t tramo(uint32_t us)
{
    if (us < 8) return (uint8_t)us;
    const uint8_t e = 31 - __builtin_clz(us);
    return (uint8_t)((e - 2) * 8 + ((us >> (e - 3)) & 7));
}
static uint32_t techo(uint8_t t)
{
    if (t < 8) return t;
    const uint8_t e = t / 8 + 2;
    return ((uint32_t)(8 + t % 8 + 1) << (e - 3)) - 1;
}
static uint32_t percentil(uint32_t porMil)
{
    const uint64_t meta = ((uint64_t)g_vueltas * porMil + 999) / 1000;
    uint64_t n = 0;
    for (uint16_t i = 0; i < 256; i++)
    {
        n += g_hist[i];
        if (n >= meta) return techo((uint8_t)i) < g_max ? techo((uint8_t)i) : g_max;
    }
    return g_max;
}
static void limpiar()
{
    memset(g_hist, 0, sizeof(g_hist));
    g_vueltas = g_max = g_mas1 = g_mas5 = g_mas10 = g_mas20 = 0;
    g_suma = 0;
}

static uint8_t g_caso = 0;
static uint32_t g_casoMs, g_previoUs, g_framErr, g_sdErr, g_rtuOk, g_rtuMal;
static JWPLCDataLog g_log;
static bool g_logListo = false;
static uint16_t g_rtu[8], g_tcp[8];
static volatile bool g_logica;
static bool g_asentado; // el primer segundo de cada caso (arranque del periferico, cambio de pantalla) no cuenta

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

static void empezarCaso()
{
    const uint8_t usa = CASOS[g_caso].usa;
    if ((usa & U_SD) && !g_logListo) g_logListo = g_log.begin(JWPLC_SD, "/ciclo.csv");
    if (usa & U_TFT) { JWPLC_Display.setUserPage(0); JWPLC_Display.enterUserUI(); }
    else JWPLC_Display.goIdle();
    static bool rtuListo = false, tcpListo = false;
    if ((usa & U_RTU) && !rtuListo)
    {
        rtuListo = JWPLC_ModbusRTU.begin(247, 115200, SERIAL_8N1);
        if (!rtuListo) Serial.printf("ERROR: RTU %s\n", JWPLC_ModbusRTU.lastErrorString());
    }
    if ((usa & U_TCP) && !tcpListo)
    {
        tcpListo = true;
        JWPLC_ModbusTCP.setHoldingRegisters(g_tcp, 8);
        JWPLC_ModbusTCP.beginServer(1, 502);
    }
#if defined(PRUEBA_WIFI_RED)
    if (usa & U_WIFI) JWPLC_WiFi.connect(PRUEBA_WIFI_RED, PRUEBA_WIFI_CLAVE);
#endif
    g_framErr = g_sdErr = g_rtuOk = g_rtuMal = 0;
    limpiar();
    g_casoMs = millis();
    g_previoUs = micros();
    g_asentado = false;
}

static void informe()
{
    Serial.printf("CICLO | %-8s | prom=%.1f | p99=%lu | p99.9=%lu | max=%lu us | vueltas=%lu | >1=%lu >5=%lu >10=%lu >20=%lu"
                  " | framErr=%lu sdErr=%lu sd=%d rtu=%lu/%lu eth=%d\n",
                  CASOS[g_caso].nombre, (double)g_suma / (g_vueltas ? g_vueltas : 1), (unsigned long)percentil(990),
                  (unsigned long)percentil(999), (unsigned long)g_max, (unsigned long)g_vueltas, (unsigned long)g_mas1,
                  (unsigned long)g_mas5, (unsigned long)g_mas10, (unsigned long)g_mas20, (unsigned long)g_framErr,
                  (unsigned long)g_sdErr, g_logListo, (unsigned long)g_rtuOk, (unsigned long)g_rtuMal,
                  JWPLC_Ethernet.isReady());
}

static void trabajo(uint8_t usa, uint32_t ms)
{
    static uint32_t tFram, tSd, tTft, tPag, tRtu;
    if ((usa & U_FRAM) && ms - tFram >= 100)
    {
        tFram = ms;
        uint8_t b[32];
        const bool ok = JWPLC_FRAM.read(0x1000, b, sizeof(b)) && JWPLC_FRAM.writeEnable(true) &&
                        JWPLC_FRAM.write(0x1000, b, sizeof(b));
        if (!ok) g_framErr++;
    }
    if ((usa & U_SD) && ms - tSd >= 100)
    {
        tSd = ms;
        char linea[48];
        snprintf(linea, sizeof(linea), "%lu;%u;%u", (unsigned long)ms, JWPLC_IO.inputs(), (unsigned)g_logica);
        if (!g_logListo || g_log.writeLine(linea) == 0) g_sdErr++;
    }
    if (usa & U_TFT)
    {
        if (ms - tTft >= 100)
        {
            tTft = ms;
            JWPLC_Display.setValue(1, (int32_t)(ms / 100));
            JWPLC_Display.setValue(2, (int32_t)(ms / 1000));
        }
        if (ms - tPag >= 3000)
        {
            static uint8_t pagina = 0;
            tPag = ms;
            pagina ^= 1;
            JWPLC_Display.setUserPage(pagina);
        }
    }
    if (usa & U_RTU)
    {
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
    }
    if (usa & U_TCP) g_tcp[0]++;
}

void setup()
{
    Serial.begin(115200);
    JWPLC_Display.setIdleWakeMode(IDLE_WAKE_DISABLED);
    JWPLC_Display.setIdleReturnMode(IDLE_RETURN_DISABLED);
    JWPLC_Display.setUserRefreshMode(USER_REFRESH_ON_DEMAND);
    if (!JWPLC_Display.setFields(FIELDS, 2)) Serial.println("ERROR: setFields");
    delay(8000); // DHCP, montaje de la microSD y primer dibujo quedan fuera de la medida
    empezarCaso();
}

void loop()
{
    const uint32_t us = micros();
    const uint32_t d = us - g_previoUs;
    g_previoUs = us;
    g_vueltas++;
    g_suma += d;
    g_hist[tramo(d)]++;
    if (d > g_max) g_max = d;
    if (d > 1000) g_mas1++;
    if (d > 5000) g_mas5++;
    if (d > 10000) g_mas10++;
    if (d > 20000) g_mas20++;

    const uint32_t ms = millis();
    logica(ms);
    trabajo(CASOS[g_caso].usa, ms);

    if (!g_asentado && ms - g_casoMs >= 1000)
    {
        g_asentado = true;
        limpiar();
        g_casoMs = ms;
    }

    if (g_asentado && ms - g_casoMs >= CASO_MS)
    {
        informe();
        g_caso = (uint8_t)((g_caso + 1) % NUM_CASOS);
        if (g_caso == 0) Serial.println("CICLO | FIN");
        empezarCaso();
    }
}
