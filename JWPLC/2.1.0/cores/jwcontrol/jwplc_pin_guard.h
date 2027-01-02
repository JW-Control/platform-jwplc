#pragma once
// Pines internos de la JWPLC Basic v3 (A22-15). En la v3 todos los GPIO del ESP32-S3 (0..48) son de la placa: pantalla, FRAM,
// W5500, microSD, botonera, buzzer, I2C, RS-485, JW-Bus, USB, flash y habilitación de relés. El sketch usa I0_x, Q0_x y AI0_x
// y los objetos del package; un GPIO por su número no se acepta:
//   - pinMode/digitalWrite/digitalRead/analogRead/ledc... con un número constante: error al compilar (Arduino.h).
//   - lo mismo con una variable, desde una librería ajena o por otra función del core: se ignora con un aviso por el puerto serie.
// Las librerías del package pasan por jwplc_pinMask() (Arduino.h), que da a cada una solo sus pines. Los drivers (UART, I2C, SPI,
// SDMMC, LEDC) solo aceptan los pines que la placa tiene cableados para ese uso, los pida quien los pida.
// No cubre el acceso directo a ESP-IDF (gpio_set_level...) ni a registros.

#include <stdint.h>
#include <stdbool.h>
#include "esp32-hal-periman.h"

#if defined(JWPLC_BASIC_V3)
#define JWPLC_GPIO_COUNT 49 // GPIO0..GPIO48

#ifdef __cplusplus
extern "C" {
#endif

// Avisa una vez por pin y devuelve siempre false.
bool jwplcPinReject(int pin, const char *fn);
// true si la placa tiene ese pin cableado para ese uso (num: número de UART, I2C o SPI). Con pin < 0 (sin cambio), true.
bool jwplcBusPinAllowed(int pin, peripheral_bus_type_t type, int num, const char *fn);

#ifdef __cplusplus
}
#endif

#define JWPLC_BUS_PIN_CHECK(pin, type, num, fn, ret)  \
  do {                                                \
    if (!jwplcBusPinAllowed((pin), (type), (num), fn)) \
      return ret;                                     \
  } while (0)
#define JWPLC_PIN_REJECT(pin, fn, ret)                 \
  do {                                                 \
    if (!jwplcPinReject((pin), fn))                    \
      return ret;                                      \
  } while (0)
#else
#define JWPLC_BUS_PIN_CHECK(pin, type, num, fn, ret) do { } while (0)
#define JWPLC_PIN_REJECT(pin, fn, ret) do { } while (0)
#endif
