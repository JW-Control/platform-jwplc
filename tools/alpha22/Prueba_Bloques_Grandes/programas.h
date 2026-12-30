// El mismo programa de 32 a 800 bloques en cinco versiones. Las salidas van en bits: una por grupo de 16 celdas.
#pragma once
#include <Arduino.h>

enum : uint8_t { V_BLOQUES, V_BLOQUES_PSRAM, V_LADDER, V_CPP, V_BLOQUES_ANTES, V_TOTAL };
extern const uint16_t TAMANOS[];
extern const uint8_t TAMANOS_TOTAL;
bool versionHay(uint8_t version, uint8_t t);
void programaIniciar(uint8_t t);
uint32_t programaCorrer(uint8_t t, uint8_t version, uint8_t in, uint32_t ms);
void programaMemoria();
