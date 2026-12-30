// JWPLC_TFT_Frame.h: búfer de pantalla en PSRAM con envío por DMA (JWPLC Basic v3, uso interno).
//
// No es API del sketch: se sigue dibujando con JWPLC_TFT, JWPLC_Display y JWPLC_UI.
//
// Cómo funciona:
//   1. Con el búfer activo, TFT_eSPI no toca el bus: sus escrituras se decodifican (CASET, RASET y RAMWR, igual
//      que el ST7789) y van a un búfer RGB565 de 320x240 en PSRAM (153 600 B).
//      Los rellenos y los caracteres se anotan en una lista en RAM interna y los dibuja la tarea «jwplcTFT».
//   2. Al soltar el candado de dibujo se despierta la tarea «jwplcTFT» (núcleo 0). Compara cada fila tocada con
//      una segunda copia, que guarda lo que el panel ya muestra, y arma rectángulos solo con lo que cambió.
//   3. Cada rectángulo se copia a un búfer de RAM interna (8 KB) y sale por GDMA a 80 MHz: 0,8 ms de bus como
//      máximo, con la CPU libre. Entre rectángulos se suelta el bus SPI3, que también usa la FRAM.
//
// El búfer intermedio evita que la PSRAM, compartida con la CPU, deje sin datos al SPI a 80 MHz.
// Sin PSRAM o sin memoria se dibuja directo, como en la v2. Si el DMA falla, se envía por la CPU.
#pragma once

#include <stdint.h>

#if defined(JWPLC_BASIC_V3)
#define JWPLC_TFT_HAS_FRAME 1

extern volatile bool jwplcFrameOn;

// Ganchos de TFT_eSPI (solo con jwplcFrameOn).
void jwplcFrameCommand(bool command);                                // DC: true = comando
void jwplcFrameWrite(uint32_t wireBits, uint8_t bits);               // bytes en el orden del cable, el bajo primero
void jwplcFrameBlock(uint16_t color, uint32_t len);
void jwplcFramePixels(const void *data, uint32_t len, bool hostOrder);
// Carácter con fondo, de w x h puntos y size píxeles por punto. bits queda en la flash: se dibuja después, en el otro núcleo.
// columns: 5 columnas de 8 puntos (GLCD); si no, filas de (w + 6) / 8 bytes (Font 2). false = no entra, dibujarlo directo.
bool jwplcFrameGlyph(int32_t x, int32_t y, uint16_t w, uint16_t h, uint8_t size, const uint8_t *bits, bool columns,
                     uint16_t color, uint16_t background);

// Activa el búfer. Se llama una vez, con el panel iniciado y en negro.
bool jwplcFrameStart(uint16_t width, uint16_t height);

// Candado de dibujo: protege el búfer, no el bus.
bool jwplcFrameLock(uint32_t timeoutMs);
void jwplcFrameUnlock(); // despierta el envío si algo cambió

// Pantalla pedida desde loop() que todavía no se dibujó: si loop() dibuja antes de que lo haga la tarea del sistema, se
// llama a esta función primero, así lo del programa queda encima. nullptr = nada pendiente.
void jwplcFrameSetPending(void (*draw)());

// Medidas para el banco.
struct JWPLC_FrameStats
{
    uint32_t rects;      // rectángulos enviados
    uint32_t drawn;      // píxeles dibujados en el búfer
    uint32_t pixels;     // píxeles enviados: lo que de verdad cambió, más lo que se junta en cada rectángulo
    uint32_t dmaErrors;  // envíos por DMA que no terminaron
    uint32_t underflows; // avisos de FIFO vacío del SPI (deben ser 0)
    uint32_t maxBusUs;   // mayor tiempo con el bus SPI3 tomado
    uint32_t maxCopyUs;  // mayor tiempo con el candado de dibujo tomado por el envío
    bool dma;            // true = GDMA, false = CPU
};
void jwplcFrameStats(JWPLC_FrameStats *out, bool reset);
// Espera a que no quede nada por enviar y devuelve una huella de lo dibujado (0 = no terminó en timeoutMs).
// different: píxeles que el envío dio por mostrados y no coinciden con lo dibujado; debe ser 0.
uint32_t jwplcFrameHash(uint32_t *different, uint32_t timeoutMs);
#endif
