#ifndef JWPLC_DISPLAY_API_H
#define JWPLC_DISPLAY_API_H

#include <Arduino.h>
#include <JWPLC_UI.h>
#include <JWPLC_Icons.h>
#include <JWPLC_UI_PixelMap.h>
#include <JWPLC_TFT.h>

// =====================================================
// JWPLC_DisplayClass
// API pública estilo objeto para el display JWPLC.
//
// Esta clase es liviana y puede exponerse desde JWPLC_Display_Auto.h
// sin incluir headers pesados del display.
// =====================================================

// A22 (R3.4.1): textos de una confirmación de la pantalla de sistema, los llena quien la provee al pedirse.
// question: pregunta (GLCD ×3, una o dos líneas); line1/line2: resumen; verb: «REINICIAR», «GUARDAR»…;
// stops: muestra «SE DETIENE EL PROGRAMA» (si no, note); note: nota bajo el resumen («SIN REINICIAR EL PLC»).
struct JWPLC_SysConfirmText
{
    const char *question = nullptr;
    const char *line1 = nullptr;
    const char *line2 = nullptr;
    const char *line3 = nullptr; // con line3, la pregunta va en letra mediana y hay sitio para cuatro líneas; «!» al principio = en ámbar
    const char *line4 = nullptr;
    const char *verb = nullptr;
    const char *note = nullptr;
    bool stops = false;
    const char *rejectTitle = nullptr; // ahora no se puede: en vez de preguntar sale este aviso y no cambia nada
    const char *rejectText = nullptr;  // líneas separadas con «\n»
    bool choose = false; // CANCELAR / verb con ▲ ▼, empezando en CANCELAR: para lo que no tiene vuelta atrás
};

class JWPLC_DisplayClass
{
public:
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

    bool isReady() const;
    bool isIdleMode() const;
    bool buttonsReady() const;

    void forceRedraw();

    void enterUserUI();
    void goIdle();
    void notifyActivity();

    void setIdleWakeMode(IdleWakeMode mode);
    IdleWakeMode idleWakeMode() const;

    void setIdleWakeButton(uint8_t buttonId);
    uint8_t idleWakeButton() const;

    void setIdleReturnMode(IdleReturnMode mode);
    IdleReturnMode idleReturnMode() const;

    void setIdleReturnButton(uint8_t buttonId);
    uint8_t idleReturnButton() const;

    void setIdleTimeoutMs(uint32_t timeoutMs);
    uint32_t idleTimeoutMs() const;

    void setIdleRefreshPeriodMs(uint32_t ms);
    uint32_t idleRefreshPeriodMs() const;

    void setUserRefreshPeriodMs(uint32_t ms);
    uint32_t userRefreshPeriodMs() const;

    void setUserRefreshMode(JWPLC_UIRefreshMode mode);
    JWPLC_UIRefreshMode userRefreshMode() const;
    void requestUserRefresh();

    void setUserPage(uint8_t page);
    uint8_t userPage() const;

    // Subvistas por página (hasta 8 subvistas 0..7 por cada página HMI).
    // Permiten cambiar el layout dentro de la misma página sin añadir pestañas al selector.
    void setPageView(uint8_t page, uint8_t subView);
    void setPageView(uint8_t subView);
    uint8_t pageView(uint8_t page) const;
    uint8_t pageView() const;

    // Navegación compacta Alpha11. Un conteo > 1 habilita el selector físico
    // NN/TT en la esquina superior derecha. El ID interno de página sigue
    // siendo 0-based; el indicador visible es 1-based.
    void setUserPageCount(uint8_t count);
    uint8_t userPageCount() const;
    bool isUserPageSelection() const;

    // Alpha15: indicador NN/TT de Alpha11 (36×12 px; invierte colores en
    // PAGE_CONTENT). Visible por defecto en (282, 3). El Designer lo mueve
    // (estilo "Contador NN/TT") o lo oculta cuando la barra NAV ya muestra su
    // propio contador.
#define JWPLC_UI_HAS_PAGE_INDICATOR_CONFIG 1
    void setPageIndicator(bool visible, int16_t x = 282, int16_t y = 3);

    bool setFields(const JWPLC_UIField *fields, size_t count);
    void clearFields();
    size_t fieldCount() const;

    // MENU declarativo (ver JWPLC_UI_Menu.h). menuChanged() devuelve true una
    // vez por cada valor confirmado con OK; menuNode() dice qué nodo fue:
    //   if (JWPLC_Display.menuChanged(MENU_AJUSTES))
    //   {
    //       if (JWPLC_Display.menuNode() == NODO_SETPOINT) { ... }
    //   }
    // (La forma vieja con puntero, menuChanged(MENU, &nodo), sigue valiendo.)
    bool setMenus(const JWPLC_UIMenu *menus, size_t count);
    void clearMenus();
    size_t menuCount() const;
    bool menuChanged(uint8_t menuId, uint8_t *nodeIndex = nullptr);
    uint8_t menuNode() const;
    bool menuEditing() const;

