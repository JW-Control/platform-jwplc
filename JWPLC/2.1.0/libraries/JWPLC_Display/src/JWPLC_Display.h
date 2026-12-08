#ifndef JWPLC_DISPLAY
#define JWPLC_DISPLAY

#include <Arduino.h>
#include <JWPLC_Display_API.h>
#include <JWPLC_TFT.h>
#include <JWPLC_GlobalPeripherals.h>

extern "C"
{
#include "jwplc_peripherals.h"
}

namespace JWPLCDisplay
{
    enum IdleWakeMode : uint8_t
    {
        IDLE_WAKE_ANY_BUTTON = 0,
        IDLE_WAKE_BUTTON_ONLY = 1,
        IDLE_WAKE_DISABLED = 2
    };

    enum IdleReturnMode : uint8_t
    {
        IDLE_RETURN_TIMEOUT = 0,
        IDLE_RETURN_ESC_ONLY = 1,
        IDLE_RETURN_DISABLED = 2,
        IDLE_RETURN_BUTTON_ONLY = 3
    };

    bool isReady();
    bool isIdleMode();
    bool buttonsReady();

    void forceRedraw();

    void enterUserUI();
    void goIdle();
    void notifyActivity();

    // A21 C2: pantalla de sistema (sólo si hay páginas registradas).
    void enterSystem();
    bool isSystemMode();

    void setIdleWakeMode(IdleWakeMode mode);
    IdleWakeMode idleWakeMode();

    void setIdleWakeButton(uint8_t buttonId);
    uint8_t idleWakeButton();

    void setIdleReturnMode(IdleReturnMode mode);
    IdleReturnMode idleReturnMode();

    void setIdleReturnButton(uint8_t buttonId);
    uint8_t idleReturnButton();

    void setIdleTimeoutMs(uint32_t timeoutMs);
    uint32_t idleTimeoutMs();

    void setIdleRefreshPeriodMs(uint32_t ms);
    uint32_t idleRefreshPeriodMs();

    void setUserRefreshPeriodMs(uint32_t ms);
    uint32_t userRefreshPeriodMs();

    void clearPendingInput();

    JWPLC_TFTClass &display();

    // Indicadores laterales
    void setRunLed(bool state);
    bool runLed();

    void setErrLed(bool state);
    bool errLed();

    bool setErrCode(const char *code);
    const char *errCode();
    void setBusLed(bool state);
    bool busLed();

    void setBusLedAuto(bool enabled);
    bool busLedAuto();

    void setEthLed(bool state);
    bool ethLed();
    void setEthLedAuto(bool enabled);
    bool ethLedAuto();

    // Event Log (Alpha16)
    bool setEventLog(const struct JWPLC_UIEventLog &config);
    void logEvent(uint16_t code, uint8_t transition = 1, uint8_t category = 3, uint8_t severity = 0, const char *desc = nullptr);
    size_t eventCount();
    void clearEvents();
}

#ifdef __cplusplus
extern "C"
{
#endif

    bool jwplcCanReturnToIdle(void);

    // API corta recomendada Alpha8.
    // Mantiene los callbacks legacy debajo por compatibilidad.
    void jwplcUIEnter(void);
    void jwplcUIPageEnter(uint8_t page);
    // Alpha15: OK/ESC cambiaron entre el selector de páginas y el contenido sin
    // cambiar de página. Se llama con el bus TFT tomado; el header del Designer
    // redibuja aquí sólo la pestaña activa de la barra de navegación.
    void jwplcUIPageModeChanged(uint8_t page, bool selecting);
    void jwplcUIUpdate(void);
    void jwplcUIExit(void);

    void jwplcUserDisplayEnterCallback(void);

    /**
     * @brief Consulta opcional previa a adquirir el bus TFT en modo USER.
     *
     * La implementación weak devuelve true, preservando compatibilidad. Una UI
     * puede devolver false cuando no tiene regiones sucias ni entrada pendiente.
     * No debe dibujar ni consumir eventos.
     */
    bool jwplcUserDisplayRefreshNeededCallback(const JWPLC_IOState *io,
                                               const JWPLC_RTCState *rtc);

    void jwplcUserDisplayRefreshCallback(const JWPLC_IOState *io, const JWPLC_RTCState *rtc);
    void jwplcUserDisplayExitCallback(void);

    /**
     * @brief Informa a la pantalla IDLE qué entradas locales están forzadas.
     *
     * Pensada para el HAL de OpenPLC: una entrada forzada desde el debugger
     * no cambia la lectura física, así que la IDLE no la mostraría. Bit i =
     * I0_i. forcedValues solo se considera en los bits de forcedMask. Una
     * entrada forzada se dibuja con su valor forzado y una "F" (rayada en ON).
     * Llamar con forcedMask = 0 para quitar el overlay. Barata si no cambia.
     */
    void jwplcDisplaySetInputForceOverlay(uint8_t forcedMask, uint8_t forcedValues);

#ifdef __cplusplus
}
#endif

#endif
