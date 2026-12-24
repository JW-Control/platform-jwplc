#ifndef JWPLC_GLOBAL_PERIPHERALS_H
#define JWPLC_GLOBAL_PERIPHERALS_H

#include <Arduino.h>
// Modo recuperación (A21, partición factory): sin RTC, FRAM, RS-485 ni Modbus RTU. Al no incluirlos, arduino-cli
// tampoco compila sus librerías (ni Adafruit_BusIO, que arrastra Wire y el driver I2C).
#if !defined(JWPLC_RECOVERY_BUILD)
#include <JW_RTC.h>
#include <JW_FRAM.h>
#endif
#include <JW_SD.h>
#include <JW_MatrixButtons.h>
#include <JWPLC_Ethernet.h>
#if !defined(JWPLC_RECOVERY_BUILD)
#include <JWPLC_RS485.h>
#include <JWPLC_ModbusRTU.h>
#endif
#include <JWPLC_RuntimeView.h>
#include "JWPLC_Buzzer.h"

// =====================================================
// IDs físicos de la botonera JWPLC
// =====================================================
// La botonera ya no pertenece al display. Es un periférico base
// del ecosistema JWPLC.

enum JWPLCButtonId : uint8_t
{
    BTN_LEFT = 0,
    BTN_UP,
    BTN_RIGHT,
    BTN_ESC,
    BTN_OK,
    BTN_DOWN,
    BTN_COUNT
};

// =====================================================
// Objetos globales del ecosistema JWPLC
// =====================================================
// Estas instancias quedan disponibles para el sketch del usuario.
// La inicialización automática la realiza el runtime del package.

#if !defined(JWPLC_RECOVERY_BUILD)
extern JW_RTC JWPLC_RTC;
extern JW_FRAM JWPLC_FRAM;
#endif
extern JW_MatrixButtons JWPLC_Buttons;
extern JW_SD JWPLC_SD;
// JWPLC_Buzzer (buzzer integrado, no bloqueante): ver JWPLC_Buzzer.h.

// JWPLC_IO y JWPLC_Time se exponen desde JWPLC_RuntimeView.h y leen
// snapshots cacheados del runtime sin transacciones adicionales.

// =====================================================
// Helpers globales de botonera
// =====================================================

namespace JWPLCButtons
{
    bool begin();
    bool isReady();

    bool anyPressed();
    bool escPressed();
    bool anyPressedOrRepeated();

    void clearPendingInput();
    // Limpia lo pendiente y descarta las teclas apretadas hasta soltarlas (IDLE -> USER).
    void clearPendingInputUntilRelease();
}

// =====================================================
// Helpers globales de microSD
// =====================================================

namespace JWPLCSD
{
    bool begin();
    bool isEnabled();
    bool isReady();
    bool isCardPresent();
    const char *lastErrorString();
}

#endif // JWPLC_GLOBAL_PERIPHERALS_H
