#include "JWPLC_IdleScreen.h"
#include "JWPLC_Display_Geometry.h"
#include <JWPLC_TFT.h>

#include <cstring>
#include <cmath>
#include <cstdio>

namespace JWPLCIdleScreen
{
    static JWPLC_TFTClass *tft = nullptr;

    static StatusPanel g_panel;
    static StatusPanel g_lastPanel;

    // Si está activo, el layout IDLE se reconstruye por fases en varias
    // llamadas consecutivas a draw(), evitando una carga visual pesada
    // en un solo tick del runtime.
    static bool g_forceFullRedraw = true;
    static uint8_t g_fullRedrawPhase = 0;

    static uint8_t g_lastDI = 0xFF;
    static uint8_t g_lastDO = 0xFF;

    // Overlay de entradas forzadas: byte alto = máscara, byte bajo = valores.
    // Lo escribe la tarea PLC y lo lee la tarea de display; un uint16_t
    // alineado se escribe de forma atómica en ESP32.
    static volatile uint16_t g_inputForceOverlay = 0;
    static uint8_t g_lastForcedMask = 0x00;

    static bool g_lastRtcValid = false;
    static uint8_t g_lastRtcHour = 0xFF;
    static uint8_t g_lastRtcMinute = 0xFF;
    static uint8_t g_lastRtcSecond = 0xFF;
    static uint8_t g_lastRtcDay = 0xFF;
    static uint8_t g_lastRtcMonth = 0xFF;
    static uint16_t g_lastRtcYear = 0xFFFF;

    static char g_title[32] = "JWPLC Basic";

    // =====================================================
    // Debug temporal de profiling
    // =====================================================
    static bool g_profileIdlePhases = false;
    static bool g_profileNormalRuntime = false;
    static bool g_profileBaseFramePendingPrint = false;

    static uint32_t g_profBaseFillScreenUs = 0;
    static uint32_t g_profBaseBorderUs = 0;
    static uint32_t g_profBaseDividersUs = 0;
    static uint32_t g_profBaseTitleUs = 0;
    static uint32_t g_profBaseTotalUs = 0;

    static uint32_t g_profPhase1TotalUs = 0;
    static uint32_t g_profPhase2TotalUs = 0;

    static uint32_t g_profUpdateIoUs = 0;
    static uint32_t g_profUpdateRtcUs = 0;
    static uint32_t g_profPhase3TotalUs = 0;
    static uint32_t g_profNormalPrintMs = 0;

    static uint32_t g_profUpdateRtcTimeUs = 0;
    static uint32_t g_profUpdateRtcDateUs = 0;

    static uint32_t g_profRtcHHUs = 0;
    static uint32_t g_profRtcMMUs = 0;
    static uint32_t g_profRtcSSUs = 0;

    // =====================================================
    // Layout
    // =====================================================
    static constexpr int SCREEN_W = JWPLC_DISPLAY_W;
    static constexpr int SCREEN_H = JWPLC_DISPLAY_H;
    // v3 (240 de alto): los 170 px de arriba son idénticos a la v2 y debajo va la franja de entradas analógicas
    // y dos líneas de estado (boceto aprobado para implementar el 28/12).
    static constexpr bool ALTO_240 = (SCREEN_H >= 240);
    static constexpr int TOP_H = 170;

    static constexpr int BORDER_X = 0;
    static constexpr int BORDER_Y = 0;
    static constexpr int BORDER_W = 320;
    static constexpr int BORDER_H = SCREEN_H;

    static constexpr int TITLE_X = 6;
    static constexpr int TITLE_Y = 4;
    static constexpr int TITLE_BOX_X = 2;
    static constexpr int TITLE_BOX_Y = 2;
    static constexpr int TITLE_BOX_W = 115;
    static constexpr int TITLE_BOX_H = 12;

    static constexpr int LEFT_DIV_X = 122;

    static constexpr int STATUS_LABEL_X = 20;
    static constexpr int STATUS_BOX_X = 62;
    static constexpr int STATUS_Y0 = 20;
    static constexpr int STATUS_STEP_Y = 22;
    static constexpr int STATUS_BOX_W = 36;
    static constexpr int STATUS_BOX_H = 12;

    static constexpr int RTC_TIME_X = 8;
    static constexpr int RTC_TIME_Y = TOP_H - 32;
    static constexpr int RTC_DATE_X = 8;
    static constexpr int RTC_DATE_Y = TOP_H - 14;

    static constexpr int RTC_TIME_CHAR_W = 12; // fuente base GLCD con textSize(2)
    static constexpr int RTC_HH_X = RTC_TIME_X;
    static constexpr int RTC_COLON1_X = RTC_HH_X + (2 * RTC_TIME_CHAR_W);
    static constexpr int RTC_MM_X = RTC_COLON1_X + RTC_TIME_CHAR_W;
    static constexpr int RTC_COLON2_X = RTC_MM_X + (2 * RTC_TIME_CHAR_W);
    static constexpr int RTC_SS_X = RTC_COLON2_X + RTC_TIME_CHAR_W;
    static constexpr int RTC_SS_TENS_X = RTC_SS_X;
    static constexpr int RTC_SS_UNITS_X = RTC_SS_X + RTC_TIME_CHAR_W;

