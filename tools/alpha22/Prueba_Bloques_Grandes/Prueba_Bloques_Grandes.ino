/*
  Prueba_Bloques_Grandes (banco, JWPLC Basic v3, sin WiFi y sin mover salidas)

  Un programa de 32, 64, 128, 256, 400, 512 y 800 bloques, con la misma función en bloques, en Ladder y en C++.
  Celda de 4 bloques: Y -> temporizador 50 ms -> memoria -> O exclusiva, en cadenas de 16 celdas con cuatro entradas de marcha.
  En cada vuelta corren todas las versiones con las mismas entradas y se comparan contra C++.

  Versiones
    BLOQUES        motor del Runtime de la v3 (800 bloques, por columnas y grupos), tablas en RAM interna
    BLOQUES_PSRAM  el mismo, con las tablas en PSRAM
    BLOQUES_ANTES  el motor anterior, bloque por bloque (125f34b7), ensanchado a 800 (AnchoEngine)
    LADDER         generado por la cadena del OpenPLC Editor (ladder/); el de 400 corre desde la RAM interna (en_ram.h)
    CPP            escrito a mano, con bucles

  Con -DCON_ETHERNET=1 corre además un servidor Modbus TCP (puerto 502, 8 registros); consultarlo desde la PC sin pausa
  para cargarlo. No empieza hasta tener IP; la imprime en la línea RED.

  Líneas (115200), en microsegundos:
    RED     | sin red, o la IP
    MEMORIA | dónde está cada tabla y cuánto ocupa
    GRANDE  | bloques | versión | min | prom | max | us por bloque (prom) | vueltas | dif contra C++ | cambios de salida
  Cada tamaño dura 5 s y loop() vuelve en cada pasada: no dispara el vigilante. Total: unos 45 s.

  Después, los programas irregulares (irregular.cpp) de 64, 256 y 800 bloques, solo con BLOQUES y BLOQUES_ANTES y cada motor
  corriendo solo, unos 60 s. Con -DSOLO_IRREGULARES=1 se salta lo de arriba.
    IRREGULAR | programa | bloques | columnas | grupos | bloques que se movieron | cambios por vuelta | dif entre motores
    IRREGULAR | programa | bloques | motor | min | prom | max | max sin interrupciones | us por bloque (prom)
*/
#include <JWPLC_Runtime.h>
#include <esp_cpu.h>
#include <esp_heap_caps.h>
#include "programas.h"
#include "en_ram.h"
#include "irregular.h"

#ifndef SOLO_IRREGULARES
#define SOLO_IRREGULARES 0
#endif

#ifndef CON_ETHERNET
#define CON_ETHERNET 0
#endif
#if CON_ETHERNET
#include <JWPLC_Ethernet.h>
#include <JWPLC_ModbusTCP.h>
static uint16_t g_tcp[8];
static bool g_esperarRed = false;
#endif

#ifndef MEDIR_MS
#define MEDIR_MS 5000UL
#endif

static const char *VERSIONES[V_TOTAL] = {"BLOQUES", "BLOQUES_PSRAM", "LADDER", "CPP", "BLOQUES_ANTES"};
struct Medida { uint64_t suma; uint32_t min, max, dif; };
static Medida g_med[V_TOTAL];
static uint32_t g_inicioMs, g_vueltas, g_cambios, g_anterior;
static uint8_t g_t = 0;

static uint8_t entradas(uint32_t ms) // marcha con pausas, cada una corrida 300 ms; paro e inversión de vez en cuando
{
    auto marcha = [ms](uint32_t corre) { return (ms + corre) % 1500 < 1200; };
    const uint32_t f = ms % 1500;
    return (marcha(0) ? 1 : 0) | (f > 1400 ? 2 : 0) | (f > 1000 && f < 1100 ? 4 : 0) | (marcha(300) ? 8 : 0) |
           (marcha(600) ? 16 : 0) | (marcha(900) ? 32 : 0);
}

