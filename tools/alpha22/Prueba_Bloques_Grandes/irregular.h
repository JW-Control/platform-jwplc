// Programas irregulares: tipos mezclados, cadenas largas, temporizadores y contadores. Cada motor se mide solo.
#pragma once
#include <Arduino.h>

bool irregularPaso(uint8_t in, uint32_t ms); // una pasada por loop(); false al terminar