    // A21: PIN de administrador sobre los nodos protegidos (JWPLC_UIMenuNodeLocked).
    //   JWPLC_Display.setMenuLocked(true);
    //   if (JWPLC_Display.menuUnlockRequested()) { /* pedir el PIN */ }
    //   JWPLC_Display.menuUnlockMenu() / menuUnlockNode(): qué nodo lo pidió.
    void setMenuLocked(bool locked);
    bool menuLocked() const;
    bool menuUnlockRequested();
    uint8_t menuUnlockMenu() const;
    uint8_t menuUnlockNode() const;

    // A21 C2: pantalla de sistema (configuración de la placa). La registra la librería JWPLC_SysScreen (no el
    // sketch). Con páginas registradas, ESC + OK juntos 3 s la abren desde la IDLE o el HMI del proyecto; ESC en la
    // raíz vuelve a la IDLE. Las filas protegidas piden el PIN (check), los nodos con confirmPopupId = i preguntan
    // con titles[i] / texts[i], y systemChanged() informa ediciones y acciones confirmadas (como menuChanged()).
    bool setSystemPages(const JWPLC_UIMenu *pages, const char *const *names, uint8_t count);
    void setSystemConfirmTexts(const char *const *titles, const char *const *texts, uint8_t count);
    void setSystemPinCheck(bool (*check)(const char *pin));
    // A22: páginas en estilo BAR. pages[0] es la raíz (una ACTION por categoría, cabecera sin ruta) y pages[1..] las
    // categorías: OK en la opción i de la raíz abre pages[i + 1]; ESC en una categoría vuelve a la raíz con el cursor
    // donde estaba. fill(id, &t) da los textos de cada confirmación.
    void setSystemConfirmProvider(void (*fill)(uint8_t id, JWPLC_SysConfirmText *out));
    // A22: luz de la TFT (sólo v3): brillo 10..100 %, atenuación al 50 % y apagado en s desde la última tecla
    // (0 = nunca), con transición de 2 s. La primera tecla con la luz baja sólo despierta.
    void setBacklightConfig(uint8_t percent, uint16_t dimSec, uint16_t offSec);
    // A22: retorno de USER a IDLE fijado en la placa (s; 0 = el del proyecto).
    void setSystemIdleReturn(uint16_t seconds);
    void enterSystem();
    bool systemActive() const;
    bool systemLocked() const;
    void systemLock();                  // cierra la sesión de administrador
    void systemBack(uint8_t levels);    // sube niveles en la vista abierta, sin preguntar
    void systemSelect(uint8_t node);    // lleva el cursor a una fila de la vista abierta
    bool systemChanged(uint8_t *page, uint8_t *node);
    void systemNotice(const char *title, const char *text, uint16_t ms = 1500);
    // A22: pregunta que no nace del menú (p. ej. la web pide detener el PLC). Se muestra desde cualquier vista, con los
    // textos de fill(id, &t); al rechazarla o vencer vuelve a la vista de origen. Tras OK sigue en la pantalla de sistema.
    enum SystemAnswer : uint8_t
    {
        SYSTEM_ASK_NONE = 0,
        SYSTEM_ASK_WAITING,
        SYSTEM_ASK_OK,
        SYSTEM_ASK_REJECTED,
        SYSTEM_ASK_TIMEOUT
    };
    void systemAsk(uint8_t confirmId, uint16_t seconds);
    SystemAnswer systemAskResult() const;

    // PixelMaps estáticos agrupados por página.
    //
    // setPixelMaps(): formato RGB565_RUN compatible, conservado sin cambios.
    // setPackedPixelMaps(): formato PACKED_SPAN16 generado automáticamente por
    // el Designer cuando reduce memoria/código y la paleta cabe en 16 colores.
    //
    // Ambos registros son mutuamente exclusivos. clearPixelMaps(),
    // pixelMapCount() y las funciones de visibilidad trabajan sobre el formato
    // activo, de modo que el sketch no necesita conocer la codificación elegida.
    bool setPixelMaps(const JWPLC_UIPixelMap *maps, size_t count);
    bool setPackedPixelMaps(const JWPLC_UIPixelPackedMap *maps, size_t count);
    void clearPixelMaps();
    size_t pixelMapCount() const;
    bool setPixelMapVisible(size_t index, bool visible);
    bool isPixelMapVisible(size_t index) const;

    template <typename T>
    bool setValue(uint8_t fieldId, T value)
    {
        return setNumericValue(fieldId, static_cast<double>(value));
    }

    bool setValue(uint8_t fieldId, bool value)
    {
        return setBool(fieldId, value);
    }

    bool setValue(uint8_t fieldId, const char *value)
    {
        return setText(fieldId, value);
    }

