#ifndef JWPLC_IDENTITY_H
#define JWPLC_IDENTITY_H

// Identidad de fábrica del JWPLC Basic v3: variante (0, 2 o 4 entradas analógicas), número de serie y revisiones de las
// placas Top y Bottom. La graba JW Control antes de vender el equipo (tools/fabrica/Identidad_V3) y el package la lee
// para no hablar con piezas que la placa no tiene (por ejemplo el ADS1115 en la variante sin AI).
//
// Vive en la NVS, espacio «jwid», clave «rec» (decisión de Jeykco 29/12: solo NVS, nada de eFuse). Es reescribible: si un
// cliente con 0 AI pide luego que se le suelden entradas, se vuelve a grabar con la variante nueva.
// Sin identidad válida el equipo se comporta como siempre (se sondea el ADS1115 y hay 4 AI).
//
// Uso desde el sketch (solo «.»):
//   JWPLC_Identity.known();          JWPLC_Identity.analogInputs();   // 0, 2 o 4 (4 si no se conoce)
//   JWPLC_Identity.serial();         JWPLC_Identity.name();           // "JWPLC Basic v3 2AI"
//   JWPLC_Identity.topRevision();    JWPLC_Identity.bottomRevision(); // "3.0.0"

#include <stdint.h>
#include <stdbool.h>

#define JWPLC_ID_SERIAL_LEN 12        // caracteres ASCII del número de serie (sin terminador)
#define JWPLC_ID_RECORD_SIZE 25       // bytes del registro
#define JWPLC_ID_FORMAT 1

// Origen de la identidad
#define JWPLC_ID_NONE  0
#define JWPLC_ID_NVS   1

// Registro tal como se graba (25 bytes). El CRC-8 (polinomio 0x07) cubre los bytes 0..23.
typedef struct __attribute__((packed))
{
    uint8_t magic[2];      // 'J', 'W'
    uint8_t format;        // JWPLC_ID_FORMAT
    uint8_t analogInputs;  // 0, 2 o 4
    uint8_t top[3];        // revisión de la placa Top: mayor, menor, parche
    uint8_t bottom[3];     // revisión de la placa Bottom
    uint8_t year;          // año de fabricación - 2000
    uint8_t month;         // 1..12
    char    serial[JWPLC_ID_SERIAL_LEN];  // relleno con '\0' si es más corto
    uint8_t crc;
} JWPLC_IdentityRecord;

#ifdef __cplusplus
extern "C" {
#endif

// Uso interno del core y de las herramientas de fábrica.
const JWPLC_IdentityRecord *jwplcIdentity(void);  // NULL si la placa no tiene identidad válida
uint8_t jwplcIdentitySource(void);                 // JWPLC_ID_NONE o JWPLC_ID_NVS
uint8_t jwplcIdentityAnalogInputs(void);           // 0, 2 o 4; 4 si no hay identidad (como hasta ahora)
void    jwplcIdentitySeal(JWPLC_IdentityRecord *rec);           // pone magic, formato y CRC
bool    jwplcIdentityValid(const JWPLC_IdentityRecord *rec);
bool    jwplcIdentityWriteNvs(const JWPLC_IdentityRecord *rec); // false si el registro no es válido o falla la NVS
bool    jwplcIdentityEraseNvs(void);
void    jwplcIdentityReload(void);                              // vuelve a leer la NVS

#ifdef __cplusplus
}

#include <WString.h>

class JWPLC_IdentityClass
{
public:
    bool known();              // hay identidad de fábrica
    uint8_t analogInputs();    // 0, 2 o 4
    String serial();           // "" si no se conoce
    String name();             // "JWPLC Basic v3", "JWPLC Basic v3 2AI" o "JWPLC Basic v3 4AI"
    String topRevision();      // "3.0.0" o ""
    String bottomRevision();
    String source();           // "NVS" o "NINGUNA"
};

extern JWPLC_IdentityClass JWPLC_Identity;
#endif

#endif
