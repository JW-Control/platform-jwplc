#ifndef JWPLC_BASIC_PINS_IS_H
#define JWPLC_BASIC_PINS_IS_H
/**
 * JWPLC Basic v3 (ESP32-S3). Mismas E/S que la v2: TCA6424A en 0x22 de la Bottom.
 * boards.txt define -DJWPLC_BASIC -DJWPLC_BASIC_V3.
 */
#if defined(JWPLC_BASIC)
// Entradas digitales (TCA6424A, puerto 0 invertido: I0_0 = P07)
static const uint16_t I0_0 = 0x2207;
static const uint16_t I0_1 = 0x2206;
static const uint16_t I0_2 = 0x2205;
static const uint16_t I0_3 = 0x2204;
static const uint16_t I0_4 = 0x2203;
static const uint16_t I0_5 = 0x2202;
static const uint16_t I0_6 = 0x2201;
static const uint16_t I0_7 = 0x2200;
static const uint8_t I0_COUNT = 8;
static const uint16_t I0_X[8] = {
    I0_0, I0_1, I0_2, I0_3,
    I0_4, I0_5, I0_6, I0_7
};

// Salidas a relé (TCA6424A, puerto 1)
static const uint16_t Q0_0 = 0x2208;
static const uint16_t Q0_1 = 0x2209;
static const uint16_t Q0_2 = 0x220A;
static const uint16_t Q0_3 = 0x220B;
static const uint16_t Q0_4 = 0x220C;
static const uint16_t Q0_5 = 0x220D;
static const uint16_t Q0_6 = 0x220E;
static const uint16_t Q0_7 = 0x220F;
static const uint8_t Q0_COUNT = 8;
static const uint16_t Q0_X[8] = {
    Q0_0, Q0_1, Q0_2, Q0_3,
    Q0_4, Q0_5, Q0_6, Q0_7
};

// Entradas analógicas aisladas (ADS1115 0x48 de la Bottom): 0–12,3 V o 4–20 mA con shunt de 500 Ω.
// AI0_0..AI0_3 = primera a cuarta entrada del borne (AIN3..AIN0 del chip). analogRead(AI0_x): 27648 = 10 V.
static const uint16_t AI0_0 = 0x4800;
static const uint16_t AI0_1 = 0x4801;
static const uint16_t AI0_2 = 0x4802;
static const uint16_t AI0_3 = 0x4803;

static const uint8_t AI0_COUNT = 4;
static const uint16_t AI0_X[4] = {AI0_0, AI0_1, AI0_2, AI0_3};

// Habilitación de relés (ENABLE -> S8050 -> OE del TCA6424A). Pin de arranque: queda en bajo al encender.
static const uint16_t EN_IO = 46;
#endif // JWPLC_BASIC
#endif // JWPLC_BASIC_PINS_IS_H
