// Banco del modo seguro de la JWPLC Basic v3 (docs/v2.1.0-alpha.22/A22_11_MODO_SEGURO_20261230.md).
// Herramientas > «Vigilante de loop() y loop1()» en 5 s (de fábrica). Por el monitor serie (115200), una letra y Enter:
//   d  delay(20000) con Modbus RTU iniciado: loop() espera
//      20 s cediendo (delay atiende el RTU)                -> NO debe reiniciar
//   e  8 s de while con delay(1) (como un connect())       -> NO debe reiniciar
//   i  8 s de while leyendo I0_0 sin delay (como el Laundry) -> NO debe reiniciar (leer entradas = esperar)
//   a  8 s de while (!Serial.available()) sin delay        -> NO debe reiniciar (mirar el Serial = esperar)
//   w  gira 3 s sin ceder                                  -> NO debe reiniciar (límite 5 s)
//   b  gira para siempre sin ceder (bucle mal hecho)       -> reinicia a los ~5 s («loop() trabado»)
//   l  loop1() gira para siempre sin ceder                 -> reinicia a los ~5 s («loop1() trabado»)
//   c  falla de memoria (puntero nulo)                     -> reinicia al instante (pánico)
//   r  ESP.restart()                                       -> reinicia, pero NO cuenta como caída
//   s  8 lecturas Modbus RTU Sync a esclavos que no existen,
//      1 s de espera cada una (8 s en una sola vuelta)     -> NO debe reiniciar (yield() cuenta como ceder)
// Tres caídas seguidas (b o c, sin esperar 60 s entre ellas) -> arranca la recuperación en Programas.
#include <Arduino.h>
#include "esp_system.h"
#include <JW_ModbusRTU.h>

JW_RS485 rs485(Serial2, JWPLC_RS485_RX_PIN, JWPLC_RS485_TX_PIN);
JW_ModbusRTU modbus(rs485);

extern "C" uint8_t jwplcSafeModeFalls(void);

static volatile bool trabarLoop1 = false;

void loop1()
{
    if (trabarLoop1)
    {
        volatile uint32_t n = 0;
        for (;;)
            ++n;
    }
    delay(10);
}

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
    rs485.setAutoDirection();
    modbus.setQueuedTxEnabled(false);
    modbus.begin(247, 115200, SERIAL_8N1);
    Serial.println("Comandos: d, e, i, a, w, b, l, c, r, s");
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
    else if (c == 'e')
    {
        Serial.println("8 s de while con delay(1)...");
        const uint32_t t = millis();
        while (millis() - t < 8000)
            delay(1);
        Serial.println("OK: sigue vivo");
    }
    else if (c == 'i')
    {
        Serial.println("8 s de while leyendo I0_0, sin delay...");
        const uint32_t t = millis();
        uint32_t n = 0;
        while (millis() - t < 8000)
            n += digitalRead(I0_0);
        Serial.printf("OK: sigue vivo (%lu)\n", (unsigned long)n);
    }
    else if (c == 'a')
    {
        Serial.println("8 s esperando el monitor con Serial.available(), sin delay (no escriba nada)...");
        const uint32_t t = millis();
        while (!Serial.available() && millis() - t < 8000)
        {
        }
        Serial.println("OK: sigue vivo");
    }
    else if (c == 'l')
    {
        Serial.println("loop1() sin fin: debe reiniciar en ~5 s");
        Serial.flush();
        trabarLoop1 = true;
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
    else if (c == 's')
    {
        Serial.println("8 lecturas Sync a esclavos 200..207 (no existen), 1 s cada una...");
        uint16_t v[2];
        const uint32_t t = millis();
        for (uint8_t id = 200; id < 208; ++id)
            modbus.readHoldingRegistersSync(id, 0, 2, v, 1000);
        Serial.printf("OK: sigue vivo tras %lu ms en una sola vuelta\n", (unsigned long)(millis() - t));
    }
    else if (c == 'r')
    {
        Serial.println("ESP.restart(): no cuenta como caida");
        Serial.flush();
        ESP.restart();
    }
}
