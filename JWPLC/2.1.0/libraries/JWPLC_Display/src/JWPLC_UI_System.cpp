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
//   proveedor. La sesión dura hasta salir, 120 s sin teclas o systemLock(). Cinco PIN errados seguidos bloquean el acceso 60 s.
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
    constexpr uint8_t MAX_PAGES = 5; // + la página del PIN (A22: raíz + 4 categorías)
    constexpr uint8_t MAX_CONFIRMS = 8;
    constexpr int16_t SCREEN_W = JWPLC_DISPLAY_W;
    constexpr int16_t TITLE_H = 19;
    constexpr int16_t NAV_Y = JWPLC_DISPLAY_H - 20; // barra inferior (v2: 150)
    constexpr int16_t NAV_H = 20;
    constexpr uint32_t IDLE_EXIT_MS = 5UL * 60UL * 1000UL;
    constexpr uint32_t SESSION_MS = 120UL * 1000UL;  // sin teclas: se cierra la sesión de administrador
    constexpr uint8_t PIN_TRIES = 5;
    constexpr uint32_t PIN_LOCK_MS = 60UL * 1000UL;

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
        OVERLAY_NOTICE,
        OVERLAY_ASK // pregunta pedida con systemAsk()
    };

    JWPLC_UIMenu g_pages[MAX_PAGES + 1];
    const char *g_names[MAX_PAGES] = {nullptr, nullptr, nullptr, nullptr};
    uint8_t g_count = 0; // páginas del proveedor; la del PIN es g_count
    bool g_available = false;

    const char *const *g_confirmTitles = nullptr;
    const char *const *g_confirmTexts = nullptr;
    uint8_t g_confirmCount = 0;
    bool (*g_pinCheck)(const char *pin) = nullptr;

    // A22 (R3.4.1): páginas en estilo BAR. La página 0 es la raíz con las categorías; las demás, una por categoría.
    bool g_bar = false;
    void (*g_confirmFill)(uint8_t id, JWPLC_SysConfirmText *out) = nullptr;

    char g_pinBuf[7] = "";
    JWPLC_UIMenuNode g_pinNodes[1];

    uint8_t g_page = 0;
    uint8_t g_returnPage = 0;
    Overlay g_overlay = OVERLAY_NONE;
    uint8_t g_confirmId = 0xFFU;
    bool g_confirmChoose = false; // la confirmación abierta tiene CANCELAR / acción
    bool g_confirmYes = false;    // opción marcada
    bool g_waitRelease = false;
    uint32_t g_activityMs = 0;

    // Intentos de PIN. Solo en RAM y no se reinician al salir de CONFIG: entrar otra vez no levanta el bloqueo.
    uint8_t g_pinFails = 0;
    bool g_pinBlocked = false;
    uint32_t g_pinBlockedAt = 0;
    int16_t g_blockShown = -1; // segundos dibujados en el aviso ACCESO BLOQUEADO; -1 = ese aviso no está abierto
    uint32_t g_pinKey = 0;     // cifras ya dibujadas
    bool g_pinFooterLast = false;

    int16_t pinBlockedLeft()
    {
        const uint32_t ms = millis() - g_pinBlockedAt;
        if (!g_pinBlocked || ms >= PIN_LOCK_MS)
        {
            g_pinBlocked = false;
            return 0;
        }
        return (int16_t)((PIN_LOCK_MS - ms + 999) / 1000);
    }

    uint32_t pinKey()
    {
        uint8_t cursor, digits;
        const uint8_t *d = JWPLCUISysMenu::pinEdit(g_count, &cursor, &digits);
        uint32_t k = 1u + cursor;
        for (uint8_t i = 0; i < digits; ++i)
            k = k * 11u + (uint32_t)(d[i] - '0');
        return k;
    }

    bool g_fullDirty = true;
    bool g_titleDirty = true;
    bool g_navDirty = true;
    bool g_boxDirty = false;
    bool g_menuDirty = false;
    bool g_drawnLocked = true;
    int16_t g_drawnSecond = -1;

    // Pregunta pedida con systemAsk() y tomada por la tarea de la pantalla.
    volatile bool g_askRequested = false;
    volatile uint8_t g_askAnswer = JWPLC_DisplayClass::SYSTEM_ASK_NONE;
    volatile uint8_t g_askId = 0;
    volatile uint16_t g_askSeconds = 60;
    uint32_t g_askUntil = 0;
    int16_t g_askLeft = -1;      // segundos ya dibujados
    bool g_askOpened = false;    // la pantalla de sistema se abrió solo para preguntar

    int16_t askLeft()
    {
        const int32_t ms = (int32_t)(g_askUntil - millis());
        return ms > 0 ? (int16_t)((ms + 999) / 1000) : 0;
    }

    // Aviso pedido por el proveedor (loop) y tomado por la tarea de la pantalla.
    volatile bool g_noticeRequested = false;
    char g_noticeTitle[24] = "";
    char g_noticeText[80] = "";

    // Copia el aviso con la Ñ en el código de la fuente GLCD (así cada carácter ocupa una celda al partir las líneas).
    void setNoticeText(const char *text)
    {
        size_t n = 0;
        for (const uint8_t *c = (const uint8_t *)(text != nullptr ? text : ""); *c != '\0' && n + 1 < sizeof(g_noticeText); ++c)
        {
            if (c[0] == 0xC3 && (c[1] == 0x91 || c[1] == 0xB1))
                g_noticeText[n++] = (char)(*++c == 0x91 ? 0xA5 : 0xA4);
            else
                g_noticeText[n++] = (char)*c;
        }
        g_noticeText[n] = '\0';
    }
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
        g_blockShown = -1;
        g_fullDirty = true; // lo que tapaba el recuadro
    }

    void showNotice(const char *title, const char *text, uint16_t ms)
    {
        strncpy(g_noticeTitle, title != nullptr ? title : "", sizeof(g_noticeTitle) - 1);
        g_noticeTitle[sizeof(g_noticeTitle) - 1] = '\0';
        setNoticeText(text);
        g_noticeUntil = millis() + (ms > 0 ? ms : 1500);
        g_blockShown = -1;
        openBox(OVERLAY_NOTICE);
    }

    void showPinBlocked()
    {
        char text[20];
        const int16_t left = pinBlockedLeft();
        snprintf(text, sizeof(text), "ESPERA %d S", left);
        showNotice("ACCESO BLOQUEADO", text, 5000);
        g_blockShown = left;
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
        const bool confirm = g_overlay != OVERLAY_NOTICE;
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


    // ------------------------------------------------------------------ A22: estilo BAR (R3.4.1)
    constexpr uint16_t B_TEXT = 0xF7BE;
    constexpr uint16_t B_SECONDARY = 0xA597;
    constexpr uint16_t B_AMBER = 0xFDE8;
    constexpr uint16_t B_ACCENT = 0x66DF;
    constexpr uint16_t B_LINE = 0x31E8;
    constexpr uint16_t B_BROWN = 0x5182;
    constexpr uint16_t B_PATH_CONFIRM = 0xFF15; // #FFE0AD
    constexpr uint16_t B_HEADER = 0x1187;
    constexpr uint16_t B_RED = 0xFB0C;
    constexpr int16_t B_X = 19;
    constexpr int16_t B_END = SCREEN_W - 17;

    void bText(JWPLC_TFTClass &t, int16_t x, int16_t y, const char *s, uint16_t fg, uint8_t size)
    {
        glcd(t, x, y, s, fg, JWPLC_TFT_BLACK, size);
        t.setTextSize(1);
    }

    void bRight(JWPLC_TFTClass &t, int16_t y, const char *s, uint16_t fg, uint8_t size)
    {
        bText(t, (int16_t)(B_END - (int16_t)strlen(s) * 6 * size), y, s, fg, size);
    }

    void bFooter(JWPLC_TFTClass &t, const char *back, const char *ok, uint16_t okColor)
    {
        const int16_t fy = JWPLC_DISPLAY_H - 30;
        t.fillRect(0, fy, SCREEN_W, 30, JWPLC_TFT_BLACK);
        t.fillRect(7, fy, SCREEN_W - 14, 1, B_LINE);
        bText(t, B_X, (int16_t)(fy + 8), back, B_SECONDARY, 2);
        if (ok != nullptr && ok[0] != '\0')
            bRight(t, (int16_t)(fy + 8), ok, okColor, 2);
    }

    // Pregunta en una o dos líneas de GLCD ×size (corta en el espacio que deja las dos más parejas).
    uint8_t splitQuestion(const char *q, char *a, char *b, size_t size, uint8_t maxChars)
    {
        const size_t n = strlen(q);
        if (n <= maxChars)
        {
            snprintf(a, size, "%s", q);
            b[0] = '\0';
            return 1;
        }
        int best = -1;
        for (size_t i = 1; i < n; ++i)
        {
            if (q[i] != ' ' || i > maxChars || n - i - 1 > maxChars)
                continue;
            if (best < 0 || abs((int)(n / 2) - (int)i) < abs((int)(n / 2) - best))
                best = (int)i;
        }
        if (best < 0)
            best = maxChars;
        snprintf(a, size, "%.*s", best, q);
        snprintf(b, size, "%s", q + best + (q[best] == ' ' ? 1 : 0));
        return 2;
    }

    void bWarnTriangle(JWPLC_TFTClass &t, int16_t x, int16_t y)
    {
        t.fillTriangle(x, (int16_t)(y + 15), (int16_t)(x + 8), y, (int16_t)(x + 16), (int16_t)(y + 15), B_AMBER);
        t.fillRect((int16_t)(x + 7), (int16_t)(y + 5), 2, 5, JWPLC_TFT_BLACK);
        t.fillRect((int16_t)(x + 7), (int16_t)(y + 11), 2, 2, JWPLC_TFT_BLACK);
    }

    // Barra del cuadro. Al abrirlo limpia la franja de la ruta: en la raíz no se dibuja ruta y ahí
    // quedarían restos de lo que había debajo (la lista, USER o IDLE).
    void bBoxHeader(JWPLC_TFTClass &t, const char *tag, uint16_t bg, uint16_t pathColor)
    {
        if (g_boxDirty)
            t.fillRect(0, 31, SCREEN_W, 12, JWPLC_TFT_BLACK);
        JWPLCUISysMenu::drawHeaderAs(g_page, t, tag, B_AMBER, bg, pathColor);
    }

    void bDrawConfirm(JWPLC_TFTClass &t)
    {
        JWPLC_SysConfirmText ct;
        if (g_confirmFill != nullptr)
            g_confirmFill(g_confirmId, &ct);
        if (ct.question == nullptr)
            ct.question = (g_confirmTitles != nullptr && g_confirmId < g_confirmCount) ? g_confirmTitles[g_confirmId]
                                                                                       : "CONTINUAR?";
        if (ct.verb == nullptr)
            ct.verb = "ACEPTAR";

        const bool ask = g_overlay == OVERLAY_ASK;
        char tag[12] = "CONFIRMAR";
        if (ask)
        {
            g_askLeft = askLeft();
            snprintf(tag, sizeof(tag), "%2d S", g_askLeft);
        }
        bBoxHeader(t, tag, B_BROWN, B_PATH_CONFIRM);
        if (ask && !g_boxDirty)
            return; // solo cambió la cuenta
        const int16_t fy = JWPLC_DISPLAY_H - 30;
        t.fillRect(0, 43, SCREEN_W, fy - 43, JWPLC_TFT_BLACK);

        const bool big = JWPLC_DISPLAY_H >= 240;
        if (ct.line3 != nullptr) // hasta cuatro líneas: la pregunta va en letra mediana
        {
            bText(t, B_X, 55, ct.question, B_AMBER, 2);
            const char *const rows[4] = {ct.line1, ct.line2, ct.line3, ct.line4};
            for (uint8_t i = 0; i < 4; ++i)
            {
                const int16_t ry = (int16_t)(87 + 24 * i);
                if (rows[i] == nullptr || ry + 14 >= fy)
                    continue;
                const bool warn = rows[i][0] == '!';
                const char *row = rows[i] + (warn ? 1 : 0);
                bText(t, B_X, ry, row, warn ? B_AMBER : i == 0 ? B_TEXT : B_SECONDARY,
                      (int16_t)strlen(row) * 12 > B_END - B_X ? 1 : 2);
            }
            char okText[24];
            snprintf(okText, sizeof(okText), "OK %s", ct.verb);
            bFooter(t, "ESC VOLVER", okText, B_AMBER);
            g_boxDirty = false;
            return;
        }
        const uint8_t qs = big ? 3 : 2;
        char qa[24];
        char qb[24];
        const uint8_t lines = splitQuestion(ct.question, qa, qb, sizeof(qa), (uint8_t)((B_END - B_X) / (6 * qs)));
        const int16_t q0 = big ? (lines == 1 ? 58 : g_confirmChoose ? 48 : 54) : 50;
        const int16_t qStep = big ? 26 : 17;
        bText(t, B_X, q0, qa, B_TEXT, qs);
        if (lines == 2)
            bText(t, B_X, (int16_t)(q0 + qStep), qb, B_TEXT, qs);

        const int16_t warnY = (int16_t)(fy - 28);
        int16_t ly = (int16_t)(q0 + lines * qStep + (big ? 10 : 4));
        const int16_t lStep = big ? 22 : 16;
        if (ct.line1 != nullptr && ct.line1[0] != '\0' && ly + 14 < warnY)
        {
            bText(t, B_X, ly, ct.line1, B_SECONDARY, 2);
            ly = (int16_t)(ly + lStep);
        }
        if (ct.line2 != nullptr && ct.line2[0] != '\0' && ly + 14 < warnY)
            bText(t, B_X, ly, ct.line2, B_SECONDARY, 2);

        if (ct.stops)
        {
            bWarnTriangle(t, 18, (int16_t)(warnY - 1));
            bText(t, 40, warnY, "SE DETIENE EL PROGRAMA", B_AMBER, 2);
        }
        else if (ct.note != nullptr)
        {
            bText(t, B_X, warnY, ct.note, B_SECONDARY, 2);
        }
        const bool choose = g_confirmChoose && !ask;
        if (choose)
        {
            const char *options[2] = {"CANCELAR", ct.verb};
            for (uint8_t i = 0; i < 2; ++i)
            {
                const int16_t ry = (int16_t)(warnY - 51 + i * 22);
                const bool on = (i == 1) == g_confirmYes;
                if (on)
                {
                    t.fillRect(7, ry, SCREEN_W - 14, 20, i == 1 ? B_BROWN : B_HEADER);
                    t.fillRect(7, ry, 4, 20, i == 1 ? B_AMBER : B_ACCENT);
                }
                glcd(t, B_X, (int16_t)(ry + 3), options[i], on ? B_TEXT : B_SECONDARY,
                     on ? (i == 1 ? B_BROWN : B_HEADER) : JWPLC_TFT_BLACK, 2);
                t.setTextSize(1);
            }
        }
        char ok[24];
        snprintf(ok, sizeof(ok), "OK %s", choose && !g_confirmYes ? "CANCELAR" : ct.verb);
        bFooter(t, ask ? "ESC RECHAZAR" : "ESC VOLVER", ok, B_AMBER);
        g_boxDirty = false;
    }

    void bDrawNotice(JWPLC_TFTClass &t)
    {
        const int16_t fy = JWPLC_DISPLAY_H - 30;
        if (g_boxDirty)
        {
            bBoxHeader(t, "AVISO", B_HEADER, B_SECONDARY);
            t.fillRect(0, 43, SCREEN_W, fy - 43, JWPLC_TFT_BLACK);
            bText(t, B_X, 56, g_noticeTitle, B_TEXT, 2);
            bFooter(t, "", "OK CERRAR", B_ACCENT);
        }
        // Texto en hasta 4 líneas de 23 caracteres (GLCD ×2), cortando en espacios o donde haya «\n».
        constexpr uint8_t COLS = 23;
        char line[COLS + 1];
        const char *p = g_noticeText;
        for (uint8_t row = 0; row < 4 && *p != '\0'; ++row)
        {
            const char *nl = strchr(p, '\n');
            size_t n = nl != nullptr ? (size_t)(nl - p) : strlen(p);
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
            for (size_t k = 0; k < n; ++k) // la pantalla del sistema va en mayúsculas, menos la unidad mA
                if (line[k] >= 'a' && line[k] <= 'z' && !(line[k] == 'm' && line[k + 1] == 'A'))
                    line[k] = (char)(line[k] - 'a' + 'A');
            const int16_t y = (int16_t)(84 + row * 20);
            if (y + 14 >= fy)
                break;
            bText(t, B_X, y, line, B_SECONDARY, 2);
            if (g_blockShown >= 0) // la cuenta se acorta al bajar de 10: tapa lo que sobra
                bText(t, (int16_t)(B_X + n * 12), y, " ", B_SECONDARY, 2);
            p += n;
            while (*p == ' ' || *p == '\n')
                p++;
        }
        g_boxDirty = false;
    }

    // Pantalla del PIN: la vista de la que se viene, la fila que lo pidió y las cifras.
    void bDrawPin(JWPLC_TFTClass &t, bool full)
    {
        uint8_t cursor, digits;
        const uint8_t *d = JWPLCUISysMenu::pinEdit(g_count, &cursor, &digits);
        const int16_t fy = JWPLC_DISPLAY_H - 30;
        if (full)
        {
            t.fillRect(0, 0, SCREEN_W, fy, JWPLC_TFT_BLACK);
            JWPLCUISysMenu::drawHeaderAs(g_returnPage, t, "", B_AMBER, B_HEADER, B_SECONDARY);
            bText(t, B_X, 62, "ACCESO ADMIN", B_TEXT, 2);
            bText(t, B_X, 85, JWPLCUISysMenu::selectedLabel(g_returnPage), B_SECONDARY, 1);
        }
        char text[20];
        size_t n = 0;
        for (uint8_t i = 0; i < digits && n + 5 < sizeof(text); ++i)
            n += (size_t)snprintf(text + n, sizeof(text) - n, i == cursor ? "[%c] " : "%c ", i == cursor ? (char)d[i] : i < cursor ? '*' : '-');
        bText(t, B_X, 104, text, B_ACCENT, 2);
        if (fy >= 180)
        {
            snprintf(text, sizeof(text), "DIGITO %u DE %u", (unsigned)cursor + 1, (unsigned)digits);
            bText(t, B_X, 154, text, B_SECONDARY, 2);
        }
        const uint32_t key = pinKey();
        if (full || g_pinFooterLast != (cursor + 1 == digits))
        {
            g_pinFooterLast = cursor + 1 == digits;
            bFooter(t, "ESC CANCELAR", g_pinFooterLast ? "OK ENTRAR" : "OK SEGUIR", B_ACCENT);
        }
        g_pinKey = key;
    }

    void bOpenCategory(uint8_t page)
    {
        if (page >= g_count)
            return;
        JWPLCUISysMenu::reset(page);
        setPage(page);
    }

    void buildPinPage()
    {
        g_pinNodes[0] = JWPLC_UIMenuEditPin(JWPLC_UI_MENU_ROOT, "PIN", g_pinBuf, 4);
        JWPLC_UIMenu pin = g_pages[g_bar && g_count > 1 ? 1 : 0];
        pin.id = 0xF0;
        pin.title = g_bar ? "INGRESE EL PIN" : "Ingrese el PIN (OK confirma)";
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

bool jwplcSysScreenAsking()
{
    return g_askRequested || g_overlay == OVERLAY_ASK;
}

void jwplcSysScreenEnter()
{
    g_askOpened = g_askRequested;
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
    if (g_overlay == OVERLAY_ASK)
        g_askAnswer = JWPLC_DisplayClass::SYSTEM_ASK_REJECTED;
    g_overlay = OVERLAY_NONE;
}

// Abre la pregunta que pidió el menú, o el motivo por el que ahora no se puede.
static void openPendingConfirm()
{
    uint8_t id;
    if (g_overlay != OVERLAY_NONE || !JWPLCUISysMenu::confirmPending(&id))
        return;
    g_confirmId = id;
    JWPLC_SysConfirmText ct;
    if (g_confirmFill != nullptr)
        g_confirmFill(id, &ct);
    if (ct.rejectTitle != nullptr)
    {
        JWPLCUISysMenu::resolveConfirm(false);
        showNotice(ct.rejectTitle, ct.rejectText, 5000);
        return;
    }
    g_confirmChoose = ct.choose;
    g_confirmYes = false;
    openBox(OVERLAY_CONFIRM);
}

// 120 s sin teclas: se cierra la sesión. Se cancela lo que estaba a medias (pregunta, cifra o PIN); los borradores quedan.
static void endSession()
{
    if (g_overlay == OVERLAY_CONFIRM)
    {
        closeBox();
        JWPLCUISysMenu::resolveConfirm(false);
    }
    if (onPinPage())
    {
        memset(g_pinBuf, 0, sizeof(g_pinBuf));
        setPage(g_returnPage);
    }
    if (JWPLCUISysMenu::locked())
        return;
    JWPLCUISysMenu::cancelEdit(g_page);
    JWPLCUISysMenu::setLocked(true);
    JWPLCUISysMenu::invalidate(g_page);
    g_fullDirty = true;
}

static bool barNavInput()
{
    // Raíz: OK en una categoría la abre; ESC sale de la pantalla de sistema.
    if (g_page == 0)
    {
        if (JWPLC_Buttons.pressed(BTN_ESC))
        {
            JWPLC_Buttons.clearPendingInput();
            return true;
        }
        JWPLCUISysMenu::handleInput(0);
        uint8_t node;
        if (JWPLCUISysMenu::changed(0, &node))
            bOpenCategory((uint8_t)(node + 1));
        return false;
    }

    // Categoría en su primer nivel: solo ESC vuelve a la raíz con el cursor donde estaba.
    if (JWPLCUISysMenu::atRoot(g_page) && JWPLC_Buttons.pressed(BTN_ESC))
    {
        JWPLC_Buttons.clearPendingInput();
        JWPLCUISysMenu::reset(g_page);
        setPage(0);
        return false;
    }
    JWPLCUISysMenu::handleInput(g_page);
    return false;
}

bool jwplcSysScreenInput()
{
    const uint32_t now = millis();

    if (g_askRequested)
    {
        g_askRequested = false;
        g_confirmId = g_askId;
        g_askUntil = now + (uint32_t)g_askSeconds * 1000u;
        g_waitRelease = true; // una tecla que ya estaba apretada no contesta
        openBox(OVERLAY_ASK);
    }
    if (g_overlay == OVERLAY_ASK && askLeft() == 0)
    {
        closeBox();
        g_askAnswer = JWPLC_DisplayClass::SYSTEM_ASK_TIMEOUT;
        return g_askOpened;
    }

    if (g_noticeRequested && g_overlay != OVERLAY_ASK)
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
    if (now - g_activityMs >= SESSION_MS)
        endSession();
    if (g_overlay == OVERLAY_NOTICE && g_blockShown >= 0 && pinBlockedLeft() != g_blockShown)
    {
        g_blockShown = pinBlockedLeft();
        if (g_blockShown == 0)
            closeBox();
        else
        {
            snprintf(g_noticeText, sizeof(g_noticeText), "ESPERA %d S", g_blockShown);
            g_menuDirty = true;
        }
    }

    if (g_overlay == OVERLAY_ASK)
    {
        const bool ok = JWPLC_Buttons.pressed(BTN_OK);
        if (!ok && !JWPLC_Buttons.pressed(BTN_ESC))
            return false;
        JWPLC_Buttons.clearPendingInput();
        closeBox();
        g_askAnswer = ok ? JWPLC_DisplayClass::SYSTEM_ASK_OK : JWPLC_DisplayClass::SYSTEM_ASK_REJECTED;
        return !ok && g_askOpened;
    }
    if (g_overlay == OVERLAY_CONFIRM)
    {
        const bool up = g_confirmChoose && JWPLC_Buttons.pressed(BTN_UP);
        const bool down = g_confirmChoose && JWPLC_Buttons.pressed(BTN_DOWN);
        if (up || down)
        {
            g_confirmYes = down;
            JWPLC_Buttons.clearPendingInput();
            g_boxDirty = true;
        }
        else if (JWPLC_Buttons.pressed(BTN_OK))
        {
            JWPLC_Buttons.clearPendingInput();
            closeBox();
            JWPLCUISysMenu::resolveConfirm(!g_confirmChoose || g_confirmYes);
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
                // Sigue con lo que se había pedido: abre el editor o la pregunta de esa fila.
                g_pinFails = 0;
                JWPLCUISysMenu::setLocked(false);
                g_titleDirty = true;
                JWPLCUISysMenu::activate(g_page);
                openPendingConfirm();
            }
            else if (++g_pinFails >= PIN_TRIES)
            {
                g_pinFails = 0;
                g_pinBlocked = true;
                g_pinBlockedAt = now;
                showPinBlocked();
            }
            else
            {
                char text[24];
                const uint8_t left = (uint8_t)(PIN_TRIES - g_pinFails);
                snprintf(text, sizeof(text), left == 1 ? "QUEDA %u INTENTO" : "QUEDAN %u INTENTOS", (unsigned)left);
                showNotice("PIN INCORRECTO", text, 2500);
            }
            g_menuDirty = JWPLCUISysMenu::poll(g_page);
            return false;
        }
        if (!JWPLCUISysMenu::editing(g_page))
            setPage(g_returnPage); // ESC: sin cambios
        g_menuDirty = g_bar && onPinPage() ? pinKey() != g_pinKey : JWPLCUISysMenu::poll(g_page);
        return false;
    }

    if (g_bar)
    {
        if (barNavInput())
            return true;
    }
    else if (JWPLCUISysMenu::atRoot(g_page))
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

    if (!g_bar)
        JWPLCUISysMenu::handleInput(g_page);

    if (JWPLCUISysMenu::unlockRequested())
    {
        if (g_pinCheck == nullptr)
        {
            showNotice("PIN", "No disponible", 1500);
        }
        else if (pinBlockedLeft() > 0)
        {
            showPinBlocked();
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

    openPendingConfirm();

    if (JWPLCUISysMenu::locked() != g_drawnLocked)
        g_titleDirty = true;

    g_menuDirty = JWPLCUISysMenu::poll(g_page);
    return false;
}

bool jwplcSysScreenNeedsDraw(const JWPLC_RTCState *rtc)
{
    const int16_t second = g_bar ? g_drawnSecond : ((rtc != nullptr && rtc->valid) ? (int16_t)rtc->second : -2);
    return g_fullDirty || g_titleDirty || g_navDirty || g_boxDirty || g_menuDirty || second != g_drawnSecond ||
           (g_overlay == OVERLAY_ASK && askLeft() != g_askLeft);
}

static void barDraw(JWPLC_TFTClass &t, bool full)
{
    if (full || g_fullDirty)
    {
        if (g_overlay == OVERLAY_NONE && onPinPage())
            bDrawPin(t, true);
        else if (g_overlay == OVERLAY_NONE)
            JWPLCUISysMenu::drawFull(g_page, t);
        g_fullDirty = false;
        g_menuDirty = false;
        g_boxDirty = g_overlay != OVERLAY_NONE;
    }
    if (g_overlay == OVERLAY_CONFIRM || g_overlay == OVERLAY_ASK)
    {
        if (g_boxDirty || g_overlay == OVERLAY_ASK)
            bDrawConfirm(t);
    }
    else if (g_overlay == OVERLAY_NOTICE)
    {
        if (g_boxDirty || (g_menuDirty && g_blockShown >= 0))
            bDrawNotice(t);
    }
    else if (g_menuDirty && onPinPage())
    {
        bDrawPin(t, false);
    }
    else if (g_menuDirty)
    {
        JWPLCUISysMenu::drawDirty(g_page, t);
    }
    g_menuDirty = false;
    g_titleDirty = false;
    g_navDirty = false;
    t.setFont(JWPLC_FONT_GLCD);
    t.setTextSize(1);
}

void jwplcSysScreenDraw(JWPLC_TFTClass &t, const JWPLC_RTCState *rtc, bool full)
{
    if (g_bar)
    {
        barDraw(t, full);
        return;
    }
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
    g_bar = pages[0].rowStyle == JWPLC_UI_MENU_ROW_BAR;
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

void JWPLC_DisplayClass::setSystemConfirmProvider(void (*fill)(uint8_t id, JWPLC_SysConfirmText *out))
{
    g_confirmFill = fill;
}

bool JWPLC_DisplayClass::systemLocked() const
{
    return JWPLCUISysMenu::locked();
}

void JWPLC_DisplayClass::systemLock()
{
    JWPLCUISysMenu::setLocked(true);
}

void JWPLC_DisplayClass::systemBack(uint8_t levels)
{
    JWPLCUISysMenu::back(g_page, levels);
}

void JWPLC_DisplayClass::systemSelect(uint8_t node)
{
    JWPLCUISysMenu::select(g_page, node);
}

bool JWPLC_DisplayClass::systemChanged(uint8_t *page, uint8_t *node)
{
    for (uint8_t i = g_bar ? 1 : 0; i < g_count; ++i)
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
    setNoticeText(text);
    g_noticeMs = ms > 0 ? ms : 1500;
    g_noticeRequested = true;
    jwplcSystemForceDisplayRefresh();
}

void JWPLC_DisplayClass::systemAsk(uint8_t confirmId, uint16_t seconds)
{
    g_askId = confirmId;
    g_askSeconds = seconds > 0 ? seconds : 60;
    g_askAnswer = SYSTEM_ASK_WAITING;
    g_askRequested = true;
    jwplcSystemForceDisplayRefresh();
}

JWPLC_DisplayClass::SystemAnswer JWPLC_DisplayClass::systemAskResult() const
{
    return (SystemAnswer)g_askAnswer;
}
