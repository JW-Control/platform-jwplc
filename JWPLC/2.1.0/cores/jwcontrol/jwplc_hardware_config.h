#ifndef JWCONTROL_JWPLC_HARDWARE_CONFIG_H
#define JWCONTROL_JWPLC_HARDWARE_CONFIG_H

// =====================================================
// Configuración de hardware JWPLC
// =====================================================
// Estos flags permiten compilar el core para distintas variantes
// físicas del JWPLC Basic.
//
// Por defecto, todos los periféricos opcionales quedan habilitados.
// Luego boards.txt podrá sobrescribir estos valores con -D si una
// variante de placa no incluye algún periférico.
//
// Variante principal:
//   JWPLC Basic
//
// Variante económica/esencial propuesta:
//   JWPLC Basic Core
// =====================================================


// =====================================================
// JWPLC Basic v3 (ESP32-S3-WROOM-1U-N16R2), A22
// =====================================================
// Pines de ALTIUM/v3.0.0 (PCB_Top, PCB_Bottom, PCB_Buttons). Se fijan aquí, antes de
// los valores por defecto de la v2. El resto (E/S del TCA6424A) es igual a la v2.
#if defined(JWPLC_BASIC_V3)
#define JWPLC_BUZZER_PIN    7    // BUZZER -> MOSFET de la botonera (activo en alto)
#define JWPLC_BTN_ROW0_PIN  5    // DO1: BTN_LEFT, BTN_UP, BTN_RIGHT
#define JWPLC_BTN_ROW1_PIN  6    // DO2: BTN_ESC,  BTN_OK, BTN_DOWN
#define JWPLC_BTN_COL0_PIN  4    // DI1 (pull-down en la botonera)
#define JWPLC_BTN_COL1_PIN  2    // DI2
#define JWPLC_BTN_COL2_PIN  1    // DI3
#define JWPLC_SD_DETECT_PIN 3    // SD-DETECT (sin eFuse de JTAG)
#define JWPLC_SD_USES_SDMMC 1    // microSD por SDMMC 1 bit (CLK16, CMD17, D0 18)
#define JWPLC_SD_CS         255  // sin CS: la microSD de la v3 no va por SPI
#define JWPLC_ETH_INT_PIN   15
#define JWPLC_ETH_RST_PIN   10   // RESET del W5500: el core da un solo pulso al arrancar (peripherals_init).
                                 // No se pasa a JWPLC_Ethernet: este resetea en cada reintento (cada 5 s) y
                                 // mira el enlace a los 80 ms, antes de que el PHY negocie (~2 s).
#define JWPLC_RS485_RX_PIN  47   // UART2 -> THVD1426 (auto-dirección)
#define JWPLC_RS485_TX_PIN  48
#define JWPLC_I2C_SDA_PIN   8
#define JWPLC_I2C_SCL_PIN   9
#define JWPLC_TCA_RST_PIN   21
#define JWPLC_TCA_INT_PIN   42   // baja cuando cambia una entrada: despierta la tarea jwplcDI (jwplc_peripherals.cpp)
#ifndef JWPLC_I2C_HZ
#define JWPLC_I2C_HZ        400000  // TCA6424A, DS3232M y ADS1115 (por ISO1541) admiten 400 kHz
#endif
#define JWPLC_JWBUS_TX_PIN  43   // reservado: JW-Bus en UART1 (v3.1)
#define JWPLC_JWBUS_RX_PIN  44
#define JWPLC_HAS_ADS1115   1    // entradas analógicas de la Bottom v3 (I2C 0x48, aisladas)
#endif

#ifndef JWPLC_I2C_SDA_PIN
#define JWPLC_I2C_SDA_PIN 21
#endif

#ifndef JWPLC_I2C_SCL_PIN
#define JWPLC_I2C_SCL_PIN 22
#endif

#ifndef JWPLC_SD_USES_SDMMC
#define JWPLC_SD_USES_SDMMC 0
#endif

// =====================================================
// Real Time Clock
// =====================================================

#ifndef JWPLC_HAS_RTC
#define JWPLC_HAS_RTC 1
#endif


// =====================================================
// FRAM
// =====================================================

#ifndef JWPLC_HAS_FRAM
#define JWPLC_HAS_FRAM 1
#endif

#ifndef JWPLC_FRAM_SIZE_BYTES
#define JWPLC_FRAM_SIZE_BYTES 0
#endif

