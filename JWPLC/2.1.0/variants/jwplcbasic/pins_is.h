#ifndef JWPLC_BASIC_PINS_IS_H
#define JWPLC_BASIC_PINS_IS_H
/**
 * Este archivo define los pines de entrada/salida extendidos para JWPLC Basic,
 * aprovechando el TCA6424A para expandir I/O.
 *
 * Para compilar estas definiciones, en boards.txt usamos:
 *    jwplcbasic.build.defines=-DJWPLC_BASIC
 */

#if defined(JWPLC_BASIC)

// Entradas digitales expandidas (TCA6424A)
static const uint16_t I0_0 = 0x2207; ///< Entrada digital 0 (borne I0.0): digitalRead(I0_0).
static const uint16_t I0_1 = 0x2206; ///< Entrada digital 1 (borne I0.1): digitalRead(I0_1).
static const uint16_t I0_2 = 0x2205; ///< Entrada digital 2 (borne I0.2): digitalRead(I0_2).
static const uint16_t I0_3 = 0x2204; ///< Entrada digital 3 (borne I0.3): digitalRead(I0_3).
static const uint16_t I0_4 = 0x2203; ///< Entrada digital 4 (borne I0.4): digitalRead(I0_4).
static const uint16_t I0_5 = 0x2202; ///< Entrada digital 5 (borne I0.5): digitalRead(I0_5).
static const uint16_t I0_6 = 0x2201; ///< Entrada digital 6 (borne I0.6): digitalRead(I0_6).
static const uint16_t I0_7 = 0x2200; ///< Entrada digital 7 (borne I0.7): digitalRead(I0_7).

static const uint8_t I0_COUNT = 8; ///< Cantidad de entradas digitales (8).
/// Las 8 entradas en orden, para recorrerlas: digitalRead(I0_X[i]) con i de 0 a 7.
static const uint16_t I0_X[8] = {
    I0_0, I0_1, I0_2, I0_3,
    I0_4, I0_5, I0_6, I0_7
};

// Salidas digitales tipo relé (TCA6424A)
static const uint16_t Q0_0 = 0x2208; ///< Salida a relé 0 (borne Q0.0): digitalWrite(Q0_0, HIGH).
static const uint16_t Q0_1 = 0x2209; ///< Salida a relé 1 (borne Q0.1): digitalWrite(Q0_1, HIGH).
static const uint16_t Q0_2 = 0x220A; ///< Salida a relé 2 (borne Q0.2): digitalWrite(Q0_2, HIGH).
static const uint16_t Q0_3 = 0x220B; ///< Salida a relé 3 (borne Q0.3): digitalWrite(Q0_3, HIGH).
static const uint16_t Q0_4 = 0x220C; ///< Salida a relé 4 (borne Q0.4): digitalWrite(Q0_4, HIGH).
static const uint16_t Q0_5 = 0x220D; ///< Salida a relé 5 (borne Q0.5): digitalWrite(Q0_5, HIGH).
static const uint16_t Q0_6 = 0x220E; ///< Salida a relé 6 (borne Q0.6): digitalWrite(Q0_6, HIGH).
static const uint16_t Q0_7 = 0x220F; ///< Salida a relé 7 (borne Q0.7): digitalWrite(Q0_7, HIGH).

static const uint8_t Q0_COUNT = 8; ///< Cantidad de salidas a relé (8).
/// Las 8 salidas en orden, para recorrerlas: digitalWrite(Q0_X[i], LOW) con i de 0 a 7.
static const uint16_t Q0_X[8] = {
    Q0_0, Q0_1, Q0_2, Q0_3,
    Q0_4, Q0_5, Q0_6, Q0_7
};

// ADC / referencias internas
static const uint16_t I_VP = 36;
static const uint16_t I_VN = 39;

// Habilitación del expansor
static const uint16_t EN_IO = 27; ///< Uso interno: GPIO27 habilita los relés y lo maneja el core. No usar en el sketch.

#endif // JWPLC_BASIC

#endif // JWPLC_BASIC_PINS_IS_H