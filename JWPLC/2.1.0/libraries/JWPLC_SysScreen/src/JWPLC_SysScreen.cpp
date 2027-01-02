#include "JWPLC_SysScreen.h"

#include <JWPLC_Display.h>
#include <JWPLC_Display_Geometry.h>
#include <JWPLC_UI_SystemHooks.h>
#include <JWPLC_Ethernet.h>
#include <JWPLC_GlobalPeripherals.h>
#include <JWPLC_SysConfig.h>
#include <JW_SD_Format.h>
#include <driver/gpio.h>
#include <esp_heap_caps.h>

#include <atomic>
#include <cstdio>
#include <cstring>

JWPLC_SysScreenClass JWPLC_SysScreen;

// A22 (R3.4.1): CONFIG del JWPLC Basic. Raíz con cuatro categorías (página 0) y una página por categoría, todas en el
// estilo BAR del motor de JWPLC_Display (el mismo de los MENU del proyecto). Los rótulos siguen Menu-CONFIG-R3.4.json.
//
//   CONFIG ─ DIAGNOSTICO       PLC, ciclo, eventos, memoria, microSD (lectura)
//          ─ RED ETHERNET      red activa, IP y DHCP (borrador → guardar y reiniciar), MAC, usar la del proyecto
//          ─ BUS Y EXPANSIONES estado del bus, equipos, ajustes Modbus RTU (sólo con Modbus RTU), usar el del proyecto
//          ─ AJUSTES DEL PLC   pantalla y brillo, fecha y hora, calibración AI (por puntos, solo v3), restaurar firmware, PIN
//
// Las ediciones cambian un borrador por sección; «Guardar» pide confirmación. Red y RTU se guardan en la NVS "jwcfg" y
// reinician el PLC; pantalla y reloj se aplican sin reiniciar. Salir de una sección con borrador pregunta si se
// descartan los cambios. Lo que cambia algo pide el PIN de administrador.

namespace
{
    // ------------------------------------------------------------------ páginas
    enum Page : uint8_t
    {
        PAGE_ROOT = 0,
        PAGE_DIAG,
        PAGE_RED,
        PAGE_BUS,
        PAGE_SYS,
        PAGE_COUNT
    };

    enum Confirm : uint8_t
    {
        CONFIRM_RED_SAVE = 0,
        CONFIRM_RED_PROJECT,
        CONFIRM_RTU_SAVE,
        CONFIRM_RTU_PROJECT,
        CONFIRM_FIRMWARE,
        CONFIRM_PIN,
        CONFIRM_LCD_SAVE,
        CONFIRM_RTC_SAVE,
        CONFIRM_CAL_SAVE,
        CONFIRM_CAL_FACTORY,
        CONFIRM_AIF_SAVE,
        CONFIRM_SHUNT_SAVE,
        CONFIRM_DISCARD,
        CONFIRM_STOP,
        CONFIRM_SD_FORMAT,
        CONFIRM_COUNT
    };

    const char *const PAGE_NAMES[PAGE_COUNT] = {"CONFIG", "DIAGNOSTICO", "RED ETHERNET", "BUS Y EXPANSIONES",
                                                "AJUSTES DEL PLC"};

    const char *const BAUD_TEXTS[] = {"1200", "2400", "4800", "9600", "19200", "38400", "57600", "115200"};
    const char *const FORMAT_TEXTS[] = {"8N1", "8E1", "8O1", "8N2", "8E2", "8O2"};
    const char *const BRIGHT_TEXTS[] = {"10%", "20%", "30%", "40%", "50%", "60%", "70%", "80%", "90%", "100%"};
    const char *const TIME_TEXTS[] = {"NUNCA", "15 s", "30 s", "60 s", "120 s", "300 s", "600 s"};
    const uint16_t TIME_VALUES[] = {0, 15, 30, 60, 120, 300, 600};
    constexpr uint8_t TIME_COUNT = sizeof(TIME_VALUES) / sizeof(TIME_VALUES[0]);

    uint8_t timeIndex(uint16_t sec)
    {
        for (uint8_t i = 0; i < TIME_COUNT; ++i)
            if (TIME_VALUES[i] == sec)
                return i;
        for (uint8_t i = 1; i < TIME_COUNT; ++i)
            if (TIME_VALUES[i] >= sec)
                return i;
        return TIME_COUNT - 1;
    }

    // ------------------------------------------------------------------ textos de lectura
    char sMode[8] = "RUN";
    uint8_t tMode = JWPLC_UI_MENU_TONE_OK;
    char sProg[24] = "ARDUINO";
    char sUptime[16] = "";
    char sAnalog[16] = "N/D";
    uint8_t tAnalog = JWPLC_UI_MENU_TONE_MUTED;
    char sFirmware[20] = "";

    char sCycNow[12] = "N/D";
    char sCycAvg[12] = "N/D";
    char sCycMin[12] = "N/D";
    char sCycMax[12] = "N/D";
    char sCycWin[12] = "60 s";
    char sCycOver[12] = "N/D";

    constexpr uint8_t EVENT_ROWS = 12;
    char sEvtTime[EVENT_ROWS][8];
    char sEvtText[EVENT_ROWS][24];
    bool sEvtShow[EVENT_ROWS]; // filas sin evento se ocultan (el contador n/m cuenta sólo las que hay)

    char sHeapPct[8] = "";
    char sHeapUse[20] = "";
    char sHeapFree[12] = "";
    char sPsram[20] = "";
    char sFram[16] = "";

    char sSdState[16] = "";
    uint8_t tSdState = JWPLC_UI_MENU_TONE_NORMAL;
    char sSdSize[16] = "";
    char sSdError[24] = "";
    char sSdErrLabel[12] = "ERROR"; // «NO RETIRAR» con los segundos mientras formatea
    bool sSdCanFormat = false; // la fila FORMATEAR solo sale con una tarjeta que el PLC no puede leer
    bool sSdCanRetry = false; // tarjeta puesta que no está montada
    bool sdFormat = false; // formateo pedido desde aquí, en curso
    uint32_t sdFormatMs = 0;

    char sNetOrigin[10] = "PROYECTO";
    char sNetDhcp[4] = "SI";
    char sNetIp[16] = "-";
    char sNetMask[16] = "-";
    char sNetGw[16] = "-";
    char sNetDns[16] = "-";
    char sMacEth[18] = "";
    char sMacBase[18] = "";

    char sBusProto[12] = "MODBUS RTU";
    char sBusOnline[12] = "-";
    char sBusFail[16] = "NINGUNO";
    uint8_t tBusFail = JWPLC_UI_MENU_TONE_NORMAL;
    char sBusLoad[8] = "-";
    char sBusRound[12] = "-";
    char sRtuOrigin[10] = "PROYECTO";
    char sRtuActive[24] = "NO USADO";
    char sBusExpected[12] = "-";

    char sCalRead[16] = "N/D";
    uint8_t tCalRead = JWPLC_UI_MENU_TONE_MUTED;
    char sCalState[24] = "SOLO V3";
    uint8_t tCalState = JWPLC_UI_MENU_TONE_MUTED;

    // ------------------------------------------------------------------ borradores
    bool dDhcp = true;
    uint8_t dIp[4];
    uint8_t dMask[4];
    uint8_t dGw[4];
    uint8_t dDns[4];
    char lIp[16] = "-"; // IP activa (con DHCP en SÍ se muestra sin editar)
    bool netDirty = false;

    int32_t dBaud = 4;
    int32_t dFormat = 0;
    int32_t dId = 1;
    bool rtuDirty = false;

    int32_t dBright = 9;
    int32_t dDim = 0;
    int32_t dOff = 0;
    int32_t dIdle = 0;
    bool lcdDirty = false;

    int32_t dYear = 2026;
    int32_t dMonth = 1;
    int32_t dDay = 1;
    int32_t dHour = 0;
    int32_t dMinute = 0;
    int32_t dSecond = 0;
    bool rtcDirty = false;
    bool rtcLoaded = false;

#if defined(JWPLC_BASIC_V3)
    // Filtro AI: red eléctrica (común) y suavizado por entrada. Lo que fija el programa se muestra, pero no se edita.
    const char *const AIF_MAINS[] = {"RAPIDO", "60 Hz", "50 Hz"};
    const char *const AIF_FILTERS[] = {"NINGUNO", "DEBIL", "MEDIO", "FUERTE"};
    int32_t dAifMains = 0;
    int32_t dAifFilter[4] = {};
    bool aifDirty = false;
    bool aifMainsEdit = true;
    bool aifMainsFixed = false;
    bool aifEdit[4] = {};
    bool aifFixed[4] = {};
    char sAifMains[24] = "";
    char sAiRead[16] = "...";
    uint8_t tAiRead = JWPLC_UI_MENU_TONE_NORMAL;
    char calInTitle[16] = "CALIBRAR";
    char sAifFilter[4][24] = {};

    // Calibración AI. Un borrador por entrada y señal: se puede pasar de una a otra sin perder los puntos.
    constexpr uint8_t CAL_N = JWPLC_AI_CAL_POINTS;
    const char *const CAL_INPUTS[] = {"AI0.0", "AI0.1", "AI0.2", "AI0.3"};
    const char *const CAL_KINDS[] = {"0-10 V", "0-20 mA"};
    struct CalTemplate
    {
        uint8_t id; // se guarda en JWPLC_AICalTable::reserved; 0 = la de siempre, para leer lo ya calibrado
        uint8_t n;  // 0 = personalizado
        float nominal[CAL_N];
    };
    constexpr uint8_t CAL_TPL_N = 5;
    constexpr uint8_t CAL_TPL_CUSTOM = 4; // id de PERSONALIZADO
    const char *const CAL_TPL_NAMES[2][CAL_TPL_N] = {
        {"0-10", "0-5-10", "0-2-4-6-8-10", "0-0.3-1-10", "PERSONALIZADO"},
        {"4-20", "4-12-20", "CADA 4 mA", "PERSONALIZADO", ""}};
    const CalTemplate CAL_TPLS[2][CAL_TPL_N] = {
        {{1, 2, {0, 10}}, {2, 3, {0, 5, 10}}, {0, 6, {0, 2, 4, 6, 8, 10}}, {3, 4, {0, 0.3f, 1, 10}}, {CAL_TPL_CUSTOM, 0, {}}},
        {{1, 2, {4, 20}}, {2, 3, {4, 12, 20}}, {0, 6, {0, 4, 8, 12, 16, 20}}, {CAL_TPL_CUSTOM, 0, {}}, {CAL_TPL_CUSTOM, 0, {}}}};
    int32_t dCalTpl = 0;
    char calTitle[16] = "PUNTOS";
    uint8_t calRows = 2; // filas visibles del personalizado
    bool calShow[CAL_N];
    bool calCanAdd = false;
    char calLabel[CAL_N][16];
    float calNow = 0; // lectura actual: una fila vacía se empieza a editar desde aquí
    constexpr int32_t CAL_NOISE_UV = 30000;     // variación máxima en 640 ms para aceptar el punto
    constexpr int32_t CAL_MAX_OFFSET_UV = 300000; // diferencia creíble con la señal: 0,3 V + 10 %
    JWPLC_AICalTable calDraft[4][2];
    int32_t dCalCh = 0;
    char sUsb[20] = "LIBRE (PIN 0000)"; // carga por USB (A22-16)
    uint8_t tUsb = JWPLC_UI_MENU_TONE_NORMAL;
    bool usbCanOpen = false;
    bool usbCanClose = false;
    bool calHasAi = true; // la placa tiene entradas analógicas (identidad de fábrica): si no, no se ofrece calibrar
    int32_t dCalKind = JWPLC_AI_CAL_V;
    bool calIsMa = false;
    float dCalPoint[CAL_N];        // lo que muestra cada fila: valor registrado o el nominal
    uint8_t tCalPoint[CAL_N];
    char calPrefix[CAL_N][4];      // «OK » en los puntos registrados
    char sCalShunt[24] = "";
    float dShunt = 500.0f; // de la entrada elegida; se guarda aparte de los puntos
    bool shuntDirty = false;
    bool shuntEdit = false;
    bool shuntFixed = false;
    bool calDirty = false;
#endif

    char newPin[7] = "";
    bool jwBus = false;  // el puerto RS-485 está en JW-Bus: se ocultan los ajustes RTU
    bool notJwBus = true;
#if defined(JWPLC_BASIC_V3)
    const bool hasBacklight = true; // sólo la v3 tiene la luz de la TFT por PWM
#else
    const bool hasBacklight = false;
#endif

    // ------------------------------------------------------------------ nodos
    // Índices fijos: systemChanged() devuelve la posición en la tabla de cada página.
    enum RootNode : uint8_t
    {
        ROOT_DIAG = 0,
        ROOT_RED,
        ROOT_BUS,
        ROOT_SYS,
        ROOT_COUNT
    };
    JWPLC_UIMenuNode rootNodes[ROOT_COUNT];

    enum DiagNode : uint8_t
    {
        DG_PLC = 0,
        DG_PLC_MODE,
        DG_PLC_PROG,
        DG_PLC_UP,
        DG_PLC_AI,
        DG_PLC_FW,
        DG_CYC,
        DG_CYC_NOW,
        DG_CYC_AVG,
        DG_CYC_MIN,
        DG_CYC_MAX,
        DG_CYC_WIN,
        DG_CYC_OVER,
        DG_EVT,
        DG_EVT_FIRST,
        DG_MEM = DG_EVT_FIRST + EVENT_ROWS,
        DG_MEM_PCT,
        DG_MEM_USE,
        DG_MEM_FREE,
        DG_MEM_PSRAM,
        DG_MEM_FRAM,
        DG_SD,
        DG_SD_STATE,
        DG_SD_SIZE,
        DG_SD_ERR,
        DG_SD_RETRY,
        DG_SD_FORMAT,
        DG_COUNT
    };
    JWPLC_UIMenuNode diagNodes[DG_COUNT];

