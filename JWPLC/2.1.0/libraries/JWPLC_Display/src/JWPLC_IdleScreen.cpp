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

    // A22: un dibujo largo se parte en tramos de ~1 ms; entre tramos se suelta el bus y la CPU (g_pause). Mientras tanto
    // el programa puede pedir otro redibujo (g_redrawRequest) o salir de la IDLE: entonces el dibujo en curso se abandona.
    static constexpr uint32_t SLICE_US = 1000;
    static bool (*g_pause)() = nullptr;
    static volatile uint32_t g_redrawRequest = 0;
    static uint32_t g_drawRequest = 0;
    static uint32_t g_sliceStartUs = 0;
    static bool g_drawAborted = false;

    // false = abandonar el dibujo.
    static bool yieldSlice()
    {
        if (g_pause == nullptr || (uint32_t)(micros() - g_sliceStartUs) < SLICE_US)
            return true;
        const bool stillIdle = g_pause();
        g_sliceStartUs = micros();
        if (!stillIdle || g_redrawRequest != g_drawRequest)
            g_drawAborted = true;
        return !g_drawAborted;
    }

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

    // A22 R3.4.1: la v3 (320x240) usa la composición de la maqueta aprobada (columna izquierda 0-114 sin PWR,
    // IN/OUT en espejo con direcciones ×2, separador y=184 y cuatro tarjetas AI de 80x55). La v2 no cambia.
    static constexpr int TITLE_X = ALTO_240 ? 15 : 6;
    static constexpr int TITLE_Y = 4;
    static constexpr int TITLE_BOX_X = ALTO_240 ? 0 : 2;
    static constexpr int TITLE_BOX_Y = ALTO_240 ? 0 : 2;
    static constexpr int TITLE_BOX_W = ALTO_240 ? 114 : 115;
    static constexpr int TITLE_BOX_H = ALTO_240 ? 15 : 12;

    static constexpr int LEFT_DIV_X = ALTO_240 ? 115 : 122;

    static constexpr int STATUS_LABEL_X = ALTO_240 ? 9 : 20;
    static constexpr int STATUS_BOX_X = ALTO_240 ? 58 : 62;
    static constexpr int STATUS_Y0 = ALTO_240 ? 21 : 20;
    static constexpr int STATUS_STEP_Y = ALTO_240 ? 23 : 22;
    static constexpr int STATUS_BOX_W = ALTO_240 ? 48 : 36;
    static constexpr int STATUS_BOX_H = ALTO_240 ? 16 : 12;
    static constexpr int STATUS_BOX_DY = ALTO_240 ? -1 : 1; // caja respecto de la línea base de la etiqueta
    static constexpr uint8_t STATUS_CODE_SIZE = ALTO_240 ? 2 : 1;

    static constexpr int RTC_TIME_X = ALTO_240 ? 10 : 8;
    static constexpr int RTC_TIME_Y = ALTO_240 ? 150 : TOP_H - 32;
    static constexpr int RTC_DATE_X = ALTO_240 ? 10 : 8;
    static constexpr int RTC_DATE_Y = ALTO_240 ? 171 : TOP_H - 14;

    // v3: IP bajo los indicadores de estado.
    static constexpr int IP_X = 8;
    static constexpr int IP_LABEL_Y = 118;
    static constexpr int IP_VALUE_Y = 130;

    static constexpr int RTC_TIME_CHAR_W = 12; // fuente base GLCD con textSize(2)
    static constexpr int RTC_HH_X = RTC_TIME_X;
    static constexpr int RTC_COLON1_X = RTC_HH_X + (2 * RTC_TIME_CHAR_W);
    static constexpr int RTC_MM_X = RTC_COLON1_X + RTC_TIME_CHAR_W;
    static constexpr int RTC_COLON2_X = RTC_MM_X + (2 * RTC_TIME_CHAR_W);
    static constexpr int RTC_SS_X = RTC_COLON2_X + RTC_TIME_CHAR_W;
    static constexpr int RTC_SS_TENS_X = RTC_SS_X;
    static constexpr int RTC_SS_UNITS_X = RTC_SS_X + RTC_TIME_CHAR_W;

    static constexpr int IN_HDR_X = ALTO_240 ? 155 : 156;
    static constexpr int OUT_HDR_X = ALTO_240 ? 251 : 252;
    static constexpr int IO_HDR_Y = ALTO_240 ? 4 : 8;

    static constexpr int IO_ROW_Y0 = ALTO_240 ? 24 : 33;
    static constexpr int IO_ROW_STEP = ALTO_240 ? 20 : 16;
    static constexpr uint8_t IO_TEXT_SIZE = ALTO_240 ? 2 : 1;
    static constexpr int IO_TEXT_DY = ALTO_240 ? 0 : 2;

    // Franja v3: separador en y=184 y 4 tarjetas de 80x55 desde y=185.
    static constexpr int AI_SEP_Y = 184;
    static constexpr int AI_STEP_X = 80;
    static constexpr int AI_X0 = 5;
    static constexpr int AI_LABEL_Y = 192;
    static constexpr int AI_VALUE_Y = 206;
    static constexpr int AI_UNIT_DX = 57;
    static constexpr int AI_BAR_Y = 228;
    static constexpr int AI_BAR_W = 70;
    static constexpr int AI_BAR_H = 6;
    static constexpr uint32_t AI_PERIOD_MS = 500;

    static constexpr int IN_TEXT_X = ALTO_240 ? 121 : 138;
    static constexpr int IN_BOX_X = ALTO_240 ? 173 : 167;

    static constexpr int MID_DIV_X = ALTO_240 ? 217 : 220;
    static constexpr int DIV_H = ALTO_240 ? 182 : TOP_H - 4;
    static constexpr int DIV_Y = ALTO_240 ? 0 : 2;

    static constexpr int OUT_BOX_X = ALTO_240 ? 225 : 238;
    static constexpr int OUT_TEXT_X = ALTO_240 ? 269 : 280;

    static constexpr int IO_BOX_W = ALTO_240 ? 38 : 36;
    static constexpr int IO_BOX_H = ALTO_240 ? 14 : 12;

    // =====================================================
    // Colores
    // =====================================================
    static constexpr uint16_t C_BG = JWPLC_TFT_BLACK;
    static constexpr uint16_t C_TEXT = ALTO_240 ? 0xF7BE : JWPLC_TFT_WHITE;    // v3: #F2F5F7
    static constexpr uint16_t C_BORDER = ALTO_240 ? 0xA597 : JWPLC_TFT_WHITE;  // v3: contorno secundario #A4B3BC
    static constexpr uint16_t C_DIVIDER = ALTO_240 ? 0x31E8 : 0x39E7;          // v3: línea #343C43
    static constexpr uint16_t C_SECONDARY = 0xA597;
    // Marca visual de la pila JWPLC_TFT/TFT_eSPI:
    // título blanco sobre bloque azul. La implementación anterior
    // dibujaba únicamente texto azul/celeste sobre fondo negro.
    static constexpr uint16_t C_TITLE_BG = ALTO_240 ? 0x31E8 : 0x39E7;
    static constexpr uint16_t C_TITLE_TEXT = ALTO_240 ? 0xF7BE : JWPLC_TFT_WHITE;
    static constexpr uint16_t C_IN_ACTIVE = ALTO_240 ? 0x572E : 0x867D;  // v3: IN y OUT en verde #56E676
    static constexpr uint16_t C_OK_GREEN = ALTO_240 ? 0x572E : 0x5FE0;
    static constexpr uint16_t C_ERR_RED = ALTO_240 ? 0xFB0C : JWPLC_TFT_RED; // v3: #FF6262
    static constexpr uint16_t C_WARN_YELLOW = 0xFEE9; // #FFDF4A: aviso, todavía no es falla
    static constexpr uint16_t C_SD_NOTE = 0xFDE8;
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
    static bool drawBaseFramePhase();
    static void drawStatusAndHeadersPhase();
    static bool drawIORangePhase(uint8_t first, uint8_t last);
    static void drawRtcTimeStaticDecorations();
    static uint32_t printRtcTimeToken(int x, const char *token);
    static void updateStatusPanel();
    static void updateIO(const JWPLC_IOState *io);
    static void formatDate(const JWPLC_RTCState *rtc, char *out, size_t len);
    static void updateRTC(const JWPLC_RTCState *rtc);

    // =====================================================
    // Helpers básicos de dibujo
    // =====================================================
    // Línea base de la etiqueta del indicador idx (0 PWR, 1 RUN, 2 ERR, 3 BUS, 4 ETH). La v3 no muestra PWR.
    static int statusY(uint8_t idx)
    {
        return ALTO_240 ? STATUS_Y0 + ((int)idx - 1) * STATUS_STEP_Y : STATUS_Y0 + idx * STATUS_STEP_Y;
    }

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

        int y_label = statusY(idx);

        tft->setTextSize(2);
        tft->setTextColor(C_TEXT, C_BG);
        tft->setCursor(STATUS_LABEL_X, y_label);
        tft->print(label);

        tft->drawRect(STATUS_BOX_X, y_label + STATUS_BOX_DY, STATUS_BOX_W, STATUS_BOX_H, C_BORDER);
    }

    static void fillStatusItemState(uint8_t idx, bool on, uint16_t onColor)
    {
        if (!tft)
            return;

        int y_label = statusY(idx);
        uint16_t color = on ? onColor : C_BG;

        tft->fillRect(STATUS_BOX_X + 1, y_label + STATUS_BOX_DY + 1, STATUS_BOX_W - 2, STATUS_BOX_H - 2, color);
    }

    static void fillStatusItemState(uint8_t idx, StatusLedState state)
    {
        if (!tft)
            return;

        int y_label = statusY(idx);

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

        tft->fillRect(STATUS_BOX_X + 1, y_label + STATUS_BOX_DY + 1, STATUS_BOX_W - 2, STATUS_BOX_H - 2, color);
    }

    static void fillStatusItemError(uint8_t idx, bool on, const char *code)
    {
        if (!tft)
            return;

        const int y_label = statusY(idx);
        const uint16_t fillColor = on ? C_ERR_RED : C_BG;

        tft->fillRect(
            STATUS_BOX_X + 1,
            y_label + STATUS_BOX_DY + 1,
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

        // v3: código ×2 si cabe (hasta 3 caracteres), si no ×1.
        const uint8_t size = (STATUS_CODE_SIZE == 2 && length <= 3) ? 2 : 1;
        tft->setTextSize(size);
        if (ALTO_240)
            tft->setTextColor(C_TEXT); // sin fondo: no borra el contorno
        else
            tft->setTextColor(C_TEXT, C_ERR_RED);

        // Fuente base GLCD: 6 px por carácter y tamaño.
        const int textWidth = length * 6 * size;
        const int textX =
            STATUS_BOX_X + ((STATUS_BOX_W - textWidth) / 2);

        tft->setCursor(textX, size == 2 ? y_label : y_label + STATUS_BOX_DY + (STATUS_BOX_H - 8) / 2);
        tft->print(safeCode);
    }

    static void fillStatusItemDiagnostic(uint8_t idx, StatusLedState state, const char *code)
    {
        if (!tft)
            return;

        int y_label = statusY(idx);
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

        tft->fillRect(STATUS_BOX_X + 1, y_label + STATUS_BOX_DY + 1, STATUS_BOX_W - 2, STATUS_BOX_H - 2, fillColor);
        tft->setTextSize(STATUS_CODE_SIZE);
        // v3: texto ×2 sin fondo (la celda ya está rellena) para no borrar el contorno de la caja.
        if (ALTO_240)
            tft->setTextColor(textColor);
        else
            tft->setTextColor(textColor, fillColor);
        if (ALTO_240)
            tft->setCursor(STATUS_BOX_X + (STATUS_BOX_W - 36) / 2, y_label);
        else
            tft->setCursor(STATUS_BOX_X + 10, y_label + 3);
        tft->print(safeCode);
    }

    static void drawIoCellStatic(uint8_t index, bool isInput)
    {
        if (!tft)
            return;

        int y = IO_ROW_Y0 + index * IO_ROW_STEP;

        tft->setTextSize(IO_TEXT_SIZE);
        tft->setTextColor(C_TEXT, C_BG);

        if (isInput)
        {
            tft->setCursor(IN_TEXT_X, y + IO_TEXT_DY);
            tft->print("I0.");
            tft->print(index);

            tft->drawRect(IN_BOX_X, y, IO_BOX_W, IO_BOX_H, C_BORDER);
        }
        else
        {
            tft->setCursor(OUT_TEXT_X, y + IO_TEXT_DY);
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

        tft->drawFastVLine(LEFT_DIV_X, DIV_Y, DIV_H, C_DIVIDER);
        tft->drawFastVLine(MID_DIV_X, DIV_Y, DIV_H, C_DIVIDER);
        if (ALTO_240)
        {
            tft->drawFastHLine(6, 112, 103, C_DIVIDER);
            tft->drawFastHLine(6, 143, 103, C_DIVIDER);
            tft->setTextSize(1);
            tft->setTextColor(C_SECONDARY, C_BG);
            tft->setCursor(IP_X, IP_LABEL_Y);
            tft->print("IP");
        }
        else
        {
            tft->drawFastHLine(RTC_TIME_X - 2, RTC_TIME_Y - 6, LEFT_DIV_X - 12, C_DIVIDER);
        }
    }

    // =====================================================
    // Franja v3 (320x240): entradas analógicas y estado
    // =====================================================
#if JWPLC_DISPLAY_H >= 240
    // Estado de cada tarjeta: el valor, la unidad (o la falla) y la barra se repintan sólo si cambian.
    static char g_aiText[JWPLC_AI_CHANNELS][8];
    static char g_aiMil[JWPLC_AI_CHANNELS]; // milésima, en letra ×1 a la derecha del valor
    static char g_aiUnit[JWPLC_AI_CHANNELS][4];
    static uint16_t g_aiColor[JWPLC_AI_CHANNELS];
    static uint16_t g_aiUnitColor[JWPLC_AI_CHANNELS];
    static int16_t g_aiBar[JWPLC_AI_CHANNELS];
    static uint32_t g_lastAiMs = 0;
    static char g_lastIp[16];

    static void resetAnalogCache()
    {
        for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
        {
            g_aiText[i][0] = '\0';
            g_aiMil[i] = 0;
            g_aiUnit[i][0] = '\0';
            g_aiColor[i] = 0;
            g_aiUnitColor[i] = 0;
            g_aiBar[i] = -1;
        }
        g_lastIp[0] = '\0';
        g_lastAiMs = 0;
    }

    // Variante de la placa (identidad de fábrica, A22_10): 4 AI = cuatro tarjetas; 2 AI = dos tarjetas del doble de
    // ancho (AI0.0 y AI0.1); 0 AI = la franja lo dice y no se lee nada.
    static uint8_t aiCount()
    {
        const uint8_t n = jwplcIdentityAnalogInputs();
        return n > JWPLC_AI_CHANNELS ? JWPLC_AI_CHANNELS : n;
    }
    static int aiCardX(uint8_t i)
    {
        return aiCount() == 2 ? AI_X0 + i * (2 * AI_STEP_X) : AI_X0 + i * AI_STEP_X;
    }
    static int aiCardW()
    {
        return aiCount() == 2 ? 2 * AI_STEP_X - (AI_STEP_X - AI_BAR_W) : AI_BAR_W;
    }

    static void drawAnalogBandStatic()
    {
        tft->drawFastHLine(0, AI_SEP_Y, SCREEN_W, C_SECONDARY);
        tft->setTextSize(1);
        const uint8_t n = aiCount();
        if (n == 0)
        {
            static const char kSin[] = "EQUIPO SIN ENTRADAS ANALOGICAS";
            tft->setTextColor(C_SECONDARY, C_BG);
            tft->setCursor((SCREEN_W - (int)(sizeof(kSin) - 1) * 6) / 2, AI_VALUE_Y + 4);
            tft->print(kSin);
        }
        tft->setTextColor(C_TEXT, C_BG);
        for (uint8_t i = 0; i < n; ++i)
        {
            const int x = aiCardX(i);
            tft->setCursor(x, AI_LABEL_Y);
            tft->print("AI0.");
            tft->print(i);
            tft->fillRect(x, AI_BAR_Y, aiCardW(), AI_BAR_H, C_DIVIDER);
        }
        resetAnalogCache();
    }

    // Valor con coma decimal, la milésima aparte (se dibuja en letra ×1: así caben 10 V y más) y la unidad (V o mA, según el modo del canal). Distingue:
    //   lectura ausente (sin Bottom o sin muestras): «---» en gris y sin barra;
    //   error detectado: valor en rojo y «ABR» (lazo abierto) o «ALT» (sobre rango) en lugar de la unidad;
    //   aviso: desde 10,5 V o 20,2 mA y aún sin falla: valor en amarillo y unidad con «!»;
    //   cero válido: «0,00» en blanco con la unidad.
    // No existe un modo «deshabilitado» en JWPLC_AI: todos los canales se leen.
    // El aviso entra en 10,50 V (20,20 mA) y sale por debajo de 10,48 V (20,15 mA): con la señal justo a
    // fondo de escala no parpadea.
    static bool g_aiAviso[JWPLC_AI_CHANNELS] = {};
    static bool avisoAnalog(uint8_t i, long medida, long entra, long sale)
    {
        if (medida >= entra)
            g_aiAviso[i] = true;
        else if (medida < sale)
            g_aiAviso[i] = false;
        return g_aiAviso[i];
    }

    static void formatAnalog(uint8_t i, char *texto, size_t n, char *milesima, char *unidad, size_t nu, uint16_t *color,
                             uint16_t *colorUnidad, int16_t *barra)
    {
        const uint16_t entrada = (uint16_t)(JWPLC_AI_PIN_BASE + i);
        const uint8_t falla = JWPLC_AI.fault(entrada);
        *color = C_TEXT;
        *colorUnidad = C_TEXT;
        if (falla == AI_NO_MODULE)
        {
            snprintf(texto, n, "---");
            *milesima = ' ';
            unidad[0] = '\0';
            *color = C_SECONDARY;
            *barra = 0;
            return;
        }

        const bool corriente = JWPLC_AI.mode(entrada) != AI_0_10V;
        bool aviso = false;
        // Milésimas de mA o de V. La entrada no mide negativos: un -1 por ruido en cero se muestra como cero.
        long mil = corriente ? lroundf(JWPLC_AI.milliamps(entrada) * 1000.0f) : (long)JWPLC_AI.millivolts(entrada);
        if (mil < 0)
            mil = 0;
        snprintf(texto, n, "%ld,%02ld", mil / 1000, (mil % 1000) / 10);
        *milesima = (char)('0' + mil % 10);
        if (corriente)
        {
            aviso = avisoAnalog(i, mil, 20200, 20150);
            snprintf(unidad, nu, aviso ? "mA!" : "mA");
        }
        else
        {
            aviso = avisoAnalog(i, mil, 10500, 10480);
            snprintf(unidad, nu, aviso ? "V!" : "V");
        }

        if (falla == AI_OPEN_LOOP || falla == AI_OVERRANGE)
        {
            snprintf(unidad, nu, falla == AI_OPEN_LOOP ? "ABR" : "ALT");
            *color = C_ERR_RED;
            *colorUnidad = C_ERR_RED;
        }
        else if (aviso)
        {
            *color = C_WARN_YELLOW;
            *colorUnidad = C_WARN_YELLOW;
        }

        // Barra normalizada al rango del modo (S7: 0..27648 = 0..10 V, 0..20 mA o 4..20 mA).
        long s7 = JWPLC_AI.read(entrada);
        if (s7 < 0)
            s7 = 0;
        if (s7 > 27648)
            s7 = 27648;
        *barra = (int16_t)((s7 * aiCardW()) / 27648);
    }

    static void updateAnalogBand(bool force)
    {
        const uint32_t now = millis();
        if (!force && (uint32_t)(now - g_lastAiMs) < AI_PERIOD_MS)
            return;
        g_lastAiMs = now;

        const uint8_t n = aiCount();
        for (uint8_t i = 0; i < n; ++i)
        {
            char texto[8];
            char milesima = ' ';
            char unidad[4];
            uint16_t color = C_TEXT;
            uint16_t colorUnidad = C_TEXT;
            int16_t barra = 0;
            formatAnalog(i, texto, sizeof(texto), &milesima, unidad, sizeof(unidad), &color, &colorUnidad, &barra);
            const int x = aiCardX(i);
            const int w = aiCardW();

            const bool cambioValor = force || strcmp(texto, g_aiText[i]) != 0 || color != g_aiColor[i];
            if (cambioValor)
            {
                // ×2 con relleno de fondo: 5 caracteres y la milésima en ×1 (66 px) caben en la tarjeta.
                tft->fillRect(x, AI_VALUE_Y, w + 2, 16, C_BG);
                tft->setTextSize(2);
                tft->setTextColor(color, C_BG);
                tft->setCursor(x, AI_VALUE_Y);
                tft->print(texto);
                strncpy(g_aiText[i], texto, sizeof(g_aiText[i]));
                g_aiColor[i] = color;
            }
            // La milésima se mueve casi siempre: cuando sólo cambia ella se dibujan sus 6x8 px, no el valor entero.
            if (cambioValor || milesima != g_aiMil[i])
            {
                tft->setTextSize(1);
                tft->setTextColor(color, C_BG);
                tft->setCursor(x + (int)strlen(texto) * 12, AI_VALUE_Y + 7); // misma línea base que el ×2
                tft->print(milesima);
                g_aiMil[i] = milesima;
            }

            if (force || strcmp(unidad, g_aiUnit[i]) != 0 || colorUnidad != g_aiUnitColor[i])
            {
                tft->fillRect(x + w - 19, AI_LABEL_Y, 24, 8, C_BG);
                tft->setTextSize(1);
                tft->setTextColor(colorUnidad, C_BG);
                // Alineada a la derecha de la tarjeta (termina en x+w-1).
                tft->setCursor(x + w - 1 - (int)strlen(unidad) * 6, AI_LABEL_Y);
                tft->print(unidad);
                strncpy(g_aiUnit[i], unidad, sizeof(g_aiUnit[i]));
                g_aiUnitColor[i] = colorUnidad;
            }

            if (force || barra != g_aiBar[i])
            {
                // Sólo se repinta el tramo que cambió.
                const int16_t antes = g_aiBar[i] < 0 ? 0 : g_aiBar[i];
                if (g_aiBar[i] < 0)
                    tft->fillRect(x, AI_BAR_Y, w, AI_BAR_H, C_DIVIDER);
                if (barra > antes)
                    tft->fillRect(x + antes, AI_BAR_Y, barra - antes, AI_BAR_H, C_TEXT);
                else if (barra < antes)
                    tft->fillRect(x + barra, AI_BAR_Y, antes - barra, AI_BAR_H, C_DIVIDER);
                g_aiBar[i] = barra;
            }
            if (force && !yieldSlice())
                return;
        }
    }

    // IP vigente bajo los indicadores (la arma JWPLC_Display fuera del lock de la TFT).
    static void updateInfoLines(bool force)
    {
        const bool note = g_panel.sdNote[0] != '\0';
        const char *value = note ? g_panel.sdNote : g_panel.ip;
        if (!force && strcmp(value, g_lastIp) == 0)
            return;
        const int16_t w = LEFT_DIV_X - IP_X - 2;
        tft->setTextSize(1);
        tft->fillRect(IP_X, IP_LABEL_Y, w, 8, C_BG);
        tft->setTextColor(C_SECONDARY, C_BG);
        tft->setCursor(IP_X, IP_LABEL_Y);
        tft->print(note ? "MICROSD" : "IP");
        tft->fillRect(IP_X, IP_VALUE_Y, w, 8, C_BG);
        tft->setTextColor(note ? C_SD_NOTE : C_TEXT, C_BG);
        tft->setCursor(IP_X, IP_VALUE_Y);
        tft->print(value);
        snprintf(g_lastIp, sizeof(g_lastIp), "%s", value);
    }
#endif

    // =====================================================
    // Fases de construcción del layout IDLE
    // =====================================================
    static bool drawBaseFramePhase()
    {
        if (!tft)
            return false;

        uint32_t tStart = micros();
        uint32_t t0 = 0;

        t0 = micros();
        // 80 MHz: 16 líneas de 320 px son 1 ms (la pantalla entera de la v3, 15 ms).
        for (int y = 0; y < SCREEN_H; y += 16)
        {
            tft->fillRect(0, y, SCREEN_W, (SCREEN_H - y) < 16 ? (SCREEN_H - y) : 16, C_BG);
            if (!yieldSlice())
                return false;
        }
        g_profBaseFillScreenUs = micros() - t0;

        t0 = micros();
        if (!ALTO_240) // la v3 no lleva marco exterior
            tft->drawRect(BORDER_X, BORDER_Y, BORDER_W, BORDER_H, C_BORDER);
        g_profBaseBorderUs = micros() - t0;

        t0 = micros();
        drawDividers();
        g_profBaseDividersUs = micros() - t0;

#if JWPLC_DISPLAY_H >= 240
        if (!yieldSlice())
            return false;
        drawAnalogBandStatic();
        if (!yieldSlice())
            return false;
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
        return true;
    }

    static void drawStatusAndHeadersPhase()
    {
        if (!tft)
            return;

        uint32_t tStart = micros();

        if (!ALTO_240) // la v3 no muestra PWR (maqueta R3.4.1)
            drawStatusItemStatic(0, "PWR");
        drawStatusItemStatic(1, "RUN");
        if (!yieldSlice())
            return;
        drawStatusItemStatic(2, "ERR");
        if (!yieldSlice())
            return;
        drawStatusItemStatic(3, "BUS");
        if (!yieldSlice())
            return;
        drawStatusItemStatic(4, "ETH");
        if (!yieldSlice())
            return;

        tft->setTextSize(2);
        tft->setTextColor(C_TEXT, C_BG);
        tft->setCursor(IN_HDR_X, IO_HDR_Y);
        tft->print("IN");

        tft->setCursor(OUT_HDR_X, IO_HDR_Y);
        tft->print("OUT");

        g_profPhase1TotalUs = micros() - tStart;
    }

    static bool drawIORangePhase(uint8_t first, uint8_t last)
    {
        if (!tft)
            return false;

        uint32_t tStart = micros();

        for (uint8_t i = first; i <= last; i++)
        {
            drawIoCellStatic(i, true);
            drawIoCellStatic(i, false);
            if (!yieldSlice())
                return false;
        }

        g_profPhase2TotalUs = micros() - tStart;
        return true;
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

        if (!ALTO_240 && (g_forceFullRedraw || g_panel.pwr != g_lastPanel.pwr))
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
                if (!yieldSlice())
                    return;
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

    static char g_lastSdNote[sizeof(StatusPanel::sdNote)] = "";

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

        const bool noteChanged = !ALTO_240 && strcmp(g_panel.sdNote, g_lastSdNote) != 0;
        if (noteChanged)
        {
            strcpy(g_lastSdNote, g_panel.sdNote);
            dateChanged = true;
        }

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

            const bool note = !ALTO_240 && g_panel.sdNote[0] != '\0';
            tft->setTextSize(1);
            if (noteChanged) // el aviso es más largo que la fecha
                tft->fillRect(RTC_DATE_X, RTC_DATE_Y, LEFT_DIV_X - RTC_DATE_X - 2, 8, C_BG);
            tft->setTextColor(note ? C_SD_NOTE : ALTO_240 ? C_SECONDARY : C_TEXT, C_BG);
            tft->setCursor(RTC_DATE_X, RTC_DATE_Y);
            if (note)
                tft->print("SD ");
            tft->print(note ? g_panel.sdNote : dateBuf);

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
        ++g_redrawRequest;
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

    void setPause(bool (*pause)())
    {
        g_pause = pause;
    }

    void forceFullRedraw()
    {
        ++g_redrawRequest;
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
        g_drawRequest = g_redrawRequest;
        g_sliceStartUs = micros();
        g_drawAborted = false;
        if (g_forceFullRedraw)
        {
            switch (g_fullRedrawPhase)
            {
            case 0:
                if (!drawBaseFramePhase())
                    return;
                g_fullRedrawPhase++;
                jwplcSystemMarkDisplayDirty();
                return;

            case 1:
                drawStatusAndHeadersPhase();
                if (g_drawAborted)
                    return;
                g_fullRedrawPhase++;
                jwplcSystemMarkDisplayDirty();
                return;

            case 2:
                if (!drawIORangePhase(0, 7))
                    return;
                g_lastDI = 0xFF;
                g_lastDO = 0xFF;
                g_fullRedrawPhase++;
                jwplcSystemMarkDisplayDirty();
                return;

            case 3:
            {
                uint32_t tStart = micros();

                updateStatusPanel();
                if (!yieldSlice())
                    return;
                updateIO(io);
                if (g_drawAborted || !yieldSlice())
                    return;
                updateRTC(rtc);
                if (!yieldSlice())
                    return;
#if JWPLC_DISPLAY_H >= 240
                updateAnalogBand(true);
                if (g_drawAborted)
                    return;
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
