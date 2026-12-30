/*
  Prueba_V3_USB_Respuestas (JWPLC Basic v3): ¿se queda alguna respuesta retenida en el USB?

  usb_respuestas.py manda miles de órdenes cortas y mide cuáles no reciben respuesta hasta que la placa escribe otra
  cosa. No usa WiFi, red ni microSD y no mueve salidas. Escribe en la NVS («usbpru») 1 de cada 20 órdenes de la segunda
  mitad: unas 150 escrituras por corrida.

  Órdenes, una por línea:
    P<n>     responde «R<n>» una sola vez
    N<n>     igual, pero antes escribe en la NVS (la flash queda ocupada)
    Z        responde «Z»: empuja lo que estuviera retenido
    CUENTAS  «CUENTAS | avisos | cortes»: veces que el core recuperó una respuesta que antes se quedaba (-1: core viejo)
*/
#include <Preferences.h>

extern "C" {
extern volatile uint32_t jwplcUsbAvisos __attribute__((weak));
extern volatile uint32_t jwplcUsbCortes __attribute__((weak));
}

static Preferences g_nvs;
static char g_linea[24];
static uint8_t g_largo = 0;

static void orden()
{
    if (g_linea[0] == 'P') { g_linea[0] = 'R'; Serial.println(g_linea); }
    else if (g_linea[0] == 'N')
    {
        g_nvs.putUInt("n", (uint32_t)atol(g_linea + 1));
        g_linea[0] = 'R';
        Serial.println(g_linea);
    }
    else if (strcmp(g_linea, "CUENTAS") == 0)
        Serial.printf("CUENTAS | %ld | %ld\n", &jwplcUsbAvisos ? (long)jwplcUsbAvisos : -1L,
                      &jwplcUsbCortes ? (long)jwplcUsbCortes : -1L);
    else Serial.println("Z");
}

void setup()
{
    Serial.begin(115200);
    g_nvs.begin("usbpru", false);
}

void loop()
{
    while (Serial.available() > 0)
    {
        const char ch = (char)Serial.read();
        if (ch == '\n') { g_linea[g_largo] = 0; g_largo = 0; orden(); }
        else if (ch != '\r' && g_largo < sizeof(g_linea) - 1) g_linea[g_largo++] = ch;
    }
}
