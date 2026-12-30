/*
  Prueba_Bloques_Ladder_Cpp (banco, JWPLC Basic v3)

  Cinco programas hechos tres veces con la misma función: en bloques (motor del Runtime), en Ladder y en C++.
  Mide cuánto tarda cada versión y comprueba en cada vuelta que las tres den las mismas salidas («dif» debe ser 0).

  Programa   Bloques  Ladder (contactos, bobinas y bloques)
  MOTORES     7        19   tres motores con marcha, paro y térmico
  ESTRELLA    6        19   arranque estrella-triángulo, dos temporizadores
  BOMBAS      6        23   dos bombas alternadas, con contador de arranques
  GRANDE     64       239   16 veces: Y, temporizador, memoria y O exclusiva
  CALCULO     -        12   cuatro analógicas a unidades y su promedio, con decimales (el Runtime no tiene estos bloques)

  El Ladder está en ladder/*.ld del proyecto que arma ladder/generar.mjs, y pasó por la cadena real del OpenPLC Editor:
  src/ es lo que esa cadena genera, sin tocarlo. ladder/programas.st es el paso intermedio.

  Casos: SOLO; ETHERNET, con servidor Modbus TCP (consultarlo desde la PC para cargarlo); TODO, además FRAM, microSD,
  pantalla y maestro RS-485. No mueve salidas ni usa WiFi: las entradas de los programas son simuladas.

  Líneas (115200), en microsegundos:
    COMPARA | caso | programa | versión | min | prom | max | vueltas | dif | cambios de salida
    VUELTA  | caso | promedio y máximo de loop() sin contar los programas medidos
  min = el programa sin interrupciones; prom incluye lo que las demás tareas le quitan. Medir suma menos de 0,05 us.
*/
#include <JWPLC_GlobalPeripherals.h>
#include <JWPLC_ModbusTCP.h>
#include <JWPLC_Runtime.h>
#include <rt/RtEngine.h>
#include <esp_cpu.h>
#include "programas.h"

#ifndef MEDIR_MS
#define MEDIR_MS 6000UL
#endif

enum Uso : uint8_t { U_TCP = 1, U_RESTO = 2 };
struct Caso { const char *nombre; uint8_t usa; };
static const Caso CASOS[] = {{"SOLO", 0}, {"ETHERNET", U_TCP}, {"TODO", U_TCP | U_RESTO}};
static const char *VERSIONES[] = {"BLOQUES", "LADDER", "CPP"};

struct Medida
{
    uint64_t suma;
    uint32_t min, max;
    void limpiar() { suma = 0; min = UINT32_MAX; max = 0; }
    void sumar(uint32_t c)
    {
        suma += c;
        if (c < min) min = c;
        if (c > max) max = c;
    }
};

static Medida g_med[3];
static uint32_t g_cambios, g_anterior;
static uint32_t g_vueltas, g_dif, g_inicioMs, g_previo, g_medido;
static uint64_t g_libre;
static uint32_t g_libreMax;
static uint8_t g_caso = 0, g_prog = 0;
static bool g_fin = false;

static const JWPLC_UIField FIELDS[] = {
    JWPLC_UIValueField(1, 20, 45, "Vuelta", "", JWPLC_UIValueFormat(6, 0, false, false), 0)};
static JWPLCDataLog g_log;
static bool g_logListo = false;
static uint16_t g_rtu[8], g_tcp[8];

static void empezarCaso()
{
    const uint8_t usa = CASOS[g_caso].usa;
    static bool tcp = false, resto = false;
    if ((usa & U_TCP) && !tcp)
    {
        tcp = true;
        JWPLC_ModbusTCP.setHoldingRegisters(g_tcp, 8);
        JWPLC_ModbusTCP.beginServer(1, 502);
    }
    if ((usa & U_RESTO) && !resto)
    {
        resto = true;
        g_logListo = g_log.begin(JWPLC_SD, "/compara.csv");
        if (!JWPLC_ModbusRTU.begin(247, 115200, SERIAL_8N1)) Serial.println("ERROR: RTU");
        JWPLC_Display.enterUserUI();
    }
}

static void empezarPrograma()
{
    programaIniciar(g_prog);
    for (Medida &m : g_med) m.limpiar();
    g_cambios = g_anterior = g_vueltas = g_dif = g_libreMax = g_medido = 0;
    g_libre = 0;
    g_inicioMs = millis();
    g_previo = esp_cpu_get_cycle_count();
}

