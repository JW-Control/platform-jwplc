#pragma once
#if !defined(JWPLC_BASIC_V3)
// La v2 dibuja directo en la pantalla: no hay estadistica de envios.
struct JWPLC_FrameStats { uint32_t rects, pixels, dmaErrors; };
static void jwplcFrameStats(JWPLC_FrameStats *s, bool) { *s = {}; }
#endif
// "dibujados" no existe en las versiones anteriores a b9e8a0d3.
template <typename T> static auto dibujados(const T &s, int) -> decltype((unsigned long)s.drawn) { return s.drawn; }
template <typename T> static unsigned long dibujados(const T &, long) { return 0; }
