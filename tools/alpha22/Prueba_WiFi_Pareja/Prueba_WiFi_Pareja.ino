/*
  Prueba_WiFi_Pareja (v2 y v3): la misma prueba de WiFi en dos placas, una por vez, con la misma red y PC.

  La red y la clave NO van en el programa: wifi_pareja.py las manda por el puerto serie desde la PC, se quedan en
  RAM hasta apagar y nunca se imprimen. Así el binario se compila en otro equipo sin conocer la clave.

  Órdenes por serie, una por línea:
    CONECTAR<tab>red<tab>clave   conecta con JWPLC_WiFi (configuración de fábrica) y dice cuánto tardó
    ESTADO                       vueltas por segundo y paro máximo de loop() desde la orden anterior, señal y memoria
    APAGAR                       corta el WiFi
  En la red: UDP 5005 devuelve cada paquete; TCP 5006 recibe («R») o envía («S») hasta que la PC cierre.
  Las dos cosas las atiende una tarea del núcleo 0. No mueve salidas y no usa Ethernet ni microSD.
*/
#include <JWPLC_WiFi.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_heap_caps.h>

static WiFiUDP g_udp;
static WiFiServer g_servidor(5006);
static volatile uint32_t g_ecos = 0, g_fallasEnvio = 0;
static uint8_t g_buf[1460];

static void eco()
{
    for (uint8_t i = 0; i < 8 && g_udp.parsePacket() > 0; i++)
    {
        const int r = g_udp.read(g_buf, sizeof g_buf);
        g_udp.beginPacket(g_udp.remoteIP(), g_udp.remotePort());
        g_udp.write(g_buf, r > 0 ? r : 0);
        if (g_udp.endPacket()) g_ecos = g_ecos + 1;
        else g_fallasEnvio = g_fallasEnvio + 1;
    }
}

static void caudal(WiFiClient &c)
{
    const uint32_t ini = millis();
    while (c.connected() && !c.available() && millis() - ini < 2000) vTaskDelay(1);
    const int modo = c.read();
    uint32_t ultimo = millis(), cede = millis();
    while (c.connected() && millis() - ultimo < 3000)
    {
        int n = 0;
        if (modo == 'S') n = c.write(g_buf, sizeof g_buf);
        else if (c.available()) n = c.read(g_buf, sizeof g_buf);
        if (n > 0) ultimo = millis();
        if (n <= 0 || millis() - cede > 50) { vTaskDelay(1); cede = millis(); } // deja correr a la tarea ociosa
    }
    c.stop();
}

static void tareaRed(void *)
{
    bool lista = false;
    for (;;)
    {
        const bool hay = JWPLC_WiFi.isReady();
        if (hay && !lista) { g_udp.begin(5005); g_servidor.begin(); g_servidor.setNoDelay(true); }
        if (!hay && lista) { g_udp.stop(); g_servidor.end(); }
        lista = hay;
        if (!lista) { vTaskDelay(pdMS_TO_TICKS(50)); continue; }
        eco();
        WiFiClient c = g_servidor.accept();
        if (c) caudal(c);
        vTaskDelay(1);
    }
}

static uint32_t g_n = 0, g_max = 0, g_prev = 0, g_ini = 0;
static char g_linea[128];
static uint8_t g_largo = 0;

static void reiniciarCuenta() { g_n = 0; g_max = 0; g_ini = g_prev = micros(); }

static void orden()
{
    if (strncmp(g_linea, "CONECTAR\t", 9) == 0)
    {
        char *red = g_linea + 9;
        char *clave = strchr(red, '\t');
        if (clave) *clave++ = 0;
        const uint32_t ini = millis();
        const bool ok = JWPLC_WiFi.connect(red, clave ? clave : "");
        while (ok && !JWPLC_WiFi.isReady() && millis() - ini < 30000) delay(1);
        if (JWPLC_WiFi.isReady())
            Serial.printf("PAREJA | CONECTADO | ip=%s | tardo=%lu ms | senal=%d dBm | canal=%d\n",
                          JWPLC_WiFi.localIP().toString().c_str(), (unsigned long)(millis() - ini),
                          (int)JWPLC_WiFi.rssi(), (int)WiFi.channel());
        else Serial.printf("PAREJA | SIN_RED | %s\n", JWPLC_WiFi.statusString());
    }
    else if (strcmp(g_linea, "ESTADO") == 0)
    {
        const float s = (micros() - g_ini) / 1000000.0f;
        Serial.printf("PAREJA | ESTADO | seg=%.1f | v/s=%.0f | max=%lu us | senal=%d dBm | ecos=%lu | fallasEnvio=%lu | "
                      "reconexiones=%lu | ram=%u\n", s, g_n / s, (unsigned long)g_max, (int)JWPLC_WiFi.rssi(),
                      (unsigned long)g_ecos, (unsigned long)g_fallasEnvio, (unsigned long)JWPLC_WiFi.reconnects(),
                      (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
        g_ecos = 0;
        g_fallasEnvio = 0;
    }
    else if (strcmp(g_linea, "APAGAR") == 0)
    {
        JWPLC_WiFi.disconnect();
        delay(500);
        Serial.println("PAREJA | APAGADO");
    }
    else Serial.println("PAREJA | ORDEN DESCONOCIDA"); // sin repetir el texto: podría traer la clave
    memset(g_linea, 0, sizeof g_linea);
    reiniciarCuenta();
}

void setup()
{
    Serial.begin(115200);
    WiFi.persistent(false); // la clave no se guarda en la NVS de la placa
    memset(g_buf, 0x55, sizeof g_buf);
    xTaskCreatePinnedToCore(tareaRed, "pareja", 6144, nullptr, 1, nullptr, 0);
    delay(1500);
    Serial.println("PAREJA | LISTA");
    reiniciarCuenta();
}

void loop()
{
    const uint32_t us = micros();
    if (us - g_prev > g_max) g_max = us - g_prev;
    g_prev = us;
    g_n++;
    if ((g_n & 63) != 0) return; // mirar el puerto serie en cada vuelta taparía la medida
    while (Serial.available() > 0)
    {
        const char ch = (char)Serial.read();
        if (ch == '\r') continue;
        if (ch == '\n') { g_linea[g_largo] = 0; g_largo = 0; orden(); break; }
        if (g_largo < sizeof(g_linea) - 1) g_linea[g_largo++] = ch;
    }
}