static void trabajo(uint8_t usa, uint32_t ms)
{
    static uint32_t tLento, tRtu;
    if (usa & U_TCP) g_tcp[0]++;
    if (!(usa & U_RESTO)) return;
    if (ms - tLento >= 100)
    {
        tLento = ms;
        uint8_t b[32];
        if (JWPLC_FRAM.read(0x1000, b, sizeof(b)) && JWPLC_FRAM.writeEnable(true)) JWPLC_FRAM.write(0x1000, b, sizeof(b));
        if (g_logListo)
        {
            char linea[24];
            snprintf(linea, sizeof(linea), "%lu", (unsigned long)ms);
            g_log.writeLine(linea);
        }
        JWPLC_Display.setValue(1, (int32_t)(ms / 100));
    }
    JWPLC_ModbusRTU.task();
    if (JWPLC_ModbusRTU.master.done()) JWPLC_ModbusRTU.master.clearResult();
    if (!JWPLC_ModbusRTU.master.busy() && ms - tRtu >= 50)
    {
        tRtu = ms;
        JWPLC_ModbusRTU.master.readHoldingRegisters(2, 0, 8, g_rtu, 40);
    }
}

static void informar()
{
    const float mhz = ESP.getCpuFreqMHz();
    for (uint8_t v = 0; v < 3; v++)
    {
        if (!programaTiene(g_prog, v)) continue;
        Serial.printf("COMPARA | %s | %s | %s | %.3f | %.3f | %.1f | %lu | %lu | %lu\n", CASOS[g_caso].nombre,
                      programaNombre(g_prog), VERSIONES[v], g_med[v].min / mhz, g_med[v].suma / mhz / g_vueltas,
                      g_med[v].max / mhz, (unsigned long)g_vueltas, (unsigned long)g_dif,
                      (unsigned long)g_cambios);
    }
    if (g_prog == 0)
        Serial.printf("VUELTA  | %s | %.2f | %.1f\n", CASOS[g_caso].nombre, g_libre / mhz / g_vueltas, g_libreMax / mhz);
}

void setup()
{
    Serial.begin(115200);
    JWPLC_Display.setIdleWakeMode(IDLE_WAKE_DISABLED);
    JWPLC_Display.setIdleReturnMode(IDLE_RETURN_DISABLED);
    JWPLC_Display.setUserRefreshMode(USER_REFRESH_ON_DEMAND);
    JWPLC_Display.setFields(FIELDS, 1);
    delay(8000); // DHCP, montaje de la microSD y primer dibujo quedan fuera de la medida
    Serial.println("Prueba_Bloques_Ladder_Cpp");
    empezarCaso();
    empezarPrograma();
}

void loop()
{
    if (g_fin) { delay(100); return; }

    const uint32_t ahora = esp_cpu_get_cycle_count();
    const uint32_t libre = ahora - g_previo - g_medido;
    g_previo = ahora;
    if (g_vueltas) // la primera incluye el arranque del caso
    {
        g_libre += libre;
        if (libre > g_libreMax) g_libreMax = libre;
    }

    const uint32_t ms = millis();
    const uint8_t in = programaEntradas(g_prog, ms - g_inicioMs);
    uint32_t salida[3] = {0, 0, 0};
    const uint8_t primero = g_vueltas % 3; // el orden rota para que ninguna versión salga siempre favorecida
    const uint32_t a = esp_cpu_get_cycle_count();
    for (uint8_t i = 0; i < 3; i++)
    {
        const uint8_t v = (primero + i) % 3;
        if (!programaTiene(g_prog, v)) continue;
        const uint32_t t = esp_cpu_get_cycle_count();
        salida[v] = programaCorrer(g_prog, v, in, ms);
        g_med[v].sumar(esp_cpu_get_cycle_count() - t);
    }
    g_medido = esp_cpu_get_cycle_count() - a;
    if (!programaIguales(g_prog, salida[1], salida[2]) ||
        (programaTiene(g_prog, 0) && !programaIguales(g_prog, salida[0], salida[2]))) g_dif++;
    if (salida[2] != g_anterior) g_cambios++;
    g_anterior = salida[2];
    g_vueltas++;

    trabajo(CASOS[g_caso].usa, ms);

    if (ms - g_inicioMs < MEDIR_MS) return;
    informar();
    if (++g_prog == programaCantidad())
    {
        g_prog = 0;
        if (++g_caso == sizeof(CASOS) / sizeof(CASOS[0]))
        {
            Serial.println("COMPARA | FIN");
            g_fin = true;
            return;
        }
        empezarCaso();
        delay(1000);
    }
    empezarPrograma();
}
