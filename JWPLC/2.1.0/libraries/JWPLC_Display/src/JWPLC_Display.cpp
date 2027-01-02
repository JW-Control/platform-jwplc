#include "JWPLC_Display.h"
#include "JWPLC_UI_EventLog.h"
#include "JWPLC_IdleScreen.h"
#include "JWPLC_Display_Geometry.h"
#include "JWPLC_UI_RuntimeHooks.h"
#include "JWPLC_Display_H3E1_Profile.h"
#include "JWPLC_UI_SystemHooks.h"

#include <cstring>
#include <JWPLC_TFT_Frame.h>


extern "C"
{
#include "jwplc_peripherals.h"
#include <JW_SD_Format.h>
}

enum DisplayMode : uint8_t
{
    DISPLAY_MODE_IDLE = 0,
    DISPLAY_MODE_USER = 1,
    // A21 C2: pantalla de sistema (configuración de la placa), JWPLC_UI_System.cpp.
    DISPLAY_MODE_SYSTEM = 2
};


static bool g_tftReady = false;
static DisplayMode g_displayMode = DISPLAY_MODE_IDLE;

static JWPLCDisplay::IdleWakeMode g_idleWakeMode = JWPLCDisplay::IDLE_WAKE_DISABLED;
static uint8_t g_idleWakeButton = BTN_OK;

static JWPLCDisplay::IdleReturnMode g_idleReturnMode = JWPLCDisplay::IDLE_RETURN_ESC_ONLY;
static uint8_t g_idleReturnButton = BTN_ESC;

static uint32_t g_idleTimeoutMs = 15000;
static uint16_t g_boardIdleSec = 0; // A22: retorno a IDLE fijado en CONFIG (0 = el del proyecto)
static uint32_t g_idleRefreshPeriodMs = 10;
static uint32_t g_userRefreshPeriodMs = 40;

static uint32_t g_lastActivityMs = 0;
static bool g_waitButtonReleaseBeforeWake = false;
static bool g_userRefreshForced = false;
// La navegacion de la TFT observa estados fisicos y detecta sus propios
// flancos. No consume pressed()/released() del sketch.
static uint8_t g_navigationPreviousMask = 0;

static bool g_runLed = true;

// ERR pertenece exclusivamente a la aplicación.
// Código vacío = sin código visible.
static bool g_errLed = false;
static char g_errCode[5] = {'\0', '\0', '\0', '\0', '\0'};

static JWPLCIdleScreen::StatusLedState g_busLedState = JWPLCIdleScreen::STATUS_LED_DISABLED;
static char g_busDiagnosticCode[4] = "---";
static bool g_busLedAuto = true;
static uint32_t g_lastBusLedAutoUpdateMs = 0;
static constexpr uint32_t BUS_LED_ACTIVE_HOLD_MS = 800;
static constexpr uint32_t BUS_LED_AUTO_PERIOD_MS = 100;

static bool g_ethLedAuto = true;
static JWPLCIdleScreen::StatusLedState g_ethLedState = JWPLCIdleScreen::STATUS_LED_OFF;
static char g_ethDiagnosticCode[4] = "---";
static uint32_t g_lastEthLedAutoUpdateMs = 0;
static constexpr uint32_t ETH_LED_AUTO_PERIOD_MS = 500;

extern "C" bool __attribute__((weak)) jwplcCanReturnToIdle(void) { return true; }

// Callbacks cortos recomendados desde Alpha8.
extern "C" void __attribute__((weak)) jwplcUIEnter(void) {}
extern "C" void __attribute__((weak)) jwplcUIPageEnter(uint8_t page) { (void)page; }
extern "C" void __attribute__((weak)) jwplcUIUpdate(void) {}
extern "C" void __attribute__((weak)) jwplcUIExit(void) {}

// Runtime HMI opcional. Estos defaults evitan arrastrar JWPLC_UI.cpp cuando el
// sketch no usa campos HMI. JWPLC_UI_API.cpp aporta implementaciones strong al
// enlazarse la API de campos, manteniendo exactamente JWPLC_Display.*.
extern "C" void __attribute__((weak)) jwplcUIRuntimeServiceInput(void) {}
extern "C" bool __attribute__((weak)) jwplcUIRuntimeArbitrateInput(void)
{
    jwplcUIRuntimeServiceInput();
    return false;
}
extern "C" bool __attribute__((weak)) jwplcUIRuntimeBlocksButtonIdleReturn(void) { return false; }
extern "C" void __attribute__((weak)) jwplcUIOverlayPoll(void) {}
extern "C" bool __attribute__((weak)) jwplcUIOverlayActive(void) { return false; }
extern "C" bool __attribute__((weak)) jwplcUIOverlayServiceInput(void) { return false; }
extern "C" bool __attribute__((weak)) jwplcUIOverlayBlocksIdle(void) { return false; }
extern "C" bool __attribute__((weak)) jwplcUIOverlayBlocksIdleWake(void) { return false; }
extern "C" bool __attribute__((weak)) jwplcUIOverlayNeedsRefresh(void) { return false; }
extern "C" bool __attribute__((weak)) jwplcUIOverlayTakeRestoreUnderlying(void) { return false; }
extern "C" void __attribute__((weak)) jwplcUIOverlayNotifyUnderlyingDraw(void) {}
extern "C" bool __attribute__((weak)) jwplcUIOverlayOverlapsRect(int16_t x, int16_t y, int16_t w, int16_t h)
{
    (void)x;
    (void)y;
    (void)w;
    (void)h;
    return false;
}
extern "C" void __attribute__((weak)) jwplcUIOverlayDraw(JWPLC_TFTClass *display, bool forceRedraw)
{
    (void)display;
    (void)forceRedraw;
}
extern "C" bool __attribute__((weak)) jwplcUIRuntimeRefreshNeeded(void) { return true; }
extern "C" bool __attribute__((weak)) jwplcUIRuntimeBackgroundTrendDue(void) { return false; }
extern "C" void __attribute__((weak)) jwplcUIRuntimeTickDueTrends(void) {}
extern "C" void __attribute__((weak)) jwplcUIRuntimeInvalidateAll(bool redrawStatic) { (void)redrawStatic; }
extern "C" void __attribute__((weak)) jwplcUIRuntimePrepareEnter(void) {}
extern "C" uint8_t __attribute__((weak)) jwplcUIRuntimeCurrentPage(void) { return 0; }
extern "C" bool __attribute__((weak)) jwplcUIRuntimePageRedrawPending(void) { return false; }
extern "C" void __attribute__((weak)) jwplcUIRuntimeConsumePageRedrawPending(void) {}
extern "C" void __attribute__((weak)) jwplcUIRuntimeConsumeRefreshRequest(void) {}
extern "C" void __attribute__((weak)) jwplcUIRuntimeDrawStatic(JWPLC_TFTClass *display) { (void)display; }
extern "C" void __attribute__((weak)) jwplcUIRuntimeDrawDirty(JWPLC_TFTClass *display) { (void)display; }

// Callbacks legacy conservados sin romper sketches existentes.
extern "C" void __attribute__((weak)) jwplcUserDisplayEnterCallback(void) {}
extern "C" bool __attribute__((weak)) jwplcUserDisplayRefreshNeededCallback(const JWPLC_IOState *io, const JWPLC_RTCState *rtc)
{
    (void)io;
    (void)rtc;
    return jwplcUIRuntimeRefreshNeeded();
}
extern "C" void __attribute__((weak)) jwplcUserDisplayRefreshCallback(const JWPLC_IOState *io, const JWPLC_RTCState *rtc)
{
    (void)io;
    (void)rtc;
}
extern "C" void __attribute__((weak)) jwplcUserDisplayExitCallback(void) {}

static bool acquireTFTBus(uint32_t timeoutMs = 50)
{
    const bool profile =
        jwplcH3E1ProfilerEnabled();

    const uint32_t acquireStartUs =
        profile ? micros() : 0U;

    const bool acquired =
        JWPLC_TFT.beginBatch(timeoutMs);

    if (profile)
    {
        jwplcH3E1RecordStage(
            JWPLC_H3E1_STAGE_SPI_MUTEX,
            (uint32_t)(micros() - acquireStartUs));

        jwplcH3E1RecordStage(
            JWPLC_H3E1_STAGE_SPI_PREPARE,
            0U);
    }

    return acquired;
}

static void releaseTFTBus()
{
    JWPLC_TFT.endBatch();
}

