#ifndef JWPLC_ANALOG_H
#define JWPLC_ANALOG_H

// Entradas analógicas de la JWPLC Basic v3: ADS1115 aislado (ISO1540) en la Bottom, I2C 0x48.
// Hoja AI_Cuad (ALTIUM v3.0.0): 4 canales 0–12,3 V (divisor 100k/20k); 4–20 mA con shunt externo
// (500 Ω por defecto, 20 mA = 10 V; con 250 Ω el PGA pasa a ±1,024 V).
//
// AI0_0..AI0_3 = AIN0..AIN3 del ADS1115 = bornes AI_A1, AI_B1, AI_A2, AI_B2 (pines 5, 4, 3, 2 del borne AI).
//
// El core convierte en segundo plano (jwplcSystemTask): un canal cada 5 ms a 250 SPS, o sea cada entrada se
// muestrea cada 20 ms. Cada muestra pasa por un promedio móvil (filtro por canal, como el S7-1200).
//
// Uso desde el sketch (solo «.»):
//   JWPLC_AI.modo(AI0_1, AI_4_20MA);  JWPLC_AI.shunt(AI0_1, 250);  JWPLC_AI.filtro(AI0_1, AI_FILTRO_MEDIO);
//   JWPLC_AI.escala(AI0_1, 0.0, 10.0);  JWPLC_AI.valor(AI0_1);  JWPLC_AI.falla(AI0_1);
// analogRead(AI0_x) = JWPLC_AI.leer(AI0_x) (escala S7, 27648 = 100 %) y analogReadMilliVolts(AI0_x) = mV del borne.

#include <stdint.h>
#include <stdbool.h>

#define JWPLC_AI_CHANNELS 4
#define JWPLC_AI_PIN_BASE 0x4800u  // 0x48 = dirección I2C del ADS1115; byte bajo = canal

// Modo de medida
#define AI_0_10V  0
#define AI_0_20MA 1
#define AI_4_20MA 2

// Filtro (promedio móvil de N muestras de 20 ms, como el alisado del S7-1200)
#define AI_FILTRO_NINGUNO 0  // 1 muestra
#define AI_FILTRO_DEBIL   1  // 4 muestras (~80 ms), por defecto
#define AI_FILTRO_MEDIO   2  // 16 muestras (~320 ms)
#define AI_FILTRO_FUERTE  3  // 32 muestras (~640 ms)

// Estado de la entrada
#define AI_OK            0
#define AI_SIN_MODULO    1  // no responde el ADS1115 (Bottom v3 ausente) o aún sin muestras
#define AI_LAZO_ABIERTO  2  // 4–20 mA por debajo de 3,8 mA (NE43): cable cortado o sin shunt
#define AI_SOBRERANGO    3  // > 20,5 mA (NE43) o tensión por encima de 11,76 V (S7 32511)

#ifdef __cplusplus
extern "C" {
#endif

static inline bool jwplc_isAnalogPinValue(uint16_t pin)
{
    return (pin & 0xFF00u) == JWPLC_AI_PIN_BASE && (pin & 0x00FFu) < JWPLC_AI_CHANNELS;
}

// Servicio del core (jwplcSystemTask). No bloquea: como máximo una lectura y un arranque de conversión I2C.
void jwplcAnalogTick(void);

// Wrappers de analogRead()/analogReadMilliVolts() (Arduino.h): AI0_x va al ADS1115 y cualquier otro pin al ADC
// del ESP32-S3.
uint16_t jwplc_analogRead(uint16_t pin);
uint32_t jwplc_analogReadMilliVolts(uint16_t pin);

#ifdef __cplusplus
}

class JWPLC_AIClass
{
public:
    // Configuración por entrada (AI0_0..AI0_3, o 0..3).
    void modo(uint16_t entrada, uint8_t modo);
    uint8_t modo(uint16_t entrada);        // modo configurado (AI_0_10V por defecto)
    void shunt(uint16_t entrada, uint16_t ohm);
    void filtro(uint16_t entrada, uint8_t filtro);
    void escala(uint16_t entrada, float minimo, float maximo);

    // Lecturas.
    long  leer(uint16_t entrada);          // escala S7: 0..27648 = 0..100 % del rango (hasta 32767)
    float valor(uint16_t entrada);         // en las unidades de escala() (por defecto 0..100 %)
    float voltios(uint16_t entrada);       // tensión en el borne
    float miliamperios(uint16_t entrada);  // corriente por el shunt
    long  milivoltios(uint16_t entrada);
    uint8_t falla(uint16_t entrada);       // AI_OK, AI_SIN_MODULO, AI_LAZO_ABIERTO, AI_SOBRERANGO
    bool  presente();                      // el ADS1115 responde
};

extern JWPLC_AIClass JWPLC_AI;
#endif

#endif // JWPLC_ANALOG_H