    static constexpr int IN_HDR_X = 156;
    static constexpr int OUT_HDR_X = 252;
    static constexpr int IO_HDR_Y = 8;

    static constexpr int IO_ROW_Y0 = 33;
    static constexpr int IO_ROW_STEP = 16;

    // Franja v3: 4 tarjetas de entrada analógica y 2 líneas de estado.
    static constexpr int AI_Y = TOP_H + 3;
    static constexpr int AI_W = 76;
    static constexpr int AI_H = 42;
    static constexpr int AI_STEP_X = 79;
    static constexpr int AI_X0 = 4;
    static constexpr int AI_BAR_W = 70;
    static constexpr int INFO1_Y = 222;
    static constexpr int INFO2_Y = 231;
    static constexpr uint32_t AI_PERIOD_MS = 500;

    static constexpr int IN_TEXT_X = 138;
    static constexpr int IN_BOX_X = 167;

    static constexpr int MID_DIV_X = 220;

    static constexpr int OUT_BOX_X = 238;
    static constexpr int OUT_TEXT_X = 280;

    static constexpr int IO_BOX_W = 36;
    static constexpr int IO_BOX_H = 12;

    // =====================================================
    // Colores
    // =====================================================
    static constexpr uint16_t C_BG = JWPLC_TFT_BLACK;
    static constexpr uint16_t C_TEXT = JWPLC_TFT_WHITE;
    static constexpr uint16_t C_BORDER = JWPLC_TFT_WHITE;
    static constexpr uint16_t C_DIVIDER = 0x39E7;
    // Marca visual de la pila JWPLC_TFT/TFT_eSPI:
    // título blanco sobre bloque azul. La implementación anterior
    // dibujaba únicamente texto azul/celeste sobre fondo negro.
    static constexpr uint16_t C_TITLE_BG = 0x39E7;
    static constexpr uint16_t C_TITLE_TEXT = JWPLC_TFT_WHITE;
    static constexpr uint16_t C_IN_ACTIVE = 0x867D;
    static constexpr uint16_t C_OK_GREEN = 0x5FE0;
    static constexpr uint16_t C_ERR_RED = JWPLC_TFT_RED;
    static constexpr uint16_t C_DISABLED_GRAY = 0xCE59;

    // Separación (px) del rayado de una entrada forzada en ON.
    static constexpr int FORCED_HATCH_STEP = 3;

    // =====================================================
    // Prototipos internos
    // =====================================================
    static void drawBox(int x, int y, int w, int h, bool on, uint16_t onColor);
    static void drawStatusItemStatic(uint8_t idx, const char *label);
    static void fillStatusItemState(uint8_t idx, bool on, uint16_t onColor);
    static void fillStatusItemState(uint8_t idx, StatusLedState state);
    static void fillStatusItemError(uint8_t idx, bool on, const char *code);
    static void fillStatusItemDiagnostic(uint8_t idx, StatusLedState state, const char *code);
    static void drawIoCellStatic(uint8_t index, bool isInput);
    static void fillIoCellState(uint8_t index, bool isInput, bool active);
    static void fillInputCell(uint8_t index, bool active, bool forced);
    static void drawDividers();
    static void drawBaseFramePhase();
    static void drawStatusAndHeadersPhase();
    static void drawIORangePhase(uint8_t first, uint8_t last);
    static void drawRtcTimeStaticDecorations();
    static uint32_t printRtcTimeToken(int x, const char *token);
    static void updateStatusPanel();
    static void updateIO(const JWPLC_IOState *io);
    static void formatDate(const JWPLC_RTCState *rtc, char *out, size_t len);
    static void updateRTC(const JWPLC_RTCState *rtc);

    // =====================================================
    // Helpers básicos de dibujo
    // =====================================================
    static void drawBox(int x, int y, int w, int h, bool on, uint16_t onColor)
    {
        if (!tft)
            return;

        tft->fillRect(x, y, w, h, on ? onColor : C_BG);
        tft->drawRect(x, y, w, h, C_BORDER);
    }

    static void drawStatusItemStatic(uint8_t idx, const char *label)
    {
        if (!tft)
            return;

        int y_label = STATUS_Y0 + idx * STATUS_STEP_Y;

        tft->setTextSize(2);
        tft->setTextColor(C_TEXT, C_BG);
        tft->setCursor(STATUS_LABEL_X, y_label);
        tft->print(label);

        tft->drawRect(STATUS_BOX_X, y_label + 1, STATUS_BOX_W, STATUS_BOX_H, C_BORDER);
    }

