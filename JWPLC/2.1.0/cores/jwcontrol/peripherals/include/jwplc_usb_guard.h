#pragma once
// JWPLC Basic v3 (A22-16): carga por USB protegida con el PIN de CONFIG y nombre del programa guardado en la placa.
//
// La carga por USB la hace el hardware del ESP32-S3 (USB Serial/JTAG) sin preguntarle al programa. Con el PIN de fábrica
// (0000) todo queda como siempre. Con otro PIN, el programa desconecta el USB al arrancar: la PC no ve el puerto, así que no
// hay carga ni monitor serie hasta habilitarlo en CONFIG > AJUSTES DEL PLC > SEGURIDAD, por unos minutos o hasta reiniciar.
// La recuperación deja siempre el USB conectado: a ella solo se entra con el PIN o tras tres caídas seguidas del programa.
// Límites: entre el encendido y el arranque del programa el USB está conectado, y los botones EN y BOOT (bajo el case)
// siempre entran al modo de carga. No se usan eFuses.
//
// El nombre del sketch queda en la NVS (espacio «jwapp», clave «nombre», blob de texto sin cero final) para que el JWPLC IDE
// pregunte antes de reemplazar un programa por otro.
#include <stdbool.h>
#include <stdint.h>

#if defined(JWPLC_BASIC_V3)
#define JWPLC_USB_UNLOCK_MS 600000UL // 10 minutos

#ifdef __cplusplus
extern "C" {
#endif

// Uso interno (main.cpp): después de initArduino(), con la NVS lista.
void jwplcUsbGuardBegin(void);
// true si hay un PIN propio, o sea, si el USB se bloquea.
bool jwplcUsbProtected(void);
// true si la PC puede ver el puerto ahora.
bool jwplcUsbEnabled(void);
// Segundos que quedan habilitado (0 = bloqueado o sin límite).
uint32_t jwplcUsbRemaining_s(void);
void jwplcUsbUnlock(uint32_t ms);
void jwplcUsbLock(void);
// Uso interno (JWPLC_SysConfig): el PIN cambió. Con un PIN nuevo el bloqueo empieza a los JWPLC_USB_UNLOCK_MS.
void jwplcUsbPinChanged(bool ownPin);

#ifdef __cplusplus
}
#endif
#endif