// =====================================================
// Buzzer (piezo pasivo, GPIO26 en JWPLC Basic v2)
// =====================================================
// Lo usa JWPLC_Buzzer (JWPLC_GlobalPeripherals). El pin se toma con LEDC sólo
// en el primer uso; si nadie usa el buzzer, el GPIO26 queda sin configurar.

#ifndef JWPLC_HAS_BUZZER
#define JWPLC_HAS_BUZZER 1
#endif

#ifndef JWPLC_BUZZER_PIN
#define JWPLC_BUZZER_PIN 26
#endif

// =====================================================
// Botonera (matriz 2 filas x 3 columnas, JWPLC Basic v2)
// =====================================================
// La escanea JWPLC_Buttons (JWPLC_GlobalPeripherals) desde el arranque.
//   fila 0: BTN_LEFT, BTN_UP, BTN_RIGHT
//   fila 1: BTN_ESC,  BTN_OK, BTN_DOWN
// Las columnas son GPIO sólo entrada (pull-up externo).

#ifndef JWPLC_BTN_ROW0_PIN
#define JWPLC_BTN_ROW0_PIN 12
#endif

#ifndef JWPLC_BTN_ROW1_PIN
#define JWPLC_BTN_ROW1_PIN 2
#endif

#ifndef JWPLC_BTN_COL0_PIN
#define JWPLC_BTN_COL0_PIN 35
#endif

#ifndef JWPLC_BTN_COL1_PIN
#define JWPLC_BTN_COL1_PIN 34
#endif

#ifndef JWPLC_BTN_COL2_PIN
#define JWPLC_BTN_COL2_PIN 36
#endif

#define JWPLC_BTN_ROWS 2
#define JWPLC_BTN_COLS 3

// =====================================================
// microSD
// =====================================================

#ifndef JWPLC_HAS_SD
#define JWPLC_HAS_SD 0
#endif

#ifndef JWPLC_SD_CS
#define JWPLC_SD_CS 32
#endif

#ifndef JWPLC_SD_DETECT_PIN
#define JWPLC_SD_DETECT_PIN 39
#endif

#ifndef JWPLC_SD_DETECT_ACTIVE_LOW
#define JWPLC_SD_DETECT_ACTIVE_LOW 1
#endif

#ifndef JWPLC_SPI_SD_HZ
#define JWPLC_SPI_SD_HZ 20000000UL
#endif

// =====================================================
// Ethernet
// =====================================================

#ifndef JWPLC_HAS_ETHERNET
#define JWPLC_HAS_ETHERNET 1
#endif

// INTn del W5500 está cableado al GPIO15 en JWPLC Basic v2.
// Es una línea activa en LOW reservada al runtime Ethernet; no forma parte
// de la API de E/S de usuario aunque el core ESP32 conserve aliases genéricos
// para GPIO15 por compatibilidad.
#ifndef JWPLC_ETH_INT_PIN
#define JWPLC_ETH_INT_PIN 15
#endif

// =====================================================
// RS-485
// =====================================================

#ifndef JWPLC_HAS_RS485
#if defined(JWPLC_BASIC) || defined(JWPLC_BASIC_CORE) || \
    defined(ARDUINO_JWPLCBASIC) || defined(ARDUINO_JWPLCBASICCORE) || \
    defined(ARDUINO_JWPLC_BASIC) || defined(ARDUINO_JWPLC_BASIC_CORE)
#define JWPLC_HAS_RS485 1
#else
#define JWPLC_HAS_RS485 0
#endif
#endif

#ifndef JWPLC_RS485_RX_PIN
#define JWPLC_RS485_RX_PIN 16
#endif

#ifndef JWPLC_RS485_TX_PIN
#define JWPLC_RS485_TX_PIN 17
#endif

// JWPLC Basic v2 usa MAX13487E con AutoDirection. Al estar habilitado,
// la UART puede encolar TX sin que el ESP32 tenga que gobernar DE/RE.
#ifndef JWPLC_RS485_AUTO_DIRECTION
#define JWPLC_RS485_AUTO_DIRECTION 1
#endif

// Buffer suficiente para encolar una ADU Modbus RTU maxima sin esperar
// fisicamente a que cada byte abandone la UART.
#ifndef JWPLC_RS485_TX_BUFFER_SIZE
#define JWPLC_RS485_TX_BUFFER_SIZE 512U
#endif

#endif // JWCONTROL_JWPLC_HARDWARE_CONFIG_H