    static void fillStatusItemState(uint8_t idx, bool on, uint16_t onColor)
    {
        if (!tft)
            return;

        int y_label = STATUS_Y0 + idx * STATUS_STEP_Y;
        uint16_t color = on ? onColor : C_BG;

        tft->fillRect(STATUS_BOX_X + 1, y_label + 2, STATUS_BOX_W - 2, STATUS_BOX_H - 2, color);
    }

    static void fillStatusItemState(uint8_t idx, StatusLedState state)
    {
        if (!tft)
            return;

        int y_label = STATUS_Y0 + idx * STATUS_STEP_Y;

        uint16_t color = C_BG;

        switch (state)
        {
        case STATUS_LED_DISABLED:
            color = C_DISABLED_GRAY;
            break;

        case STATUS_LED_GREEN:
            color = C_OK_GREEN;
            break;

        case STATUS_LED_RED:
            color = C_ERR_RED;
            break;

        case STATUS_LED_OFF:
        default:
            color = C_BG;
            break;
        }

        tft->fillRect(STATUS_BOX_X + 1, y_label + 2, STATUS_BOX_W - 2, STATUS_BOX_H - 2, color);
    }

    static void fillStatusItemError(uint8_t idx, bool on, const char *code)
    {
        if (!tft)
            return;

        const int y_label = STATUS_Y0 + idx * STATUS_STEP_Y;
        const uint16_t fillColor = on ? C_ERR_RED : C_BG;

        tft->fillRect(
            STATUS_BOX_X + 1,
            y_label + 2,
            STATUS_BOX_W - 2,
            STATUS_BOX_H - 2,
            fillColor);

        // setErrLed(true) legacy: rojo simple, sin texto.
        if (!on || code == nullptr || code[0] == '\0')
            return;

        char safeCode[5] = {'\0', '\0', '\0', '\0', '\0'};
        uint8_t length = 0;

        while (length < 4 && code[length] != '\0')
        {
            safeCode[length] = code[length];
            ++length;
        }

        safeCode[length] = '\0';

        tft->setTextSize(1);
        tft->setTextColor(C_TEXT, C_ERR_RED);

        // Fuente base GLCD: ~6 px por carácter.
        const int textWidth = length * 6;
        const int textX =
            STATUS_BOX_X + ((STATUS_BOX_W - textWidth) / 2);

        tft->setCursor(textX, y_label + 3);
        tft->print(safeCode);
    }

    static void fillStatusItemDiagnostic(uint8_t idx, StatusLedState state, const char *code)
    {
        if (!tft)
            return;

        int y_label = STATUS_Y0 + idx * STATUS_STEP_Y;
        uint16_t fillColor = C_BG;

        switch (state)
        {
        case STATUS_LED_DISABLED:
            fillColor = C_DISABLED_GRAY;
            break;
        case STATUS_LED_GREEN:
            fillColor = C_OK_GREEN;
            break;
        case STATUS_LED_RED:
            fillColor = C_ERR_RED;
            break;
        case STATUS_LED_OFF:
        default:
            fillColor = C_BG;
            break;
        }

        const uint16_t textColor =
            (state == STATUS_LED_GREEN || state == STATUS_LED_DISABLED) ? C_BG : C_TEXT;

        char safeCode[4] = {'-', '-', '-', '\0'};
        if (code != nullptr)
        {
            for (uint8_t i = 0; i < 3 && code[i] != '\0'; i++)
            {
                safeCode[i] = code[i];
            }
        }

        tft->fillRect(STATUS_BOX_X + 1, y_label + 2, STATUS_BOX_W - 2, STATUS_BOX_H - 2, fillColor);
        tft->setTextSize(1);
        tft->setTextColor(textColor, fillColor);
        tft->setCursor(STATUS_BOX_X + 10, y_label + 3);
        tft->print(safeCode);
    }

    static void drawIoCellStatic(uint8_t index, bool isInput)
    {
        if (!tft)
            return;

        int y = IO_ROW_Y0 + index * IO_ROW_STEP;

        tft->setTextSize(1);
        tft->setTextColor(C_TEXT, C_BG);

        if (isInput)
        {
            tft->setCursor(IN_TEXT_X, y + 2);
            tft->print("I0.");
            tft->print(index);

            tft->drawRect(IN_BOX_X, y, IO_BOX_W, IO_BOX_H, C_BORDER);
        }
        else
        {
            tft->setCursor(OUT_TEXT_X, y + 2);
            tft->print("Q0.");
            tft->print(index);

            tft->drawRect(OUT_BOX_X, y, IO_BOX_W, IO_BOX_H, C_BORDER);
        }
    }

    static void fillIoCellState(uint8_t index, bool isInput, bool active)
    {
        if (!tft)
            return;

        int y = IO_ROW_Y0 + index * IO_ROW_STEP;
        uint16_t color = active ? (isInput ? C_IN_ACTIVE : C_OK_GREEN) : C_BG;

        if (isInput)
        {
            tft->fillRect(IN_BOX_X + 1, y + 1, IO_BOX_W - 2, IO_BOX_H - 2, color);
        }
        else
        {
            tft->fillRect(OUT_BOX_X + 1, y + 1, IO_BOX_W - 2, IO_BOX_H - 2, color);
        }
    }