    enum RedNode : uint8_t
    {
        RD_ACT = 0,
        RD_ACT_ORIGIN,
        RD_ACT_DHCP,
        RD_ACT_IP,
        RD_ACT_MASK,
        RD_ACT_GW,
        RD_ACT_DNS,
        RD_IP,
        RD_IP_DHCP,
        RD_IP_LIVE,
        RD_IP_IP,
        RD_IP_MASK,
        RD_IP_GW,
        RD_IP_DNS,
        RD_IP_SAVE,
        RD_MAC,
        RD_MAC_ETH,
        RD_MAC_BASE,
        RD_PROJECT,
        RD_COUNT
    };
    JWPLC_UIMenuNode redNodes[RD_COUNT];

    enum BusNode : uint8_t
    {
        BS_PORT = 0,
        BS_PORT_PROTO,
        BS_PORT_ONLINE,
        BS_PORT_FAIL,
        BS_PORT_LOAD,
        BS_PORT_ROUND,
        BS_PORT_ORIGIN,
        BS_DEV,
        BS_DEV_ONLINE,
        BS_DEV_EXPECTED,
        BS_DEV_FAIL,
        BS_DEV_RTU,
        BS_RTU,
        BS_RTU_BAUD,
        BS_RTU_FORMAT,
        BS_RTU_ID,
        BS_RTU_SAVE,
        BS_PROJECT,
        BS_COUNT
    };
    JWPLC_UIMenuNode busNodes[BS_COUNT];

    enum SysNode : uint8_t
    {
        SY_LCD = 0,
        SY_LCD_BRIGHT,
        SY_LCD_DIM,
        SY_LCD_OFF,
        SY_LCD_IDLE,
        SY_LCD_SAVE,
        SY_RTC,
        SY_RTC_YEAR,
        SY_RTC_MONTH,
        SY_RTC_DAY,
        SY_RTC_HOUR,
        SY_RTC_MIN,
        SY_RTC_SEC,
        SY_RTC_SAVE,
#if defined(JWPLC_BASIC_V3)
        SY_AI, // todo lo de una entrada: se elige arriba y el resto de la vista es de ella
        SY_CAL_INPUT,
        SY_AI_READ,
        SY_CAL,
        SY_AIF_F0,
        SY_AIF_MAINS = SY_AIF_F0 + 8, // antes, dos filas por entrada: la editable y la fijada por el programa
        SY_AIF_MAINS_FIX,
        SY_AIF_SAVE,
#else
        SY_CAL,
#endif
#if defined(JWPLC_BASIC_V3)
        SY_CAL_KIND,
        SY_CAL_TPL_V,
        SY_CAL_TPL_MA,
        SY_CAL_SHUNT,
        SY_CAL_SHUNT_FIX,
        SY_CAL_SHUNT_SAVE,
#endif
        SY_CAL_STATE,
        SY_CAL_READ,
#if defined(JWPLC_BASIC_V3)
        SY_CAL_PTS,
        SY_CAL_PSTATE,
        SY_CAL_PREAD,
        SY_CAL_V0,
        SY_CAL_ADD = SY_CAL_V0 + JWPLC_AI_CAL_POINTS,
        SY_CAL_SAVE,
        SY_CAL_FACTORY,
#endif
        SY_FIRMWARE,
#if defined(JWPLC_BASIC_V3)
        SY_SEC, // SEGURIDAD: carga por USB y PIN
        SY_USB_STATE,
        SY_USB_ON,
        SY_USB_OFF,
#endif
        SY_PIN,
        SY_COUNT
    };
    JWPLC_UIMenuNode sysNodes[SY_COUNT];

    JWPLC_UIMenu pages[PAGE_COUNT];

    JWPLC_UIMenuNode prot(JWPLC_UIMenuNode node, uint8_t confirm = 0xFFU)
    {
        node = JWPLC_UIMenuNodeLocked(node);
        if (confirm != 0xFFU)
            node = JWPLC_UIMenuNodeConfirm(node, confirm);
        return node;
    }

    JWPLC_UIMenuNode section(uint8_t parent, const char *label, const char *title, const bool *draft = nullptr)
    {
        JWPLC_UIMenuNode n = JWPLC_UIMenuNodeScreenTitle(JWPLC_UIMenuSubmenu(parent, label), title);
        if (draft != nullptr)
            n = JWPLC_UIMenuNodeDraft(n, draft, CONFIRM_DISCARD);
        return n;
    }

    JWPLC_UIMenuNode text(uint8_t parent, const char *label, const char *value, const uint8_t *tone = nullptr)
    {
        JWPLC_UIMenuNode n = JWPLC_UIMenuViewText(parent, label, value);
        if (tone != nullptr)
            n = JWPLC_UIMenuNodeTone(n, tone);
        return n;
    }

    JWPLC_UIMenuNode saveRow(uint8_t parent, const char *label, const bool *draft, uint8_t confirm)
    {
        return JWPLC_UIMenuNodeDraft(prot(JWPLC_UIMenuAction(parent, label), confirm), draft);
    }

    JWPLC_UIMenuNode num2(uint8_t parent, const char *label, int32_t *value, int32_t min, int32_t max)
    {
        return JWPLC_UIMenuNodeFormat(prot(JWPLC_UIMenuEditNum(parent, label, value, min, max, 1)), nullptr, 2);
    }

    JWPLC_UIMenu page(uint8_t id, const char *title, const JWPLC_UIMenuNode *nodes, uint8_t count)
    {
        JWPLC_UIMenu m = JWPLC_UIMenuField(id, 0, 0, JWPLC_DISPLAY_W, JWPLC_DISPLAY_H, title, nodes, count, 0, 2, false);
        return JWPLC_UIMenuBarStyle(m, "CONFIG");
    }

    // Cada fila pasa por copias temporales de JWPLC_UIMenuNode y el compilador no reutiliza su sitio: en una sola función eran
    // más de 6 KB de pila y desbordaban loopTask (8 KB) al arrancar. Por eso va por partes y ninguna se integra en otra.
#define BUILD_STEP __attribute__((noinline))
    constexpr uint8_t R = JWPLC_UI_MENU_ROOT;

    BUILD_STEP void buildRoot()
    {
        // Raíz: cuatro categorías con descripción.
        const char *const descs[ROOT_COUNT] = {"ESTADO, CICLO, EVENTOS, MEMORIA, MICROSD",
                                               "DIRECCION IP, DHCP, MASCARA Y MAC",
                                               "RS-485, EQUIPOS, FALLOS Y PROTOCOLO",
                                               "PANTALLA, HORA, ANALOGICAS Y FIRMWARE"};
        for (uint8_t i = 0; i < ROOT_COUNT; ++i)
            rootNodes[i] = JWPLC_UIMenuNodeOkText(
                JWPLC_UIMenuNodeDescription(JWPLC_UIMenuAction(R, PAGE_NAMES[i + 1]), descs[i]), "ENTRAR");
        {
            JWPLC_UIMenu m = JWPLC_UIMenuField(0xE0, 0, 0, JWPLC_DISPLAY_W, JWPLC_DISPLAY_H, "CONFIG", rootNodes,
                                               ROOT_COUNT, 0, 2, false);
            pages[PAGE_ROOT] = JWPLC_UIMenuBarStyle(m, nullptr, "MENU PRINCIPAL");
        }
    }

    BUILD_STEP void buildDiag()
    {
        // DIAGNOSTICO
        diagNodes[DG_PLC] = section(R, "ESTADO DEL PLC", "PLC");
        diagNodes[DG_PLC_MODE] = text(DG_PLC, "MODO", sMode, &tMode);
        diagNodes[DG_PLC_PROG] = text(DG_PLC, "PROGRAMA", sProg);
        diagNodes[DG_PLC_UP] = text(DG_PLC, "ENCENDIDO", sUptime);
        diagNodes[DG_PLC_AI] = text(DG_PLC, "ANALOGICAS", sAnalog, &tAnalog);
        diagNodes[DG_PLC_FW] = text(DG_PLC, "FIRMWARE", sFirmware);
        diagNodes[DG_CYC] = section(R, "TIEMPO DE CICLO", "CICLO");
        diagNodes[DG_CYC_NOW] = text(DG_CYC, "ACTUAL", sCycNow);
        diagNodes[DG_CYC_AVG] = text(DG_CYC, "PROMEDIO", sCycAvg);
        diagNodes[DG_CYC_MIN] = text(DG_CYC, "MINIMO", sCycMin);
        diagNodes[DG_CYC_MAX] = text(DG_CYC, "MAXIMO", sCycMax);
        diagNodes[DG_CYC_WIN] = text(DG_CYC, "VENTANA", sCycWin);
        diagNodes[DG_CYC_OVER] = text(DG_CYC, "EXCESOS", sCycOver);
        diagNodes[DG_EVT] = section(R, "EVENTOS", "EVENTOS");
        for (uint8_t i = 0; i < EVENT_ROWS; ++i)
        {
            sEvtTime[i][0] = '\0';
            sEvtText[i][0] = '\0';
            sEvtShow[i] = (i == 0);
            diagNodes[DG_EVT_FIRST + i] = JWPLC_UIMenuNodeShowIf(text(DG_EVT, sEvtTime[i], sEvtText[i]), &sEvtShow[i], true);
        }
    }