    bool setText(uint8_t fieldId, const char *value);
    bool setBool(uint8_t fieldId, bool value);
    bool setBar(uint8_t fieldId, float value);
    bool setTrend(uint8_t fieldId, float value);
    bool setTrend(uint8_t fieldId, float v1, float v2);
    bool setTrend(uint8_t fieldId, float v1, float v2, float v3);
    // ICON (JWPLC_UI_HAS_ICON): estado 0..N-1. setBool() también vale (0/1).
    bool setIconState(uint8_t fieldId, uint8_t state);

    void invalidateField(uint8_t fieldId);
    void invalidateAllFields();

    void clearPendingInput();

    // Alias principal recomendado.
    JWPLC_TFTClass &tft();

    // Alias compatible/legible.
    JWPLC_TFTClass &display();

    // Indicadores laterales de la pantalla IDLE.
    void setRunLed(bool state);
    bool runLed() const;

    void setErrLed(bool state);
    bool errLed() const;

    // Código ERR definido por la aplicación.
    //
    // Formato:
    //   - 1..4 caracteres A-Z / 0-9.
    //   - minúsculas se normalizan a mayúsculas.
    //   - vacío, nullptr o sólo ceros significan "sin error".
    //   - una entrada inválida conserva el estado anterior.
    //
    // setErrLed(bool) se conserva por compatibilidad; para código nuevo
    // se recomienda setErrCode().
    bool setErrCode(const char *code);
    const char *errCode() const;
    void setBusLed(bool state);
    bool busLed() const;

    void setBusLedAuto(bool enabled);
    bool busLedAuto() const;

    void setEthLed(bool state);
    bool ethLed() const;
    void setEthLedAuto(bool enabled);
    bool ethLedAuto() const;

    // Event Log (Alpha16)
    bool setEventLog(const struct JWPLC_UIEventLog &config);
    void logEvent(uint16_t code, uint8_t transition = 1, uint8_t category = 3, uint8_t severity = 0, const char *desc = nullptr);
    size_t eventCount() const;
    // A22: registro i (0 = el más reciente) y texto de un código, para la vista EVENTOS de CONFIG.
    bool eventRecord(size_t index, struct JWPLC_UIEventRecord &out) const;
    const char *eventLabel(uint16_t code) const;
    void clearEvents();

    // Ventanas emergentes modales (I5-I6)
    bool setPopups(const JWPLC_UIPopup *popups, size_t count);
    void clearPopups();
    bool showPopup(uint8_t id);
    bool showPopup(
        JWPLC_UIPopupPreset preset,
        const char *title,
        const char *message,
        const char *code = nullptr,
        uint16_t autoCloseMs = 0);
    void dismissPopup(uint8_t id = JWPLC_UI_POPUP_NONE);
    bool popupActive() const;
    bool popupConfirmed(uint8_t id);

private:
    bool setNumericValue(uint8_t fieldId, double value);
};

// Objeto global recomendado para sketches.
extern JWPLC_DisplayClass JWPLC_Display;

// =====================================================
// Alias globales de compatibilidad y uso directo.
//
// Arduino IDE recibe sugerencias contextuales desde la extensión JWPLC al
// escribir los setters habituales; no es necesario introducir namespaces
// adicionales que ensucien el autocompletado global.
// =====================================================

using JWPLC_DisplayIdleWakeMode = JWPLC_DisplayClass::IdleWakeMode;

static constexpr JWPLC_DisplayIdleWakeMode IDLE_WAKE_ANY_BUTTON =
    JWPLC_DisplayClass::IDLE_WAKE_ANY_BUTTON;

static constexpr JWPLC_DisplayIdleWakeMode IDLE_WAKE_BUTTON_ONLY =
    JWPLC_DisplayClass::IDLE_WAKE_BUTTON_ONLY;

static constexpr JWPLC_DisplayIdleWakeMode IDLE_WAKE_DISABLED =
    JWPLC_DisplayClass::IDLE_WAKE_DISABLED;

using JWPLC_DisplayIdleReturnMode = JWPLC_DisplayClass::IdleReturnMode;

static constexpr JWPLC_DisplayIdleReturnMode IDLE_RETURN_TIMEOUT =
    JWPLC_DisplayClass::IDLE_RETURN_TIMEOUT;

static constexpr JWPLC_DisplayIdleReturnMode IDLE_RETURN_ESC_ONLY =
    JWPLC_DisplayClass::IDLE_RETURN_ESC_ONLY;

static constexpr JWPLC_DisplayIdleReturnMode IDLE_RETURN_DISABLED =
    JWPLC_DisplayClass::IDLE_RETURN_DISABLED;

static constexpr JWPLC_DisplayIdleReturnMode IDLE_RETURN_BUTTON_ONLY =
    JWPLC_DisplayClass::IDLE_RETURN_BUTTON_ONLY;

#endif // JWPLC_DISPLAY_API_H
