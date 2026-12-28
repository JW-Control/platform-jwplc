// A21 C2: pantalla de sistema del JWPLC Basic (configuración de la placa).
//
// Es un modo propio de JWPLC_Display, aparte de la IDLE y del HMI del proyecto: ESC + OK juntos 3 s la abren (ver
// JWPLC_Display.cpp). El contenido (páginas MENU, textos de confirmación, comprobación del PIN) lo registra quien la
// provee (JWPLC_SysScreen); aquí sólo se dibuja y se maneja la botonera:
//
//   ┌ JWPLC Basic   ADMIN        08/12/2026 14:03:22 ┐  barra de título (hora con segundos)
//   │  MENU de la página (tarjetas)                   │  4..145
//   └ Estado │ Red │ RTU │ Programas ────────────────┘  pestañas, ◄► en la raíz
//
// - Las filas protegidas piden el PIN: se abre la página del PIN, se edita y se comprueba con el callback del
//   proveedor. Desbloqueado queda hasta salir (ESC en la raíz) o 5 min sin teclas.
// - Los nodos con confirmPopupId preguntan en un recuadro propio (texto del proveedor por id), no en las ventanas
//   emergentes del proyecto.
// - systemNotice() muestra un aviso (lo pide el proveedor desde su loop).
//
// Bus SPI: sólo se dibuja en jwplcSysScreenDraw(), que JWPLC_Display llama con el bus de la TFT tomado.

#include "JWPLC_Display_API.h"
#include "JWPLC_UI_SystemMenu.h"
#include "JWPLC_UI_SystemHooks.h"
#include "JWPLC_Display_Geometry.h"
#include <JWPLC_TFT.h>

#include <JWPLC_GlobalPeripherals.h>
#include <Arduino.h>

#include <cstdio>
#include <cstring>

namespace
{
    constexpr uint8_t MAX_PAGES = 4; // + la página del PIN
    constexpr uint8_t MAX_CONFIRMS = 8;
    constexpr int16_t SCREEN_W = JWPLC_DISPLAY_W;
    constexpr int16_t TITLE_H = 19;
    constexpr int16_t NAV_Y = JWPLC_DISPLAY_H - 20; // barra inferior (v2: 150)
    constexpr int16_t NAV_H = 20;
    constexpr uint32_t IDLE_EXIT_MS = 5UL * 60UL * 1000UL;

    constexpr uint16_t C_TITLE_BG = 0x09CC; // #0B3A66
    constexpr uint16_t C_GREEN = 0x3E8D;    // #3BD16F
    constexpr uint16_t C_GREY = 0x8410;
    constexpr uint16_t C_CARD = 0x18E3;
    constexpr uint16_t C_CARD_BORDER = 0x39E7;
    constexpr uint16_t C_TAB_ON = 0x055A;
    constexpr uint16_t C_CYAN = 0x07FF;
    constexpr uint16_t C_ORANGE = 0xFD20;

    enum Overlay : uint8_t
    {
        OVERLAY_NONE = 0,
        OVERLAY_CONFIRM,
        OVERLAY_NOTICE
    };

    JWPLC_UIMenu g_pages[MAX_PAGES + 1];
    const char *g_names[MAX_PAGES] = {nullptr, nullptr, nullptr, nullptr};
    uint8_t g_count = 0; // páginas del proveedor; la del PIN es g_count
    bool g_available = false;

    const char *const *g_confirmTitles = nullptr;
    const char *const *g_confirmTexts = nullptr;
    uint8_t g_confirmCount = 0;
    bool (*g_pinCheck)(const char *pin) = nullptr;

    char g_pinBuf[7] = "";
    JWPLC_UIMenuNode g_pinNodes[1];

    uint8_t g_page = 0;
    uint8_t g_returnPage = 0;
    Overlay g_overlay = OVERLAY_NONE;
    uint8_t g_confirmId = 0xFFU;
    bool g_waitRelease = false;
    uint32_t g_activityMs = 0;

    bool g_fullDirty = true;
    bool g_titleDirty = true;
    bool g_navDirty = true;
    bool g_boxDirty = false;
    bool g_menuDirty = false;
    bool g_drawnLocked = true;
    int16_t g_drawnSecond = -1;

