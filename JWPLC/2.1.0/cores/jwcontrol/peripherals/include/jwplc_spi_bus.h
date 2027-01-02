#ifndef JWCONTROL_JWPLC_SPI_BUS_H
#define JWCONTROL_JWPLC_SPI_BUS_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

// =====================================================
// Pines SPI compartidos JWPLC Basic
// =====================================================
#if defined(JWPLC_BASIC_V3)
// JWPLC Basic v3 (ESP32-S3): dos buses SPI y microSD por SDMMC.
// JWPLC_SPI_* = bus del W5500 (objeto SPI global, FSPI).
#define JWPLC_SPI_MOSI 11
#define JWPLC_SPI_MISO 12
#define JWPLC_SPI_SCK  13
#define JWPLC_ETH_CS   14

// Bus de la TFT y la FRAM (objeto JWPLC_SPI_PANEL, HSPI/SPI3).
#define JWPLC_PANEL_SPI_MOSI 40
#define JWPLC_PANEL_SPI_MISO 35
#define JWPLC_PANEL_SPI_SCK  41
#define JWPLC_TFT_CS   37
#define JWPLC_TFT_DC   38
#define JWPLC_TFT_RST  39
#define JWPLC_TFT_BL   45   // TFT-PWM (pin de arranque: en bajo al encender)
#define JWPLC_FRAM_CS  36

// microSD por SDMMC de 1 bit (no usa SPI).
#define JWPLC_SD_MMC_CLK  16
#define JWPLC_SD_MMC_CMD  17
#define JWPLC_SD_MMC_D0   18
#else
#define JWPLC_SPI_MOSI 23
#define JWPLC_SPI_MISO 19
#define JWPLC_SPI_SCK  18

#define JWPLC_TFT_CS   33
#define JWPLC_TFT_DC   25
#define JWPLC_TFT_RST  14

#define JWPLC_SD_CS    32
#define JWPLC_FRAM_CS  13
#define JWPLC_ETH_CS   5

// En la v2 la TFT y la FRAM comparten el único bus.
#define JWPLC_PANEL_SPI_MOSI JWPLC_SPI_MOSI
#define JWPLC_PANEL_SPI_MISO JWPLC_SPI_MISO
#define JWPLC_PANEL_SPI_SCK  JWPLC_SPI_SCK
#endif

// =====================================================
// Frecuencias SPI sugeridas
// =====================================================
// Estas constantes quedan disponibles para las librerías que sí usen SPI.h.
#define JWPLC_SPI_TFT_HZ   80000000UL
#define JWPLC_SPI_ETH_HZ   20000000UL
#ifndef JWPLC_SPI_SD_HZ
#define JWPLC_SPI_SD_HZ    20000000UL
#endif
#if defined(JWPLC_BASIC_V3)
#define JWPLC_SPI_FRAM_HZ  40000000UL // FM25V02A: tope de 40 MHz; probado en placa sin errores
#else
#define JWPLC_SPI_FRAM_HZ  10000000UL
#endif

// Inicialización base de pines CS y mutex.
// No llama a SPI.begin() porque este archivo pertenece al core.
bool jwplcSPI_begin(void);
bool jwplcSPI_isReady(void);

// Mutex general del bus SPI.
// timeoutMs = 0 no espera.
// timeoutMs = 0xFFFFFFFF espera indefinidamente.
bool jwplcSPI_acquire(uint32_t timeoutMs);
void jwplcSPI_release(void);

#if defined(JWPLC_BASIC_V3)
// v3: candado propio del bus de la TFT y la FRAM (JWPLC_SPI_PANEL). El de arriba queda solo para el W5500, así
// dibujar o escribir la FRAM no detiene la red.
bool jwplcPanelSPI_acquire(uint32_t timeoutMs);
void jwplcPanelSPI_release(void);
// Entre dos envios largos, con el candado suelto: deja pasar a quien este esperando el SPI3 (p. ej. la FRAM).
void jwplcPanelSPI_yield(void);
void jwplcPanelSPI_deselectAll(void);
#endif

// CS seguros. En la v3 cada función toca solo los CS de su bus: el otro puede estar en uso por otra tarea.
void jwplcSPI_deselectAll(void);
void jwplcSPI_prepareForTFT(void);

#ifdef __cplusplus
}
#endif

#endif // JWCONTROL_JWPLC_SPI_BUS_H