    // Celda de entrada con estado de forzado. Sin forzar es idéntica a
    // fillIoCellState(). Forzada lleva una "F"; en ON el relleno es rayado
    // para no confundirla con una entrada física activa.
    static void fillInputCell(uint8_t index, bool active, bool forced)
    {
        if (!tft)
            return;

        if (!forced)
        {
            fillIoCellState(index, true, active);
            return;
        }

        const int x = IN_BOX_X + 1;
        const int y = IO_ROW_Y0 + index * IO_ROW_STEP + 1;
        const int w = IO_BOX_W - 2;
        const int h = IO_BOX_H - 2;

        tft->fillRect(x, y, w, h, C_BG);

        if (active)
        {
            // Diagonales "/" cada FORCED_HATCH_STEP px, recortadas a la celda.
            for (int d = 0; d < w + h; d += FORCED_HATCH_STEP)
            {
                const int t0 = (d > w - 1) ? d - (w - 1) : 0;
                const int t1 = (d < h - 1) ? d : h - 1;
                if (t0 <= t1)
                    tft->drawLine(x + d - t0, y + t0, x + d - t1, y + t1, C_IN_ACTIVE);
            }
        }

        // "F" centrada sobre fondo negro para que se lea encima del rayado.
        const int fx = x + (w - 6) / 2;
        tft->fillRect(fx - 1, y, 7, h, C_BG);
        tft->setTextSize(1);
        tft->setTextColor(C_TEXT, C_BG);
        tft->setCursor(fx, y + 1);
        tft->print('F');
    }

    static void drawDividers()
    {
        if (!tft)
            return;

        tft->drawFastVLine(LEFT_DIV_X, 2, TOP_H - 4, C_DIVIDER);
        tft->drawFastVLine(MID_DIV_X, 2, TOP_H - 4, C_DIVIDER);
        tft->drawFastHLine(RTC_TIME_X - 2, RTC_TIME_Y - 6, LEFT_DIV_X - 12, C_DIVIDER);
    }

    // =====================================================
    // Franja v3 (320x240): entradas analógicas y estado
    // =====================================================
#if JWPLC_DISPLAY_H >= 240
    static constexpr uint16_t C_AI_V = 0x867D;   // celeste (mismo que entrada activa)
    static constexpr uint16_t C_AI_MA = 0x5FE0;  // verde
    static constexpr uint16_t C_LABEL = 0xCE59;  // gris claro

    static char g_aiText[JWPLC_AI_CHANNELS][12];
    static char g_aiTag[JWPLC_AI_CHANNELS][8];
    static int16_t g_aiBar[JWPLC_AI_CHANNELS];
    static uint16_t g_aiBarColor[JWPLC_AI_CHANNELS];
    static uint32_t g_lastAiMs = 0;
    static char g_lastInfo1[54];
    static char g_lastInfo2[54];

    static void resetAnalogCache()
    {
        for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
        {
            g_aiText[i][0] = '\0';
            g_aiTag[i][0] = '\0';
            g_aiBar[i] = -1;
            g_aiBarColor[i] = 0;
        }
        g_lastInfo1[0] = '\0';
        g_lastInfo2[0] = '\0';
        g_lastAiMs = 0;
    }

    static void drawAnalogBandStatic()
    {
        tft->drawFastHLine(2, TOP_H, SCREEN_W - 4, C_DIVIDER);
        tft->setTextSize(1);
        for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
        {
            const int x = AI_X0 + i * AI_STEP_X;
            tft->drawRect(x, AI_Y, AI_W, AI_H, C_DIVIDER);
            tft->setTextColor(C_LABEL, C_BG);
            tft->setCursor(x + 3, AI_Y + 3);
            tft->print("AI0.");
            tft->print(i);
            tft->drawRect(x + 3, AI_Y + 30, AI_BAR_W, 8, C_DIVIDER);
        }
        resetAnalogCache();
    }

    // Texto con coma decimal, como el resto de la pantalla en español.
    static void formatAnalog(uint8_t i, char *texto, size_t n, char *tag, size_t nt, int16_t *barra,
                             uint16_t *color)
    {
        const uint16_t entrada = (uint16_t)(JWPLC_AI_PIN_BASE + i);
        const uint8_t falla = JWPLC_AI.falla(entrada);
        tag[0] = '\0';
        if (falla == AI_SIN_MODULO)
        {
            snprintf(texto, n, "---");
            *barra = 0;
            *color = C_AI_V;
            return;
        }

        const bool corriente = JWPLC_AI.modo(entrada) != AI_0_10V;
        if (corriente)
        {
            const long ua = lroundf(JWPLC_AI.miliamperios(entrada) * 100.0f);  // centésimas de mA
            snprintf(texto, n, "%ld,%02ld mA", ua / 100, ua % 100);
            *color = C_AI_MA;
        }
        else
        {
            const long mv = JWPLC_AI.milivoltios(entrada);
            snprintf(texto, n, "%ld,%02ld V", mv / 1000, (mv % 1000) / 10);
            *color = C_AI_V;
        }

        if (falla == AI_LAZO_ABIERTO)
            snprintf(tag, nt, "<4mA");
        else if (falla == AI_SOBRERANGO)
            snprintf(tag, nt, "ALTO");

        long s7 = JWPLC_AI.leer(entrada);
        if (s7 < 0)
            s7 = 0;
        if (s7 > 27648)
            s7 = 27648;
        *barra = (int16_t)((s7 * (AI_BAR_W - 2)) / 27648);
    }