    // Aviso pedido por el proveedor (loop) y tomado por la tarea de la pantalla.
    volatile bool g_noticeRequested = false;
    char g_noticeTitle[24] = "";
    char g_noticeText[80] = "";
    uint16_t g_noticeMs = 1500;
    uint32_t g_noticeUntil = 0;

    bool anyKeyDown()
    {
        return JWPLC_Buttons.isDown(BTN_LEFT) || JWPLC_Buttons.isDown(BTN_RIGHT) || JWPLC_Buttons.isDown(BTN_UP) ||
               JWPLC_Buttons.isDown(BTN_DOWN) || JWPLC_Buttons.isDown(BTN_OK) || JWPLC_Buttons.isDown(BTN_ESC);
    }

    bool onPinPage()
    {
        return g_page == g_count;
    }

    void setPage(uint8_t page)
    {
        g_page = page;
        JWPLCUISysMenu::invalidate(page);
        g_fullDirty = true;
    }

    void openBox(Overlay kind)
    {
        g_overlay = kind;
        g_boxDirty = true;
    }

    void closeBox()
    {
        g_overlay = OVERLAY_NONE;
        g_fullDirty = true; // lo que tapaba el recuadro
    }

    void showNotice(const char *title, const char *text, uint16_t ms)
    {
        strncpy(g_noticeTitle, title != nullptr ? title : "", sizeof(g_noticeTitle) - 1);
        g_noticeTitle[sizeof(g_noticeTitle) - 1] = '\0';
        strncpy(g_noticeText, text != nullptr ? text : "", sizeof(g_noticeText) - 1);
        g_noticeText[sizeof(g_noticeText) - 1] = '\0';
        g_noticeUntil = millis() + (ms > 0 ? ms : 1500);
        openBox(OVERLAY_NOTICE);
    }

    // ------------------------------------------------------------------ dibujo
    void glcd(JWPLC_TFTClass &t, int16_t x, int16_t y, const char *s, uint16_t fg, uint16_t bg, uint8_t size = 1)
    {
        t.setFont(JWPLC_FONT_GLCD);
        t.setTextSize(size);
        t.setTextColor(fg, bg);
        t.setCursor(x, y);
        t.print(s);
    }

    void drawTitle(JWPLC_TFTClass &t)
    {
        t.fillRect(0, 0, 190, TITLE_H, C_TITLE_BG);
        t.setFont(JWPLC_FONT_SANS_BOLD_9);
        t.setTextSize(1);
        t.setTextColor(JWPLC_TFT_WHITE);
        t.setCursor(4, 14);
        t.print("JWPLC Basic");
        const int16_t nameEnd = (int16_t)(4 + t.textWidth("JWPLC Basic"));
        t.setFont(JWPLC_FONT_GLCD);
        const bool locked = JWPLCUISysMenu::locked();
        if (!locked) // a la derecha del nombre, sin taparlo (y antes de la hora, x = 190)
            glcd(t, (int16_t)(nameEnd + 14 < 158 ? nameEnd + 14 : 158), 6, "ADMIN", C_GREEN, C_TITLE_BG);
        g_drawnLocked = locked;
        g_titleDirty = false;
    }

    void drawTime(JWPLC_TFTClass &t, const JWPLC_RTCState *rtc)
    {
        char text[24];
        if (rtc != nullptr && rtc->valid)
        {
            snprintf(text, sizeof(text), "%02u/%02u/%04u %02u:%02u:%02u", (unsigned)rtc->day, (unsigned)rtc->month,
                     (unsigned)rtc->year, (unsigned)rtc->hour, (unsigned)rtc->minute, (unsigned)rtc->second);
            g_drawnSecond = rtc->second;
        }
        else
        {
            strcpy(text, "--/--/---- --:--:--");
            g_drawnSecond = -2;
        }
        t.fillRect(190, 0, SCREEN_W - 190, TITLE_H, C_TITLE_BG);
        glcd(t, SCREEN_W - 4 - 19 * 6, 6, text, JWPLC_TFT_WHITE, C_TITLE_BG);
    }