// A22: entre tramos de un redibujo largo de la IDLE. La tarea del sistema tiene más prioridad que el loop() y comparte su
// núcleo: vTaskDelay(1) le deja correr al programa; soltar el bus deja pasar a los demás equipos SPI.
static bool pauseIdleDraw()
{
    releaseTFTBus();
    vTaskDelay(1);
    while (!acquireTFTBus(50))
    {
    }
    return g_displayMode == DISPLAY_MODE_IDLE;
}

// Página USER completa, con el bus de dibujo tomado.
static void drawUserEntry()
{
    JWPLC_TFT.fillScreen(JWPLC_TFT_BLACK);

    jwplcUserDisplayEnterCallback();
    jwplcUIEnter();
    jwplcUIPageEnter(jwplcUIRuntimeCurrentPage());

    jwplcUIRuntimeDrawStatic(&JWPLC_TFT);
    jwplcUIRuntimeDrawDirty(&JWPLC_TFT);
    jwplcUIOverlayDraw(&JWPLC_TFT, true);
    jwplcUIRuntimeConsumePageRedrawPending();
    jwplcUIRuntimeConsumeRefreshRequest();

    g_userRefreshForced = false;
}

#if defined(JWPLC_TFT_HAS_FRAME)
extern TaskHandle_t loopTaskHandle;
static volatile bool g_systemRefreshRunning = false;
static volatile bool g_userEntryPending = false;

// La dibuja quien llegue primero: la tarea del sistema o loop(), si dibuja en la TFT justo después de enterUserUI().
static void drawPendingUserEntry()
{
    if (!acquireTFTBus(200))
    {
        return; // sigue pendiente: se intenta en el próximo ciclo de pantalla
    }
    if (g_userEntryPending)
    {
        g_userEntryPending = false;
        drawUserEntry();
        jwplcFrameSetPending(nullptr);
    }
    releaseTFTBus();
}
#endif

// Sale de USER. Si la página pedida no llegó a dibujarse, tampoco hubo entrada que cerrar.
static void leaveUserUI()
{
#if defined(JWPLC_TFT_HAS_FRAME)
    if (g_userEntryPending)
    {
        g_userEntryPending = false;
        jwplcFrameSetPending(nullptr);
        return;
    }
#endif
    jwplcUserDisplayExitCallback();
    jwplcUIExit();
}

static void resetDisplayState()
{
    g_lastActivityMs = millis();
}

static bool setDiagnosticCode(char destination[4], const char *source)
{
    char next[4] = {'-', '-', '-', '\0'};

    if (source != nullptr)
    {
        for (uint8_t i = 0; i < 3 && source[i] != '\0'; i++)
        {
            next[i] = source[i];
        }
    }

    if (strncmp(destination, next, 4) == 0)
    {
        return false;
    }

    memcpy(destination, next, 4);
    return true;
}

