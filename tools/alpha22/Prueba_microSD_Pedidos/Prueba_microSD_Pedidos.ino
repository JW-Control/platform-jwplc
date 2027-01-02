/*
  Prueba_microSD_Pedidos (banco, JWPLC Basic v2 y v3)

  Guarda y lee archivos de 1, 16 y 256 KB de tres formas, con un DataLog activo:
    DIRECTO  JWPLC_SD.open() + write()/read() + close() dentro de loop(). GUARDA es lo que espera el sketch, y GRABADO,
             lo que tarda la tarjeta por detras mientras loop() sigue
    PEDIDO   JWPLCFileJob: loop() sigue dando vueltas
    SINCOPIA JWPLCFileJob.writeFrom(): igual, sin copiar el arreglo al pedir
  No mueve salidas. Usa solo /p_dir.bin, /p_ped.bin y /p_log.txt.

  Lineas:
    SD | forma | accion | KB | ok | iguales | total ms | paro max de loop us | vueltas
    SD | RAM | WiFi conectada (-1: sin WiFi) | RAM interna libre para DMA al empezar | la menor vista durante los pedidos
  La diferencia entre las dos muestra el tamaño de parte que alcanzo a usar JWPLCFileJob.
  WiFi (v3): con prueba_wifi_cred.h junto al sketch (git lo ignora). Solo en placas con la antena puesta.
  «iguales» compara cada byte leido con el patron. Al final: dos pedidos seguidos y «SD | FIN».
  Con la tarjeta retirada a mitad de un pedido debe salir «No card» y loop() seguir: escribir r en el monitor
  repite un guardado de 256 KB para retirarla durante ese tiempo.
*/
#include <esp_heap_caps.h>
#if defined(JWPLC_BASIC_V3) && __has_include("prueba_wifi_cred.h")
#include "prueba_wifi_cred.h"
#endif
#if defined(PRUEBA_WIFI_RED)
#include <JWPLC_WiFi.h>
#include <WiFi.h>
#endif

#if defined(JWPLC_BASIC_V3)
static const uint32_t TAMANOS[] = {1024, 16384, 262144};
#else
static const uint32_t TAMANOS[] = {1024, 16384, 32768}; // la v2 no tiene PSRAM
#endif
#ifndef VUELTAS_PRUEBA
#define VUELTAS_PRUEBA 5
#endif

JWPLCFileJob guardar, leer;
JWPLCDataLog registro;
uint8_t *g_datos = nullptr;
uint32_t g_vueltas = 0, g_max = 0, g_antes = 0, g_inicio = 0, g_ultimoLog = 0, g_ultimaRam = 0;
size_t g_ramInicio = 0, g_ramMenor = 0;
uint8_t g_tam = 0, g_ronda = 0, g_paso = 0;

size_t ramLibre() { return heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL); }

uint8_t patron(uint32_t i, uint8_t semilla) { return (uint8_t)((i * 31) ^ (i >> 8) ^ semilla); }

void medirVuelta()
{
    const uint32_t ahora = micros();
    if (ahora - g_antes > g_max) g_max = ahora - g_antes;
    g_antes = ahora;
    g_vueltas++;
}

void empezar()
{
    g_vueltas = g_max = 0;
    g_inicio = millis();
    g_antes = micros();
}

void informe(const char *forma, const char *accion, bool ok, int iguales)
{
    medirVuelta();
    const uint32_t total = millis() - g_inicio;
    Serial.printf("SD | %s | %s | %lu | %d | %d | %lu | %lu | %lu\n", forma, accion, (unsigned long)(TAMANOS[g_tam] / 1024), ok,
                  iguales, (unsigned long)total, (unsigned long)g_max, (unsigned long)g_vueltas);
}

void llenar()
{
    for (uint32_t i = 0; i < TAMANOS[g_tam]; i++) g_datos[i] = patron(i, g_ronda);
}

void setup()
{
    Serial.begin(115200);
    delay(2000);
#if defined(JWPLC_BASIC_V3)
    g_datos = (uint8_t *)ps_malloc(TAMANOS[2]);
#endif
    if (g_datos == nullptr) g_datos = (uint8_t *)malloc(TAMANOS[2]);
#if defined(PRUEBA_WIFI_RED)
    JWPLC_WiFi.connect(PRUEBA_WIFI_RED, PRUEBA_WIFI_CLAVE);
    for (uint8_t i = 0; i < 100 && WiFi.status() != WL_CONNECTED; i++) delay(200);
    delay(1000);
#endif
    const bool log = registro.begin(JWPLC_SD, "/p_log.txt");
    Serial.printf("SD | INICIO | listo=%d datalog=%d ram=%d\n", JWPLC_SD.isReady(), log, g_datos != nullptr);
    if (g_datos == nullptr || !JWPLC_SD.isReady()) g_paso = 99;
    g_ramInicio = g_ramMenor = ramLibre();
}

