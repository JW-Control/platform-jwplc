/*
  Prueba_Pantalla_Datos (banco, JWPLC Basic v2 y v3)

  Cuanto le cuesta la pantalla a loop() en funcionamiento normal y al cambiar de vista, y que pasa si la red demora.
  Una pasada dura ~70 s y se repite. Con DHCP no hace falta tocar nada.

  Casos (10 s cada uno):
    QUIETA     pagina con 16 valores que no cambian: referencia
    16x500ms   cambian los 16 valores cada 500 ms
    16x250ms   cambian los 16 valores cada 250 ms
    16x100ms   cambian los 16 valores cada 100 ms
    PAGINA     cambio de pagina con setUserPage() cada 1 s
    ENTRAR     IDLE y enterUserUI() cada 1 s, pedido desde loop()
  Despues, RED_LENTA: tres conexiones de 2 s a una direccion que no responde, hechas dentro de loop(). Mientras,
  otra tarea cambia un valor cada 250 ms: si "envios" es cercano a 8 por espera, la pantalla sigue dibujando.

  Al final, RED_PEDIDO: la misma direccion, pero pedida con JWPLC_HTTP.get(). La espera ocurre en otra tarea: el paro
  maximo de loop() debe ser de pocos ms.

  Linea: DATOS | caso | vueltas por segundo | costo % frente a QUIETA | us de CPU por actualizacion | paro maximo us |
         vueltas > 1 ms | envios | pixeles

  Linea NUCLEOS: % de cada nucleo, por caso. n0 = todo lo que corre en el nucleo 0 (WiFi incluido); tft = la tarea de pantalla;
  sis = la tarea del sistema (nucleo 1, donde dibujaba todo antes). "extra0" = n0 menos lo que tenia en QUIETA.
  El sketch compila tambien con el package desde f1eb1fc8, para comparar versiones con la misma prueba.

  En la v2 no hay copia de la pantalla en PSRAM ni tarea «jwplcTFT»: envios, px, dibujados, dmaErr y tft salen en 0, y la
  pagina usa los mismos 16 valores con filas mas juntas (170 lineas de alto en vez de 240).

  Nucleo de la pantalla: 0 de fabrica; para comparar, compilar con -DJWPLC_TFT_FRAME_CORE=1.
  Buzzer: con -DPRUEBA_MEZCLA=1 suenan 4 notas mezcladas, muy bajo, durante todos los casos.
  WiFi: con prueba_wifi_cred.h (git lo ignora; PRUEBA_WIFI_RED y PRUEBA_WIFI_CLAVE), RED_LENTA va por WiFi y durante todos
  los casos hay un servidor de eco UDP en el puerto 5005. Solo en placas con la antena puesta.
*/
#include <JWPLC_TFT_Frame.h>
#include <JWPLC_Ethernet.h>
#include <Ticker.h>
#include <JWPLC_HTTP.h>
#include <JWPLC_Display_H3E1_Profile.h>
#include "dibujados.h"
// Tiempo de CPU acumulado por tarea, en us (va aqui arriba por los prototipos que genera Arduino; contador de FreeRTOS de 32 bits: basta con la resta).
struct Cpu { uint32_t us, libre0, tft, sis; };
#if __has_include("prueba_wifi_cred.h")
#include "prueba_wifi_cred.h"
#endif
#if defined(PRUEBA_WIFI_RED)
#include <JWPLC_WiFi.h>
#include <WiFi.h>
#include <WiFiUdp.h>
static WiFiUDP g_udp;
#endif

#ifndef JWPLC_TFT_FRAME_CORE
#define JWPLC_TFT_FRAME_CORE 0
#endif

// Con -DPRUEBA_PERFIL=1 se agrega de que esta hecho cada refresco (us por actualizacion, nucleo 1).
#ifndef PRUEBA_PERFIL
#define PRUEBA_PERFIL 0
#endif
#if PRUEBA_PERFIL
extern "C" bool jwplcH3E1ProfilerEnabled(void) { return true; }
#endif

static const uint32_t CASO_MS = 10000;
static const uint8_t N = 16;

