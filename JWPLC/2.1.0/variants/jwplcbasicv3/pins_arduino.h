#ifndef Pins_Arduino_h
#define Pins_Arduino_h

// JWPLC Basic v3 (ESP32-S3-WROOM-1U-N16R2). Pines tomados de ALTIUM/v3.0.0/PCB_Top (28/12/2026).
// Carga y Serial por el USB nativo (IO19/IO20). Sin LED ni RGB integrado.

#include <stdint.h>
#include "soc/soc_caps.h"
#include "pins_is.h"  // E/S del TCA6424A (I0_x / Q0_x) y pines propios del JWPLC Basic v3

#define USB_VID 0x303a
#define USB_PID 0x1001

// UART0 sin uso en la v3: IO43/IO44 quedan reservados para el JW-Bus (UART1 por matriz GPIO).
static const uint8_t TX = 43;
static const uint8_t RX = 44;

// I2C interno (RTC DS3232, TCA6424A y ADS1115 de la Bottom)
static const uint8_t SDA = 8;
static const uint8_t SCL = 9;

// SPI por defecto (objeto SPI) = bus del W5500. La TFT y la FRAM van en su propio bus SPI3
// (JWPLC_SPI_PANEL: MOSI 40, MISO 35, SCK 41; FRAM CS 36, TFT CS 37).
static const uint8_t SS = 14;
static const uint8_t MOSI = 11;
static const uint8_t MISO = 12;
static const uint8_t SCK = 13;

// Pines por defecto de las UART: los del S3 (UART1 15/16 y UART2 19/20) chocan con el W5500 y con el USB.
// Serial1 = JW-Bus (IO44 RX / IO43 TX) y Serial2 = RS-485 (IO47 RX / IO48 TX).
#define RX1 (gpio_num_t)44
#define TX1 (gpio_num_t)43
#define RX2 (gpio_num_t)47
#define TX2 (gpio_num_t)48

#endif /* Pins_Arduino_h */
