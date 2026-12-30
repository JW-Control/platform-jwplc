// Banco del modo seguro de la JWPLC Basic v3 (docs/v2.1.0-alpha.22/A22_11_MODO_SEGURO_20261230.md).
// Por el monitor serie (115200), una letra y Enter:
//   d  delay(20000): loop() espera 20 s cediendo           -> NO debe reiniciar
//   w  gira 3 s sin ceder                                  -> NO debe reiniciar (límite 5 s)
//   b  gira para siempre sin ceder (bucle mal hecho)       -> reinicia a los ~5 s («loop() trabado»)
//   c  falla de memoria (puntero nulo)                     -> reinicia al instante (pánico)
//   r  ESP.restart()                                       -> reinicia, pero NO cuenta como caída
// Tres caídas seguidas (b o c, sin esperar 60 s entre ellas) -> arranca la recuperación en Programas.
#include <Arduino.h>
#include "esp_system.h"

extern "C" uint8_t jwplcSafeModeFalls(void);

static const char *motivo(esp_reset_reason_t r)
{
    switch (r)
    {
    case ESP_RST_POWERON: return "encendido";
    case ESP_RST_SW: return "por software";
    case ESP_RST_PANIC: return "panico";
    case ESP_RST_INT_WDT: return "watchdog de interrupciones";
    case ESP_RST_TASK_WDT: return "watchdog de tareas";
    case ESP_RST_WDT: return "otro watchdog";
    case ESP_RST_BROWNOUT: return "baja tension";
    default: return "otro";
    }
}

void setup()
{
    Serial.begin(115200);
    delay(1500);
    Serial.printf("\nModo seguro: arranque por %s, caidas seguidas %u de 3\n", motivo(esp_reset_reason()),
                  jwplcSafeModeFalls());
    Serial.println("Comandos: d, w, b, c, r");
}

void loop()
{
    if (!Serial.available())
    {
        delay(10);
        return;
    }
    const char c = (char)Serial.read();
    if (c == 'd')
    {
        Serial.println("delay(20000)...");
        delay(20000);
        Serial.println("OK: sigue vivo");
    }
    else if (c == 'w')
    {
        Serial.println("3 s sin ceder...");
        const uint32_t t = millis();
        while (millis() - t < 3000)
        {
        }
        Serial.println("OK: sigue vivo");
    }
    else if (c == 'b')
    {
        Serial.println("bucle sin fin: debe reiniciar en ~5 s");
        Serial.flush();
        volatile uint32_t n = 0;
        for (;;)
            ++n;
    }
    else if (c == 'c')
    {
        Serial.println("puntero nulo: reinicia ya");
        Serial.flush();
        volatile uint32_t *p = nullptr;
        *p = 1;
    }
    else if (c == 'r')
    {
        Serial.println("ESP.restart(): no cuenta como caida");
        Serial.flush();
        ESP.restart();
    }
}
