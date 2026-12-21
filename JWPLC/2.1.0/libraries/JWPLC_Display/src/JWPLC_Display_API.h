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

    /// true cuando la pantalla ya arrancó y se puede dibujar.
    bool isReady() const;
    /// true si se ve la pantalla de estado (IDLE) del core y no la del usuario.
    bool isIdleMode() const;
    /// true cuando la botonera está lista.
    bool buttonsReady() const;

    /// Redibuja toda la pantalla en la próxima pasada.
    void forceRedraw();

    /// Pasa de la pantalla de estado (IDLE) a las páginas del usuario.
    void enterUserUI();
    /// Vuelve a la pantalla de estado (IDLE) del core.
    void goIdle();
    /// Reinicia el tiempo de inactividad (como si se pulsara una tecla).
    void notifyActivity();

    /// Cómo se sale de IDLE: IDLE_WAKE_ANY_BUTTON, IDLE_WAKE_BUTTON_ONLY o IDLE_WAKE_DISABLED.
    void setIdleWakeMode(IdleWakeMode mode);
    /// Modo actual para salir de IDLE.
    IdleWakeMode idleWakeMode() const;

    /// Tecla que sale de IDLE con IDLE_WAKE_BUTTON_ONLY (BTN_OK…).
    void setIdleWakeButton(uint8_t buttonId);
    /// Tecla configurada para salir de IDLE.
    uint8_t idleWakeButton() const;

    /// Cómo se vuelve a IDLE: IDLE_RETURN_TIMEOUT, IDLE_RETURN_ESC_ONLY, IDLE_RETURN_BUTTON_ONLY o IDLE_RETURN_DISABLED.
    void setIdleReturnMode(IdleReturnMode mode);
    /// Modo actual para volver a IDLE.
    IdleReturnMode idleReturnMode() const;

    /// Tecla que vuelve a IDLE con IDLE_RETURN_BUTTON_ONLY.
    void setIdleReturnButton(uint8_t buttonId);
    /// Tecla configurada para volver a IDLE.
    uint8_t idleReturnButton() const;

    /// Tiempo sin teclas (ms) para volver a IDLE con IDLE_RETURN_TIMEOUT.
    void setIdleTimeoutMs(uint32_t timeoutMs);
    /// Tiempo sin teclas (ms) para volver a IDLE.
    uint32_t idleTimeoutMs() const;

    /// Cada cuánto se refresca la pantalla de estado (ms).
    void setIdleRefreshPeriodMs(uint32_t ms);
    /// Periodo de refresco de la pantalla de estado (ms).
    uint32_t idleRefreshPeriodMs() const;

    /// Cada cuánto se refrescan las páginas del usuario (ms).
    void setUserRefreshPeriodMs(uint32_t ms);
    /// Periodo de refresco de las páginas del usuario (ms).
    uint32_t userRefreshPeriodMs() const;

    /// Modo de refresco de las páginas del usuario (periódico o a pedido con requestUserRefresh()).
    void setUserRefreshMode(JWPLC_UIRefreshMode mode);
    /// Modo de refresco de las páginas del usuario.
    JWPLC_UIRefreshMode userRefreshMode() const;
    /// Pide redibujar la página del usuario en la próxima pasada.
    void requestUserRefresh();

    /// Muestra la página del usuario número page (desde 0).
    void setUserPage(uint8_t page);
    /// Página del usuario que se ve (desde 0).
    uint8_t userPage() const;

    // Subvistas por página (hasta 8 subvistas 0..7 por cada página HMI).
    // Permiten cambiar el layout dentro de la misma página sin añadir pestañas al selector.

    /// Cambia la subvista (0..7) de una página sin añadir pestañas al selector.
    void setPageView(uint8_t page, uint8_t subView);
    /// Cambia la subvista (0..7) de una página sin añadir pestañas al selector.
    void setPageView(uint8_t subView);
    /// Subvista actual (0..7) de la página.
    uint8_t pageView(uint8_t page) const;
    /// Subvista actual (0..7) de la página.
    uint8_t pageView() const;

    // Navegación compacta Alpha11. Un conteo > 1 habilita el selector físico
    // NN/TT en la esquina superior derecha. El ID interno de página sigue
    // siendo 0-based; el indicador visible es 1-based.

    /// Cantidad de páginas del usuario; con más de 1 aparece el selector NN/TT.
    void setUserPageCount(uint8_t count);
    /// Cantidad de páginas del usuario.
    uint8_t userPageCount() const;
    /// true mientras el usuario está eligiendo página con el selector.
    bool isUserPageSelection() const;

    // Alpha15: indicador NN/TT de Alpha11 (36×12 px; invierte colores en
    // PAGE_CONTENT). Visible por defecto en (282, 3). El Designer lo mueve
    // (estilo "Contador NN/TT") o lo oculta cuando la barra NAV ya muestra su
    // propio contador.