    static void updateAnalogBand(bool force)
    {
        const uint32_t now = millis();
        if (!force && (uint32_t)(now - g_lastAiMs) < AI_PERIOD_MS)
            return;
        g_lastAiMs = now;

        for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
        {
            char texto[12];
            char tag[8];
            int16_t barra = 0;
            uint16_t color = C_AI_V;
            formatAnalog(i, texto, sizeof(texto), tag, sizeof(tag), &barra, &color);
            const int x = AI_X0 + i * AI_STEP_X;

            if (force || strcmp(texto, g_aiText[i]) != 0)
            {
                tft->setFont(JWPLC_FONT_16);
                tft->setTextDatum(DATUM_TOP_LEFT);
                tft->setTextColor(C_TEXT, C_BG);
                tft->setTextPadding(AI_W - 6);
                tft->drawString(texto, x + 3, AI_Y + 12);
                tft->setTextPadding(0);
                tft->setFont(JWPLC_FONT_GLCD);
                strncpy(g_aiText[i], texto, sizeof(g_aiText[i]));
            }

            if (force || strcmp(tag, g_aiTag[i]) != 0)
            {
                tft->fillRect(x + 44, AI_Y + 2, 30, 9, C_BG);
                if (tag[0] != '\0')
                {
                    tft->setTextSize(1);
                    tft->setTextColor(C_ERR_RED, C_BG);
                    tft->setCursor(x + 46, AI_Y + 3);
                    tft->print(tag);
                }
                strncpy(g_aiTag[i], tag, sizeof(g_aiTag[i]));
            }

            if (force || barra != g_aiBar[i] || color != g_aiBarColor[i])
            {
                const int bx = x + 4;
                const int by = AI_Y + 31;
                // Solo se repinta lo que cambió de la barra.
                const int16_t antes = (g_aiBar[i] < 0 || color != g_aiBarColor[i]) ? 0 : g_aiBar[i];
                if (antes == 0)
                    tft->fillRect(bx, by, AI_BAR_W - 2, 6, C_BG);
                if (barra > antes)
                    tft->fillRect(bx + antes, by, barra - antes, 6, color);
                else if (barra < antes)
                    tft->fillRect(bx + barra, by, antes - barra, 6, C_BG);
                g_aiBar[i] = barra;
                g_aiBarColor[i] = color;
            }
        }
    }

    static void updateInfoLines(bool force)
    {
        tft->setTextSize(1);
        tft->setTextColor(C_LABEL, C_BG);
        if (force || strcmp(g_panel.info1, g_lastInfo1) != 0)
        {
            tft->fillRect(4, INFO1_Y, SCREEN_W - 8, 8, C_BG);
            tft->setCursor(5, INFO1_Y);
            tft->print(g_panel.info1);
            strncpy(g_lastInfo1, g_panel.info1, sizeof(g_lastInfo1));
        }
        if (force || strcmp(g_panel.info2, g_lastInfo2) != 0)
        {
            tft->fillRect(4, INFO2_Y, SCREEN_W - 8, 8, C_BG);
            tft->setCursor(5, INFO2_Y);
            tft->print(g_panel.info2);
            strncpy(g_lastInfo2, g_panel.info2, sizeof(g_lastInfo2));
        }
    }
#endif

    // =====================================================
    // Fases de construcción del layout IDLE
    // =====================================================
    static void drawBaseFramePhase()
    {
        if (!tft)
            return;

        uint32_t tStart = micros();
        uint32_t t0 = 0;

        t0 = micros();
        tft->fillScreen(C_BG);
        g_profBaseFillScreenUs = micros() - t0;

        t0 = micros();
        tft->drawRect(BORDER_X, BORDER_Y, BORDER_W, BORDER_H, C_BORDER);
        g_profBaseBorderUs = micros() - t0;

        t0 = micros();
        drawDividers();
        g_profBaseDividersUs = micros() - t0;

#if JWPLC_DISPLAY_H >= 240
        drawAnalogBandStatic();
#endif

        t0 = micros();

        // Visual marker for the current JWPLC_TFT-backed display stack.
        // Keep it inside the left panel so it is unmistakable on hardware
        // without changing the public display API.
        tft->fillRect(
            TITLE_BOX_X,
            TITLE_BOX_Y,
            TITLE_BOX_W,
            TITLE_BOX_H,
            C_TITLE_BG);
        tft->setTextSize(1);
        tft->setTextColor(C_TITLE_TEXT, C_TITLE_BG);
        tft->setCursor(TITLE_X, TITLE_Y);
        tft->print(g_title);

        drawRtcTimeStaticDecorations();

        g_profBaseTitleUs = micros() - t0;

        g_profBaseTotalUs = micros() - tStart;

        if (g_profileIdlePhases)
        {
            g_profileBaseFramePendingPrint = true;
        }
    }

