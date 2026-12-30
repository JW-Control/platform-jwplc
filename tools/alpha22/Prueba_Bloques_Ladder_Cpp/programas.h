// Los cinco programas en sus tres versiones (0 = bloques, 1 = Ladder, 2 = C++). Las salidas van en bits: bit 0 = Q1.
#pragma once
#include <Arduino.h>

uint8_t programaCantidad();
const char *programaNombre(uint8_t p);
bool programaTiene(uint8_t p, uint8_t version);
void programaIniciar(uint8_t p);
uint8_t programaEntradas(uint8_t p, uint32_t ms); // secuencia de prueba, igual para las tres versiones
uint32_t programaCorrer(uint8_t p, uint8_t version, uint8_t in, uint32_t ms);
bool programaIguales(uint8_t p, uint32_t a, uint32_t b); // CALCULO: decimales iguales hasta 0,001