void loop()
{
    medirVuelta();
    if (millis() - g_ultimoLog >= 100)
    {
        g_ultimoLog = millis();
        registro.writeLine("0123456789012345678901234567890123456789");
    }
    if (g_paso < 4 || g_paso == 6)
    {
        if (millis() - g_ultimaRam >= 5)
        {
            g_ultimaRam = millis();
            const size_t libre = ramLibre();
            if (libre < g_ramMenor) g_ramMenor = libre;
        }
    }

    const uint32_t tam = TAMANOS[g_tam];
    switch (g_paso)
    {
    case 0:
    {
        llenar();
        empezar();
        JWPLCFile f = JWPLC_SD.open("/p_dir.bin", FILE_WRITE);
        const bool ok = f && f.write(g_datos, tam) == tam;
        f.close();
        informe("DIRECTO", "GUARDA", ok, -1);
        g_paso = 7;
        break;
    }
    case 7:
    {
        if (JWPLC_SD.writesPending()) break; // la tarjeta termina por detras
        informe("DIRECTO", "GRABADO", JWPLC_SD.failedWrites() == 0, -1);
        memset(g_datos, 0, tam);
        empezar();
        JWPLCFile f = JWPLC_SD.open("/p_dir.bin", FILE_READ);
        const bool leido = f && f.read(g_datos, tam) == tam;
        f.close();
        medirVuelta();
        bool iguales = true;
        for (uint32_t i = 0; i < tam; i++) iguales = iguales && g_datos[i] == patron(i, g_ronda);
        informe("DIRECTO", "LEE", leido, iguales);
        llenar();
        empezar();
        g_paso = guardar.write(JWPLC_SD, "/p_ped.bin", g_datos, tam) ? 6 : 98;
        break;
    }
    case 6:
        if (!guardar.done()) break;
        informe("PEDIDO", "GUARDA", guardar.ok(), -1);
        empezar();
        g_paso = guardar.writeFrom(JWPLC_SD, "/p_ped.bin", g_datos, tam) ? 1 : 98;
        break;
    case 1:
        if (!guardar.done()) break;
        informe("SINCOPIA", "GUARDA", guardar.ok(), -1);
        empezar();
        g_paso = leer.read(JWPLC_SD, "/p_ped.bin") ? 2 : 98;
        break;
    case 2:
    {
        if (!leer.done()) break;
        medirVuelta();
        const uint32_t total = millis() - g_inicio, paro = g_max;
        bool iguales = leer.size() == tam;
        for (uint32_t i = 0; i < tam; i++) iguales = iguales && leer.byteAt(i) == patron(i, g_ronda);
        Serial.printf("SD | PEDIDO | LEE | %lu | %d | %d | %lu | %lu | %lu\n", (unsigned long)(tam / 1024), leer.ok(), iguales,
                      (unsigned long)total, (unsigned long)paro, (unsigned long)g_vueltas);
        leer.clear();
        g_paso = 0;
        if (++g_ronda < VUELTAS_PRUEBA) break;
        g_ronda = 0;
        if (++g_tam < 3) break;
        g_tam = 1;
        llenar();
        empezar();
        guardar.write(JWPLC_SD, "/p_ped.bin", g_datos, TAMANOS[1]);
        leer.read(JWPLC_SD, "/p_ped.bin"); // en cola: debe leer lo recien guardado
        g_paso = 3;
        break;
    }
    case 3:
        if (!leer.done()) break;
        informe("PEDIDO", "SEGUIDOS", guardar.done() && guardar.ok() && leer.ok(),
                leer.size() == tam && leer.byteAt(tam - 1) == patron(tam - 1, g_ronda));
        leer.clear();
    {
        int wifi = -1;
#if defined(PRUEBA_WIFI_RED)
        wifi = WiFi.status() == WL_CONNECTED;
#endif
        Serial.printf("SD | RAM | %d | %u | %u\n", wifi, (unsigned)g_ramInicio, (unsigned)g_ramMenor);
        Serial.printf("SD | FIN | datalog fallas=%lu perdidos=%lu\n", (unsigned long)registro.failedCommits(),
                      (unsigned long)registro.lostRecords());
    }
        g_paso = 4;
        break;
    case 4:
        if (Serial.available() && Serial.read() == 'r')
        {
            g_tam = 2;
            llenar();
            empezar();
            Serial.println("SD | RETIRAR | pedido en curso");
            g_paso = guardar.write(JWPLC_SD, "/p_ped.bin", g_datos, TAMANOS[2]) ? 5 : 98;
        }
        break;
    case 5:
        if (!guardar.done()) break;
        informe("PEDIDO", guardar.errorString(), guardar.ok(), -1);
        g_paso = 4;
        break;
    case 98:
        Serial.printf("SD | ERROR | %s / %s\n", guardar.errorString(), leer.errorString());
        g_paso = 4;
        break;
    default:
        break;
    }
}