#define CAMPO(id, x, y, nombre, pagina) \
    JWPLC_UIValueField(id, x, y, nombre, "", JWPLC_UIValueFormat(6, 1, false, false), pagina)

#if defined(JWPLC_BASIC_V3)
#define FILA(n) (25 + 25 * (n))
#else
#define FILA(n) (22 + 18 * (n))
#endif

static const JWPLC_UIField FIELDS[] = {
    CAMPO(1, 5, FILA(0), "T1", 0),   CAMPO(2, 5, FILA(1), "T2", 0),    CAMPO(3, 5, FILA(2), "T3", 0),    CAMPO(4, 5, FILA(3), "T4", 0),
    CAMPO(5, 5, FILA(4), "T5", 0),  CAMPO(6, 5, FILA(5), "T6", 0),   CAMPO(7, 5, FILA(6), "T7", 0),   CAMPO(8, 5, FILA(7), "T8", 0),
    CAMPO(9, 165, FILA(0), "P1", 0), CAMPO(10, 165, FILA(1), "P2", 0), CAMPO(11, 165, FILA(2), "P3", 0), CAMPO(12, 165, FILA(3), "P4", 0),
    CAMPO(13, 165, FILA(4), "P5", 0), CAMPO(14, 165, FILA(5), "P6", 0), CAMPO(15, 165, FILA(6), "P7", 0), CAMPO(16, 165, FILA(7), "P8", 0),
    CAMPO(17, 5, 50, "A1", 1),  CAMPO(18, 5, 100, "A2", 1),
    CAMPO(19, 20, 60, "Cuenta", 2)};

struct Caso { const char *nombre; uint32_t cadaMs; uint8_t que; }; // que: 0 nada, 1 valores, 2 pagina, 3 entrar
static const Caso CASOS[] = {{"QUIETA", 0, 0},   {"16x500ms", 500, 1}, {"16x250ms", 250, 1},
                             {"16x100ms", 100, 1}, {"PAGINA", 1000, 2},  {"ENTRAR", 1000, 3}};
static const uint8_t NUM_CASOS = sizeof(CASOS) / sizeof(CASOS[0]);

static uint8_t g_caso = 0;
static bool g_midiendo = false;
static uint32_t g_inicio, g_previo, g_vueltas, g_max, g_mas1, g_cambios, g_ultimo;
static uint32_t g_n = 0;
static float g_base = 0; // vueltas por segundo de QUIETA
static uint32_t g_eco = 0;

static Cpu g_cpu;
static float g_n0Quieta = 0;

static uint32_t tiempoDe(TaskHandle_t t)
{
#if defined(JWSIM)
    (void)t;
    return 0;
#else
    TaskStatus_t e = {};
    if (t != nullptr) vTaskGetInfo(t, &e, pdFALSE, eRunning);
    return (uint32_t)e.ulRunTimeCounter;
#endif
}

static Cpu leerCpu()
{
    Cpu c = {};
#if !defined(JWSIM)
    static TaskHandle_t tft = nullptr, sis = nullptr;
    if (tft == nullptr) tft = xTaskGetHandle("jwplcTFT");
    if (sis == nullptr) sis = xTaskGetHandle("jwplcSystemTask");
    c.us = micros();
    c.libre0 = tiempoDe(xTaskGetIdleTaskHandleForCore(0));
    c.tft = tiempoDe(tft);
    c.sis = tiempoDe(sis);
#endif
    return c;
}

static void informeNucleos()
{
    const Cpu c = leerCpu();
    const float t = (float)(uint32_t)(c.us - g_cpu.us) / 100.0f;
    if (t <= 0) return;
    const float n0 = 100.0f - (uint32_t)(c.libre0 - g_cpu.libre0) / t;
    if (g_caso == 0) g_n0Quieta = n0;
    Serial.printf("NUCLEOS | %-8s | n0=%.2f%% extra0=%.2f%% | tft=%.2f%% (nucleo %d) | sis=%.2f%% (nucleo 1)\n", CASOS[g_caso].nombre,
                  n0, n0 - g_n0Quieta, (uint32_t)(c.tft - g_cpu.tft) / t, (int)JWPLC_TFT_FRAME_CORE,
                  (uint32_t)(c.sis - g_cpu.sis) / t);
}

