#ifndef JWCONTROL_JWPLC_PERIPHERALS_H
#define JWCONTROL_JWPLC_PERIPHERALS_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    volatile uint8_t di_raw_bank0;          // Lectura cruda P00..P07
    volatile uint8_t di_logical_bank0;      // Reordenada I0_0..I0_7
    volatile uint8_t do_bank1;              // Shadow Q0_0..Q0_7
    volatile uint8_t do_bank2;              // Reservado
    volatile bool initialized;
    volatile bool display_dirty;            // Hay cambios que la TFT debe reflejar
    volatile uint32_t last_scan_ms;
    volatile uint32_t last_display_refresh_ms;
} JWPLC_IOState;

typedef struct
{
    volatile bool present;
    volatile bool valid;
    volatile bool lost_power;
    volatile uint8_t status;
    volatile uint8_t day_of_week;
    volatile uint8_t second;
    volatile uint8_t minute;
    volatile uint8_t hour;
    volatile uint8_t day;
    volatile uint8_t month;
    volatile uint16_t year;
    volatile uint32_t last_update_ms;
} JWPLC_RTCState;

// Wrappers Arduino redirigidos
void jwplc_pinMode(uint16_t pin, uint8_t mode);
void jwplc_digitalWrite(uint16_t pin, uint8_t val);
int  jwplc_digitalRead(uint16_t pin);

// Helpers Arduino-like por bloque.
// En I0_X/Q0_X se optimizan usando cache/shadow y escritura por banco.
uint8_t jwplc_digitalReadBlock(const uint16_t *pins, uint8_t count);
void jwplc_digitalWriteBlock(const uint16_t *pins, uint8_t count, uint8_t bitmap);

// Helpers directos estilo JWPLC.
// Bit 0 -> I0_0 / Q0_0
// ...
// Bit 7 -> I0_7 / Q0_7
uint8_t JWPLC_readInputs(void);
uint8_t JWPLC_readOutputs(void);
void JWPLC_writeOutputs(uint8_t bitmap);

// Estado/cache del sistema
const JWPLC_IOState* jwplcGetIOState(void);
const JWPLC_RTCState* jwplcGetRTCState(void);

// Runtime automático JWPLC
void jwplcSystemInitState(void);
void jwplcSystemSetIOReady(bool ready);
void jwplcSystemScanIO(void);
// Ciclo minimo de loop() en ms (0 = sin espera). El sketch usa JWPLC_Cycle.setMinimum().
void jwplcSetMinimumCycle(uint16_t ms);
// Servicio que se atiende en cada vuelta de loop() y cada 1 ms dentro de sus delay(). Lo usa JWPLC_ModbusRTU.
void jwplcSetLoopService(void (*service)(void));
bool jwplcLoopDelay(uint32_t ms);
// STOP / RUN del PLC (main.cpp). jwplcPlcStop() pide terminar la vuelta de loop() y apagar las salidas; jwplcPlcRun() sigue
// sin pasar por setup(). Devuelven false si el estado no lo permite. jwplcPlcHold(): una tarea que ejecute lógica de
// proceso fuera de loop() no debe hacerlo mientras sea true.
#define JWPLC_PLC_RUN 0
#define JWPLC_PLC_STOPPING 1
#define JWPLC_PLC_STOP 2
#define JWPLC_PLC_STARTING 3
bool jwplcPlcStop(void);
bool jwplcPlcRun(void);
uint8_t jwplcPlcState(void);
bool jwplcPlcHold(void);
// Muestra la primera pantalla IDLE, completa, al terminar setup().
void jwplcSystemShowFirstFrame(void);
#if defined(JWPLC_BASIC_V3)
// v3: el TCA6424A avisa por TCA-INT y una tarea lee las entradas en el momento. La lectura periodica queda de respaldo.
void jwplcSystemStartInputInterrupt(void);
// Registra la interrupcion antes de arrancar I2C, TFT y demas (ver el comentario en jwplc_peripherals.cpp).
void jwplcSystemPrepareInputInterrupt(void);
// Tiempo que un cambio debe mantenerse para aceptarse (rebote de contactos). 0 = sin filtro. Por defecto 5 ms.
void jwplcSystemSetInputFilter_ms(uint8_t ms);
uint8_t jwplcSystemInputFilter_ms(void);
#endif
// Pausa dentro de un trabajo largo de la tarea del sistema (dibujar una página entera): deja correr al loop() y sigue leyendo
// las entradas en su período. Fuera de esa tarea no hace nada y devuelve false.
bool jwplcSystemPause(void);
void jwplcSystemTickRTC(void);
void jwplcSystemDisplayHook(void);

// Shadow de salidas
void jwplcSystemSetOutputShadow(uint8_t bank1, uint8_t bank2);
void jwplcSystemClearOutputShadow(void);

// Control de refresco de display
void jwplcSystemMarkDisplayDirty(void);
void jwplcSystemForceDisplayRefresh(void);
bool jwplcSystemConsumeDisplayDirty(void);

// Hooks de display para implementar desde el sketch si se desea
bool jwplcDisplayBeginCallback(void);
void jwplcDisplayRefreshCallback(const JWPLC_IOState* io, const JWPLC_RTCState* rtc);
// Dibuja la IDLE completa de una sola vez. No hace nada si el sketch ya entro a USER en setup().
void jwplcDisplayFirstFrameCallback(const JWPLC_IOState* io, const JWPLC_RTCState* rtc);

// Hooks de RTC para implementar desde el sketch si se desea
bool jwplcRTCBeginCallback(void);
bool jwplcRTCReadCallback(JWPLC_RTCState* rtc);

// Hooks de FRAM para proveedor interno del ecosistema
bool jwplcFRAMBeginCallback(void);

// Hooks de microSD para proveedor interno del ecosistema
bool jwplcSDBeginCallback(void);

// Hooks de botonera para proveedor interno del ecosistema
bool jwplcButtonsBeginCallback(void);

// Hook de Ethernet para proveedor interno del ecosistema
void jwplcEthernetTickCallback(void);

// Hook DataLog solo para variantes con microSD.
// En JWPLC Basic Core JWPLC_HAS_SD=0 y esta ruta no existe.
#if JWPLC_HAS_SD
void jwplcDataLogTickCallback(void);
#endif

#ifdef __cplusplus
}
#endif

#endif