    static void drawStatusAndHeadersPhase()
    {
        if (!tft)
            return;

        uint32_t tStart = micros();

        drawStatusItemStatic(0, "PWR");
        drawStatusItemStatic(1, "RUN");
        drawStatusItemStatic(2, "ERR");
        drawStatusItemStatic(3, "BUS");
        drawStatusItemStatic(4, "ETH");

        tft->setTextSize(2);
        tft->setTextColor(C_TEXT, C_BG);
        tft->setCursor(IN_HDR_X, IO_HDR_Y);
        tft->print("IN");

        tft->setCursor(OUT_HDR_X, IO_HDR_Y);
        tft->print("OUT");

        g_profPhase1TotalUs = micros() - tStart;
    }

    static void drawIORangePhase(uint8_t first, uint8_t last)
    {
        if (!tft)
            return;

        uint32_t tStart = micros();

        for (uint8_t i = first; i <= last; i++)
        {
            drawIoCellStatic(i, true);
            drawIoCellStatic(i, false);
        }

        g_profPhase2TotalUs = micros() - tStart;
    }

    // =====================================================
    // Actualizaciones parciales
    // =====================================================
    static uint32_t g_profUpdateStatusUs = 0;

    static void updateStatusPanel()
    {
        if (!tft)
            return;

        uint32_t tStart = micros();

        if (g_forceFullRedraw || g_panel.pwr != g_lastPanel.pwr)
            fillStatusItemState(0, g_panel.pwr, C_OK_GREEN);

        if (g_forceFullRedraw || g_panel.run != g_lastPanel.run)
            fillStatusItemState(1, g_panel.run, C_OK_GREEN);

        const bool errChanged =
            g_forceFullRedraw ||
            g_panel.err != g_lastPanel.err ||
            strncmp(g_panel.errCode, g_lastPanel.errCode, 5) != 0;

        if (errChanged)
        {
            fillStatusItemError(
                2,
                g_panel.err,
                g_panel.errCode);
        }

        const bool busChanged =
            g_forceFullRedraw ||
            g_panel.bus != g_lastPanel.bus ||
            strncmp(g_panel.busCode, g_lastPanel.busCode, 4) != 0;

        if (busChanged)
            fillStatusItemDiagnostic(3, g_panel.bus, g_panel.busCode);

        const bool ethChanged =
            g_forceFullRedraw ||
            g_panel.eth != g_lastPanel.eth ||
            strncmp(g_panel.ethCode, g_lastPanel.ethCode, 4) != 0;

        if (ethChanged)
            fillStatusItemDiagnostic(4, g_panel.eth, g_panel.ethCode);

        g_lastPanel = g_panel;
        g_profUpdateStatusUs = micros() - tStart;
    }

    static void updateIO(const JWPLC_IOState *io)
    {
        if (!tft || !io)
            return;

        uint32_t tStart = micros();

        // Las entradas forzadas muestran el valor forzado, no la lectura física.
        const uint16_t overlay = g_inputForceOverlay;
        const uint8_t forcedMask = (uint8_t)(overlay >> 8);
        uint8_t di = (uint8_t)((io->di_logical_bank0 & ~forcedMask) | (overlay & forcedMask));
        uint8_t doo = io->do_bank1;

        if (g_forceFullRedraw)
        {
            for (uint8_t i = 0; i < 8; i++)
            {
                fillInputCell(i, (di >> i) & 0x01, (forcedMask >> i) & 0x01);
                fillIoCellState(i, false, (doo >> i) & 0x01);
            }

            g_lastDI = di;
            g_lastDO = doo;
            g_lastForcedMask = forcedMask;
            g_profUpdateIoUs = micros() - tStart;
            return;
        }

        uint8_t diffDI = (uint8_t)((g_lastDI ^ di) | (g_lastForcedMask ^ forcedMask));
        uint8_t diffDO = g_lastDO ^ doo;

        for (uint8_t i = 0; i < 8; i++)
        {
            if (diffDI & (1 << i))
            {
                fillInputCell(i, (di >> i) & 0x01, (forcedMask >> i) & 0x01);
            }

            if (diffDO & (1 << i))
            {
                fillIoCellState(i, false, (doo >> i) & 0x01);
            }
        }

        g_lastDI = di;
        g_lastDO = doo;
        g_lastForcedMask = forcedMask;
        g_profUpdateIoUs = micros() - tStart;
    }