static void ponerValores()
{
    g_n++;
    for (uint8_t i = 0; i < N; i++) JWPLC_Display.setValue(i + 1, (float)((g_n * 37 + i * 101) % 9999) / 10.0f);
}

static void empezar()
{
    JWPLC_Display.setUserPage(0);
    JWPLC_Display.enterUserUI();
    g_midiendo = false;
    g_inicio = millis();
}

static void informe(uint32_t ms)
{
    JWPLC_FrameStats s;
    jwplcFrameStats(&s, true);
    const float porSeg = g_vueltas * 1000.0f / ms;
    if (g_caso == 0) g_base = porSeg;
    const float costo = g_base > 0 ? 100.0f * (1.0f - porSeg / g_base) : 0;
    const float us = g_cambios ? costo / 100.0f * ms * 1000.0f / g_cambios : 0;
    Serial.printf("DATOS | %-8s | v/s=%.0f | costo=%.2f%% | us/act=%.0f | max=%lu us | >1ms=%lu | envios=%lu | px=%lu dibujados=%lu"
                  " | act=%lu eco=%lu dmaErr=%lu\n",
                  CASOS[g_caso].nombre, porSeg, costo, us, (unsigned long)g_max, (unsigned long)g_mas1, (unsigned long)s.rects,
                  (unsigned long)s.pixels, dibujados(s, 0), (unsigned long)g_cambios, (unsigned long)g_eco, (unsigned long)s.dmaErrors);
    g_eco = 0;
    informeNucleos();
#if PRUEBA_PERFIL
    if (g_cambios && CASOS[g_caso].que == 1)
    {
        static JWPLCH3E1Stats p;
        jwplcH3E1Snapshot(&p);
        uint32_t limpiar = 0, alinear = 0, escribir = 0;
        for (const JWPLCH3E1FieldStats &f : p.fields)
        {
            limpiar += f.clear_total_us;
            alinear += f.align_total_us;
            escribir += f.print_total_us;
        }
        Serial.printf("PERFIL | %-8s | refresco=%lu dibujar=%lu limpiar=%lu alinear=%lu escribir=%lu esperar=%lu soltar=%lu"
                      " | pasadas=%lu dibujados=%lu\n",
                      CASOS[g_caso].nombre, (unsigned long)(p.refresh_total.total_us / g_cambios),
                      (unsigned long)(p.draw_dirty.total_us / g_cambios), (unsigned long)(limpiar / g_cambios),
                      (unsigned long)(alinear / g_cambios), (unsigned long)(escribir / g_cambios),
                      (unsigned long)(p.spi_wait.total_us / g_cambios), (unsigned long)(p.release_bus.total_us / g_cambios),
                      (unsigned long)p.refresh_total.calls, dibujados(s, 0) / g_cambios);
    }
#endif
}

static Ticker g_reloj;
static volatile uint32_t g_cuenta = 0;
static void contar() { JWPLC_Display.setValue(19, (float)++g_cuenta); }

