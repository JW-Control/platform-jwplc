#ifndef JWPLC_ANALOG_H
#define JWPLC_ANALOG_H

// Entradas analógicas de la JWPLC Basic v3: ADS1115 aislado (ISO1540) en la Bottom, I2C 0x48.
// Hoja AI_Cuad (ALTIUM v3.0.0): 4 canales 0–12,3 V (divisor 100k/20k, PGA ±2,048 V);
// 4–20 mA con shunt externo de 500 Ω (20 mA = 10 V).
//
// AI0_0..AI0_3 = AIN0..AIN3 del ADS1115 = bornes AI_A1, AI_B1, AI_A2, AI_B2 (pines 5, 4, 3, 2 del borne AI).
//
// El core convierte en segundo plano (jwplcSystemTask, un canal cada 5 ms a 250 SPS) y publica el promedio de
// cada canal cada 100 ms. analogRead(AI0_x) devuelve la escala tipo S7-1200: 0 = 0 V, 27648 = 10 V
// (= 20 mA con 500 Ω), tope 32767. analogReadMilliVolts(AI0_x) devuelve la tensión del borne en mV.

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JWPLC_AI_CHANNELS 4
#define JWPLC_AI_PIN_BASE 0x4800u  // 0x48 = dirección I2C del ADS1115; byte bajo = canal

static inline bool jwplc_isAnalogPinValue(uint16_t pin)
{
    return (pin & 0xFF00u) == JWPLC_AI_PIN_BASE && (pin & 0x00FFu) < JWPLC_AI_CHANNELS;
}

// Servicio del core (jwplcSystemTask). No bloquea: como máximo una lectura y un arranque de conversión I2C.
void jwplcAnalogTick(void);

bool     jwplcAnalogPresent(void);           // el ADS1115 respondió (Bottom v3 conectada)
bool     jwplcAnalogValid(uint8_t channel);  // ya hay un promedio publicado del canal
int32_t  jwplcAnalogMilliVolts(uint8_t channel);
uint16_t jwplcAnalogS7(uint8_t channel);     // 0..32767, 27648 = 10 V

// Wrappers de analogRead()/analogReadMilliVolts() (Arduino.h): AI0_x va al ADS1115 y cualquier otro pin al ADC
// del ESP32-S3.
uint16_t jwplc_analogRead(uint16_t pin);
uint32_t jwplc_analogReadMilliVolts(uint16_t pin);

#ifdef __cplusplus
}
#endif

#endif // JWPLC_ANALOG_H