    static void formatDate(const JWPLC_RTCState *rtc, char *out, size_t len)
    {
        if (!rtc || !rtc->valid)
        {
            snprintf(out, len, "----/--/--");
            return;
        }

        snprintf(out, len, "%04u/%02u/%02u", rtc->year, rtc->month, rtc->day);
    }

    static void drawRtcTimeStaticDecorations()
    {
        if (!tft)
            return;

        tft->setTextSize(2);
        tft->setTextColor(C_TEXT, C_BG);

        tft->setCursor(RTC_COLON1_X, RTC_TIME_Y);
        tft->print(":");

        tft->setCursor(RTC_COLON2_X, RTC_TIME_Y);
        tft->print(":");
    }

    static uint32_t printRtcTimeToken(int x, const char *token)
    {
        if (!tft)
            return 0;

        uint32_t tStart = micros();

        tft->setTextSize(2);
        tft->setTextColor(C_TEXT, C_BG);
        tft->setCursor(x, RTC_TIME_Y);
        tft->print(token);

        return micros() - tStart;
    }

    static void updateRTC(const JWPLC_RTCState *rtc)
    {
        if (!tft || !rtc)
            return;

        uint32_t tStart = micros();

        bool hhChanged =
            g_forceFullRedraw ||
            (rtc->valid != g_lastRtcValid) ||
            (rtc->hour != g_lastRtcHour);

        bool mmChanged =
            g_forceFullRedraw ||
            (rtc->valid != g_lastRtcValid) ||
            (rtc->minute != g_lastRtcMinute);

        bool ssChanged =
            g_forceFullRedraw ||
            (rtc->valid != g_lastRtcValid) ||
            (rtc->second != g_lastRtcSecond);

        bool dateChanged =
            g_forceFullRedraw ||
            (rtc->valid != g_lastRtcValid) ||
            (rtc->day != g_lastRtcDay) ||
            (rtc->month != g_lastRtcMonth) ||
            (rtc->year != g_lastRtcYear);

        uint32_t tTimeStart = micros();

        if (hhChanged)
        {
            char hhBuf[3];
            if (rtc->valid)
                snprintf(hhBuf, sizeof(hhBuf), "%02u", rtc->hour);
            else
                snprintf(hhBuf, sizeof(hhBuf), "--");

            g_profRtcHHUs = printRtcTimeToken(RTC_HH_X, hhBuf);
        }
        else
        {
            g_profRtcHHUs = 0;
        }

        if (mmChanged)
        {
            char mmBuf[3];
            if (rtc->valid)
                snprintf(mmBuf, sizeof(mmBuf), "%02u", rtc->minute);
            else
                snprintf(mmBuf, sizeof(mmBuf), "--");

            g_profRtcMMUs = printRtcTimeToken(RTC_MM_X, mmBuf);
        }
        else
        {
            g_profRtcMMUs = 0;
        }

        if (ssChanged)
        {
            char ssTensBuf[2];
            char ssUnitsBuf[2];

            if (rtc->valid)
            {
                ssTensBuf[0] = char('0' + (rtc->second / 10));
                ssUnitsBuf[0] = char('0' + (rtc->second % 10));
            }
            else
            {
                ssTensBuf[0] = '-';
                ssUnitsBuf[0] = '-';
            }

            ssTensBuf[1] = '\0';
            ssUnitsBuf[1] = '\0';

            uint32_t ssDrawUs = 0;

            bool validChanged = (rtc->valid != g_lastRtcValid);

            bool tensChanged =
                g_forceFullRedraw ||
                validChanged ||
                ((rtc->second / 10) != (g_lastRtcSecond / 10));

            bool unitsChanged =
                g_forceFullRedraw ||
                validChanged ||
                ((rtc->second % 10) != (g_lastRtcSecond % 10));

            if (tensChanged)
            {
                ssDrawUs += printRtcTimeToken(RTC_SS_TENS_X, ssTensBuf);
            }

            if (unitsChanged)
            {
                ssDrawUs += printRtcTimeToken(RTC_SS_UNITS_X, ssUnitsBuf);
            }

            g_profRtcSSUs = ssDrawUs;
        }
        else
        {
            g_profRtcSSUs = 0;
        }

        g_profUpdateRtcTimeUs = (hhChanged || mmChanged || ssChanged)
                                    ? (micros() - tTimeStart)
                                    : 0;

        uint32_t tDateStart = micros();

        if (dateChanged)
        {
            char dateBuf[16];
            formatDate(rtc, dateBuf, sizeof(dateBuf));

            tft->setTextSize(1);
            tft->setTextColor(C_TEXT, C_BG);
            tft->setCursor(RTC_DATE_X, RTC_DATE_Y);
            tft->print(dateBuf);

            g_profUpdateRtcDateUs = micros() - tDateStart;
        }
        else
        {
            g_profUpdateRtcDateUs = 0;
        }

        g_lastRtcValid = rtc->valid;
        g_lastRtcHour = rtc->hour;
        g_lastRtcMinute = rtc->minute;
        g_lastRtcSecond = rtc->second;
        g_lastRtcDay = rtc->day;
        g_lastRtcMonth = rtc->month;
        g_lastRtcYear = rtc->year;

        g_profUpdateRtcUs = micros() - tStart;
    }