static void redLenta()
{
    g_reloj.attach_ms(250, contar);
    JWPLC_Display.setUserPage(2);
    delay(1500);
    for (uint8_t i = 0; i < 3; i++)
    {
        JWPLC_FrameStats s;
        jwplcFrameStats(&s, true);
        const uint32_t t0 = millis();
#if defined(PRUEBA_WIFI_RED)
        WiFiClient cliente;
        const bool ok = cliente.connect(IPAddress(10, 255, 255, 1), 81, 2000);
        const char *red = "wifi";
#else
        EthernetClient cliente;
        cliente.setConnectionTimeout(2000);
        const bool ok = cliente.connect(IPAddress(10, 255, 255, 1), 81);
        const char *red = "eth";
#endif
        const uint32_t dt = millis() - t0;
        cliente.stop();
        jwplcFrameStats(&s, true);
        Serial.printf("DATOS | RED_LENTA %s | conecto=%d | loop detenido=%lu ms | envios=%lu | px=%lu\n", red, ok,
                      (unsigned long)dt, (unsigned long)s.rects, (unsigned long)s.pixels);
    }

    JWPLC_HTTP.setTimeout(2000);
    const uint32_t t0 = millis();
    uint32_t previo = micros(), peor = 0, vueltas = 0;
    const bool pedido = JWPLC_HTTP.get("http://10.255.255.1:81/");
    while (pedido && !JWPLC_HTTP.done() && millis() - t0 < 15000)
    {
        const uint32_t ahora = micros();
        if (ahora - previo > peor) peor = ahora - previo;
        previo = ahora;
        vueltas++;
    }
    JWPLC_FrameStats s;
    jwplcFrameStats(&s, true);
    Serial.printf("DATOS | RED_PEDIDO | pedido=%d codigo=%d | termino en %lu ms | max=%lu us | vueltas=%lu | envios=%lu\n",
                  pedido, JWPLC_HTTP.code(), (unsigned long)(millis() - t0), (unsigned long)peor, (unsigned long)vueltas,
                  (unsigned long)s.rects);
    g_reloj.detach();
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
    delay(8000);
#if defined(PRUEBA_WIFI_RED)
    g_udp.begin(5005);
    Serial.printf("DATOS | WiFi %s\n", WiFi.localIP().toString().c_str());
#endif
    Serial.printf("DATOS | pantalla en el nucleo %d\n", (int)JWPLC_TFT_FRAME_CORE);
#if PRUEBA_MEZCLA
    JWPLC_Buzzer.setVolume(1);
    JWPLC_Buzzer.setMode(JWPLC_BUZZER_MIX);
    Serial.println("DATOS | mezcla del buzzer sonando");
#endif
    empezar();
}

void loop()
{
#if PRUEBA_MEZCLA
    static uint32_t acorde = 0;
    if (acorde == 0 || millis() - acorde >= 20000)
    {
        acorde = millis();
        JWPLC_Buzzer.chord(30000, 262, 330, 392, 523);
    }
#endif
    const uint32_t us = micros();
    const uint32_t d = us - g_previo;
    g_previo = us;
    g_vueltas++;
    if (d > g_max) g_max = d;
    if (d > 1000) g_mas1++;

    const uint32_t ms = millis();
#if defined(PRUEBA_WIFI_RED)
    static uint32_t eco = 0;
    if (ms != eco)
    {
        eco = ms;
        const int n = g_udp.parsePacket();
        if (n > 0)
        {
            static uint8_t b[1024];
            const int r = g_udp.read(b, sizeof(b));
            g_udp.beginPacket(g_udp.remoteIP(), g_udp.remotePort());
            g_udp.write(b, r);
            g_udp.endPacket();
            g_eco++;
        }
    }
#endif

    // El primer segundo de cada caso no cuenta: ahi se dibuja la pagina.
    if (!g_midiendo)
    {
        if (ms - g_inicio >= 1000)
        {
            g_midiendo = true;
            g_inicio = g_ultimo = ms;
            JWPLC_FrameStats s;
            jwplcFrameStats(&s, true);
#if PRUEBA_PERFIL
            jwplcH3E1Reset();
#endif
            g_vueltas = g_max = g_mas1 = g_cambios = 0;
            g_cpu = leerCpu();
            g_previo = micros();
        }
        return;
    }

    const Caso &c = CASOS[g_caso];
    if (c.que != 0 && ms - g_ultimo >= c.cadaMs)
    {
        g_ultimo = ms;
        g_cambios++;
        if (c.que == 1) ponerValores();
        else if (c.que == 2) JWPLC_Display.setUserPage(g_cambios & 1);
        else if (g_cambios & 1) JWPLC_Display.goIdle();
        else JWPLC_Display.enterUserUI();
    }

    if (ms - g_inicio >= CASO_MS)
    {
        informe(ms - g_inicio);
        g_caso++;
        if (g_caso == NUM_CASOS)
        {
            g_caso = 0;
            JWPLC_Display.enterUserUI();
            redLenta();
            Serial.println("DATOS | FIN");
        }
        empezar();
    }
}