    BUILD_STEP void buildDiagMemory()
    {
        diagNodes[DG_MEM] = section(R, "MEMORIA", "MEMORIA");
        diagNodes[DG_MEM_PCT] = text(DG_MEM, "HEAP USADO", sHeapPct);
        diagNodes[DG_MEM_USE] = text(DG_MEM, "USO/TOTAL", sHeapUse);
        diagNodes[DG_MEM_FREE] = text(DG_MEM, "LIBRE", sHeapFree);
        diagNodes[DG_MEM_PSRAM] = text(DG_MEM, "PSRAM", sPsram);
        diagNodes[DG_MEM_FRAM] = text(DG_MEM, "FRAM", sFram);
        diagNodes[DG_SD] = section(R, "TARJETA MICROSD", "MICROSD");
        diagNodes[DG_SD_STATE] = text(DG_SD, "ESTADO", sSdState, &tSdState);
        diagNodes[DG_SD_SIZE] = text(DG_SD, "CAPACIDAD", sSdSize);
        diagNodes[DG_SD_ERR] = text(DG_SD, sSdErrLabel, sSdError);
        diagNodes[DG_SD_RETRY] = JWPLC_UIMenuNodeShowIf(
            JWPLC_UIMenuNodeOkText(JWPLC_UIMenuAction(DG_SD, "PROBAR OTRA VEZ"), "PROBAR"), &sSdCanRetry, true);
        diagNodes[DG_SD_FORMAT] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuAction(DG_SD, "FORMATEAR TARJETA"), CONFIRM_SD_FORMAT), &sSdCanFormat, true);
        pages[PAGE_DIAG] = page(0xE1, PAGE_NAMES[PAGE_DIAG], diagNodes, DG_COUNT);
    }

    BUILD_STEP void buildNet()
    {
        // RED ETHERNET
        redNodes[RD_ACT] = section(R, "VER IP Y RED ACTIVA", "RED ACTIVA");
        redNodes[RD_ACT_ORIGIN] = text(RD_ACT, "ORIGEN", sNetOrigin);
        redNodes[RD_ACT_DHCP] = text(RD_ACT, "DHCP", sNetDhcp);
        redNodes[RD_ACT_IP] = text(RD_ACT, "IP", sNetIp);
        redNodes[RD_ACT_MASK] = text(RD_ACT, "MASCARA", sNetMask);
        redNodes[RD_ACT_GW] = text(RD_ACT, "PUERTA", sNetGw);
        redNodes[RD_ACT_DNS] = text(RD_ACT, "DNS", sNetDns);
        redNodes[RD_IP] = section(R, "AJUSTAR IP Y DHCP", "IP Y DHCP", &netDirty);
        // DHCP alterna con OK (tras el PIN). Con DHCP en SÍ sólo se ve la IP vigente; en NO, los cuatro campos.
        redNodes[RD_IP_DHCP] =
            JWPLC_UIMenuNodeDirectToggle(prot(JWPLC_UIMenuEditBool(RD_IP, "DHCP", &dDhcp, "NO", "SI")));
        redNodes[RD_IP_LIVE] = JWPLC_UIMenuNodeShowIf(text(RD_IP, "IP ACTIVA", lIp), &dDhcp, true);
        redNodes[RD_IP_IP] = JWPLC_UIMenuNodeShowIf(prot(JWPLC_UIMenuEditIp(RD_IP, "IP", dIp)), &dDhcp, false);
        redNodes[RD_IP_MASK] = JWPLC_UIMenuNodeShowIf(prot(JWPLC_UIMenuEditIp(RD_IP, "MASCARA", dMask)), &dDhcp, false);
        redNodes[RD_IP_GW] = JWPLC_UIMenuNodeShowIf(prot(JWPLC_UIMenuEditIp(RD_IP, "PUERTA", dGw)), &dDhcp, false);
        redNodes[RD_IP_DNS] = JWPLC_UIMenuNodeShowIf(prot(JWPLC_UIMenuEditIp(RD_IP, "DNS", dDns)), &dDhcp, false);
        redNodes[RD_IP_SAVE] = saveRow(RD_IP, "GUARDAR Y REINICIAR", &netDirty, CONFIRM_RED_SAVE);
        redNodes[RD_MAC] = section(R, "DIRECCIONES MAC", "MAC");
        redNodes[RD_MAC_ETH] = text(RD_MAC, "ETH HW", sMacEth);
        redNodes[RD_MAC_BASE] = text(RD_MAC, "BASE", sMacBase);
        redNodes[RD_PROJECT] = prot(JWPLC_UIMenuAction(R, "USAR RED DEL PROYECTO"), CONFIRM_RED_PROJECT);
        pages[PAGE_RED] = page(0xE2, PAGE_NAMES[PAGE_RED], redNodes, RD_COUNT);
    }

    BUILD_STEP void buildBus()
    {
        // BUS Y EXPANSIONES
        busNodes[BS_PORT] = section(R, "ESTADO DEL BUS", "ESTADO DEL BUS");
        busNodes[BS_PORT_PROTO] = text(BS_PORT, "PROTOCOLO", sBusProto);
        busNodes[BS_PORT_ONLINE] = text(BS_PORT, "EN LINEA", sBusOnline);
        busNodes[BS_PORT_FAIL] = text(BS_PORT, "FALLO", sBusFail, &tBusFail);
        busNodes[BS_PORT_LOAD] = text(BS_PORT, "CARGA", sBusLoad);
        busNodes[BS_PORT_ROUND] = text(BS_PORT, "RONDA", sBusRound);
        busNodes[BS_PORT_ORIGIN] = JWPLC_UIMenuNodeShowIf(text(BS_PORT, "ORIGEN", sRtuOrigin), &notJwBus, true);
        busNodes[BS_DEV] = section(R, "EQUIPOS CONECTADOS", "EQUIPOS");
        busNodes[BS_DEV_ONLINE] = text(BS_DEV, "EN LINEA", sBusOnline);
        busNodes[BS_DEV_EXPECTED] = text(BS_DEV, "ESPERADOS", sBusExpected);
        busNodes[BS_DEV_FAIL] = text(BS_DEV, "PRIMER FALLO", sBusFail, &tBusFail);
        busNodes[BS_DEV_RTU] = JWPLC_UIMenuNodeShowIf(text(BS_DEV, "RTU", sRtuActive), &notJwBus, true);
        busNodes[BS_RTU] = JWPLC_UIMenuNodeShowIf(section(R, "AJUSTES MODBUS RTU", "RTU", &rtuDirty), &notJwBus, true);
        busNodes[BS_RTU_BAUD] = prot(JWPLC_UIMenuEditEnum(BS_RTU, "BAUDIOS", &dBaud, BAUD_TEXTS, 8));
        busNodes[BS_RTU_FORMAT] = prot(JWPLC_UIMenuEditEnum(BS_RTU, "FORMATO", &dFormat, FORMAT_TEXTS, 6));
        busNodes[BS_RTU_ID] = JWPLC_UIMenuNodeLRStep(prot(JWPLC_UIMenuEditNum(BS_RTU, "ID", &dId, 1, 247, 1)), 10);
        busNodes[BS_RTU_SAVE] = saveRow(BS_RTU, "GUARDAR Y REINICIAR", &rtuDirty, CONFIRM_RTU_SAVE);
        busNodes[BS_PROJECT] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuAction(R, "USAR RTU DEL PROYECTO"), CONFIRM_RTU_PROJECT), &notJwBus, true);
        pages[PAGE_BUS] = page(0xE3, PAGE_NAMES[PAGE_BUS], busNodes, BS_COUNT);
    }

    BUILD_STEP void buildSysDisplay()
    {
        // AJUSTES DEL PLC
        sysNodes[SY_LCD] = section(R, "PANTALLA Y BRILLO", "PANTALLA", &lcdDirty);
        sysNodes[SY_LCD_BRIGHT] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuEditEnum(SY_LCD, "BRILLO", &dBright, BRIGHT_TEXTS, 10)), &hasBacklight, true);
        sysNodes[SY_LCD_DIM] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuEditEnum(SY_LCD, "ATENUAR AL 50%", &dDim, TIME_TEXTS, TIME_COUNT)), &hasBacklight, true);
        sysNodes[SY_LCD_OFF] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuEditEnum(SY_LCD, "APAGAR", &dOff, TIME_TEXTS, TIME_COUNT)), &hasBacklight, true);
        sysNodes[SY_LCD_IDLE] = prot(JWPLC_UIMenuEditEnum(SY_LCD, "RETORNO IDLE", &dIdle, TIME_TEXTS, TIME_COUNT));
        sysNodes[SY_LCD_SAVE] = saveRow(SY_LCD, "GUARDAR", &lcdDirty, CONFIRM_LCD_SAVE);
    }

    BUILD_STEP void buildSysClock()
    {
        sysNodes[SY_RTC] = section(R, "FECHA Y HORA", nullptr, &rtcDirty);
        sysNodes[SY_RTC_YEAR] = JWPLC_UIMenuNodeLRStep(prot(JWPLC_UIMenuEditNum(SY_RTC, "AÑO", &dYear, 2000, 2099, 1)), 10);
        sysNodes[SY_RTC_MONTH] = num2(SY_RTC, "MES", &dMonth, 1, 12);
        sysNodes[SY_RTC_DAY] = num2(SY_RTC, "DIA", &dDay, 1, 31);
        sysNodes[SY_RTC_HOUR] = num2(SY_RTC, "HORA", &dHour, 0, 23);
        sysNodes[SY_RTC_MIN] = num2(SY_RTC, "MINUTO", &dMinute, 0, 59);
        sysNodes[SY_RTC_SEC] = num2(SY_RTC, "SEGUNDO", &dSecond, 0, 59);
        sysNodes[SY_RTC_SAVE] = saveRow(SY_RTC, "GUARDAR", &rtcDirty, CONFIRM_RTC_SAVE);
    }

#if defined(JWPLC_BASIC_V3)
    BUILD_STEP void buildSysAnalog()
    {
        // Variante de la placa (A22_10): con 2 AI solo se ofrecen AI0.0 y AI0.1; sin AI la sección no aparece.
        const uint8_t aiN = jwplcIdentityAnalogInputs() > 4 ? 4 : jwplcIdentityAnalogInputs();
        calHasAi = aiN > 0;
        sysNodes[SY_AI] = JWPLC_UIMenuNodeShowIf(section(R, "ENTRADAS ANALOGICAS", "ANALOGICAS", &aifDirty), &calHasAi, true);
        sysNodes[SY_CAL_INPUT] = JWPLC_UIMenuEditEnum(SY_AI, "ENTRADA", &dCalCh, CAL_INPUTS, aiN > 0 ? aiN : 1);
        sysNodes[SY_AI_READ] = text(SY_AI, "LECTURA", sAiRead, &tAiRead);
        for (uint8_t i = 0; i < 4; ++i)
        {
            sysNodes[SY_AIF_F0 + 2 * i] = JWPLC_UIMenuNodeShowIf(
                prot(JWPLC_UIMenuEditEnum(SY_AI, "SUAVIZADO", &dAifFilter[i], AIF_FILTERS, 4)), &aifEdit[i], true);
            sysNodes[SY_AIF_F0 + 2 * i + 1] = JWPLC_UIMenuNodeShowIf(text(SY_AI, "SUAVIZ.", sAifFilter[i]), &aifFixed[i], true);
        }
        sysNodes[SY_AIF_MAINS] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuEditEnum(SY_AI, "RED (TODAS)", &dAifMains, AIF_MAINS, 3)), &aifMainsEdit, true);
        sysNodes[SY_AIF_MAINS_FIX] = JWPLC_UIMenuNodeShowIf(text(SY_AI, "RED", sAifMains), &aifMainsFixed, true);
        sysNodes[SY_AIF_SAVE] = saveRow(SY_AI, "GUARDAR", &aifDirty, CONFIRM_AIF_SAVE);
    }

    BUILD_STEP void buildSysCal()
    {
        sysNodes[SY_CAL] = section(SY_AI, "CALIBRAR", calInTitle, &shuntDirty);
        sysNodes[SY_CAL_KIND] = JWPLC_UIMenuEditEnum(SY_CAL, "SEÑAL", &dCalKind, CAL_KINDS, 2);
        sysNodes[SY_CAL_SHUNT] = JWPLC_UIMenuNodeShowIf(
            JWPLC_UIMenuNodeDigits(prot(JWPLC_UIMenuEditNum(SY_CAL, "SHUNT", &dShunt, 10.0f, 999.999f, 0.001f, 3, "ohm"))), &shuntEdit, true);
        sysNodes[SY_CAL_SHUNT_FIX] = JWPLC_UIMenuNodeShowIf(text(SY_CAL, "SHUNT", sCalShunt), &shuntFixed, true);
        sysNodes[SY_CAL_SHUNT_SAVE] = JWPLC_UIMenuNodeShowIf(saveRow(SY_CAL, "GUARDAR SHUNT", &shuntDirty, CONFIRM_SHUNT_SAVE), &shuntDirty, true);
        sysNodes[SY_CAL_TPL_V] = JWPLC_UIMenuNodeShowIf(JWPLC_UIMenuEditEnum(SY_CAL, "PLANTILLA", &dCalTpl, CAL_TPL_NAMES[0], 5), &calIsMa, false);
        sysNodes[SY_CAL_TPL_MA] = JWPLC_UIMenuNodeShowIf(JWPLC_UIMenuEditEnum(SY_CAL, "PLANTILLA", &dCalTpl, CAL_TPL_NAMES[1], 4), &calIsMa, true);
        sysNodes[SY_CAL_PTS] = prot(section(SY_CAL, "PUNTOS", calTitle, &calDirty));
        sysNodes[SY_CAL_PSTATE] = text(SY_CAL_PTS, "ESTADO", sCalState, &tCalState);
        sysNodes[SY_CAL_PREAD] = text(SY_CAL_PTS, "LECTURA", sCalRead, &tCalRead);
    }

    BUILD_STEP void buildSysCalPoints()
    {
        for (uint8_t i = 0; i < CAL_N; ++i)
        {
            JWPLC_UIMenuNode n = JWPLC_UIMenuEditNum(SY_CAL_PTS, calLabel[i], &dCalPoint[i], 0.0f, 10.0f, 0.001f);
            n.decimals = 3;
            n.valuePrefix = calPrefix[i];
            n.emptyStart = &calNow;
            n = JWPLC_UIMenuNodeLRStep(JWPLC_UIMenuNodeTone(prot(n), &tCalPoint[i]), 100);
            sysNodes[SY_CAL_V0 + i] = JWPLC_UIMenuNodeShowIf(n, &calShow[i], true);
        }
        sysNodes[SY_CAL_ADD] = JWPLC_UIMenuNodeShowIf(JWPLC_UIMenuNodeFormat(JWPLC_UIMenuNodeOkText(JWPLC_UIMenuAction(SY_CAL_PTS, "AÑADIR PUNTO"), "AÑADIR"), "+"), &calCanAdd, true);
        sysNodes[SY_CAL_SAVE] = saveRow(SY_CAL_PTS, "GUARDAR", &calDirty, CONFIRM_CAL_SAVE);
        sysNodes[SY_CAL_FACTORY] = prot(JWPLC_UIMenuAction(SY_CAL, "VALOR DE FABRICA"), CONFIRM_CAL_FACTORY);
    }
#endif

    BUILD_STEP void buildSysRest()
    {
#if !defined(JWPLC_BASIC_V3)
        sysNodes[SY_CAL] = section(R, "ENTRADAS ANALOGICAS", "ANALOGICAS");
#endif
        sysNodes[SY_CAL_STATE] = text(SY_CAL, "ESTADO", sCalState, &tCalState);
        sysNodes[SY_CAL_READ] = text(SY_CAL, "LECTURA", sCalRead, &tCalRead);
        sysNodes[SY_FIRMWARE] = prot(JWPLC_UIMenuAction(R, "RESTAURAR FIRMWARE"), CONFIRM_FIRMWARE);
#if defined(JWPLC_BASIC_V3)
        sysNodes[SY_SEC] = section(R, "SEGURIDAD", "SEGURIDAD");
        sysNodes[SY_USB_STATE] = text(SY_SEC, "USB", sUsb, &tUsb);
        sysNodes[SY_USB_ON] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuNodeOkText(JWPLC_UIMenuAction(SY_SEC, "HABILITAR USB 10 MIN"), "HABILITAR")), &usbCanOpen, true);
        sysNodes[SY_USB_OFF] = JWPLC_UIMenuNodeShowIf(
            JWPLC_UIMenuNodeOkText(JWPLC_UIMenuAction(SY_SEC, "BLOQUEAR USB AHORA"), "BLOQUEAR"), &usbCanClose, true);
        constexpr uint8_t PIN_PARENT = SY_SEC;
#else
        constexpr uint8_t PIN_PARENT = R;
#endif
        sysNodes[SY_PIN] = prot(JWPLC_UIMenuEditPin(PIN_PARENT, "CAMBIAR PIN", newPin, 4), CONFIRM_PIN);
        pages[PAGE_SYS] = page(0xE4, PAGE_NAMES[PAGE_SYS], sysNodes, SY_COUNT);
    }

    void buildPages()
    {
        buildRoot();
        buildDiag();
        buildDiagMemory();
        buildNet();
        buildBus();
        buildSysDisplay();
        buildSysClock();
#if defined(JWPLC_BASIC_V3)
        buildSysAnalog();
        buildSysCal();
        buildSysCalPoints();
#endif
        buildSysRest();
    }
