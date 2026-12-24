#pragma once
// Carga WiFi del banco (24/12), compartida por JWBusTest_Master (banco JWC17, pc/jwb_jwc17*.sh) y JWBusTest_OpenPLC
// (pc/jwb_openplc.sh, que copia los .h de JWBusTest_Master). Solo con JWB_WIFI=1.
// JWB_WIFI=1: carga WiFi en paralelo (matriz nucleo 0/1 x WiFi, 24/12). El maestro se conecta a la red de
// jwb_wifi_cred.h (lo generan pc/jwb_openplc.sh y pc/jwb_jwc17*.sh desde JWB_WIFI_SSID/JWB_WIFI_PASS; no va al repo) y devuelve por
// UDP 5005 cada paquete que le manda pc/jwb_wifi_carga.py. La tarea del eco va en el nucleo 0 con prioridad 1,
// como jwplc_wifi del package; el driver WiFi y lwIP ya estan en el nucleo 0 por sdkconfig.
#ifndef JWB_WIFI
#define JWB_WIFI 0
#endif
#if JWB_WIFI
#include <WiFi.h>
#include <WiFiUdp.h>
#include "jwb_wifi_cred.h"
namespace jwwifi
{
static WiFiUDP udp;
static volatile bool ready = false;
static volatile uint32_t echoed = 0, reconnects = 0;
static bool shown = false;

static void task(void *)
{
    static uint8_t buf[1472];
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.begin(JWB_WIFI_SSID, JWB_WIFI_PASS);
    bool up = false;
    for (;;)
    {
        if (WiFi.status() != WL_CONNECTED)
        {
            if (up)
            {
                up = false;
                ready = false;
                reconnects++;
                udp.stop();
            }
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (!up)
        {
            udp.begin(5005);
            up = true;
            ready = true;
        }
        const int n = udp.parsePacket();
        if (n > 0)
        {
            const int r = udp.read(buf, sizeof buf);
            udp.beginPacket(udp.remoteIP(), udp.remotePort());
            udp.write(buf, r > 0 ? r : 0);
            udp.endPacket();
            echoed++;
        }
        // Siempre cede 1 tick (hasta 1000 paquetes/s): con cola llena el eco no debe tapar a IDLE0 (24/12,
        // tx_c0p2w: el watchdog salto con jwb_wifi corriendo en la CPU 0).
        vTaskDelay(1);
    }
}

static void begin()
{
    xTaskCreatePinnedToCore(task, "jwb_wifi", 6144, nullptr, 1, nullptr, 0);
}

// Desde sketch_loop (las impresiones las hace loop(), como en el resto del banco).
static void report(bool final)
{
    if (ready && !shown)
    {
        shown = true;
        Serial.printf("WIFI | conectado IP=%s RSSI=%d dBm canal=%d | eco UDP en el puerto 5005\n",
                      WiFi.localIP().toString().c_str(), (int)WiFi.RSSI(), (int)WiFi.channel());
    }
    if (final)
        Serial.printf("WIFI FINAL | eco=%lu paquetes | reconexiones=%lu | RSSI=%d dBm\n", (unsigned long)echoed,
                      (unsigned long)reconnects, (int)WiFi.RSSI());
}
} // namespace jwwifi
#endif