    void drawNav(JWPLC_TFTClass &t)
    {
        t.fillRect(0, NAV_Y, SCREEN_W, NAV_H, JWPLC_TFT_BLACK);
        if (g_count == 0)
            return;
        const int16_t w = (int16_t)((SCREEN_W - 8) / g_count);
        for (uint8_t i = 0; i < g_count; ++i)
        {
            const bool on = (i == g_page) || (onPinPage() && i == g_returnPage);
            const int16_t x = (int16_t)(4 + i * w);
            const uint16_t bg = on ? C_TAB_ON : C_CARD;
            t.fillRoundRect(x + 1, NAV_Y + 2, w - 2, NAV_H - 4, 3, bg);
            const char *name = g_names[i] != nullptr ? g_names[i] : "";
            const int16_t tw = (int16_t)(strlen(name) * 6);
            glcd(t, (int16_t)(x + (w - tw) / 2), NAV_Y + 6, name, on ? JWPLC_TFT_WHITE : C_GREY, bg);
        }
        g_navDirty = false;
    }

    // Texto en hasta 3 líneas de ~40 caracteres, cortando en espacios.
    void drawWrapped(JWPLC_TFTClass &t, int16_t x, int16_t y, const char *text, uint16_t fg, uint16_t bg)
    {
        constexpr uint8_t COLS = 40;
        char line[COLS + 1];
        const char *p = text;
        for (uint8_t row = 0; row < 3 && *p != '\0'; ++row)
        {
            size_t n = strlen(p);
            if (n > COLS)
            {
                n = COLS;
                while (n > 0 && p[n] != ' ')
                    n--;
                if (n == 0)
                    n = COLS;
            }
            memcpy(line, p, n);
            line[n] = '\0';
            glcd(t, x, (int16_t)(y + row * 11), line, fg, bg);
            p += n;
            while (*p == ' ')
                p++;
        }
    }

    void drawBox(JWPLC_TFTClass &t)
    {
        const int16_t x = 30, y = 36, w = 260, h = 96;
        const bool confirm = g_overlay == OVERLAY_CONFIRM;
        const uint16_t border = confirm ? C_CYAN : C_ORANGE;
        t.fillRoundRect(x, y, w, h, 6, C_CARD);
        t.drawRoundRect(x, y, w, h, 6, border);
        t.fillRect(x + 2, y + 2, w - 4, 18, confirm ? C_TAB_ON : C_TITLE_BG);

        const char *title = g_noticeTitle;
        const char *text = g_noticeText;
        if (confirm)
        {
            title = (g_confirmTitles != nullptr && g_confirmId < g_confirmCount) ? g_confirmTitles[g_confirmId] : "Confirmar";
            text = (g_confirmTexts != nullptr && g_confirmId < g_confirmCount) ? g_confirmTexts[g_confirmId] : "Continuar?";
        }
        glcd(t, x + 8, y + 7, title, JWPLC_TFT_WHITE, confirm ? C_TAB_ON : C_TITLE_BG);
        drawWrapped(t, x + 10, y + 30, text, JWPLC_TFT_WHITE, C_CARD);
        if (confirm)
            glcd(t, x + 10, y + h - 16, "OK = si        ESC = no", C_CYAN, C_CARD);
        g_boxDirty = false;
    }

    void buildPinPage()
    {
        g_pinNodes[0] = JWPLC_UIMenuEditPin(JWPLC_UI_MENU_ROOT, "PIN", g_pinBuf, 4);
        JWPLC_UIMenu pin = g_pages[0];
        pin.id = 0xF0;
        pin.title = "Ingrese el PIN (OK confirma)";
        pin.nodes = g_pinNodes;
        pin.nodeCount = 1;
        g_pages[g_count] = pin;
    }
}

// ---------------------------------------------------------------------- ganchos (JWPLC_Display.cpp)

bool jwplcSysScreenAvailable()
{
    return g_available;
}

void jwplcSysScreenEnter()
{
    JWPLCUISysMenu::setLocked(true);
    for (uint8_t i = 0; i <= g_count; ++i)
        JWPLCUISysMenu::reset(i);
    g_page = 0;
    g_returnPage = 0;
    g_overlay = OVERLAY_NONE;
    g_waitRelease = true; // ESC + OK siguen apretadas
    g_activityMs = millis();
    g_fullDirty = true;
    g_noticeRequested = false;
}