    // =====================================================
    // API pública
    // =====================================================
    void begin(JWPLC_TFTClass *display)
    {
        tft = display;
        g_forceFullRedraw = true;
        g_fullRedrawPhase = 0;
    }

    void setTitle(const char *title)
    {
        if (!title)
            return;

        strncpy(g_title, title, sizeof(g_title) - 1);
        g_title[sizeof(g_title) - 1] = '\0';
        g_forceFullRedraw = true;
        g_fullRedrawPhase = 0;
    }

    void setStatusPanel(const StatusPanel &panel)
    {
        g_panel = panel;
    }

    const StatusPanel &statusPanel()
    {
        return g_panel;
    }

    void forceFullRedraw()
    {
        g_forceFullRedraw = true;
        g_fullRedrawPhase = 0;
    }

    bool setInputForceOverlay(uint8_t forcedMask, uint8_t forcedValues)
    {
        const uint16_t next = (uint16_t)(((uint16_t)forcedMask << 8) | (forcedValues & forcedMask));
        if (next == g_inputForceOverlay)
            return false;

        g_inputForceOverlay = next;
        return true;
    }

    void draw(const JWPLC_IOState *io, const JWPLC_RTCState *rtc)
    {
        if (!tft)
            return;

        // Construcción escalonada del layout completo.
        // Cada llamada dibuja una parte y retorna rápido para no
        // bloquear tanto el resto del sistema.
        if (g_forceFullRedraw)
        {
            switch (g_fullRedrawPhase)
            {
            case 0:
                drawBaseFramePhase();
                g_fullRedrawPhase++;
                jwplcSystemMarkDisplayDirty();
                return;

            case 1:
                drawStatusAndHeadersPhase();
                g_fullRedrawPhase++;
                jwplcSystemMarkDisplayDirty();
                return;

            case 2:
                drawIORangePhase(0, 7);
                g_lastDI = 0xFF;
                g_lastDO = 0xFF;
                g_fullRedrawPhase++;
                jwplcSystemMarkDisplayDirty();
                return;

            case 3:
            {
                uint32_t tStart = micros();

                updateStatusPanel();
                updateIO(io);
                updateRTC(rtc);
#if JWPLC_DISPLAY_H >= 240
                updateAnalogBand(true);
                updateInfoLines(true);
#endif

                g_profPhase3TotalUs = micros() - tStart;

                if (g_profileIdlePhases && g_profileBaseFramePendingPrint)
                {
                    Serial.printf(
                        "[IDLE PROFILE] phase0 total=%lu us | fillScreen=%lu us | border=%lu us | dividers=%lu us | title=%lu us | phase1=%lu us | phase2=%lu us | phase3=%lu us\r\n",
                        (unsigned long)g_profBaseTotalUs,
                        (unsigned long)g_profBaseFillScreenUs,
                        (unsigned long)g_profBaseBorderUs,
                        (unsigned long)g_profBaseDividersUs,
                        (unsigned long)g_profBaseTitleUs,
                        (unsigned long)g_profPhase1TotalUs,
                        (unsigned long)g_profPhase2TotalUs,
                        (unsigned long)g_profPhase3TotalUs);

                    g_profileBaseFramePendingPrint = false;
                    g_profileIdlePhases = false;
                }

                g_forceFullRedraw = false;
                g_fullRedrawPhase = 0;
                return;
            }
            }
        }

        updateStatusPanel();
        updateIO(io);
        updateRTC(rtc);
#if JWPLC_DISPLAY_H >= 240
        updateAnalogBand(false);
        updateInfoLines(false);
#endif

        if (g_profileNormalRuntime)
        {
            uint32_t nowMs = millis();

            if ((uint32_t)(nowMs - g_profNormalPrintMs) >= 500)
            {
                g_profNormalPrintMs = nowMs;
                Serial.printf(
                    "[IDLE NORMAL] status=%lu us | io=%lu us | rtc=%lu us (time=%lu us, date=%lu us | hh=%lu us, mm=%lu us, ss=%lu us)\r\n",
                    (unsigned long)g_profUpdateStatusUs,
                    (unsigned long)g_profUpdateIoUs,
                    (unsigned long)g_profUpdateRtcUs,
                    (unsigned long)g_profUpdateRtcTimeUs,
                    (unsigned long)g_profUpdateRtcDateUs,
                    (unsigned long)g_profRtcHHUs,
                    (unsigned long)g_profRtcMMUs,
                    (unsigned long)g_profRtcSSUs);
            }
        }
    }
}
