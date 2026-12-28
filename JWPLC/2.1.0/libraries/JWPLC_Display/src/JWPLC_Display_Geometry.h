#ifndef JWPLC_DISPLAY_GEOMETRY_H
#define JWPLC_DISPLAY_GEOMETRY_H

// Tamaño de la TFT apaisada según la placa.
// JWPLC Basic v2: ST7789 de 1,9" a 320x170. JWPLC Basic v3: ST7789 de 2" a 320x240 (A22).
#define JWPLC_DISPLAY_W 320
#if defined(JWPLC_BASIC_V3)
#define JWPLC_DISPLAY_H 240
#else
#define JWPLC_DISPLAY_H 170
#endif

#endif // JWPLC_DISPLAY_GEOMETRY_H