void jwplcSysScreenExit()
{
    uint8_t id;
    if (JWPLCUISysMenu::confirmPending(&id))
        JWPLCUISysMenu::resolveConfirm(false);
    JWPLCUISysMenu::setLocked(true);
    memset(g_pinBuf, 0, sizeof(g_pinBuf));
    g_overlay = OVERLAY_NONE;
}

bool jwplcSysScreenInput()
{
    const uint32_t now = millis();

    if (g_noticeRequested)
    {
        g_noticeRequested = false;
        g_noticeUntil = now + g_noticeMs;
        openBox(OVERLAY_NOTICE);
    }

    if (g_waitRelease)
    {
        if (anyKeyDown())
            return false;
        g_waitRelease = false;
        JWPLC_Buttons.clearPendingInput();
    }

    if (anyKeyDown())
        g_activityMs = now;
    else if (now - g_activityMs >= IDLE_EXIT_MS)
        return true;

    if (g_overlay == OVERLAY_CONFIRM)
    {
        if (JWPLC_Buttons.pressed(BTN_OK))
        {
            JWPLC_Buttons.clearPendingInput();
            closeBox();
            JWPLCUISysMenu::resolveConfirm(true);
        }
        else if (JWPLC_Buttons.pressed(BTN_ESC))
        {
            JWPLC_Buttons.clearPendingInput();
            closeBox();
            JWPLCUISysMenu::resolveConfirm(false);
        }
        return false;
    }
    if (g_overlay == OVERLAY_NOTICE)
    {
        if ((int32_t)(now - g_noticeUntil) >= 0 || JWPLC_Buttons.pressed(BTN_OK) || JWPLC_Buttons.pressed(BTN_ESC))
        {
            JWPLC_Buttons.clearPendingInput();
            closeBox();
        }
        return false;
    }

    if (onPinPage())
    {
        JWPLCUISysMenu::handleInput(g_page);
        uint8_t node;
        if (JWPLCUISysMenu::changed(g_page, &node))
        {
            const bool ok = g_pinCheck != nullptr && g_pinCheck(g_pinBuf);
            memset(g_pinBuf, 0, sizeof(g_pinBuf));
            setPage(g_returnPage);
            if (ok)
            {
                JWPLCUISysMenu::setLocked(false);
                g_titleDirty = true;
                showNotice("PIN", "Desbloqueado", 1200);
            }
            else
            {
                showNotice("PIN", "PIN incorrecto", 1800);
            }
        }
        else if (!JWPLCUISysMenu::editing(g_page))
        {
            setPage(g_returnPage); // ESC: sin cambios
        }
        g_menuDirty = JWPLCUISysMenu::poll(g_page);
        return false;
    }

    if (JWPLCUISysMenu::atRoot(g_page))
    {
        if (JWPLC_Buttons.pressed(BTN_ESC))
        {
            JWPLC_Buttons.clearPendingInput();
            return true;
        }
        if (JWPLC_Buttons.pressed(BTN_LEFT) && g_count > 1)
        {
            setPage((uint8_t)((g_page + g_count - 1) % g_count));
            JWPLCUISysMenu::reset(g_page);
            g_navDirty = true;
        }
        else if (JWPLC_Buttons.pressed(BTN_RIGHT) && g_count > 1)
        {
            setPage((uint8_t)((g_page + 1) % g_count));
            JWPLCUISysMenu::reset(g_page);
            g_navDirty = true;
        }
    }

    JWPLCUISysMenu::handleInput(g_page);

    if (JWPLCUISysMenu::unlockRequested())
    {
        if (g_pinCheck == nullptr)
        {
            showNotice("PIN", "No disponible", 1500);
        }
        else
        {
            g_returnPage = g_page;
            memset(g_pinBuf, 0, sizeof(g_pinBuf));
            JWPLCUISysMenu::startEditFirst(g_count);
            g_page = g_count;
            g_fullDirty = true;
            g_navDirty = true;
        }
    }

    uint8_t id;
    if (g_overlay == OVERLAY_NONE && JWPLCUISysMenu::confirmPending(&id))
    {
        g_confirmId = id;
        openBox(OVERLAY_CONFIRM);
    }

    if (JWPLCUISysMenu::locked() != g_drawnLocked)
        g_titleDirty = true;

    g_menuDirty = JWPLCUISysMenu::poll(g_page);
    return false;
}