#undef BUILD_STEP

    bool checkPin(const char *pin)
    {
        return JWPLC_SysConfig.checkPin(pin);
    }

    void formatMac(char *out, size_t n, const uint8_t m[6])
    {
        snprintf(out, n, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    }

    bool isZero(const uint8_t a[4])
    {
        return a[0] == 0 && a[1] == 0 && a[2] == 0 && a[3] == 0;
    }

    void ipText(char *out, size_t n, const IPAddress &a)
    {
        if (a[0] == 0 && a[1] == 0 && a[2] == 0 && a[3] == 0)
            snprintf(out, n, "-");
        else
            snprintf(out, n, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
    }

    void ip4Text(char *out, size_t n, const uint8_t a[4])
    {
        snprintf(out, n, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
    }

    bool liveNet(uint8_t ip[4], uint8_t mask[4], uint8_t gw[4], uint8_t dns[4])
    {
        if (!JWPLC_Ethernet.isReady())
            return false;
        const IPAddress a = JWPLC_Ethernet.localIP();
        const IPAddress m = JWPLC_Ethernet.subnetMask();
        const IPAddress g = JWPLC_Ethernet.gatewayIP();
        const IPAddress d = JWPLC_Ethernet.dnsServerIP();
        for (uint8_t i = 0; i < 4; ++i)
        {
            ip[i] = a[i];
            mask[i] = m[i];
            gw[i] = g[i];
            dns[i] = d[i];
        }
        return !isZero(ip);
    }

    // ------------------------------------------------------------------ borradores
    void loadNetDraft()
    {
        const jwcfg::NetConfig &n = JWPLC_SysConfig.net();
        dDhcp = n.dhcp;
        memcpy(dIp, n.ip, 4);
        memcpy(dMask, n.mask, 4);
        memcpy(dGw, n.gw, 4);
        memcpy(dDns, n.dns, 4);
        // Sin red fija guardada: se parte de la actual, así al pasar a NO sólo se retoca lo necesario.
        uint8_t ip[4], mask[4], gw[4], dns[4];
        if (isZero(dIp) && liveNet(ip, mask, gw, dns))
        {
            memcpy(dIp, ip, 4);
            memcpy(dMask, mask, 4);
            memcpy(dGw, gw, 4);
            memcpy(dDns, dns, 4);
        }
    }

    void loadRtuDraft()
    {
        const jwcfg::RtuConfig &r = JWPLC_SysConfig.rtu();
        const int16_t bi = jwcfg::baudIndex(r.baud);
        dBaud = bi >= 0 ? bi : 4;
        dFormat = r.format;
        dId = r.slaveId;
    }

#if defined(JWPLC_BASIC_V3)
    void loadAifDraft()
    {
        JWPLC_AIConfig c;
        jwplcAnalogConfigGet(&c);
        dAifMains = c.mains;
        for (uint8_t k = 0; k < 4; ++k)
            dAifFilter[k] = c.filter[k];
    }
#endif

    void loadLcdDraft()
    {
        const JWPLC_DisplayConfig &c = JWPLC_SysConfig.display();
        dBright = (int32_t)((c.brightness + 5) / 10) - 1;
        if (dBright < 0)
            dBright = 0;
        if (dBright > 9)
            dBright = 9;
        dDim = timeIndex(c.dimSec);
        dOff = timeIndex(c.offSec);
        dIdle = timeIndex(c.idleSec);
    }

    void loadRtcDraft()
    {
        const JWPLC_RTCState *rtc = jwplcGetRTCState();
        if (rtc != nullptr && rtc->valid)
        {
            dYear = rtc->year;
            dMonth = rtc->month;
            dDay = rtc->day;
            dHour = rtc->hour;
            dMinute = rtc->minute;
            dSecond = rtc->second;
        }
        rtcLoaded = true;
    }

#if defined(JWPLC_BASIC_V3)
    JWPLC_AICalTable &calTable()
    {
        return calDraft[dCalCh & 3][dCalKind & 1];
    }

    void loadShuntDraft()
    {
        dShunt = JWPLC_AI.shunt((uint16_t)(AI0_0 + dCalCh));
    }

    // Después de cambiar la entrada, la señal o el valor.
    void updateShunt()
    {
        const float now = JWPLC_AI.shunt((uint16_t)(AI0_0 + dCalCh));
        const bool fixed = jwplcAnalogShuntFixed((uint8_t)dCalCh);
        shuntFixed = calIsMa && fixed;
        shuntEdit = calIsMa && !fixed;
        shuntDirty = !fixed && lroundf(dShunt * 1000.0f) != lroundf(now * 1000.0f);
        snprintf(sCalShunt, sizeof(sCalShunt), "%.3f (PROGRAMA)", (double)now);
    }

    bool calShuntChanged(const JWPLC_AICalTable &t)
    {
        return dCalKind == JWPLC_AI_CAL_MA && t.mask != 0 && t.shunt != jwplcAnalogShunt((uint8_t)dCalCh);
    }

    const CalTemplate &calTpl()
    {
        return CAL_TPLS[calIsMa ? 1 : 0][dCalTpl];
    }

    // Filas de puntos según la entrada, la señal y la plantilla elegidas.
    void showCalPoints()
    {
        const JWPLC_AICalTable &t = calTable();
        const bool other = calShuntChanged(t);
        calIsMa = dCalKind == JWPLC_AI_CAL_MA;
        const CalTemplate &p = calTpl();
        snprintf(calInTitle, sizeof(calInTitle), "CALIBRAR %s", CAL_INPUTS[dCalCh & 3]);
        snprintf(calTitle, sizeof(calTitle), "PUNTOS %s", CAL_INPUTS[dCalCh & 3]);
        const uint8_t rows = p.n ? p.n : calRows;
        const float top = calIsMa ? 20.0f : 10.0f;
        calCanAdd = p.n == 0 && rows < CAL_N;
        for (uint8_t i = 0; i < CAL_N; ++i)
        {
            const bool set = (t.mask & (1u << i)) != 0;
            JWPLC_UIMenuNode &n = sysNodes[SY_CAL_V0 + i];
            calShow[i] = i < rows;
            if (p.n)
            {
                // Margen: hasta 1 V (2 mA) del nominal, sin llegar al punto vecino.
                float lo = calIsMa ? 2.0f : 1.0f, hi = lo;
                if (i > 0 && (p.nominal[i] - p.nominal[i - 1]) / 2 < lo)
                    lo = (p.nominal[i] - p.nominal[i - 1]) / 2;
                if (i + 1 < p.n && (p.nominal[i + 1] - p.nominal[i]) / 2 < hi)
                    hi = (p.nominal[i + 1] - p.nominal[i]) / 2;
                n.min = p.nominal[i] < lo ? 0.0f : p.nominal[i] - lo;
                n.max = p.nominal[i] + hi;
                snprintf(calLabel[i], sizeof(calLabel[i]), "PUNTO %g %s", (double)p.nominal[i], calIsMa ? "mA" : "V");
            }
            else
            {
                n.min = 0.0f;
                n.max = top * 1.1f;
                snprintf(calLabel[i], sizeof(calLabel[i]), "PUNTO %u", (unsigned)i + 1);
            }
            dCalPoint[i] = set ? t.real[i] / 1000.0f : (p.n ? p.nominal[i] : NAN);
            strcpy(calPrefix[i], set ? "OK " : "");
            tCalPoint[i] = !set ? JWPLC_UI_MENU_TONE_MUTED : (other ? JWPLC_UI_MENU_TONE_WARN : JWPLC_UI_MENU_TONE_OK);
        }
    }

    // Plantilla con la que se hizo una tabla. Si los puntos no son los suyos (cargados por el grabador), PERSONALIZADO.
    uint8_t tplOf(const JWPLC_AICalTable &t, uint8_t kind)
    {
        if (t.mask == 0)
            return 1; // sin calibrar: la segunda de la lista (0-5-10 V o 4-12-20 mA)
        uint8_t custom = 0;
        for (uint8_t i = 0; i < CAL_TPL_N; ++i)
        {
            const CalTemplate &p = CAL_TPLS[kind][i];
            if (p.id == CAL_TPL_CUSTOM)
            {
                custom = i;
                break;
            }
            bool fits = p.id == t.reserved;
            for (uint8_t k = 0; k < CAL_N && fits; ++k)
                if (t.mask & (1u << k))
                    fits = k < p.n && fabsf(t.real[k] / 1000.0f - p.nominal[k]) <= (kind == JWPLC_AI_CAL_MA ? 2.0f : 1.0f);
            if (fits)
                return i;
        }
        return custom;
    }

    void countCalRows()
    {
        calRows = 2;
        for (uint8_t i = 2; i < CAL_N; ++i)
            if (calTable().mask & (1u << i))
                calRows = i + 1;
    }

    // Entrada y señal elegidas: su borrador o, si no tiene puntos, lo guardado, con su plantilla.
    void tplFromTable()
    {
        calIsMa = dCalKind == JWPLC_AI_CAL_MA;
        if (calTable().mask == 0)
            jwplcAnalogCalGet((uint8_t)dCalCh, (uint8_t)dCalKind, &calTable());
        dCalTpl = tplOf(calTable(), (uint8_t)(dCalKind & 1));
        countCalRows();
    }

    // Copia ordenada de menor a mayor y sin huecos: el personalizado se puede llenar en cualquier orden.
    JWPLC_AICalTable calSorted(const JWPLC_AICalTable &t)
    {
        if (t.reserved != CAL_TPL_CUSTOM)
            return t;
        JWPLC_AICalTable o = {};
        o.reserved = t.reserved;
        o.shunt = t.shunt;
        uint8_t n = 0;
        for (uint8_t i = 0; i < CAL_N; ++i)
        {
            if ((t.mask & (1u << i)) == 0)
                continue;
            uint8_t k = n++;
            for (; k > 0 && o.raw[k - 1] > t.raw[i]; --k)
            {
                o.raw[k] = o.raw[k - 1];
                o.real[k] = o.real[k - 1];
            }
            o.raw[k] = t.raw[i];
            o.real[k] = t.real[i];
        }
        o.mask = (uint8_t)((1u << n) - 1);
        return o;
    }

    void selectCalInput(int32_t ch)
    {
        dCalCh = ch & 3;
        dCalKind = JWPLC_AI.mode((uint16_t)dCalCh) == AI_0_10V ? JWPLC_AI_CAL_V : JWPLC_AI_CAL_MA;
        tplFromTable();
        loadShuntDraft();
        showCalPoints();
    }

    // Otra plantilla: se empieza de cero en el borrador; lo guardado sigue valiendo hasta GUARDAR.
    void selectCalTpl()
    {
        JWPLC_AICalTable saved;
        jwplcAnalogCalGet((uint8_t)dCalCh, (uint8_t)dCalKind, &saved);
        calTable() = saved.mask != 0 && tplOf(saved, (uint8_t)(dCalKind & 1)) == dCalTpl ? saved : JWPLC_AICalTable{};
        countCalRows();
        showCalPoints();
    }

    void loadCalDraft()
    {
        for (uint8_t c = 0; c < 4; ++c)
            for (uint8_t k = 0; k < 2; ++k)
                jwplcAnalogCalGet(c, k, &calDraft[c][k]);
        showCalPoints();
    }

    // Un borrador sin puntos no es un cambio: elegir otra plantilla no borra lo guardado.
    bool calTableDirty(uint8_t c, uint8_t k)
    {
        if (calDraft[c][k].mask == 0)
            return false;
        JWPLC_AICalTable saved;
        jwplcAnalogCalGet(c, k, &saved);
        return memcmp(&saved, &calDraft[c][k], sizeof(saved)) != 0;
    }

    // OK sobre un punto: toma lo que está midiendo el ADC y lo asocia al valor real que escribió el usuario.
    // Devuelve nullptr si quedó registrado o el motivo del rechazo.
    const char *captureCalPoint(uint8_t i)
    {
        int32_t uv = 0, pp = 0;
        if (calIsMa && shuntDirty)
            return "GUARDE ANTES EL SHUNT";
        if (!JWPLC_AI.present())
            return "NO RESPONDE EL MODULO ANALOGICO";
        if (!jwplcAnalogCalSample((uint8_t)dCalCh, &uv, &pp))
            return "ESPERE UN SEGUNDO Y REPITA";
        if (pp > CAL_NOISE_UV)
            return "SEÑAL INESTABLE: ESPERE Y REPITA";
        const uint16_t shunt = jwplcAnalogShunt((uint8_t)dCalCh);
        const int32_t real = (int32_t)lroundf(dCalPoint[i] * 1000.0f);
        const int64_t expected = (int64_t)real * (calIsMa ? shunt : 1000);
        const int64_t diff = uv > expected ? uv - expected : expected - uv;
        if (diff > CAL_MAX_OFFSET_UV + expected / 10)
            return calIsMa ? "NO COINCIDE: REVISE SEÑAL Y SHUNT" : "NO COINCIDE CON LA SEÑAL";

        JWPLC_AICalTable t = calTable();
        if (calShuntChanged(t))
            t = JWPLC_AICalTable{}; // los puntos de otro shunt no se mezclan
        // Deben crecer junto con los puntos vecinos, separados al menos 0,2 V del borne.
        for (uint8_t j = 0; j < CAL_N; ++j)
        {
            if (j == i || (t.mask & (1u << j)) == 0)
                continue;
            const bool after = calTpl().n ? j < i : uv > t.raw[j];
            const int32_t dRaw = after ? uv - t.raw[j] : t.raw[j] - uv;
            const int32_t dReal = after ? real - t.real[j] : t.real[j] - real;
            if (dRaw < 200000 || dReal <= 0)
                return "MUY CERCA DE OTRO PUNTO";
        }
        t.shunt = calIsMa ? shunt : 0;
        t.reserved = calTpl().id;
        t.mask |= (uint8_t)(1u << i);
        t.real[i] = real;
        t.raw[i] = uv;
        calTable() = t;
        return nullptr;
    }

    void updateCal()
    {
        const JWPLC_AICalTable &t = calTable();
        const uint16_t shunt = jwplcAnalogShunt((uint8_t)dCalCh);
        uint8_t n = 0;
        for (uint8_t i = 0; i < CAL_N; ++i)
            n += (t.mask >> i) & 1u;
        updateShunt();
        JWPLC_AICalTable inUse = calSorted(t); // con la que se muestra LECTURA
        if (n == 0)
        {
            jwplcAnalogCalGet((uint8_t)dCalCh, (uint8_t)dCalKind, &inUse);
            strcpy(sCalState, inUse.mask != 0 ? "SIGUE LA ANTERIOR" : "SIN CALIBRAR");
            tCalState = inUse.mask != 0 ? JWPLC_UI_MENU_TONE_WARN : JWPLC_UI_MENU_TONE_NORMAL;
        }
        else if (calShuntChanged(t))
        {
            snprintf(sCalState, sizeof(sCalState), "ERA %u ohm", (unsigned)t.shunt);
            tCalState = JWPLC_UI_MENU_TONE_WARN;
        }
        else if (n < JWPLC_AI_CAL_MIN_POINTS)
        {
            strcpy(sCalState, "FALTA 1 PUNTO");
            tCalState = JWPLC_UI_MENU_TONE_WARN;
        }
        else
        {
            if (jwplcAnalogCalIsFactory((uint8_t)dCalCh, (uint8_t)dCalKind) &&
                !calTableDirty((uint8_t)dCalCh, (uint8_t)dCalKind))
                strcpy(sCalState, "DE FABRICA");
            else
                snprintf(sCalState, sizeof(sCalState), "%u PUNTOS", (unsigned)n);
            tCalState = JWPLC_UI_MENU_TONE_OK;
        }
        if (n > 0 && !calShuntChanged(t) && calTpl().n && n < calTpl().n)
        {
            snprintf(sCalState, sizeof(sCalState), "%u DE %u PUNTOS", (unsigned)n, (unsigned)calTpl().n);
            tCalState = JWPLC_UI_MENU_TONE_WARN;
        }

        // Lectura con el borrador aplicado: al registrar un punto se ve enseguida el resultado.
        int32_t uv = 0, pp = 0;
        if (!jwplcAnalogCalSample((uint8_t)dCalCh, &uv, &pp))
        {
            strcpy(sCalRead, JWPLC_AI.present() ? "..." : "SIN MODULO");
            tCalRead = JWPLC_UI_MENU_TONE_MUTED;
            return;
        }
        float v;
        if (calIsMa && (jwplcAnalogCalCount(&inUse) < JWPLC_AI_CAL_MIN_POINTS || inUse.shunt != shunt))
            v = jwplcAnalogShuntMilliamps((uint8_t)dCalCh, uv); // sin tabla que valga: el shunt exacto, como la lee el programa
        else
        {
            uv = jwplcAnalogCalApply(&inUse, (uint8_t)dCalKind, shunt, uv);
            v = calIsMa ? uv / 1000.0f / (float)shunt : uv / 1000000.0f;
        }
        calNow = v;
        snprintf(sCalRead, sizeof(sCalRead), "%.3f %s", (double)v, calIsMa ? "mA" : "V");
        tCalRead = pp > CAL_NOISE_UV ? JWPLC_UI_MENU_TONE_WARN : JWPLC_UI_MENU_TONE_NORMAL; // ámbar: aún inestable
    }
#endif

    // Cede el paso a loop() entre partes (solo v3).
    void rest()
    {
#if defined(JWPLC_BASIC_V3)
        jwplcSystemPause();
#endif
    }

    void loadDrafts()
    {
#if defined(JWPLC_BASIC_V3)
        loadCalDraft();
        selectCalInput(0);
#endif
        JWPLC_SysConfig.reload();
        loadNetDraft();
        loadRtuDraft();
        loadLcdDraft();
        loadRtcDraft();
#if defined(JWPLC_BASIC_V3)
        loadAifDraft();
#endif
        memset(newPin, 0, sizeof(newPin));
    }

#if defined(JWPLC_BASIC_V3)
    bool aifChanged(const JWPLC_AIConfig &saved, uint8_t i)
    {
        return i < jwplcIdentityAnalogInputs() && !jwplcAnalogFilterFixed(i) && dAifFilter[i] != saved.filter[i];
    }

    void updateUsb()
    {
        const bool own = jwplcUsbProtected();
        const bool on = jwplcUsbEnabled();
        const uint32_t left = jwplcUsbRemaining_s();
        usbCanOpen = own && !on;
        usbCanClose = own && on;
        tUsb = !own ? JWPLC_UI_MENU_TONE_NORMAL : on ? JWPLC_UI_MENU_TONE_WARN : JWPLC_UI_MENU_TONE_OK;
        if (!own)
            strcpy(sUsb, "LIBRE (PIN 0000)");
        else if (on)
            snprintf(sUsb, sizeof(sUsb), "HABILITADO %u:%02u", (unsigned)(left / 60), (unsigned)(left % 60));
        else
            strcpy(sUsb, "BLOQUEADO");
    }

    void updateAif()
    {
        JWPLC_AIConfig c;
        jwplcAnalogConfigGet(&c);
        aifMainsFixed = jwplcAnalogMainsFixed();
        aifMainsEdit = !aifMainsFixed;
        snprintf(sAifMains, sizeof(sAifMains), "%s (PROGRAMA)", AIF_MAINS[JWPLC_AI.mains()]);
        aifDirty = aifMainsEdit && dAifMains != c.mains;
        for (uint8_t i = 0; i < 4; ++i)
        {
            const bool fixed = jwplcAnalogFilterFixed(i);
            aifFixed[i] = i == dCalCh && fixed;
            aifEdit[i] = i == dCalCh && !fixed;
            snprintf(sAifFilter[i], sizeof(sAifFilter[i]), "%s (PROGRAMA)", AIF_FILTERS[JWPLC_AI.filter(AI0_0 + i)]);
            aifDirty = aifDirty || aifChanged(c, i);
        }

        // Lo mismo que lee el programa: con su filtro y la calibración guardada.
        const uint16_t in = (uint16_t)(AI0_0 + dCalCh);
        const bool ma = JWPLC_AI.mode(in) != AI_0_10V;
        if (JWPLC_AI.present())
            snprintf(sAiRead, sizeof(sAiRead), "%.3f %s", (double)(ma ? JWPLC_AI.milliamps(in) : JWPLC_AI.volts(in)), ma ? "mA" : "V");
        else
            strcpy(sAiRead, "SIN MODULO");
        tAiRead = JWPLC_AI.present() ? JWPLC_UI_MENU_TONE_NORMAL : JWPLC_UI_MENU_TONE_MUTED;
    }
#endif

    // Borradores con cambios respecto a lo guardado (se recalcula en cada service()).
    void updateDirty()
    {
#if defined(JWPLC_BASIC_V3)
        updateAif();
        updateUsb();
        updateShunt();
        calDirty = false;
        for (uint8_t c = 0; c < 4; ++c)
            for (uint8_t k = 0; k < 2; ++k)
                calDirty = calDirty || calTableDirty(c, k);
#endif
        const jwcfg::NetConfig &n = JWPLC_SysConfig.net();
        if (dDhcp != n.dhcp)
            netDirty = true;
        else if (dDhcp)
            netDirty = false;
        else
            netDirty = memcmp(dIp, n.ip, 4) != 0 || memcmp(dMask, n.mask, 4) != 0 || memcmp(dGw, n.gw, 4) != 0 ||
                       memcmp(dDns, n.dns, 4) != 0 || !JWPLC_SysConfig.netFromBoard();

        const jwcfg::RtuConfig &r = JWPLC_SysConfig.rtu();
        rtuDirty = jwcfg::baudAt((uint8_t)dBaud) != r.baud || (uint8_t)dFormat != r.format || (uint8_t)dId != r.slaveId;

        const JWPLC_DisplayConfig &c = JWPLC_SysConfig.display();
        lcdDirty = (uint8_t)((dBright + 1) * 10) != c.brightness || TIME_VALUES[dDim] != c.dimSec ||
                   TIME_VALUES[dOff] != c.offSec || TIME_VALUES[dIdle] != c.idleSec;
    }

    // ------------------------------------------------------------------ estado
    bool plcRunning = true;
    bool plcNoted = false;
    bool rtuNoted = false;
    uint32_t rtuBaud = 0;
    uint8_t rtuFormat = 0;
    uint8_t rtuId = 0;
    bool rtuFromBoard = false;
    bool busNoted = false;
    uint8_t busOnline = 0;
    uint8_t busTotal = 0;
    uint8_t busOfflineSlot = 0;
    static constexpr uint16_t BUS_UNIT_UNKNOWN = 0x100;
    uint16_t busOfflineUnit = BUS_UNIT_UNKNOWN;
    uint8_t busLoad = 0;
    uint16_t busRoundMs = 0;
    uint32_t statusAt = 0;

    // Ciclo (lo informa el HAL con noteCycle). Ventana de 60 s.
    bool cycNoted = false;
    uint32_t cycLast = 0;
    uint32_t cycMin = 0xFFFFFFFFu;
    uint32_t cycMax = 0;
    uint64_t cycSum = 0;
    uint32_t cycCount = 0;
    uint32_t cycOver = 0;
    uint32_t cycLimit = 0;
    uint32_t cycWindowAt = 0;
    // Último cierre de ventana (lo que se muestra).
    uint32_t cycShowMin = 0, cycShowMax = 0, cycShowAvg = 0, cycShowOver = 0;
    bool cycHasWindow = false;
    bool cycWindowDone = false;

    void usText(char *out, size_t n, uint32_t us)
    {
        if (us < 10000)
            snprintf(out, n, "%lu,%01lu ms", (unsigned long)(us / 1000), (unsigned long)((us % 1000) / 100));
        else
            snprintf(out, n, "%lu ms", (unsigned long)(us / 1000));
    }

    void kibText(char *out, size_t n, size_t bytes)
    {
        snprintf(out, n, "%lu KiB", (unsigned long)(bytes / 1024));
    }

    // Nombre de los eventos del sistema (el registro guarda sólo el código, no el texto).
    const char *systemEventName(uint16_t code)
    {
        switch (code)
        {
        case JWPLC_EVT_SYS_BOOT:
            return "ARRANQUE";
        case JWPLC_EVT_SYS_ETH_UP:
            return "ETHERNET CONECTADA";
        case JWPLC_EVT_SYS_ETH_DOWN:
            return "ETHERNET CAIDA";
        case JWPLC_EVT_SYS_MODBUS_ERR:
            return "FALLA DEL BUS";
        case JWPLC_EVT_SYS_MODBUS_OK:
            return "BUS NORMAL";
        case JWPLC_EVT_SYS_SD_MOUNT:
            return "MICROSD MONTADA";
        case JWPLC_EVT_SYS_SD_EJECT:
            return "MICROSD RETIRADA";
        case JWPLC_EVT_SYS_SD_FAULT:
            return "FALLA DE MICROSD";
        case JWPLC_EVT_SYS_RTC_SYNC:
            return "HORA SINCRONIZADA";
        default:
            return nullptr;
        }
    }

    void updateEvents()
    {
        const size_t count = JWPLC_Display.eventCount();
        for (uint8_t i = 0; i < EVENT_ROWS; ++i)
        {
            JWPLC_UIEventRecord rec;
            if (i < count && JWPLC_Display.eventRecord(i, rec))
            {
                const uint32_t t = rec.timestamp;
                if ((t & 0x80000000u) != 0)
                {
                    const uint32_t up = t & 0x7FFFFFFFu;
                    snprintf(sEvtTime[i], sizeof(sEvtTime[i]), "+%luh", (unsigned long)(up / 3600));
                }
                else
                {
                    const uint32_t daySec = t % 86400u;
                    snprintf(sEvtTime[i], sizeof(sEvtTime[i]), "%02lu:%02lu", (unsigned long)(daySec / 3600),
                             (unsigned long)((daySec / 60) % 60));
                }
                const char *label = JWPLC_Display.eventLabel(rec.code);
                if (label == nullptr)
                    label = systemEventName(rec.code);
                if (label != nullptr)
                    snprintf(sEvtText[i], sizeof(sEvtText[i]), "%s", label);
                else
                    snprintf(sEvtText[i], sizeof(sEvtText[i]), "EVENTO %u", (unsigned)rec.code);
                sEvtShow[i] = true;
                for (char *c = sEvtText[i]; *c != '\0'; ++c)
                    if (*c >= 'a' && *c <= 'z')
                        *c = (char)(*c - 32);
            }
            else if (i == 0)
            {
                strcpy(sEvtTime[i], "-");
                strcpy(sEvtText[i], "SIN EVENTOS");
                sEvtShow[i] = true;
            }
            else
            {
                sEvtTime[i][0] = '\0';
                sEvtText[i][0] = '\0';
                sEvtShow[i] = false;
            }
        }
    }

    void sdSizeText(uint64_t size)
    {
        if (size == 0)
            strcpy(sSdSize, "-");
        else if (size >= (uint64_t)1024 * 1024 * 1024)
            snprintf(sSdSize, sizeof(sSdSize), "%lu GiB", (unsigned long)(size / ((uint64_t)1024 * 1024 * 1024)));
        else
            snprintf(sSdSize, sizeof(sSdSize), "%lu MiB", (unsigned long)(size / (1024 * 1024)));
    }

    void updateStatus()
    {
        // PLC
        strcpy(sMode, plcRunning ? "RUN" : "STOP");
        tMode = plcRunning ? JWPLC_UI_MENU_TONE_OK : JWPLC_UI_MENU_TONE_WARN;
        const uint32_t up = millis() / 1000;
        if (up >= 86400)
            snprintf(sUptime, sizeof(sUptime), "%lud %02lu:%02lu", (unsigned long)(up / 86400),
                     (unsigned long)((up / 3600) % 24), (unsigned long)((up / 60) % 60));
        else
            snprintf(sUptime, sizeof(sUptime), "%02lu:%02lu:%02lu", (unsigned long)(up / 3600),
                     (unsigned long)((up / 60) % 60), (unsigned long)(up % 60));
#if defined(JWPLC_BASIC_V3)
        const uint8_t aiN = jwplcIdentityAnalogInputs() > 4 ? 4 : jwplcIdentityAnalogInputs();
        if (aiN == 0)
        {
            strcpy(sAnalog, "NO TIENE"); // variante sin entradas analógicas: no es una falla
            tAnalog = JWPLC_UI_MENU_TONE_MUTED;
        }
        else if (!JWPLC_AI.present())
        {
            strcpy(sAnalog, "SIN MODULO");
            tAnalog = JWPLC_UI_MENU_TONE_ERROR;
        }
        else
        {
            bool fault = false;
            for (uint8_t i = 0; i < aiN; ++i)
                fault = fault || JWPLC_AI.fault(i) != AI_OK;
            strcpy(sAnalog, fault ? "FALLA" : "OK");
            tAnalog = fault ? JWPLC_UI_MENU_TONE_WARN : JWPLC_UI_MENU_TONE_OK;
        }
#else
        strcpy(sAnalog, "OK");
        tAnalog = JWPLC_UI_MENU_TONE_OK;
#endif

        // Ciclo
        if (!cycNoted)
        {
            strcpy(sCycNow, "N/D");
            strcpy(sCycAvg, "N/D");
            strcpy(sCycMin, "N/D");
            strcpy(sCycMax, "N/D");
            strcpy(sCycOver, "N/D");
        }
        else
        {
            usText(sCycNow, sizeof(sCycNow), cycLast);
            if (cycHasWindow)
            {
                usText(sCycAvg, sizeof(sCycAvg), cycShowAvg);
                usText(sCycMin, sizeof(sCycMin), cycShowMin);
                usText(sCycMax, sizeof(sCycMax), cycShowMax);
                if (cycLimit > 0)
                    snprintf(sCycOver, sizeof(sCycOver), "%lu", (unsigned long)cycShowOver);
                else
                    strcpy(sCycOver, "N/D");
            }
        }

        // Memoria: heap interno, en bytes del mismo conjunto (MALLOC_CAP_INTERNAL).
        const size_t heapTotal = heap_caps_get_total_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        const size_t heapFree = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        const size_t heapUsed = heapTotal > heapFree ? heapTotal - heapFree : 0;
        snprintf(sHeapPct, sizeof(sHeapPct), "%u%%", heapTotal > 0 ? (unsigned)((heapUsed * 100 + heapTotal / 2) / heapTotal) : 0u);
        snprintf(sHeapUse, sizeof(sHeapUse), "%lu/%lu KiB", (unsigned long)(heapUsed / 1024), (unsigned long)(heapTotal / 1024));
        kibText(sHeapFree, sizeof(sHeapFree), heapFree);
        const size_t psTotal = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
        if (psTotal == 0)
            strcpy(sPsram, "NO TIENE");
        else
            snprintf(sPsram, sizeof(sPsram), "%lu/%lu KiB",
                     (unsigned long)((psTotal - heap_caps_get_free_size(MALLOC_CAP_SPIRAM)) / 1024),
                     (unsigned long)(psTotal / 1024));
#if defined(JWPLC_FRAM_SIZE_BYTES) && JWPLC_FRAM_SIZE_BYTES > 0
        snprintf(sFram, sizeof(sFram), "%u KiB", (unsigned)(JWPLC_FRAM_SIZE_BYTES / 1024));
#else
        strcpy(sFram, "NO TIENE");
#endif

        // microSD: sólo lo que el driver ya sabe (no lee la tarjeta desde aquí).
        sSdCanFormat = !sdFormat && JWPLC_SD.needsFormat();
        const JW_SDFault sdFault = JWPLC_SD.fault();
        sSdCanRetry = !sdFormat && JWPLC_SD.isCardPresent() && !JWPLC_SD.isReady();
        strcpy(sSdErrLabel, sdFormat ? "NO RETIRAR" : "FALLA");
        if (sdFormat)
        {
            strcpy(sSdState, "FORMATEANDO");
            tSdState = JWPLC_UI_MENU_TONE_WARN;
            sdSizeText(JW_SDFormat::capacity());
            snprintf(sSdError, sizeof(sSdError), "%lu s", (unsigned long)((millis() - sdFormatMs) / 1000));
        }
        else if (sSdCanFormat)
        {
            strcpy(sSdState, "NO COMPATIBLE");
            tSdState = JWPLC_UI_MENU_TONE_WARN;
            sdSizeText(JW_SDFormat::capacity());
            strcpy(sSdError, JWPLC_SD.faultText());
        }
        else if (JWPLC_SD.isReady())
        {
            const bool bad = sdFault != JW_SD_FAULT_NONE;
            strcpy(sSdState, bad ? "CON FALLA" : "LISTA");
            tSdState = bad ? JWPLC_UI_MENU_TONE_ERROR : JWPLC_UI_MENU_TONE_OK;
            sdSizeText(JWPLC_SD.cardSize());
            strcpy(sSdError, bad ? JWPLC_SD.faultText() : "NINGUNA");
        }
        else
        {
            const bool present = JWPLC_SD.isCardPresent();
            const bool bad = sdFault != JW_SD_FAULT_NONE;
            strcpy(sSdState, bad ? "CON FALLA" : present ? "PROBANDO" : "SIN TARJETA");
            tSdState = bad ? JWPLC_UI_MENU_TONE_ERROR : JWPLC_UI_MENU_TONE_WARN;
            sdSizeText(JW_SDFormat::capacity());
            strcpy(sSdError, bad ? JWPLC_SD.faultText() : "-");
        }

        // Red activa
        const bool board = JWPLC_SysConfig.netFromBoard();
        strcpy(sNetOrigin, board ? "PLACA" : "PROYECTO");
        uint8_t ip[4], mask[4], gw[4], dns[4];
        if (liveNet(ip, mask, gw, dns))
        {
            strcpy(sNetDhcp, JWPLC_Ethernet.mode() == JWPLC_ETH_MODE_DHCP ? "SI" : "NO");
            ip4Text(sNetIp, sizeof(sNetIp), ip);
            ip4Text(sNetMask, sizeof(sNetMask), mask);
            ip4Text(sNetGw, sizeof(sNetGw), gw);
            ip4Text(sNetDns, sizeof(sNetDns), dns);
            ip4Text(lIp, sizeof(lIp), ip);
        }
        else
        {
            strcpy(sNetDhcp, JWPLC_Ethernet.mode() == JWPLC_ETH_MODE_DHCP ? "SI" : "NO");
            strcpy(sNetIp, "SIN RED");
            strcpy(sNetMask, "-");
            strcpy(sNetGw, "-");
            strcpy(sNetDns, "-");
            strcpy(lIp, "SIN RED");
        }

        // Bus
        strcpy(sBusProto, jwBus ? "JW-BUS" : "MODBUS RTU");
        strcpy(sRtuOrigin, rtuFromBoard ? "PLACA" : "PROYECTO");
        if (rtuNoted)
            snprintf(sRtuActive, sizeof(sRtuActive), "%lu %s ID%u", (unsigned long)rtuBaud,
                     jwcfg::formatName(rtuFormat), (unsigned)rtuId);
        else
            strcpy(sRtuActive, "NO USADO");
        if (!busNoted || busTotal == 0)
        {
            strcpy(sBusOnline, "-");
            strcpy(sBusExpected, "0");
            strcpy(sBusFail, "NINGUNO");
            tBusFail = JWPLC_UI_MENU_TONE_NORMAL;
            strcpy(sBusLoad, "-");
            strcpy(sBusRound, "-");
        }
        else
        {
            snprintf(sBusOnline, sizeof(sBusOnline), "%u/%u", (unsigned)busOnline, (unsigned)busTotal);
            snprintf(sBusExpected, sizeof(sBusExpected), "%u", (unsigned)busTotal);
            snprintf(sBusLoad, sizeof(sBusLoad), "%u%%", (unsigned)busLoad);
            snprintf(sBusRound, sizeof(sBusRound), "%u ms", (unsigned)busRoundMs);
            if (busOnline >= busTotal)
            {
                strcpy(sBusFail, "NINGUNO");
                tBusFail = JWPLC_UI_MENU_TONE_OK;
            }
            else
            {
                if (busOfflineUnit == BUS_UNIT_UNKNOWN)
                    snprintf(sBusFail, sizeof(sBusFail), "S%u", (unsigned)busOfflineSlot);
                else if (busOfflineSlot != 0)
                    snprintf(sBusFail, sizeof(sBusFail), "S%u ID%u", (unsigned)busOfflineSlot, (unsigned)busOfflineUnit);
                else if (busOfflineUnit != 0)
                    snprintf(sBusFail, sizeof(sBusFail), "ID%u", (unsigned)busOfflineUnit);
                else
                    strcpy(sBusFail, "SER");
                tBusFail = JWPLC_UI_MENU_TONE_ERROR;
            }
        }

#if defined(JWPLC_BASIC_V3)
        updateCal();
#endif
    }

    // ------------------------------------------------------------------ confirmaciones
    char cLine1[28];
    char cLine2[24];

    // Pedido de detener el PLC (requestStop). Lo escribe la tarea web y lo atiende la de la pantalla.
    volatile uint8_t stopNow = JWPLC_SysScreenClass::STOP_NONE;
    char stopWho[16] = "";
    constexpr uint32_t OUTPUTS_IDLE_MS = 3000;
    volatile bool outputsOffLong = false;

    void confirmText(uint8_t id, JWPLC_SysConfirmText *t)
    {
        cLine1[0] = '\0';
        cLine2[0] = '\0';
        t->line1 = cLine1;
        t->line2 = cLine2;
        switch (id)
        {
        case CONFIRM_RED_SAVE:
            t->question = "GUARDAR Y REINICIAR?";
            strcpy(cLine1, "RED DE LA PLACA");
            if (dDhcp)
                strcpy(cLine2, "IP POR DHCP");
            else
                snprintf(cLine2, sizeof(cLine2), "IP FIJA %u.%u.%u.%u", dIp[0], dIp[1], dIp[2], dIp[3]);
            t->verb = "REINICIAR";
            t->stops = true;
            break;
        case CONFIRM_RED_PROJECT:
            t->question = "REINICIAR EL PLC?";
            strcpy(cLine1, "USAR LA RED");
            strcpy(cLine2, "DEL PROYECTO");
            t->verb = "REINICIAR";
            t->stops = true;
            break;
        case CONFIRM_RTU_SAVE:
            t->question = "GUARDAR Y REINICIAR?";
            strcpy(cLine1, "MODBUS RTU DE LA PLACA");
            snprintf(cLine2, sizeof(cLine2), "%s %s ID %ld", BAUD_TEXTS[dBaud], FORMAT_TEXTS[dFormat], (long)dId);
            t->verb = "REINICIAR";
            t->stops = true;
            break;
        case CONFIRM_RTU_PROJECT:
            t->question = "REINICIAR EL PLC?";
            strcpy(cLine1, "USAR MODBUS RTU");
            strcpy(cLine2, "DEL PROYECTO");
            t->verb = "REINICIAR";
            t->stops = true;
            break;
        case CONFIRM_FIRMWARE:
            t->question = "REINICIAR EL PLC?";
            strcpy(cLine1, "ABRIR LOS RESPALDOS");
            strcpy(cLine2, "DE FIRMWARE EN MICROSD");
            t->verb = "REINICIAR";
            t->stops = true;
            break;
        case CONFIRM_PIN:
            t->question = "CAMBIAR PIN?";
            strcpy(cLine1, "ACCESO DE");
            strcpy(cLine2, "ADMINISTRADOR");
#if defined(JWPLC_BASIC_V3)
            strcpy(cLine1, "ADMINISTRADOR Y CARGA");
            strcpy(cLine2, "POR USB (0000 = LIBRE)");
#endif
            t->verb = "GUARDAR";
            t->note = "SIN REINICIAR EL PLC";
            break;
        case CONFIRM_LCD_SAVE:
        {
            t->question = "GUARDAR CAMBIOS?";
            const JWPLC_DisplayConfig &c = JWPLC_SysConfig.display();
            snprintf(cLine1, sizeof(cLine1), "BRILLO %u%% > %u%%", (unsigned)c.brightness, (unsigned)((dBright + 1) * 10));
            snprintf(cLine2, sizeof(cLine2), "APAGAR %s", TIME_TEXTS[dOff]);
            t->verb = "GUARDAR";
            t->note = "SIN REINICIAR EL PLC";
            break;
        }
        case CONFIRM_RTC_SAVE:
            t->question = "AJUSTAR EL RELOJ?";
            snprintf(cLine1, sizeof(cLine1), "%04ld/%02ld/%02ld", (long)dYear, (long)dMonth, (long)dDay);
            snprintf(cLine2, sizeof(cLine2), "%02ld:%02ld:%02ld", (long)dHour, (long)dMinute, (long)dSecond);
            t->verb = "GUARDAR";
            t->note = "SIN REINICIAR EL PLC";
            break;
#if defined(JWPLC_BASIC_V3)
        case CONFIRM_AIF_SAVE:
        {
            t->question = "GUARDAR CAMBIOS?";
            JWPLC_AIConfig c;
            jwplcAnalogConfigGet(&c);
            snprintf(cLine1, sizeof(cLine1), "RED %s", AIF_MAINS[aifMainsEdit ? dAifMains : c.mains]);
            for (uint8_t i = 0; i < 4; ++i)
                if (aifChanged(c, i))
                    snprintf(cLine2 + strlen(cLine2), sizeof(cLine2) - strlen(cLine2), "%s%s", cLine2[0] ? " " : "", CAL_INPUTS[i]);
            if (cLine2[0] != '\0')
                strcat(cLine1, ", SUAVIZADO DE"); // «RED 60 Hz, SUAVIZADO DE» / «AI0.0 AI0.3»
            else
                strcpy(cLine2, "SUAVIZADO SIN CAMBIOS");
            t->verb = "GUARDAR";
            t->note = "SIN REINICIAR EL PLC";
            break;
        }
        case CONFIRM_SHUNT_SAVE:
        {
            t->question = "GUARDAR SHUNT?";
            snprintf(cLine1, sizeof(cLine1), "%s  %.3f > %.3f", CAL_INPUTS[dCalCh & 3],
                     (double)JWPLC_AI.shunt((uint16_t)(AI0_0 + dCalCh)), (double)dShunt);
            JWPLC_AICalTable saved;
            jwplcAnalogCalGet((uint8_t)dCalCh, JWPLC_AI_CAL_MA, &saved);
            strcpy(cLine2, saved.mask != 0 && saved.shunt != (uint16_t)lroundf(dShunt) ? "DEBE RECALIBRAR LOS mA" : "SE APLICA AL INSTANTE");
            t->verb = "GUARDAR";
            t->note = "SIN REINICIAR EL PLC";
            break;
        }
        case CONFIRM_CAL_SAVE:
        {
            uint8_t used = 0;
            for (uint8_t c = 0; c < 4; ++c)
                for (uint8_t k = 0; k < 2; ++k)
                    used += calTableDirty(c, k) ? 1 : 0;
            t->question = "GUARDAR CALIBRACION?";
            if (used == 1)
                for (uint8_t c = 0; c < 4; ++c)
                    for (uint8_t k = 0; k < 2; ++k)
                        if (calTableDirty(c, k))
                            snprintf(cLine1, sizeof(cLine1), "%s  %s", CAL_INPUTS[c], CAL_KINDS[k]);
            if (used != 1)
                snprintf(cLine1, sizeof(cLine1), "%u TABLAS CAMBIADAS", (unsigned)used);
            strcpy(cLine2, "SE APLICA AL INSTANTE");
            t->verb = "GUARDAR";
            t->note = "SIN REINICIAR EL PLC";
            break;
        }
        case CONFIRM_CAL_FACTORY:
            t->question = "VOLVER A FABRICA?";
            snprintf(cLine1, sizeof(cLine1), "%s  %s", CAL_INPUTS[dCalCh & 3], CAL_KINDS[dCalKind & 1]);
            strcpy(cLine2, jwplcAnalogCalHasFactory((uint8_t)dCalCh, (uint8_t)dCalKind) ? "BORRA SUS PUNTOS"
                                                                                        : "QUEDA SIN CALIBRAR");
            t->verb = "BORRAR";
            t->note = "SIN REINICIAR EL PLC";
            break;
#endif
        case CONFIRM_STOP:
            t->question = "DETENER EL PLC?";
            snprintf(cLine1, sizeof(cLine1), "PIDE: %s", stopWho);
            strcpy(cLine2, "DESDE LA PAGINA WEB");
            t->verb = "DETENER";
            t->stops = true;
            break;
        case CONFIRM_SD_FORMAT:
            t->question = "FORMATEAR LA MICROSD?";
            snprintf(cLine1, sizeof(cLine1), "%s: SE BORRA TODO", sSdSize);
            t->verb = "FORMATEAR";
            t->note = "EL PROGRAMA SIGUE";
            t->choose = true;
            break;
        case CONFIRM_DISCARD:
        default:
            t->question = "DESCARTAR CAMBIOS?";
            strcpy(cLine1, "SE PERDERAN LOS CAMBIOS");
            strcpy(cLine2, "SIN GUARDAR");
            t->verb = "DESCARTAR";
            t->note = "ESC VUELVE AL BORRADOR";
            break;
        }
    }

    // ------------------------------------------------------------------ acciones
    enum Pending : uint8_t
    {
        PENDING_NONE = 0,
        PENDING_RESTART,
        PENDING_PROGRAMS
    };
    Pending pending = PENDING_NONE;
    uint32_t pendingAt = 0;
    constexpr uint32_t RESTART_DELAY_MS = 1500;

    void schedule(Pending what)
    {
        pending = what;
        pendingAt = millis() + RESTART_DELAY_MS;
    }

    // EN_IO en 0: los relés quedan sin habilitar aunque el programa siga escribiendo salidas hasta el reinicio.
    void enableOutputs(bool on)
    {
        gpio_set_level((gpio_num_t)EN_IO, on ? 1 : 0);
    }

    // Fin del formateo de la microSD. Se atiende aunque se haya cerrado CONFIG; el aviso solo sale si sigue abierta.
    void serviceSdFormat()
    {
        if (!sdFormat || JW_SDFormat::running(JWPLC_SD))
            return;
        sdFormat = false;
        updateStatus();
        if (JWPLC_Display.systemActive())
        {
            const bool ok = JW_SDFormat::ok(JWPLC_SD);
            JWPLC_Display.systemNotice(ok ? "TARJETA LISTA" : "NO SE PUDO FORMATEAR",
                                       ok ? "YA SE PUEDE USAR" : "PRUEBE CON OTRA TARJETA", ok ? 2500 : 5000);
        }
    }

    void serviceStop()
    {
        static uint32_t lastOnMs = 0;
        const JWPLC_IOState *io = jwplcGetIOState();
        if (io == nullptr || io->do_bank1 != 0 || io->do_bank2 != 0)
            lastOnMs = millis();
        outputsOffLong = millis() - lastOnMs >= OUTPUTS_IDLE_MS;

        bool go = false;
        if (stopNow == JWPLC_SysScreenClass::STOP_REQUESTED)
        {
            go = outputsOffLong;
            if (!go)
            {
                JWPLC_Display.systemAsk(CONFIRM_STOP, 60);
                stopNow = JWPLC_SysScreenClass::STOP_WAITING;
            }
        }
        else if (stopNow == JWPLC_SysScreenClass::STOP_WAITING)
        {
            const JWPLC_DisplayClass::SystemAnswer a = JWPLC_Display.systemAskResult();
            go = a == JWPLC_DisplayClass::SYSTEM_ASK_OK;
            if (a == JWPLC_DisplayClass::SYSTEM_ASK_REJECTED)
                stopNow = JWPLC_SysScreenClass::STOP_REJECTED;
            else if (a == JWPLC_DisplayClass::SYSTEM_ASK_TIMEOUT)
                stopNow = JWPLC_SysScreenClass::STOP_TIMEOUT;
        }
        if (!go)
            return;
        enableOutputs(false);
        JWPLC_Display.enterSystem(); // si ya está abierta no hace nada
        JWPLC_Display.systemNotice("PLC DETENIDO", "SALIDAS APAGADAS. REINICIANDO EN RECUPERACION...", 5000);
        schedule(PENDING_PROGRAMS);
        stopNow = JWPLC_SysScreenClass::STOP_STOPPING;
    }

    // Guardar con reinicio: si falla la validación o la NVS no reinicia, conserva el borrador y muestra el motivo.
    void savedRestart(const char *title, bool ok)
    {
        if (ok)
        {
            JWPLC_Display.systemNotice(title, "GUARDADO. REINICIANDO EL PLC...", 3000);
            schedule(PENDING_RESTART);
        }
        else
        {
            JWPLC_Display.systemNotice(title, JWPLC_SysConfig.lastError() ? JWPLC_SysConfig.lastError() : "ERROR", 3000);
        }
    }

    bool leapYear(int32_t y)
    {
        return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    }

    uint8_t daysInMonth(int32_t y, int32_t m)
    {
        static const uint8_t days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        if (m < 1 || m > 12)
            return 31;
        return (m == 2 && leapYear(y)) ? 29 : days[m - 1];
    }

    // Día de la semana (1 = domingo … 7 = sábado), Zeller.
    uint8_t dayOfWeek(int32_t y, int32_t m, int32_t d)
    {
        if (m < 3)
        {
            m += 12;
            y -= 1;
        }
        const int32_t k = y % 100;
        const int32_t j = y / 100;
        const int32_t h = (d + 13 * (m + 1) / 5 + k + k / 4 + j / 4 + 5 * j) % 7; // 0 = sábado
        return (uint8_t)(((h + 6) % 7) + 1);
    }

    void handle(uint8_t pg, uint8_t node)
    {
        if (pg == PAGE_RED)
        {
            if (node == RD_IP_SAVE)
            {
                jwcfg::NetConfig n;
                n.dhcp = dDhcp;
                memcpy(n.ip, dIp, 4);
                memcpy(n.mask, dMask, 4);
                memcpy(n.gw, dGw, 4);
                memcpy(n.dns, dDns, 4);
                savedRestart("RED ETHERNET", JWPLC_SysConfig.saveNet(n));
            }
            else if (node == RD_PROJECT)
                savedRestart("RED ETHERNET", JWPLC_SysConfig.useProjectNet());
            else if (node == RD_IP) // salió descartando
                loadNetDraft();
        }
        else if (pg == PAGE_DIAG)
        {
            if (node == DG_SD_RETRY)
            {
                JWPLC_SD.retry();
                updateStatus();
            }
            else if (node == DG_SD_FORMAT)
            {
                sdFormatMs = millis();
                sdFormat = JW_SDFormat::start(JWPLC_SD);
                if (!sdFormat)
                    JWPLC_Display.systemNotice("MICROSD", "NO SE PUDO EMPEZAR", 3000);
                updateStatus();
            }
        }
        else if (pg == PAGE_BUS)
        {
            if (node == BS_RTU_SAVE)
            {
                jwcfg::RtuConfig r;
                r.baud = jwcfg::baudAt((uint8_t)dBaud);
                r.format = (uint8_t)dFormat;
                r.slaveId = (uint8_t)dId;
                savedRestart("MODBUS RTU", JWPLC_SysConfig.saveRtu(r));
            }
            else if (node == BS_PROJECT)
                savedRestart("MODBUS RTU", JWPLC_SysConfig.useProjectRtu());
            else if (node == BS_RTU)
                loadRtuDraft();
        }
        else if (pg == PAGE_SYS)
        {
            if (node == SY_LCD_SAVE)
            {
                JWPLC_DisplayConfig c;
                c.brightness = (uint8_t)((dBright + 1) * 10);
                c.dimSec = TIME_VALUES[dDim];
                c.offSec = TIME_VALUES[dOff];
                c.idleSec = TIME_VALUES[dIdle];
                if (JWPLC_SysConfig.saveDisplay(c))
                {
                    JWPLC_Display.setBacklightConfig(c.brightness, c.dimSec, c.offSec);
                    JWPLC_Display.setSystemIdleReturn(c.idleSec);
                    JWPLC_Display.systemNotice("PANTALLA", "AJUSTES GUARDADOS", 1500);
                }
                else
                {
                    JWPLC_Display.systemNotice("PANTALLA", JWPLC_SysConfig.lastError(), 3000);
                }
            }
            else if (node == SY_LCD)
                loadLcdDraft();
            else if (node == SY_RTC_SAVE)
            {
                if (dDay > daysInMonth(dYear, dMonth))
                {
                    JWPLC_Display.systemNotice("FECHA Y HORA", "DIA NO VALIDO PARA ESE MES Y AÑO", 3000);
                    return;
                }
                JW_RTC::DateTime dt;
                dt.year = (uint16_t)dYear;
                dt.month = (uint8_t)dMonth;
                dt.day = (uint8_t)dDay;
                dt.hour = (uint8_t)dHour;
                dt.minute = (uint8_t)dMinute;
                dt.second = (uint8_t)dSecond;
                dt.dayOfWeek = dayOfWeek(dYear, dMonth, dDay);
                dt.valid = true;
                if (JWPLC_RTC.write(dt))
                {
                    rtcDirty = false;
                    JWPLC_Display.systemNotice("FECHA Y HORA", "RELOJ AJUSTADO", 1500);
                }
                else
                {
                    JWPLC_Display.systemNotice("FECHA Y HORA", "NO RESPONDE EL RTC", 3000);
                }
            }
            else if (node == SY_RTC)
            {
                rtcDirty = false;
                loadRtcDraft();
            }
            else if (node >= SY_RTC_YEAR && node <= SY_RTC_SEC)
            {
                rtcDirty = true;
            }
#if defined(JWPLC_BASIC_V3)
            else if (node == SY_AIF_SAVE)
            {
                JWPLC_AIConfig c;
                jwplcAnalogConfigGet(&c);
                if (aifMainsEdit)
                    c.mains = (uint8_t)dAifMains;
                for (uint8_t i = 0; i < 4; ++i)
                    if (aifChanged(c, i))
                        c.filter[i] = (uint8_t)dAifFilter[i];
                const bool ok = jwplcAnalogConfigSave(&c);
                JWPLC_Display.systemNotice("ENTRADAS ANALOGICAS", ok ? "AJUSTES GUARDADOS" : "NO SE PUDO GUARDAR", ok ? 1500 : 3000);
            }
            else if (node == SY_AI)
                loadAifDraft();
            else if (node == SY_CAL_SHUNT_SAVE)
            {
                const bool ok = jwplcAnalogShuntSave((uint8_t)dCalCh, lroundf(dShunt * 1000.0f) / 1000.0f);
                if (ok)
                    loadShuntDraft();
                showCalPoints();
                updateCal();
                JWPLC_Display.systemNotice("SHUNT", ok ? "GUARDADO" : "NO SE PUDO GUARDAR", ok ? 1500 : 3000);
            }
            else if (node == SY_CAL) // salió descartando el shunt
            {
                loadShuntDraft();
                updateShunt();
            }
            else if (node == SY_CAL_PTS) // salió descartando
            {
                loadCalDraft();
                selectCalTpl(); // se queda en la plantilla elegida
                updateCal();
            }
            else if (node == SY_CAL_INPUT)
            {
                selectCalInput(dCalCh);
                updateCal();
            }
            else if (node == SY_CAL_TPL_V || node == SY_CAL_TPL_MA)
            {
                selectCalTpl();
                updateCal();
            }
            else if (node == SY_CAL_ADD)
            {
                if (calRows < CAL_N)
                    ++calRows;
                showCalPoints();
            }
            else if (node == SY_CAL_KIND)
            {
                tplFromTable();
                showCalPoints();
                updateCal();
            }
            else if (node >= SY_CAL_V0 && node < SY_CAL_ADD)
            {
                const char *error = captureCalPoint((uint8_t)((node - SY_CAL_V0) % CAL_N));
                showCalPoints();
                updateCal();
                if (error != nullptr)
                    JWPLC_Display.systemNotice("CALIBRACION", error, 3000);
            }
            else if (node == SY_CAL_SAVE)
            {
                for (uint8_t c = 0; c < 4; ++c)
                    for (uint8_t k = 0; k < 2; ++k)
                        if (calTableDirty(c, k) && jwplcAnalogCalCount(&calDraft[c][k]) == 1)
                        {
                            char why[64];
                            snprintf(why, sizeof(why), "%s %s: REGISTRE AL MENOS 2 PUNTOS", CAL_INPUTS[c], CAL_KINDS[k]);
                            JWPLC_Display.systemNotice("NO SE GUARDO", why, 4000);
                            return;
                        }
                bool ok = true;
                for (uint8_t c = 0; c < 4; ++c)
                    for (uint8_t k = 0; k < 2; ++k)
                        if (calTableDirty(c, k))
                        {
                            calDraft[c][k] = calSorted(calDraft[c][k]);
                            ok = jwplcAnalogCalSave(c, k, &calDraft[c][k]) && ok;
                        }
                showCalPoints(); // ya ordenados
                updateCal();
                JWPLC_Display.systemNotice("CALIBRACION", ok ? "CALIBRACION GUARDADA" : "ERROR AL GUARDAR EN NVS",
                                           ok ? 1500 : 3000);
            }
            else if (node == SY_CAL_FACTORY)
            {
                const JWPLC_AICalTable empty = {};
                const bool ok = jwplcAnalogCalSave((uint8_t)dCalCh, (uint8_t)dCalKind, &empty);
                if (ok)
                    jwplcAnalogCalGet((uint8_t)dCalCh, (uint8_t)dCalKind, &calTable()); // la de fábrica, si hay
                tplFromTable();
                showCalPoints();
                updateCal();
                JWPLC_Display.systemNotice("CALIBRACION", ok ? "VALOR DE FABRICA" : "ERROR AL GUARDAR EN NVS",
                                           ok ? 1500 : 3000);
            }
#endif
            else if (node == SY_FIRMWARE)
            {
                enableOutputs(false);
                JWPLC_Display.systemNotice("PLC DETENIDO", "SALIDAS APAGADAS. REINICIANDO EN RECUPERACION...", 5000);
                schedule(PENDING_PROGRAMS);
            }
#if defined(JWPLC_BASIC_V3)
            else if (node == SY_USB_ON)
            {
                jwplcUsbUnlock(JWPLC_USB_UNLOCK_MS);
                updateUsb();
                JWPLC_Display.systemNotice("CARGA POR USB", jwplcUsbEnabled() ? "HABILITADA 10 MIN O HASTA REINICIAR" : "NO SE PUDO HABILITAR", 2500);
            }
            else if (node == SY_USB_OFF)
            {
                jwplcUsbLock();
                updateUsb();
                JWPLC_Display.systemNotice("CARGA POR USB", "BLOQUEADA", 1500);
            }
#endif
            else if (node == SY_PIN)
            {
                const bool ok = JWPLC_SysConfig.setPin(newPin);
                memset(newPin, 0, sizeof(newPin));
#if defined(JWPLC_BASIC_V3)
                updateUsb();
                if (ok && jwplcUsbProtected())
                    JWPLC_Display.systemNotice("PIN CAMBIADO", "LA CARGA POR USB SE BLOQUEA EN 10 MIN", 4000);
                else
#endif
                    JWPLC_Display.systemNotice("PIN", ok ? "PIN CAMBIADO" : JWPLC_SysConfig.lastError(), 2000);
            }
        }
        // Las ediciones (DHCP, IP, baudios…) sólo cambian el borrador: se guardan con «Guardar».
    }

    bool started = false;
    bool wasActive = false;
}

bool JWPLC_SysScreenClass::begin()
{
    if (started)
        return true;
    JWPLC_SysConfig.begin();
    uint8_t m[6];
    JWPLC_SysConfig.ethernetMac(m);
    formatMac(sMacEth, sizeof(sMacEth), m);
    JWPLC_SysConfig.baseMac(m);
    formatMac(sMacBase, sizeof(sMacBase), m);
#if defined(JWPLC_BASIC_V3)
    snprintf(sFirmware, sizeof(sFirmware), "V3 2.1.0");
#else
    snprintf(sFirmware, sizeof(sFirmware), "V2 2.1.0");
#endif
    loadDrafts();
    buildPages();
    JWPLC_Display.setSystemConfirmProvider(confirmText);
    JWPLC_Display.setSystemPinCheck(checkPin);
    started = JWPLC_Display.setSystemPages(pages, PAGE_NAMES, PAGE_COUNT);
    const JWPLC_DisplayConfig &c = JWPLC_SysConfig.display();
    JWPLC_Display.setBacklightConfig(c.brightness, c.dimSec, c.offSec);
    JWPLC_Display.setSystemIdleReturn(c.idleSec);
    return started;
}

// A22: CONFIG estándar. JWPLC_Display lo llama en cada refresco (tarea del sistema, después del setup()): arranca CONFIG
// si el programa no lo hizo y la atiende aunque el loop() del sketch esté ocupado.
void jwplcSysScreenAutoService()
{
    JWPLC_SysScreen.begin();
    JWPLC_SysScreen.service();
}

void JWPLC_SysScreenClass::service()
{
    if (!started)
        return;
    // El HAL de OpenPLC y los sketches anteriores la llaman también desde el loop(): el que llega mientras otro la
    // atiende se retira.
    static std::atomic_flag busy = ATOMIC_FLAG_INIT;
    if (busy.test_and_set(std::memory_order_acquire))
        return;
    serviceOnce();
    busy.clear(std::memory_order_release);
}

void JWPLC_SysScreenClass::serviceOnce()
{

    if (pending != PENDING_NONE && (int32_t)(millis() - pendingAt) >= 0)
    {
        const Pending what = pending;
        pending = PENDING_NONE;
        if (what == PENDING_PROGRAMS)
        {
            if (!JWPLC_SysConfig.rebootToPrograms())
            {
                enableOutputs(true); // sigue el programa
                if (stopNow == STOP_STOPPING)
                    stopNow = STOP_FAILED;
                JWPLC_Display.systemNotice("FIRMWARE", JWPLC_SysConfig.lastError(), 3000);
            }
        }
        else
        {
            ESP.restart();
        }
        return;
    }

    serviceStop();
    serviceSdFormat();

    // Sin registro de eventos del proyecto, CONFIG arranca uno en RAM (sin FRAM ni microSD: no toca memoria del
    // usuario). Se hace en el loop, después del setup(), para no adelantarse a la configuración del proyecto.
    static bool eventsChecked = false;
    if (!eventsChecked)
    {
        eventsChecked = true;
        if (!JWPLCUIEventLog::started())
        {
            JWPLC_UIEventLog log = {};
            log.page = JWPLC_EVENT_NO_PAGE;
            log.ramCapacity = 0; // la capacidad por defecto
            log.enableFram = false;
            log.enableSd = false;
            JWPLC_Display.setEventLog(log);
        }
    }

    const bool active = JWPLC_Display.systemActive();
    if (active && !wasActive)
    {
        // Lo atiende la tarea del sistema: por partes, para no detener a loop() al abrir CONFIG.
        loadDrafts();
        rest();
        updateStatus();
        rest();
        updateEvents();
        rest();
        statusAt = millis();
    }
    wasActive = active;
    if (!active)
        return;

    uint8_t pg;
    uint8_t node;
    while (JWPLC_Display.systemChanged(&pg, &node))
        handle(pg, node);
    updateDirty();

    if (millis() - statusAt >= 500)
    {
        statusAt = millis();
        updateStatus();
        rest();
        updateEvents();
        // Fecha y hora: mientras no se edite, el borrador sigue al reloj.
        if (!rtcDirty)
            loadRtcDraft();
    }
}

bool JWPLC_SysScreenClass::requestStop(const char *who)
{
    if (stopNow == STOP_REQUESTED || stopNow == STOP_WAITING || stopNow == STOP_STOPPING)
        return false;
    snprintf(stopWho, sizeof(stopWho), "%s", who != nullptr ? who : "");
    stopNow = STOP_REQUESTED;
    return true;
}

JWPLC_SysScreenClass::StopState JWPLC_SysScreenClass::stopState() const { return (StopState)stopNow; }

bool JWPLC_SysScreenClass::outputsIdle() const { return outputsOffLong; }

void JWPLC_SysScreenClass::noteRtu(uint32_t baud, uint8_t format, uint8_t slaveId, bool fromBoard)
{
    rtuNoted = true;
    rtuBaud = baud;
    rtuFormat = format;
    rtuId = slaveId;
    rtuFromBoard = fromBoard;
}

void JWPLC_SysScreenClass::noteBus(uint8_t online, uint8_t total, uint8_t offlineSlot, uint8_t loadPercent,
                                   uint16_t roundMs)
{
    busNoted = true;
    busOnline = online;
    busTotal = total;
    busOfflineSlot = offlineSlot;
    busOfflineUnit = BUS_UNIT_UNKNOWN;
    busLoad = loadPercent;
    busRoundMs = roundMs;
}

void JWPLC_SysScreenClass::noteBus(uint8_t online, uint8_t total, uint8_t offlineSlot, uint8_t offlineUnit,
                                   uint8_t loadPercent, uint16_t roundMs)
{
    noteBus(online, total, offlineSlot, loadPercent, roundMs);
    busOfflineUnit = offlineUnit;
}

void JWPLC_SysScreenClass::noteBusProtocol(bool jwBusProtocol)
{
    jwBus = jwBusProtocol;
    notJwBus = !jwBusProtocol;
}

void JWPLC_SysScreenClass::noteCycle(uint32_t cycleUs, uint32_t limitUs)
{
    const uint32_t now = millis();
    if (!cycNoted)
    {
        cycNoted = true;
        cycWindowAt = now;
    }
    cycLast = cycleUs;
    cycLimit = limitUs;
    if (cycleUs < cycMin)
        cycMin = cycleUs;
    if (cycleUs > cycMax)
        cycMax = cycleUs;
    cycSum += cycleUs;
    cycCount++;
    if (limitUs > 0 && cycleUs > limitUs)
        cycOver++;
    if (now - cycWindowAt >= 60000UL)
    {
        cycShowMin = cycMin;
        cycShowMax = cycMax;
        cycShowAvg = cycCount > 0 ? (uint32_t)(cycSum / cycCount) : 0;
        cycShowOver = cycOver;
        cycHasWindow = true;
        cycWindowDone = true;
        cycMin = 0xFFFFFFFFu;
        cycMax = 0;
        cycSum = 0;
        cycCount = 0;
        cycOver = 0;
        cycWindowAt = now;
    }
    else if (!cycWindowDone && cycCount > 0)
    {
        // Antes de cerrar la primera ventana se muestra lo acumulado.
        cycShowMin = cycMin;
        cycShowMax = cycMax;
        cycShowAvg = (uint32_t)(cycSum / cycCount);
        cycShowOver = cycOver;
        cycHasWindow = true;
    }
}

void JWPLC_SysScreenClass::noteProgram(const char *text)
{
    strncpy(sProg, text != nullptr ? text : "", sizeof(sProg) - 1);
    sProg[sizeof(sProg) - 1] = '\0';
    for (char *c = sProg; *c != '\0'; ++c)
        if (*c >= 'a' && *c <= 'z')
            *c = (char)(*c - 32);
}

void JWPLC_SysScreenClass::notePlcRunning(bool running)
{
    plcRunning = running;
    plcNoted = true;
}