#define JWPLC_UI_HAS_PAGE_INDICATOR_CONFIG 1
    /// Muestra u oculta el indicador NN/TT y lo ubica en x, y.
    void setPageIndicator(bool visible, int16_t x = 282, int16_t y = 3);

    /// Registra los campos de la HMI (los genera el HMI Designer). false si no caben.
    bool setFields(const JWPLC_UIField *fields, size_t count);
    /// Quita todos los campos registrados.
    void clearFields();
    /// Cantidad de campos registrados.
    size_t fieldCount() const;

    // MENU declarativo (ver JWPLC_UI_Menu.h). menuChanged() devuelve true una
    // vez por cada valor confirmado con OK; menuNode() dice qué nodo fue:
    //   if (JWPLC_Display.menuChanged(MENU_AJUSTES))
    //   {
    //       if (JWPLC_Display.menuNode() == NODO_SETPOINT) { ... }
    //   }
    // (La forma vieja con puntero, menuChanged(MENU, &nodo), sigue valiendo.)

    /// Registra los menús de la HMI (los genera el HMI Designer).
    bool setMenus(const JWPLC_UIMenu *menus, size_t count);
    /// Quita todos los menús.
    void clearMenus();
    /// Cantidad de menús registrados.
    size_t menuCount() const;
    /// true una vez por cada valor confirmado con OK en el menú menuId; menuNode() dice qué nodo fue.
    bool menuChanged(uint8_t menuId, uint8_t *nodeIndex = nullptr);
    /// Nodo del último cambio confirmado en un menú (ver menuChanged()).
    uint8_t menuNode() const;
    /// true mientras se edita un valor de un menú.
    bool menuEditing() const;

    // PixelMaps estáticos agrupados por página.
    //
    // setPixelMaps(): formato RGB565_RUN compatible, conservado sin cambios.
    // setPackedPixelMaps(): formato PACKED_SPAN16 generado automáticamente por
    // el Designer cuando reduce memoria/código y la paleta cabe en 16 colores.
    //
    // Ambos registros son mutuamente exclusivos. clearPixelMaps(),
    // pixelMapCount() y las funciones de visibilidad trabajan sobre el formato
    // activo, de modo que el sketch no necesita conocer la codificación elegida.

    /// Registra las imágenes de la HMI (formato RGB565_RUN, las genera el Designer).
    bool setPixelMaps(const JWPLC_UIPixelMap *maps, size_t count);
    /// Registra las imágenes de la HMI en formato comprimido (las genera el Designer).
    bool setPackedPixelMaps(const JWPLC_UIPixelPackedMap *maps, size_t count);
    /// Quita todas las imágenes registradas.
    void clearPixelMaps();
    /// Cantidad de imágenes registradas.
    size_t pixelMapCount() const;
    /// Muestra u oculta la imagen número index.
    bool setPixelMapVisible(size_t index, bool visible);
    /// true si la imagen número index está visible.
    bool isPixelMapVisible(size_t index) const;

    /// Valor de un campo de la HMI: número, true/false o texto. Solo se redibuja si cambió.
    template <typename T>
    bool setValue(uint8_t fieldId, T value)
    {
        return setNumericValue(fieldId, static_cast<double>(value));
    }

    /// Valor de un campo de la HMI: número, true/false o texto. Solo se redibuja si cambió.
    bool setValue(uint8_t fieldId, bool value)
    {
        return setBool(fieldId, value);
    }

    /// Valor de un campo de la HMI: número, true/false o texto. Solo se redibuja si cambió.
    bool setValue(uint8_t fieldId, const char *value)
    {
        return setText(fieldId, value);
    }

    /// Texto de un campo de la HMI. Solo se redibuja si cambió.
    bool setText(uint8_t fieldId, const char *value);
    /// Estado sí/no de un campo de la HMI (indicador, icono). Solo se redibuja si cambió.
    bool setBool(uint8_t fieldId, bool value);
    /// Valor de una barra de la HMI. Solo se redibuja si cambió.
    bool setBar(uint8_t fieldId, float value);
    /// Agrega una muestra (hasta 3 curvas) a una gráfica de tendencia de la HMI.
    bool setTrend(uint8_t fieldId, float value);
    /// Agrega una muestra (hasta 3 curvas) a una gráfica de tendencia de la HMI.
    bool setTrend(uint8_t fieldId, float v1, float v2);
    /// Agrega una muestra (hasta 3 curvas) a una gráfica de tendencia de la HMI.
    bool setTrend(uint8_t fieldId, float v1, float v2, float v3);
    /// ICON (JWPLC_UI_HAS_ICON): estado 0..N-1. setBool() también vale (0/1).
    bool setIconState(uint8_t fieldId, uint8_t state);

    /// Obliga a redibujar el campo fieldId.
    void invalidateField(uint8_t fieldId);
    /// Obliga a redibujar todos los campos.
    void invalidateAllFields();

    /// Descarta las teclas pendientes de la pantalla.
    void clearPendingInput();

    // Alias principal recomendado.

    /// Acceso a la pantalla para dibujar (mejor usar JWPLC_TFT directamente).
    JWPLC_TFTClass &tft();

    // Alias compatible/legible.

    /// Igual que tft(): acceso a la pantalla para dibujar.
    JWPLC_TFTClass &display();

    // Indicadores laterales de la pantalla IDLE.

    /// Enciende o apaga el indicador RUN de la pantalla de estado.
    void setRunLed(bool state);
    /// Estado del indicador RUN de la pantalla de estado.
    bool runLed() const;

    /// Enciende o apaga el indicador ERR (para código nuevo, mejor setErrCode()).
    void setErrLed(bool state);
    /// Estado del indicador ERR.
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

    /// Código de error de la aplicación (1..4 letras o números, p. ej. "E01"); vacío o "0" = sin error.
    bool setErrCode(const char *code);
    /// Código de error actual (vacío si no hay error).
    const char *errCode() const;
    /// Enciende o apaga el indicador BUS (RS-485) de la pantalla de estado.
    void setBusLed(bool state);
    /// Estado del indicador BUS.
    bool busLed() const;

    /// true: el indicador BUS lo maneja el core según el tráfico RS-485.
    void setBusLedAuto(bool enabled);
    /// true si el indicador BUS es automático.
    bool busLedAuto() const;

    /// Enciende o apaga el indicador ETH de la pantalla de estado.
    void setEthLed(bool state);
    /// Estado del indicador ETH.
    bool ethLed() const;
    /// true: el indicador ETH lo maneja el core según la red.
    void setEthLedAuto(bool enabled);
    /// true si el indicador ETH es automático.
    bool ethLedAuto() const;

    // Event Log (Alpha16)

    /// Activa el registro de eventos de la HMI con su configuración (lo genera el Designer).
    bool setEventLog(const struct JWPLC_UIEventLog &config);
    /// Registra un evento (código, transición, categoría, severidad y descripción opcional).
    void logEvent(uint16_t code, uint8_t transition = 1, uint8_t category = 3, uint8_t severity = 0, const char *desc = nullptr);
    /// Cantidad de eventos registrados.
    size_t eventCount() const;
    /// Borra el registro de eventos.
    void clearEvents();

    // Ventanas emergentes modales (I5-I6)

    /// Registra las ventanas emergentes de la HMI (las genera el Designer).
    bool setPopups(const JWPLC_UIPopup *popups, size_t count);
    /// Quita todas las ventanas emergentes.
    void clearPopups();
    /// Muestra una ventana emergente: registrada (por id) o rápida (tipo, título, mensaje).
    bool showPopup(uint8_t id);
    /// Muestra una ventana emergente: registrada (por id) o rápida (tipo, título, mensaje).
    bool showPopup(
        JWPLC_UIPopupPreset preset,
        const char *title,
        const char *message,
        const char *code = nullptr,
        uint16_t autoCloseMs = 0);
    /// Cierra la ventana emergente id (sin id, la que esté abierta).
    void dismissPopup(uint8_t id = JWPLC_UI_POPUP_NONE);
    /// true mientras hay una ventana emergente abierta.
    bool popupActive() const;
    /// true una vez cuando el usuario confirma con OK la ventana emergente id.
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
