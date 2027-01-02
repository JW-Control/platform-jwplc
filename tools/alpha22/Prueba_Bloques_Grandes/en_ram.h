// Con 1, el código Ladder de 400 bloques (39 KB) se carga en la RAM interna en vez de leerse de la flash por la caché de
// instrucciones de 32 KB. Con 0 queda como sale del editor. Los demás tamaños no cambian y sirven de referencia.
#pragma once
#include <esp_attr.h>

#ifndef LADDER_400_EN_RAM
#define LADDER_400_EN_RAM 1
#endif

#if LADDER_400_EN_RAM
#define LADDER_400_ATTR IRAM_ATTR
#else
#define LADDER_400_ATTR
#endif
