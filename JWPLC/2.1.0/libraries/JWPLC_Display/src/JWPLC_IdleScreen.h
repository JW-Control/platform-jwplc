#ifndef JWPLC_IDLESCREEN_H
#define JWPLC_IDLESCREEN_H

#include <Arduino.h>
#include "JWPLC_Display_Geometry.h"

class JWPLC_TFTClass;

extern "C"
{
#include "jwplc_peripherals.h"
}

namespace JWPLCIdleScreen
{
    enum StatusLedState : uint8_t
    {
        STATUS_LED_DISABLED = 0, // Gris: periférico no disponible o no iniciado
        STATUS_LED_OFF,          // Negro: disponible, pero inactivo
        STATUS_LED_GREEN,        // Verde: OK / actividad
        STATUS_LED_RED           // Rojo: error
    };

    struct StatusPanel
    {
        bool pwr = true;
        bool run = true;
        bool err = false;

        // Código ERR de aplicación. Cadena vacía = sin código visible.
        char errCode[5] = {'\0', '\0', '\0', '\0', '\0'};

        StatusLedState bus = STATUS_LED_DISABLED;
        StatusLedState eth = STATUS_LED_DISABLED;
        char busCode[4] = {'-', '-', '-', '\0'};
        char ethCode[4] = {'-', '-', '-', '\0'};
        // Las arma JWPLC_Display fuera del lock de la TFT; la pantalla solo las dibuja si cambian. El aviso de la microSD
        // ocupa por turnos el sitio de la IP (v3) o el de la fecha (v2).
        char sdNote[16] = {'\0'};
#if JWPLC_DISPLAY_H >= 240
        char ip[16] = {'\0'};
#endif
    };

    void begin(JWPLC_TFTClass *display);
    void setTitle(const char *title);
    void setStatusPanel(const StatusPanel &panel);
    const StatusPanel &statusPanel();

    void forceFullRedraw();
    // Pausa entre tramos de un dibujo largo: suelta y retoma el bus. Devuelve false si ya no se está en la IDLE.
    void setPause(bool (*pause)());
    void draw(const JWPLC_IOState *io, const JWPLC_RTCState *rtc);

    // Overlay de entradas forzadas por el debugger (bit i = I0_i).
    // forcedMask: entradas forzadas. forcedValues: valor forzado de cada una.
    // Una entrada forzada se dibuja con su valor forzado y una "F"; en ON
    // va rayada para distinguirla de una entrada física activa.
    // Retorna true si el overlay cambió.
    bool setInputForceOverlay(uint8_t forcedMask, uint8_t forcedValues);
}

#endif // JWPLC_IDLESCREEN_H