bool jwplcSysScreenNeedsDraw(const JWPLC_RTCState *rtc)
{
    const int16_t second = (rtc != nullptr && rtc->valid) ? (int16_t)rtc->second : -2;
    return g_fullDirty || g_titleDirty || g_navDirty || g_boxDirty || g_menuDirty || second != g_drawnSecond;
}

void jwplcSysScreenDraw(JWPLC_TFTClass &t, const JWPLC_RTCState *rtc, bool full)
{
    if (full || g_fullDirty)
    {
        t.fillScreen(JWPLC_TFT_BLACK);
        drawTitle(t);
        drawTime(t, rtc);
        JWPLCUISysMenu::drawFull(g_page, t);
        drawNav(t);
        if (g_overlay != OVERLAY_NONE)
            drawBox(t);
        g_fullDirty = false;
        g_menuDirty = false;
        t.setFont(JWPLC_FONT_GLCD);
        return;
    }

    if (g_titleDirty)
        drawTitle(t);
    const int16_t second = (rtc != nullptr && rtc->valid) ? (int16_t)rtc->second : -2;
    if (second != g_drawnSecond)
        drawTime(t, rtc);
    if (g_overlay != OVERLAY_NONE)
    {
        if (g_boxDirty)
            drawBox(t);
    }
    else if (g_menuDirty)
    {
        JWPLCUISysMenu::drawDirty(g_page, t);
    }
    g_menuDirty = false;
    if (g_navDirty)
        drawNav(t);
    t.setFont(JWPLC_FONT_GLCD);
}

// ---------------------------------------------------------------------- API (JWPLC_Display)

bool JWPLC_DisplayClass::setSystemPages(const JWPLC_UIMenu *pages, const char *const *names, uint8_t count)
{
    if (pages == nullptr || count == 0 || count > MAX_PAGES)
        return false;
    for (uint8_t i = 0; i < count; ++i)
    {
        g_pages[i] = pages[i];
        g_names[i] = (names != nullptr) ? names[i] : nullptr;
    }
    g_count = count;
    buildPinPage();
    g_available = JWPLCUISysMenu::setPages(g_pages, (uint8_t)(count + 1));
    return g_available;
}

void JWPLC_DisplayClass::setSystemConfirmTexts(const char *const *titles, const char *const *texts, uint8_t count)
{
    g_confirmTitles = titles;
    g_confirmTexts = texts;
    g_confirmCount = (count > MAX_CONFIRMS) ? MAX_CONFIRMS : count;
}

void JWPLC_DisplayClass::setSystemPinCheck(bool (*check)(const char *pin))
{
    g_pinCheck = check;
}

bool JWPLC_DisplayClass::systemLocked() const
{
    return JWPLCUISysMenu::locked();
}

bool JWPLC_DisplayClass::systemChanged(uint8_t *page, uint8_t *node)
{
    for (uint8_t i = 0; i < g_count; ++i)
    {
        if (JWPLCUISysMenu::changed(i, node))
        {
            if (page != nullptr)
                *page = i;
            return true;
        }
    }
    return false;
}

void JWPLC_DisplayClass::systemNotice(const char *title, const char *text, uint16_t ms)
{
    strncpy(g_noticeTitle, title != nullptr ? title : "", sizeof(g_noticeTitle) - 1);
    g_noticeTitle[sizeof(g_noticeTitle) - 1] = '\0';
    strncpy(g_noticeText, text != nullptr ? text : "", sizeof(g_noticeText) - 1);
    g_noticeText[sizeof(g_noticeText) - 1] = '\0';
    g_noticeMs = ms > 0 ? ms : 1500;
    g_noticeRequested = true;
    jwplcSystemForceDisplayRefresh();
}