static bool normalizeApplicationErrCode(
    const char *source,
    char destination[5],
    bool &hasError)
{
    destination[0] = '\0';
    hasError = false;

    // nullptr y cadena vacía significan "sin error".
    if (source == nullptr || source[0] == '\0')
    {
        return true;
    }

    const size_t length = strlen(source);

    if (length > 4)
    {
        return false;
    }

    bool onlyZeros = true;

    for (size_t i = 0; i < length; i++)
    {
        char c = source[i];

        if (c >= 'a' && c <= 'z')
        {
            c = (char)(c - 'a' + 'A');
        }

        const bool valid =
            (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9');

        if (!valid)
        {
            return false;
        }

        if (c != '0')
        {
            onlyZeros = false;
        }

        destination[i] = c;
    }

    destination[length] = '\0';

    // "0", "00", "000" y "0000" equivalen a OK / sin error.
    if (onlyZeros)
    {
        destination[0] = '\0';
        hasError = false;
        return true;
    }

    hasError = true;
    return true;
}

extern "C" uint32_t jwplcDisplayDesiredPeriod_ms(void)
{
    uint32_t periodMs =
        (g_displayMode == DISPLAY_MODE_IDLE) ? g_idleRefreshPeriodMs : g_userRefreshPeriodMs;

    if ((g_displayMode == DISPLAY_MODE_IDLE) &&
        g_busLedAuto &&
        (g_busLedState == JWPLCIdleScreen::STATUS_LED_GREEN) &&
        periodMs > BUS_LED_AUTO_PERIOD_MS)
    {
        return BUS_LED_AUTO_PERIOD_MS;
    }

    return periodMs;
}

static uint8_t readButtonDownMask()
{
    if (!JWPLCButtons::isReady())
    {
        return 0;
    }

    uint8_t mask = 0;

    if (JWPLC_Buttons.isDown(BTN_LEFT))
        mask |= (uint8_t)(1u << BTN_LEFT);
    if (JWPLC_Buttons.isDown(BTN_UP))
        mask |= (uint8_t)(1u << BTN_UP);
    if (JWPLC_Buttons.isDown(BTN_RIGHT))
        mask |= (uint8_t)(1u << BTN_RIGHT);
    if (JWPLC_Buttons.isDown(BTN_ESC))
        mask |= (uint8_t)(1u << BTN_ESC);
    if (JWPLC_Buttons.isDown(BTN_OK))
        mask |= (uint8_t)(1u << BTN_OK);
    if (JWPLC_Buttons.isDown(BTN_DOWN))
        mask |= (uint8_t)(1u << BTN_DOWN);

    return mask;
}

static uint8_t buttonMaskForId(uint8_t buttonId)
{
    return (buttonId < 8)
               ? (uint8_t)(1u << buttonId)
               : 0;
}

static bool shouldWakeFromIdle(uint8_t pressedEdges)
{
    switch (g_idleWakeMode)
    {
    case JWPLCDisplay::IDLE_WAKE_ANY_BUTTON:
        return pressedEdges != 0;

    case JWPLCDisplay::IDLE_WAKE_BUTTON_ONLY:
        return (pressedEdges & buttonMaskForId(g_idleWakeButton)) != 0;

    case JWPLCDisplay::IDLE_WAKE_DISABLED:
    default:
        return false;
    }
}

static bool shouldReturnToIdleByButton(uint8_t pressedEdges)
{
    switch (g_idleReturnMode)
    {
    case JWPLCDisplay::IDLE_RETURN_ESC_ONLY:
        return (pressedEdges & buttonMaskForId(BTN_ESC)) != 0;

    case JWPLCDisplay::IDLE_RETURN_BUTTON_ONLY:
        return (pressedEdges & buttonMaskForId(g_idleReturnButton)) != 0;

    default:
        return false;
    }
}

static void serviceIdleWake()
{
    const uint8_t downMask = readButtonDownMask();
    const uint8_t pressedEdges =
        (uint8_t)(downMask & (uint8_t)~g_navigationPreviousMask);

    g_navigationPreviousMask = downMask;

    if (g_waitButtonReleaseBeforeWake)
    {
        if (downMask != 0)
        {
            return;
        }

        g_waitButtonReleaseBeforeWake = false;
        g_navigationPreviousMask = 0;
        return;
    }

    // I4/I5-I6: un modal activo sobre IDLE arbitra la botonera sin despertar el HMI.
    if (jwplcUIOverlayServiceInput() || jwplcUIOverlayBlocksIdleWake())
    {
        return;
    }

    if (shouldWakeFromIdle(pressedEdges))
    {
        JWPLCDisplay::notifyActivity();
        JWPLCDisplay::enterUserUI();
    }
}

static void serviceUserIdleReturn(bool inputConsumed)
{
    if (g_displayMode != DISPLAY_MODE_USER)
    {
        return;
    }

    const uint8_t downMask = readButtonDownMask();
    const uint8_t pressedEdges =
        (uint8_t)(downMask & (uint8_t)~g_navigationPreviousMask);

    g_navigationPreviousMask = downMask;

    // I4: si un dueño de foco (aviso, EVENT_LOG, MENU o selector) consumió la
    // tecla en este tick, o si tiene foco modal, no volver a IDLE por botón.
    if (!inputConsumed &&
        !jwplcUIRuntimeBlocksButtonIdleReturn() &&
        shouldReturnToIdleByButton(pressedEdges) &&
        jwplcCanReturnToIdle())
    {
        JWPLCDisplay::goIdle();
        return;
    }

    if (downMask != 0)
    {
        JWPLCDisplay::notifyActivity();
    }

    // La vuelta por inactividad sigue funcionando en submenús, pero un aviso
    // crítico activo la bloquea (I4 / B.2).
    // A22: el retorno a IDLE ajustado en CONFIG (AJUSTES DEL PLC > PANTALLA) manda sobre el del proyecto.
    const uint32_t idleTimeoutMs = (g_boardIdleSec > 0) ? (uint32_t)g_boardIdleSec * 1000u : g_idleTimeoutMs;
    if ((g_boardIdleSec > 0 || g_idleReturnMode == JWPLCDisplay::IDLE_RETURN_TIMEOUT) &&
        (idleTimeoutMs > 0) &&
        !jwplcUIOverlayBlocksIdle() &&
        jwplcCanReturnToIdle())
    {
        const uint32_t now = millis();

        if ((uint32_t)(now - g_lastActivityMs) >= idleTimeoutMs)
        {
            JWPLCDisplay::goIdle();
        }
    }
}

// ---------------------------------------------------------------------------
// A21 C2: pantalla de sistema
// ---------------------------------------------------------------------------
// Versiones débiles: sin páginas de sistema registradas no hay combo ni modo sistema.
bool __attribute__((weak)) jwplcSysScreenAvailable() { return false; }
// A22: CONFIG estándar. JWPLC_SysScreen aporta la versión fuerte: la arranca y la atiende sin código en el sketch.
void __attribute__((weak)) jwplcSysScreenAutoService() {}
bool __attribute__((weak)) jwplcSysScreenAsking() { return false; }
void __attribute__((weak)) jwplcSysScreenEnter() {}
void __attribute__((weak)) jwplcSysScreenExit() {}
bool __attribute__((weak)) jwplcSysScreenInput() { return true; }
bool __attribute__((weak)) jwplcSysScreenNeedsDraw(const JWPLC_RTCState *) { return false; }
void __attribute__((weak)) jwplcSysScreenDraw(JWPLC_TFTClass &, const JWPLC_RTCState *, bool) {}

static bool g_systemForceDraw = false;

// ESC + OK juntos (y ninguna otra tecla) durante 3 s abren la pantalla de sistema desde la IDLE o el HMI del
// proyecto. Combo limpio: se parte de la botonera suelta, las dos bajan casi a la vez (≤ 1 s) y se mantienen sin
// soltar; otra tecla, soltar antes o una mucho antes que la otra anulan el intento hasta soltar todo. Los 3 s se
// cuentan desde que las dos están apretadas (con 400 ms una pulsación algo desfasada se anulaba sin aviso y
// parecía que el combo tardaba más).
static constexpr uint32_t SYSTEM_COMBO_HOLD_MS = 3000;
static constexpr uint32_t SYSTEM_COMBO_PAIR_MS = 1000;

static void serviceSystemCombo()
{
    // Marcas con bandera propia: no se usa «now | 1» como «hay hora», porque con millis() par queda 1 ms en el
    // futuro, now - firstDownAt da 0xFFFFFFFF y el intento se anulaba en la primera lectura (la mitad de las veces).
    static bool armed = false;
    static bool started = false;
    static bool held = false;
    static uint32_t firstDownAt = 0;
    static uint32_t heldSince = 0;

    const uint8_t down = readButtonDownMask();
    const uint8_t pair = (uint8_t)((1u << BTN_ESC) | (1u << BTN_OK));
    const uint32_t now = millis();

    if (down == 0)
    {
        armed = true;
        started = false;
        held = false;
        return;
    }
    if (!armed)
        return;
    if ((down & (uint8_t)~pair) != 0)
    {
        armed = false;
        return;
    }
    if (!started)
    {
        started = true;
        firstDownAt = now;
    }
    if (down != pair)
    {
        if (held || (uint32_t)(now - firstDownAt) > SYSTEM_COMBO_PAIR_MS)
            armed = false;
        return;
    }
    if (!held)
    {
        if ((uint32_t)(now - firstDownAt) > SYSTEM_COMBO_PAIR_MS)
        {
            armed = false;
            return;
        }
        held = true;
        heldSince = now;
        return;
    }
    if ((uint32_t)(now - heldSince) >= SYSTEM_COMBO_HOLD_MS)
    {
        armed = false;
        JWPLCDisplay::enterSystem();
    }
}

static bool g_systemFromUser = false; // A22: CONFIG se abrió desde USER (al salir vuelve a esa página)

static void serviceSystemMode(const JWPLC_RTCState *rtc)
{
    if (jwplcSysScreenInput())
    {
        // Sale a la vista de origen: USER en la misma página (contador y pestañas intactos) o IDLE.
        const bool backToUser = g_systemFromUser;
        g_systemFromUser = false;
        JWPLCDisplay::goIdle();
        if (backToUser)
            JWPLCDisplay::enterUserUI();
        return;
    }
    if (!g_systemForceDraw && !jwplcSysScreenNeedsDraw(rtc))
        return;
    if (!acquireTFTBus(20))
        return;
    jwplcSysScreenDraw(JWPLC_TFT, rtc, g_systemForceDraw);
    g_systemForceDraw = false;
    releaseTFTBus();
}

static const char *computeAutomaticEthDiagnosticCode()
{
    return JWPLC_Ethernet.diagnosticCode();
}

static JWPLCIdleScreen::StatusLedState computeAutomaticEthLedState()
{
    const char *code = computeAutomaticEthDiagnosticCode();

    if (strcmp(code, "DIS") == 0)
    {
        return JWPLCIdleScreen::STATUS_LED_DISABLED;
    }

    if (strcmp(code, "---") == 0)
    {
        return JWPLCIdleScreen::STATUS_LED_GREEN;
    }

    if (strcmp(code, "INI") == 0 ||
        strcmp(code, "PHY") == 0 ||
        strcmp(code, "LNK") == 0)
    {
        return JWPLCIdleScreen::STATUS_LED_OFF;
    }

    if (strcmp(code, "DHC") == 0)
    {
        if (JWPLC_Ethernet.runtimeState() == JWPLC_ETH_STATE_ERROR ||
            JWPLC_Ethernet.lastError() == JWPLC_ETH_DHCP_FAILED)
        {
            return JWPLCIdleScreen::STATUS_LED_RED;
        }

        // Durante renew/rebind el lease vigente sigue operativo.
        if (JWPLC_Ethernet.isReady())
        {
            return JWPLCIdleScreen::STATUS_LED_GREEN;
        }

        return JWPLCIdleScreen::STATUS_LED_OFF;
    }

    // HW, IP, SPI y cualquier código inesperado representan una causa que
    // requiere atención en el indicador ETH, sin tocar ERR de aplicación.
    return JWPLCIdleScreen::STATUS_LED_RED;
}

// Estado agregado del bus, opcional: lo define un maestro con varios equipos (HAL del Backplane de OpenPLC).
// Devuelve true si lo informa; en error, JWPLC_MODBUS_OK o el error del primer equipo fuera de línea.
extern "C" bool jwplcBusAggregateError(uint8_t *error) __attribute__((weak));

static JWPLCModbusRTUError busModbusError()
{
    uint8_t aggregate = JWPLC_MODBUS_OK;
    if (jwplcBusAggregateError != nullptr && jwplcBusAggregateError(&aggregate))
    {
        return static_cast<JWPLCModbusRTUError>(aggregate);
    }
    return JWPLC_ModbusRTU.lastError();
}

static const char *computeAutomaticBusDiagnosticCode()
{
    if (!JWPLC_RS485.isEnabled())
    {
        return "DIS";
    }

    if (!JWPLC_RS485.isReady())
    {
        switch (JWPLC_RS485.lastError())
        {
        case JWPLC_RS485_DISABLED:
            return "DIS";
        case JWPLC_RS485_INVALID_SERIAL:
        case JWPLC_RS485_UNKNOWN_ERROR:
            return "SER";
        case JWPLC_RS485_OK:
        case JWPLC_RS485_NOT_STARTED:
        default:
            return "INI";
        }
    }

    // Modbus es opcional. NOT_STARTED/DISABLED significan que RS-485 crudo
    // puede estar perfectamente operativo, por lo que no se marcan como error.
    switch (busModbusError())
    {
    case JWPLC_MODBUS_OK:
    case JWPLC_MODBUS_DISABLED:
    case JWPLC_MODBUS_NOT_STARTED:
        return "---";
    case JWPLC_MODBUS_INVALID_SLAVE_ID:
        return "SID";
    case JWPLC_MODBUS_INVALID_REGISTER_MAP:
        return "MAP";
    case JWPLC_MODBUS_TIMEOUT:
        return "TMO";
    case JWPLC_MODBUS_CRC_ERROR:
        return "CRC";
    case JWPLC_MODBUS_EXCEPTION:
        return "EXC";
    case JWPLC_MODBUS_INVALID_RESPONSE:
        return "RSP";
    case JWPLC_MODBUS_BUFFER_OVERFLOW:
        return "OVF";
    case JWPLC_MODBUS_UNSUPPORTED_FUNCTION:
        return "FUN";
    default:
        return "SER";
    }
}

static JWPLCIdleScreen::StatusLedState computeAutomaticBusLedState()
{
    const char *code = computeAutomaticBusDiagnosticCode();

    if (strcmp(code, "DIS") == 0)
    {
        return JWPLCIdleScreen::STATUS_LED_DISABLED;
    }

    if (strcmp(code, "INI") == 0)
    {
        return JWPLCIdleScreen::STATUS_LED_OFF;
    }

    if (strcmp(code, "---") != 0)
    {
        return JWPLCIdleScreen::STATUS_LED_RED;
    }

    if (JWPLC_RS485.hasRecentActivity(BUS_LED_ACTIVE_HOLD_MS))
    {
        return JWPLCIdleScreen::STATUS_LED_GREEN;
    }

    return JWPLCIdleScreen::STATUS_LED_OFF;
}

static void updateAutomaticBusLed()
{
    if (!g_busLedAuto)
    {
        return;
    }

    const uint32_t now = millis();

    if ((uint32_t)(now - g_lastBusLedAutoUpdateMs) < BUS_LED_AUTO_PERIOD_MS)
    {
        return;
    }

    g_lastBusLedAutoUpdateMs = now;

    JWPLCIdleScreen::StatusLedState newState = computeAutomaticBusLedState();
    const bool codeChanged = setDiagnosticCode(g_busDiagnosticCode, computeAutomaticBusDiagnosticCode());

    if (newState != g_busLedState || codeChanged)
    {
        const JWPLCIdleScreen::StatusLedState oldBusState = g_busLedState;
        g_busLedState = newState;

        if (newState == JWPLCIdleScreen::STATUS_LED_RED && oldBusState != JWPLCIdleScreen::STATUS_LED_RED)
        {
            JWPLCUIEventLog::logEvent(JWPLC_EVT_SYS_MODBUS_ERR, JWPLC_EVENT_TRANS_ACTIVE, JWPLC_EVENT_CAT_SYSTEM, JWPLC_EVENT_SEV_WARN, "Error en bus RS485/Modbus");
        }
        else if (newState == JWPLCIdleScreen::STATUS_LED_GREEN && oldBusState == JWPLCIdleScreen::STATUS_LED_RED)
        {
            JWPLCUIEventLog::logEvent(JWPLC_EVT_SYS_MODBUS_OK, JWPLC_EVENT_TRANS_NORMAL, JWPLC_EVENT_CAT_SYSTEM, JWPLC_EVENT_SEV_INFO, "Bus RS485 normalizado");
        }

        if (g_displayMode == DISPLAY_MODE_IDLE)
        {
            jwplcSystemForceDisplayRefresh();
        }
    }
}

extern "C" void jwplcRs485ActivityCallback(void)
{
    if (!g_busLedAuto)
    {
        return;
    }

    JWPLCIdleScreen::StatusLedState newState = computeAutomaticBusLedState();
    const bool codeChanged = setDiagnosticCode(g_busDiagnosticCode, computeAutomaticBusDiagnosticCode());

    if (newState != g_busLedState || codeChanged)
    {
        g_busLedState = newState;
    }

    if (g_displayMode == DISPLAY_MODE_IDLE)
    {
        jwplcSystemForceDisplayRefresh();
    }
}

#if JWPLC_DISPLAY_H >= 240
static char g_ethIpText[16] = "SIN RED"; // IDLE v3: va bajo los indicadores
#endif
// PLC detenido en CONFIG (main.cpp). Débil: el core de la v2 va precompilado y la recibe al cierre de la versión.
extern "C" uint8_t jwplcPlcState(void) __attribute__((weak));
static bool plcStopped()
{
    return jwplcPlcState != nullptr && jwplcPlcState() == JWPLC_PLC_STOP;
}

static char g_idleSdNote[16] = ""; // vacío = se ve la IP (v3) o la fecha (v2)
static JW_SDFault g_loggedSdFault = JW_SD_FAULT_NONE;

// Falla de la microSD: se turna cada 3 s con la IP (v3) o la fecha (v2) y deja un solo evento. Con la tarjeta bien, o sin
// tarjeta, no sale nada. Solo lee lo que JW_SD ya sabe: no toca la tarjeta.
static void updateIdleSdNote()
{
    const JW_SDFault fault = JWPLC_SD.fault();
    if (fault != g_loggedSdFault)
    {
        g_loggedSdFault = fault;
        if (fault != JW_SD_FAULT_NONE)
            JWPLCUIEventLog::logEvent(JWPLC_EVT_SYS_SD_FAULT, JWPLC_EVENT_TRANS_ACTIVE, JWPLC_EVENT_CAT_SYSTEM, JWPLC_EVENT_SEV_WARN, "Falla de la microSD");
    }

    char note[sizeof(g_idleSdNote)] = "";
    if ((millis() / 3000U) % 2U != 0)
    {
        const char *text = plcStopped() ? "PLC DETENIDO" : JW_SDFormat::running(JWPLC_SD) ? "FORMATEANDO" : JWPLC_SD.faultText();
        size_t n = 0;
        for (; *text != '\0' && n < sizeof(note) - 1; ++text)
        {
            if ((uint8_t)*text == 0xC3 && (uint8_t)text[1] == 0x91) // Ñ en la fuente GLCD
            {
                note[n++] = (char)0xA5;
                ++text;
            }
            else
                note[n++] = *text;
        }
        note[n] = '\0';
    }
    if (strcmp(note, g_idleSdNote) == 0)
        return;
    strcpy(g_idleSdNote, note);
    if (g_displayMode == DISPLAY_MODE_IDLE)
        jwplcSystemForceDisplayRefresh();
}

static void updateAutomaticEthLed()
{
    static uint32_t lastSdNoteMs = 0;
    if (millis() - lastSdNoteMs >= ETH_LED_AUTO_PERIOD_MS)
    {
        lastSdNoteMs = millis();
        updateIdleSdNote();
    }

    if (!g_ethLedAuto)
    {
        return;
    }

    const uint32_t now = millis();

    if ((uint32_t)(now - g_lastEthLedAutoUpdateMs) < ETH_LED_AUTO_PERIOD_MS)
    {
        return;
    }

    g_lastEthLedAutoUpdateMs = now;

    JWPLCIdleScreen::StatusLedState newState = computeAutomaticEthLedState();
    const bool codeChanged = setDiagnosticCode(g_ethDiagnosticCode, computeAutomaticEthDiagnosticCode());

    if (newState != g_ethLedState || codeChanged)
    {
        const JWPLCIdleScreen::StatusLedState oldEthState = g_ethLedState;
        g_ethLedState = newState;

#if JWPLC_DISPLAY_H >= 240
        // La IP se lee aquí, fuera del lock de la TFT, solo cuando cambia el estado del enlace.
        if (newState == JWPLCIdleScreen::STATUS_LED_GREEN)
        {
            const IPAddress ip = JWPLC_Ethernet.localIP();
            snprintf(g_ethIpText, sizeof(g_ethIpText), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
        }
        else
        {
            snprintf(g_ethIpText, sizeof(g_ethIpText), "SIN RED");
        }
#endif

        if (oldEthState == JWPLCIdleScreen::STATUS_LED_GREEN && newState != JWPLCIdleScreen::STATUS_LED_GREEN)
        {
            JWPLCUIEventLog::logEvent(JWPLC_EVT_SYS_ETH_DOWN, JWPLC_EVENT_TRANS_ACTIVE, JWPLC_EVENT_CAT_SYSTEM, JWPLC_EVENT_SEV_WARN, "Enlace Ethernet caido");
        }
        else if (oldEthState != JWPLCIdleScreen::STATUS_LED_GREEN && newState == JWPLCIdleScreen::STATUS_LED_GREEN)
        {
            JWPLCUIEventLog::logEvent(JWPLC_EVT_SYS_ETH_UP, JWPLC_EVENT_TRANS_NORMAL, JWPLC_EVENT_CAT_SYSTEM, JWPLC_EVENT_SEV_INFO, "Enlace Ethernet restablecido");
        }

        if (g_displayMode == DISPLAY_MODE_IDLE)
        {
            jwplcSystemForceDisplayRefresh();
        }
    }
}

namespace JWPLCDisplay
{
    bool isReady()
    {
        return g_tftReady;
    }

    bool isIdleMode()
    {
        return (g_displayMode == DISPLAY_MODE_IDLE);
    }

    bool buttonsReady()
    {
        return JWPLCButtons::isReady();
    }

    void forceRedraw()
    {
        if (g_displayMode == DISPLAY_MODE_IDLE)
        {
            JWPLCIdleScreen::forceFullRedraw();
        }
        else if (g_displayMode == DISPLAY_MODE_SYSTEM)
        {
            g_systemForceDraw = true;
        }
        else
        {
            g_userRefreshForced = true;
            jwplcUIRuntimeInvalidateAll(true);
        }
        jwplcSystemForceDisplayRefresh();
    }

    void notifyActivity()
    {
        g_lastActivityMs = millis();
    }

    void enterUserUI()
    {
        if (g_displayMode == DISPLAY_MODE_USER)
        {
            g_lastActivityMs = millis();
            return;
        }

        g_displayMode = DISPLAY_MODE_USER;
        g_userRefreshForced = true;
        resetDisplayState();
        // Absorbe el estado fisico actual para la navegacion interna.
        // alpha.21 (decision del propietario, 21/12/2026): lo que se pulso en
        // IDLE no pasa al sketch. Se limpian pressed()/released()/repeticiones
        // pendientes y la tecla que desperto la pantalla se ignora hasta
        // soltarla (su RELEASE tampoco llega a USER).
        g_navigationPreviousMask = readButtonDownMask();
        JWPLCButtons::clearPendingInputUntilRelease();

        jwplcUIRuntimePrepareEnter();

#if defined(JWPLC_TFT_HAS_FRAME)
        // v3: pedida desde loop(), la dibuja la tarea del sistema por partes y loop() sigue. Durante setup() esa tarea aún
        // no corre: se dibuja aquí.
        if (g_systemRefreshRunning && jwplcFrameOn && xTaskGetCurrentTaskHandle() == loopTaskHandle)
        {
            g_userEntryPending = true;
            jwplcFrameSetPending(drawPendingUserEntry);
            jwplcSystemForceDisplayRefresh();
            return;
        }
#endif

        if (acquireTFTBus(100))
        {
            drawUserEntry();
            releaseTFTBus();
        }

        jwplcSystemForceDisplayRefresh();
    }

    void enterSystem()
    {
        if (!jwplcSysScreenAvailable() || g_displayMode == DISPLAY_MODE_SYSTEM)
            return;
        g_systemFromUser = (g_displayMode == DISPLAY_MODE_USER);
        if (g_displayMode == DISPLAY_MODE_USER)
        {
            leaveUserUI();
        }
        g_displayMode = DISPLAY_MODE_SYSTEM;
        g_userRefreshForced = false;
        jwplcSysScreenEnter();
        g_systemForceDraw = true;
        g_lastActivityMs = millis();
        jwplcSystemForceDisplayRefresh();
    }

    bool isSystemMode()
    {
        return g_displayMode == DISPLAY_MODE_SYSTEM;
    }

    void goIdle()
    {
        if (g_displayMode == DISPLAY_MODE_USER)
        {
            leaveUserUI();
        }
        else if (g_displayMode == DISPLAY_MODE_SYSTEM)
        {
            jwplcSysScreenExit();
        }

        g_displayMode = DISPLAY_MODE_IDLE;
        g_userRefreshForced = false;
        resetDisplayState();
        g_waitButtonReleaseBeforeWake = true;
        g_navigationPreviousMask = readButtonDownMask();

        JWPLCIdleScreen::forceFullRedraw();
        jwplcSystemForceDisplayRefresh();
    }

    void setIdleWakeMode(IdleWakeMode mode)
    {
        g_idleWakeMode = mode;
    }

    IdleWakeMode idleWakeMode()
    {
        return g_idleWakeMode;
    }

    void setIdleWakeButton(uint8_t buttonId)
    {
        g_idleWakeButton = buttonId;
    }

    uint8_t idleWakeButton()
    {
        return g_idleWakeButton;
    }

    void setIdleReturnMode(IdleReturnMode mode)
    {
        g_idleReturnMode = mode;
    }

    IdleReturnMode idleReturnMode()
    {
        return g_idleReturnMode;
    }

    void setIdleReturnButton(uint8_t buttonId)
    {
        g_idleReturnButton = buttonId;
    }

    uint8_t idleReturnButton()
    {
        return g_idleReturnButton;
    }

    void setIdleTimeoutMs(uint32_t timeoutMs)
    {
        g_idleTimeoutMs = timeoutMs;
    }

    uint32_t idleTimeoutMs()
    {
        return g_idleTimeoutMs;
    }

    void setIdleRefreshPeriodMs(uint32_t ms)
    {
        g_idleRefreshPeriodMs = (ms == 0) ? 1 : ms;
    }

    uint32_t idleRefreshPeriodMs()
    {
        return g_idleRefreshPeriodMs;
    }

    void setUserRefreshPeriodMs(uint32_t ms)
    {
        g_userRefreshPeriodMs = (ms == 0) ? 1 : ms;
    }

    uint32_t userRefreshPeriodMs()
    {
        return g_userRefreshPeriodMs;
    }

    void clearPendingInput()
    {
        JWPLCButtons::clearPendingInput();
    }

    JWPLC_TFTClass &display()
    {
        return JWPLC_TFT;
    }

    void setRunLed(bool state)
    {
        g_runLed = state;
        if (g_displayMode == DISPLAY_MODE_IDLE)
            jwplcSystemForceDisplayRefresh();
    }

    bool runLed()
    {
        return g_runLed;
    }

    void setErrLed(bool state)
    {
        // API histórica conservada por compatibilidad.
        // El modo manual no muestra código alfanumérico.
        g_errLed = state;
        memset(g_errCode, 0, sizeof(g_errCode));

        if (g_displayMode == DISPLAY_MODE_IDLE)
            jwplcSystemForceDisplayRefresh();
    }

    bool errLed()
    {
        return g_errLed;
    }

    bool setErrCode(const char *code)
    {
        char normalized[5] = {'\0', '\0', '\0', '\0', '\0'};
        bool hasError = false;

        if (!normalizeApplicationErrCode(code, normalized, hasError))
        {
            // Código inválido: conservar diagnóstico anterior.
            return false;
        }

        g_errLed = hasError;

        if (hasError)
            memcpy(g_errCode, normalized, sizeof(g_errCode));
        else
            memset(g_errCode, 0, sizeof(g_errCode));

        if (g_displayMode == DISPLAY_MODE_IDLE)
            jwplcSystemForceDisplayRefresh();

        return true;
    }

    const char *errCode()
    {
        return g_errCode;
    }

    void setBusLed(bool state)
    {
        g_busLedAuto = false;
        g_busLedState = state ? JWPLCIdleScreen::STATUS_LED_GREEN
                              : JWPLCIdleScreen::STATUS_LED_OFF;
        setDiagnosticCode(g_busDiagnosticCode, "---");

        if (g_displayMode == DISPLAY_MODE_IDLE)
        {
            jwplcSystemForceDisplayRefresh();
        }
    }

    bool busLed()
    {
        return g_busLedState == JWPLCIdleScreen::STATUS_LED_GREEN;
    }

    void setBusLedAuto(bool enabled)
    {
        g_busLedAuto = enabled;
        g_lastBusLedAutoUpdateMs = 0;

        if (enabled)
        {
            g_busLedState = computeAutomaticBusLedState();
            setDiagnosticCode(g_busDiagnosticCode, computeAutomaticBusDiagnosticCode());
        }
        else
        {
            setDiagnosticCode(g_busDiagnosticCode, "---");
        }

        if (g_displayMode == DISPLAY_MODE_IDLE)
        {
            jwplcSystemForceDisplayRefresh();
        }
    }

    bool busLedAuto()
    {
        return g_busLedAuto;
    }

    void setEthLed(bool state)
    {
        g_ethLedAuto = false;
        g_ethLedState = state ? JWPLCIdleScreen::STATUS_LED_GREEN : JWPLCIdleScreen::STATUS_LED_OFF;
        setDiagnosticCode(g_ethDiagnosticCode, "---");

        if (g_displayMode == DISPLAY_MODE_IDLE)
        {
            jwplcSystemForceDisplayRefresh();
        }
    }

    bool ethLed()
    {
        return g_ethLedState == JWPLCIdleScreen::STATUS_LED_GREEN;
    }

    void setEthLedAuto(bool enabled)
    {
        g_ethLedAuto = enabled;
        g_lastEthLedAutoUpdateMs = 0;

        if (enabled)
        {
            g_ethLedState = computeAutomaticEthLedState();
            setDiagnosticCode(g_ethDiagnosticCode, computeAutomaticEthDiagnosticCode());
        }
        else
        {
            setDiagnosticCode(g_ethDiagnosticCode, "---");
        }

        if (g_displayMode == DISPLAY_MODE_IDLE)
        {
            jwplcSystemForceDisplayRefresh();
        }
    }

    bool ethLedAuto()
    {
        return g_ethLedAuto;
    }
}

extern "C" bool jwplcDisplayBeginCallback(void)
{
    // Alpha5 PILOTO: la inicializacion fisica puede ejecutarse durante
    // initPeripherals(), antes de setup(). La llamada posterior del
    // runtime debe reconocer la TFT ya inicializada y no repetir tft.init().
    if (g_tftReady)
    {
        return true;
    }

    if (!JWPLC_TFT.begin(100))
    {
        return false;
    }

    JWPLCIdleScreen::begin(&JWPLC_TFT);
    JWPLCIdleScreen::setPause(pauseIdleDraw);
    #if JWPLC_DISPLAY_H >= 240
    JWPLCIdleScreen::setTitle("JWPLC Basic v3");
#else
    JWPLCIdleScreen::setTitle("JWPLC Basic");
#endif

    g_tftReady = true;
    g_displayMode = DISPLAY_MODE_IDLE;
    g_userRefreshForced = false;

    // No reiniciamos configuración de transición, refresh ni LEDs aquí.
    // Los setters pueden llamarse desde setup() antes de que la TFT esté lista.
    if (g_busLedAuto)
    {
        g_busLedState = computeAutomaticBusLedState();
        setDiagnosticCode(g_busDiagnosticCode, computeAutomaticBusDiagnosticCode());
    }

    if (g_ethLedAuto)
    {
        g_ethLedState = computeAutomaticEthLedState();
        setDiagnosticCode(g_ethDiagnosticCode, computeAutomaticEthDiagnosticCode());
    }

    g_lastBusLedAutoUpdateMs = 0;
    g_lastEthLedAutoUpdateMs = 0;

    resetDisplayState();
    JWPLCIdleScreen::forceFullRedraw();

    Serial.println("JWPLC_Display inicializado");
    return true;
}

// Definida en este objeto (siempre enlazado junto a jwplcDisplayRefreshCallback)
// para que un HAL que la declare weak la resuelva sin depender del orden del linker.
extern "C" void jwplcDisplaySetInputForceOverlay(uint8_t forcedMask, uint8_t forcedValues)
{
    if (JWPLCIdleScreen::setInputForceOverlay(forcedMask, forcedValues))
    {
        jwplcSystemMarkDisplayDirty();
    }
}

// ---------------------------------------------------------------------------
// A22 (R3.4.1): luz de la TFT. Atenuación al 50 % del brillo elegido y apagado opcional, contados desde la última
// tecla, con una transición gradual de 2 s. La primera tecla con la luz atenuada o apagada sólo despierta: se consume
// hasta soltarla. Sólo la v3 tiene la luz por PWM (IO45); en la v2 la luz queda fija.
// ---------------------------------------------------------------------------
namespace
{
    constexpr uint32_t BL_FADE_MS = 2000;
    constexpr uint32_t BL_PWM_HZ = 5000;
    constexpr uint8_t BL_PWM_BITS = 10;

    uint8_t g_blPercent = 100;
    uint16_t g_blDimSec = 0;
    uint16_t g_blOffSec = 0;
    bool g_blAttached = false;
    uint32_t g_blDuty = 0;
    uint32_t g_blLastKeyMs = 0;
    uint8_t g_blPrevMask = 0;

    enum BacklightLevel : uint8_t
    {
        BL_FULL = 0,
        BL_DIM,
        BL_OFF
    };
    BacklightLevel g_blLevel = BL_FULL;

    uint32_t blDutyFor(BacklightLevel level)
    {
        const uint32_t full = ((uint32_t)g_blPercent * ((1u << BL_PWM_BITS) - 1u) + 50u) / 100u;
        if (level == BL_OFF)
            return 0;
        return level == BL_DIM ? full / 2u : full;
    }

    void blApply(BacklightLevel level, bool fade)
    {
#if defined(JWPLC_BASIC_V3) && defined(JWPLC_TFT_BL)
        if (!g_blAttached)
        {
            g_blAttached = ledcAttach(JWPLC_TFT_BL, BL_PWM_HZ, BL_PWM_BITS);
            g_blDuty = (1u << BL_PWM_BITS) - 1u; // JWPLC_TFT la dejó encendida al 100 %
            if (g_blAttached)
                ledcWrite(JWPLC_TFT_BL, g_blDuty);
        }
        if (!g_blAttached)
            return;
        const uint32_t target = blDutyFor(level);
        if (target != g_blDuty)
        {
            if (fade)
                ledcFade(JWPLC_TFT_BL, g_blDuty, target, (int)BL_FADE_MS);
            else
                ledcWrite(JWPLC_TFT_BL, target);
            g_blDuty = target;
        }
#else
        (void)fade;
#endif
        g_blLevel = level;
    }

    // true = la tecla sólo despertó la pantalla (no debe llegar a la IDLE, al HMI ni a CONFIG).
    bool serviceBacklight(uint8_t downMask)
    {
        const uint32_t now = millis();
        const uint8_t edges = (uint8_t)(downMask & (uint8_t)~g_blPrevMask);
        g_blPrevMask = downMask;
        if (downMask != 0)
        {
            g_blLastKeyMs = now;
            if (edges != 0 && g_blLevel != BL_FULL)
            {
                blApply(BL_FULL, false);
                JWPLC_Buttons.clearPendingInputUntilRelease();
                return true;
            }
            return false;
        }
        const uint32_t idle = now - g_blLastKeyMs;
        if (g_blOffSec > 0 && idle >= (uint32_t)g_blOffSec * 1000u)
        {
            if (g_blLevel != BL_OFF)
                blApply(BL_OFF, true);
        }
        else if (g_blDimSec > 0 && idle >= (uint32_t)g_blDimSec * 1000u)
        {
            if (g_blLevel == BL_FULL)
                blApply(BL_DIM, true);
        }
        return false;
    }
}

void JWPLC_DisplayClass::setBacklightConfig(uint8_t percent, uint16_t dimSec, uint16_t offSec)
{
    g_blPercent = percent < 10 ? 10 : (percent > 100 ? 100 : percent);
    g_blDimSec = dimSec;
    g_blOffSec = offSec;
    g_blLastKeyMs = millis();
    blApply(BL_FULL, false);
}

void JWPLC_DisplayClass::setSystemIdleReturn(uint16_t seconds)
{
    g_boardIdleSec = seconds;
}

extern "C" void jwplcDisplayFirstFrameCallback(const JWPLC_IOState *io, const JWPLC_RTCState *rtc)
{
    if (!g_tftReady || g_displayMode != DISPLAY_MODE_IDLE)
    {
        return; // el sketch ya muestra lo suyo
    }

    jwplcSysScreenAutoService(); // puede escribir la NVS: antes de tomar el bus

    // La IDLE se dibuja en 4 partes, una por llamada. En la v3 el búfer se envía recién al soltar el bus; en la v2, que
    // dibuja directo, el panel queda apagado mientras tanto. Así aparece completa de una vez.
    if (!acquireTFTBus(200))
    {
        return;
    }
    JWPLC_TFT.setPanelOn(false);
    for (uint8_t part = 0; part < 4; ++part)
    {
        jwplcDisplayRefreshCallback(io, rtc);
    }
    JWPLC_TFT.setPanelOn(true);
    releaseTFTBus();
}

extern "C" void jwplcDisplayRefreshCallback(const JWPLC_IOState *io, const JWPLC_RTCState *rtc)
{
    if (!g_tftReady)
    {
        return;
    }

    // Antes de tomar el bus de la TFT: puede escribir la NVS o reiniciar (cambios guardados en CONFIG).
    jwplcSysScreenAutoService();

#if defined(JWPLC_TFT_HAS_FRAME)
    g_systemRefreshRunning = true;
    if (g_userEntryPending)
    {
        drawPendingUserEntry();
        return;
    }
#endif

    // Una pregunta pedida desde fuera (systemAsk) enciende la luz y se abre desde cualquier vista.
    if (jwplcSysScreenAsking() && jwplcSysScreenAvailable())
    {
        g_blLastKeyMs = millis();
        if (g_blLevel != BL_FULL)
            blApply(BL_FULL, false);
        JWPLCDisplay::enterSystem();
    }

    if (serviceBacklight(readButtonDownMask()))
    {
        return;
    }

    const bool profile =
        jwplcH3E1ProfilerEnabled();

    const uint32_t refreshStartUs =
        profile ? micros() : 0U;

    const uint32_t precheckStartUs =
        profile ? micros() : 0U;

    jwplcUIOverlayPoll();

    // A21 C2: la pantalla de sistema es dueña de la TFT y de la botonera mientras está abierta; el HMI del proyecto
    // y la IDLE no se atienden (sus avisos quedan para cuando se vuelva a la IDLE).
    if (jwplcSysScreenAvailable())
    {
        if (g_displayMode == DISPLAY_MODE_SYSTEM)
        {
            updateAutomaticBusLed();
            updateAutomaticEthLed();
            serviceSystemMode(rtc);
            return;
        }
        serviceSystemCombo();
        if (g_displayMode == DISPLAY_MODE_SYSTEM)
            return; // se abrió en este tick: se dibuja en el siguiente
    }

    if (g_displayMode == DISPLAY_MODE_IDLE)
    {
        serviceIdleWake();
        if (g_displayMode == DISPLAY_MODE_USER)
        {
            (void)jwplcUIRuntimeArbitrateInput();
        }
    }
    else if (g_displayMode == DISPLAY_MODE_USER)
    {
        // I4: la entrada HMI se arbitra antes de consultar retorno a IDLE por
        // botón para que avisos, EVENT_LOG, MENU o páginas consuman su ESC.
        const bool inputConsumed = jwplcUIRuntimeArbitrateInput();
        serviceUserIdleReturn(inputConsumed);
    }

    if (jwplcUIOverlayTakeRestoreUnderlying())
    {
        if (g_displayMode == DISPLAY_MODE_IDLE)
        {
            JWPLCIdleScreen::forceFullRedraw();
        }
        else if (g_displayMode == DISPLAY_MODE_USER)
        {
            g_userRefreshForced = true;
            jwplcUIRuntimeInvalidateAll(true);
        }
    }

    updateAutomaticBusLed();
    updateAutomaticEthLed();

    if (profile)
    {
        jwplcH3E1RecordStage(
            JWPLC_H3E1_STAGE_PRECHECK,
            (uint32_t)(micros() - precheckStartUs));
    }

    // La consulta USER ocurre antes del lock SPI. Sin HMI de campos el hook
    // weak devuelve true y preserva el comportamiento legacy. Con HMI enlazada
    // se usa dirty/refreshNeeded sin obligar al sketch vacío a cargar el motor.
    if (g_displayMode == DISPLAY_MODE_USER &&
        !g_userRefreshForced)
    {
        const uint32_t neededStartUs =
            profile ? micros() : 0U;

        const bool refreshNeeded =
            jwplcUserDisplayRefreshNeededCallback(io, rtc) ||
            jwplcUIOverlayNeedsRefresh();

        if (profile)
        {
            jwplcH3E1RecordStage(
                JWPLC_H3E1_STAGE_REFRESH_NEEDED,
                (uint32_t)(micros() - neededStartUs));
        }

        if (!refreshNeeded)
        {
            if (jwplcUIRuntimeBackgroundTrendDue())
            {
                jwplcUIUpdate();
                jwplcUIRuntimeTickDueTrends();
            }

            if (profile)
            {
                jwplcH3E1RecordRefreshSkippedClean();

                jwplcH3E1RecordStage(
                    JWPLC_H3E1_STAGE_REFRESH_TOTAL,
                    (uint32_t)(micros() - refreshStartUs));
            }

            return;
        }
    }

    const uint32_t spiWaitStartUs =
        profile ? micros() : 0U;

    const bool acquired =
        acquireTFTBus(20);

    if (profile)
    {
        jwplcH3E1RecordStage(
            JWPLC_H3E1_STAGE_SPI_WAIT,
            (uint32_t)(micros() - spiWaitStartUs));
    }

    if (!acquired)
    {
        if (profile)
        {
            jwplcH3E1RecordSpiAcquireFailure();

            jwplcH3E1RecordStage(
                JWPLC_H3E1_STAGE_REFRESH_TOTAL,
                (uint32_t)(micros() - refreshStartUs));
        }

        return;
    }

    if (g_displayMode == DISPLAY_MODE_IDLE)
    {
        static bool idleBasePaintedUnderOverlay = false;
        const bool overlayOnIdle = jwplcUIOverlayActive();
        const bool overlayDirty = jwplcUIOverlayNeedsRefresh();
        const bool drawBase = !overlayOnIdle || !idleBasePaintedUnderOverlay;

        if (drawBase)
        {
            JWPLCIdleScreen::StatusPanel panel;
            panel.pwr = true;
            panel.run = g_runLed && !plcStopped();
            panel.err = g_errLed;
            memcpy(panel.errCode, g_errCode, sizeof(panel.errCode));

            panel.bus = g_busLedState;
            panel.eth = g_ethLedState;
            memcpy(panel.busCode, g_busDiagnosticCode, sizeof(panel.busCode));
            memcpy(panel.ethCode, g_ethDiagnosticCode, sizeof(panel.ethCode));
            strcpy(panel.sdNote, g_idleSdNote);
#if JWPLC_DISPLAY_H >= 240
            strcpy(panel.ip, g_ethIpText);
#endif

            JWPLCIdleScreen::setStatusPanel(panel);
            JWPLCIdleScreen::draw(io, rtc);
            idleBasePaintedUnderOverlay = overlayOnIdle;
        }

        if (overlayOnIdle)
        {
            jwplcUIOverlayDraw(&JWPLC_TFT, drawBase || overlayDirty);
        }

        const uint32_t releaseStartUs =
            profile ? micros() : 0U;

        releaseTFTBus();

        if (jwplcUIRuntimeBackgroundTrendDue())
        {
            jwplcUIUpdate();
            jwplcUIRuntimeTickDueTrends();
        }

        if (profile)
        {
            jwplcH3E1RecordStage(
                JWPLC_H3E1_STAGE_RELEASE_BUS,
                (uint32_t)(micros() - releaseStartUs));

            jwplcH3E1RecordStage(
                JWPLC_H3E1_STAGE_REFRESH_TOTAL,
                (uint32_t)(micros() - refreshStartUs));
        }

        return;
    }

    const bool pageRedrawnForOverlay = jwplcUIRuntimePageRedrawPending();
    if (pageRedrawnForOverlay)
    {
        const uint32_t clearStartUs =
            profile ? micros() : 0U;

        JWPLC_TFT.fillScreen(JWPLC_TFT_BLACK);

        if (profile)
        {
            jwplcH3E1RecordStage(
                JWPLC_H3E1_STAGE_PAGE_CLEAR,
                (uint32_t)(micros() - clearStartUs));
        }

        const uint32_t enterStartUs =
            profile ? micros() : 0U;

        jwplcUIPageEnter(
            jwplcUIRuntimeCurrentPage());

        if (profile)
        {
            jwplcH3E1RecordStage(
                JWPLC_H3E1_STAGE_PAGE_ENTER,
                (uint32_t)(micros() - enterStartUs));
        }

        const uint32_t staticStartUs =
            profile ? micros() : 0U;

        jwplcUIRuntimeDrawStatic(&JWPLC_TFT);

        if (profile)
        {
            jwplcH3E1RecordStage(
                JWPLC_H3E1_STAGE_DRAW_STATIC,
                (uint32_t)(micros() - staticStartUs));
        }

        jwplcUIRuntimeConsumePageRedrawPending();
    }

    // Legacy y API corta se ejecutan con el bus TFT adquirido.
    // Para HMI basada en campos no es obligatorio implementar callbacks:
    // setValue()/setText()/setBool()/setBar() disparan el refresh por si solos.
    const uint32_t callbackStartUs =
        profile ? micros() : 0U;

    jwplcUserDisplayRefreshCallback(io, rtc);

    if (profile)
    {
        jwplcH3E1RecordStage(
            JWPLC_H3E1_STAGE_USER_CALLBACK,
            (uint32_t)(micros() - callbackStartUs));
    }

    const uint32_t updateStartUs =
        profile ? micros() : 0U;

    jwplcUIUpdate();

    if (profile)
    {
        jwplcH3E1RecordStage(
            JWPLC_H3E1_STAGE_UI_UPDATE,
            (uint32_t)(micros() - updateStartUs));
    }

    // Solo las regiones VALUE marcadas dirty se redibujan.
    const uint32_t dirtyStartUs =
        profile ? micros() : 0U;

    jwplcUIRuntimeDrawDirty(&JWPLC_TFT);
    jwplcUIOverlayDraw(&JWPLC_TFT, pageRedrawnForOverlay);

    if (profile)
    {
        jwplcH3E1RecordStage(
            JWPLC_H3E1_STAGE_DRAW_DIRTY,
            (uint32_t)(micros() - dirtyStartUs));
    }

    jwplcUIRuntimeConsumeRefreshRequest();

    g_userRefreshForced = false;

    const uint32_t releaseStartUs =
        profile ? micros() : 0U;

    releaseTFTBus();

    if (profile)
    {
        jwplcH3E1RecordStage(
            JWPLC_H3E1_STAGE_RELEASE_BUS,
            (uint32_t)(micros() - releaseStartUs));

        jwplcH3E1RecordStage(
            JWPLC_H3E1_STAGE_REFRESH_TOTAL,
            (uint32_t)(micros() - refreshStartUs));
    }
}

JWPLC_DisplayClass JWPLC_Display;

static JWPLCDisplay::IdleWakeMode toLegacyIdleWakeMode(JWPLC_DisplayClass::IdleWakeMode mode)
{
    return static_cast<JWPLCDisplay::IdleWakeMode>(mode);
}

static JWPLC_DisplayClass::IdleWakeMode fromLegacyIdleWakeMode(JWPLCDisplay::IdleWakeMode mode)
{
    return static_cast<JWPLC_DisplayClass::IdleWakeMode>(mode);
}

static JWPLCDisplay::IdleReturnMode toLegacyIdleReturnMode(JWPLC_DisplayClass::IdleReturnMode mode)
{
    return static_cast<JWPLCDisplay::IdleReturnMode>(mode);
}

static JWPLC_DisplayClass::IdleReturnMode fromLegacyIdleReturnMode(JWPLCDisplay::IdleReturnMode mode)
{
    return static_cast<JWPLC_DisplayClass::IdleReturnMode>(mode);
}

bool JWPLC_DisplayClass::isReady() const { return JWPLCDisplay::isReady(); }
bool JWPLC_DisplayClass::isIdleMode() const { return JWPLCDisplay::isIdleMode(); }
bool JWPLC_DisplayClass::buttonsReady() const { return JWPLCDisplay::buttonsReady(); }
void JWPLC_DisplayClass::forceRedraw() { JWPLCDisplay::forceRedraw(); }
void JWPLC_DisplayClass::enterUserUI() { JWPLCDisplay::enterUserUI(); }
void JWPLC_DisplayClass::goIdle() { JWPLCDisplay::goIdle(); }
void JWPLC_DisplayClass::enterSystem() { JWPLCDisplay::enterSystem(); }
bool JWPLC_DisplayClass::systemActive() const { return JWPLCDisplay::isSystemMode(); }
void JWPLC_DisplayClass::notifyActivity() { JWPLCDisplay::notifyActivity(); }
void JWPLC_DisplayClass::setIdleWakeMode(IdleWakeMode mode) { JWPLCDisplay::setIdleWakeMode(toLegacyIdleWakeMode(mode)); }
JWPLC_DisplayClass::IdleWakeMode JWPLC_DisplayClass::idleWakeMode() const { return fromLegacyIdleWakeMode(JWPLCDisplay::idleWakeMode()); }
void JWPLC_DisplayClass::setIdleWakeButton(uint8_t buttonId) { JWPLCDisplay::setIdleWakeButton(buttonId); }
uint8_t JWPLC_DisplayClass::idleWakeButton() const { return JWPLCDisplay::idleWakeButton(); }
void JWPLC_DisplayClass::setIdleReturnMode(IdleReturnMode mode) { JWPLCDisplay::setIdleReturnMode(toLegacyIdleReturnMode(mode)); }
JWPLC_DisplayClass::IdleReturnMode JWPLC_DisplayClass::idleReturnMode() const { return fromLegacyIdleReturnMode(JWPLCDisplay::idleReturnMode()); }
void JWPLC_DisplayClass::setIdleReturnButton(uint8_t buttonId) { JWPLCDisplay::setIdleReturnButton(buttonId); }
uint8_t JWPLC_DisplayClass::idleReturnButton() const { return JWPLCDisplay::idleReturnButton(); }
void JWPLC_DisplayClass::setIdleTimeoutMs(uint32_t timeoutMs) { JWPLCDisplay::setIdleTimeoutMs(timeoutMs); }
uint32_t JWPLC_DisplayClass::idleTimeoutMs() const { return JWPLCDisplay::idleTimeoutMs(); }
void JWPLC_DisplayClass::setIdleRefreshPeriodMs(uint32_t ms) { JWPLCDisplay::setIdleRefreshPeriodMs(ms); }
uint32_t JWPLC_DisplayClass::idleRefreshPeriodMs() const { return JWPLCDisplay::idleRefreshPeriodMs(); }
void JWPLC_DisplayClass::setUserRefreshPeriodMs(uint32_t ms) { JWPLCDisplay::setUserRefreshPeriodMs(ms); }
uint32_t JWPLC_DisplayClass::userRefreshPeriodMs() const { return JWPLCDisplay::userRefreshPeriodMs(); }
void JWPLC_DisplayClass::clearPendingInput() { JWPLCDisplay::clearPendingInput(); }
JWPLC_TFTClass &JWPLC_DisplayClass::tft() { return JWPLCDisplay::display(); }
JWPLC_TFTClass &JWPLC_DisplayClass::display() { return JWPLCDisplay::display(); }
void JWPLC_DisplayClass::setRunLed(bool state) { JWPLCDisplay::setRunLed(state); }
bool JWPLC_DisplayClass::runLed() const { return JWPLCDisplay::runLed(); }
void JWPLC_DisplayClass::setErrLed(bool state) { JWPLCDisplay::setErrLed(state); }
bool JWPLC_DisplayClass::errLed() const { return JWPLCDisplay::errLed(); }
bool JWPLC_DisplayClass::setErrCode(const char *code) { return JWPLCDisplay::setErrCode(code); }
const char *JWPLC_DisplayClass::errCode() const { return JWPLCDisplay::errCode(); }
void JWPLC_DisplayClass::setBusLed(bool state) { JWPLCDisplay::setBusLed(state); }
bool JWPLC_DisplayClass::busLed() const { return JWPLCDisplay::busLed(); }
void JWPLC_DisplayClass::setBusLedAuto(bool enabled) { JWPLCDisplay::setBusLedAuto(enabled); }
bool JWPLC_DisplayClass::busLedAuto() const { return JWPLCDisplay::busLedAuto(); }
void JWPLC_DisplayClass::setEthLed(bool state) { JWPLCDisplay::setEthLed(state); }
bool JWPLC_DisplayClass::ethLed() const { return JWPLCDisplay::ethLed(); }
void JWPLC_DisplayClass::setEthLedAuto(bool enabled) { JWPLCDisplay::setEthLedAuto(enabled); }
bool JWPLC_DisplayClass::ethLedAuto() const { return JWPLCDisplay::ethLedAuto(); }

bool JWPLC_DisplayClass::setEventLog(const JWPLC_UIEventLog &config)
{
    return JWPLCUIEventLog::begin(config);
}

void JWPLC_DisplayClass::logEvent(uint16_t code, uint8_t transition, uint8_t category, uint8_t severity, const char *desc)
{
    JWPLCUIEventLog::logEvent(code, transition, category, severity, desc);
}

size_t JWPLC_DisplayClass::eventCount() const
{
    return JWPLCUIEventLog::count();
}

void JWPLC_DisplayClass::clearEvents()
{
    JWPLCUIEventLog::clear();
}

bool JWPLC_DisplayClass::eventRecord(size_t index, JWPLC_UIEventRecord &out) const
{
    return JWPLCUIEventLog::getRecord(index, out);
}

const char *JWPLC_DisplayClass::eventLabel(uint16_t code) const
{
    return JWPLCUIEventLog::label(code);
}

namespace JWPLCDisplay
{
    bool setEventLog(const JWPLC_UIEventLog &config)
    {
        return JWPLCUIEventLog::begin(config);
    }

    void logEvent(uint16_t code, uint8_t transition, uint8_t category, uint8_t severity, const char *desc)
    {
        JWPLCUIEventLog::logEvent(code, transition, category, severity, desc);
    }

    size_t eventCount()
    {
        return JWPLCUIEventLog::count();
    }

    void clearEvents()
    {
        JWPLCUIEventLog::clear();
    }
}
