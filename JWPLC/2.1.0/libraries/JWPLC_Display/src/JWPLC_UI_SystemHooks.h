#ifndef JWPLC_UI_SYSTEM_HOOKS_H
#define JWPLC_UI_SYSTEM_HOOKS_H

// Interno (A21 C2): JWPLC_Display.cpp llama a la pantalla de sistema por estos ganchos. Tienen versión débil en
// JWPLC_Display.cpp (sin pantalla de sistema) y la fuerte en JWPLC_UI_System.cpp, que sólo se enlaza si alguien
// registra páginas con JWPLC_Display.setSystemPages().

#include <stdint.h>

extern "C"
{
#include "jwplc_peripherals.h"
}

class JWPLC_TFTClass;

bool jwplcSysScreenAvailable();
// A22: una vez por refresco del display, en la tarea del sistema y sin el bus SPI tomado (JWPLC_SysScreen.cpp).
void jwplcSysScreenAutoService();
// A22: hay una pregunta de JWPLC_Display.systemAsk() por mostrar o en pantalla.
bool jwplcSysScreenAsking();
void jwplcSysScreenEnter();
void jwplcSysScreenExit();
// Teclas (sin bus SPI). true = salir a la IDLE.
bool jwplcSysScreenInput();
bool jwplcSysScreenNeedsDraw(const JWPLC_RTCState *rtc);
// Con el bus de la TFT tomado.
void jwplcSysScreenDraw(JWPLC_TFTClass &tft, const JWPLC_RTCState *rtc, bool full);

#endif