static void empezar()
{
    programaIniciar(g_t);
    for (Medida &m : g_med) m = {0, UINT32_MAX, 0, 0};
    g_vueltas = g_cambios = g_anterior = 0;
    g_inicioMs = millis();
}

void setup()
{
    Serial.begin(115200);
    delay(5000);
    Serial.println("Prueba_Bloques_Grandes");
#if CON_ETHERNET
    JWPLC_ModbusTCP.setHoldingRegisters(g_tcp, 8);
    JWPLC_ModbusTCP.beginServer(1, 502);
    g_esperarRed = true; // la red puede terminar de iniciar despues de setup(): se espera en loop()
#else
    Serial.println("RED     | sin red");
#endif
    if (SOLO_IRREGULARES) { g_t = TAMANOS_TOTAL; g_inicioMs = millis(); return; }
    empezar();
    programaMemoria();
    Serial.printf("MEMORIA | LADDER de 400 en %s | RAM interna libre %u B\n", LADDER_400_EN_RAM ? "RAM interna" : "flash",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

void loop()
{
#if CON_ETHERNET
    if (g_esperarRed)
    {
        static uint32_t aviso = 0;
        delay(100);
        if (!JWPLC_Ethernet.isReady() || (uint32_t)Ethernet.localIP() == 0)
        {
            if (millis() - aviso >= 5000)
            {
                aviso = millis();
                Serial.println("RED     | esperando IP: revisar el cable");
            }
            return;
        }
        Serial.printf("RED     | %s\n", Ethernet.localIP().toString().c_str());
        delay(5000); // tiempo para que la PC se conecte
        g_esperarRed = false;
        if (g_t == TAMANOS_TOTAL) g_inicioMs = millis();
        else empezar();
    }
#endif
    const uint32_t ms = millis();
    if (g_t == TAMANOS_TOTAL)
    {
        if (!irregularPaso(entradas(ms - g_inicioMs), ms)) delay(100);
        return;
    }
    const uint8_t in = entradas(ms - g_inicioMs);
    uint32_t salida[V_TOTAL] = {0};
    for (uint8_t i = 0; i < V_TOTAL; i++)
    {
        const uint8_t v = (g_vueltas + i) % V_TOTAL; // el orden rota para que ninguna salga siempre favorecida
        if (!versionHay(v, g_t)) continue;
        const uint32_t t = esp_cpu_get_cycle_count();
        salida[v] = programaCorrer(g_t, v, in, ms);
        const uint32_t c = esp_cpu_get_cycle_count() - t;
        g_med[v].suma += c;
        if (c < g_med[v].min) g_med[v].min = c;
        if (c > g_med[v].max) g_med[v].max = c;
    }
    for (uint8_t v = 0; v < V_TOTAL; v++)
        if (versionHay(v, g_t) && salida[v] != salida[V_CPP]) g_med[v].dif++;
    if (salida[V_CPP] != g_anterior) g_cambios++;
    g_anterior = salida[V_CPP];
    g_vueltas++;
    if (ms - g_inicioMs < MEDIR_MS) return;

    const float mhz = ESP.getCpuFreqMHz();
    for (uint8_t v = 0; v < V_TOTAL; v++)
    {
        if (!versionHay(v, g_t)) continue;
        const float prom = g_med[v].suma / mhz / g_vueltas;
        Serial.printf("GRANDE | %u | %s | %.2f | %.2f | %.1f | %.3f | %lu | %lu | %lu\n", TAMANOS[g_t], VERSIONES[v],
                      g_med[v].min / mhz, prom, g_med[v].max / mhz, prom / TAMANOS[g_t], (unsigned long)g_vueltas,
                      (unsigned long)g_med[v].dif, (unsigned long)g_cambios);
    }
    delay(20);
    if (++g_t < TAMANOS_TOTAL) empezar();
    else Serial.println("GRANDE | FIN");
}
