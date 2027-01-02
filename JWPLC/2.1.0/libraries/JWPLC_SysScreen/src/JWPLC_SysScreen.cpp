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

// STOP / RUN (main.cpp). Débiles: el core de la v2 va precompilado y las recibe al cierre de la versión; hasta entonces las
// filas DETENER PLC y ARRANCAR PLC no salen.
extern "C" bool jwplcPlcStop(void) __attribute__((weak));
extern "C" bool jwplcPlcRun(void) __attribute__((weak));
extern "C" uint8_t jwplcPlcState(void) __attribute__((weak));

// A22 (R3.4.1): CONFIG del JWPLC Basic. Raíz con cuatro categorías (página 0) y una página por categoría, todas en el
// estilo BAR del motor de JWPLC_Display (el mismo de los MENU del proyecto). Los rótulos siguen Menu-CONFIG-R3.4.json.
//
//   CONFIG ─ DIAGNOSTICO       PLC, ciclo, eventos, memoria, microSD (lectura)
//          ─ RED ETHERNET      red activa, IP y DHCP (borrador → guardar y reiniciar), MAC, usar la del proyecto
//          ─ BUS Y EXPANSIONES estado del bus, equipos, ajustes Modbus RTU (sólo con Modbus RTU), usar el del proyecto
//          ─ AJUSTES DEL PLC   pantalla y brillo, fecha y hora, entradas analógicas (solo v3), restaurar firmware,
//                              PIN y sesión, detener y arrancar el PLC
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
        CONFIRM_CAL_TPL,
        CONFIRM_AI_SAVE,
        CONFIRM_MAINS_SAVE,
        CONFIRM_PLC_STOP,
        CONFIRM_PLC_RUN,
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
    // Entradas analógicas. Lo que fija el programa se muestra con «(PROGRAMA)» y no recibe el cursor.
    const char *const AIF_MAINS[] = {"RAPIDO", "60 Hz", "50 Hz"};
    const char *const AIF_FILTERS[] = {"NINGUNO", "DEBIL", "MEDIO", "FUERTE"};
    const char *const AI_TYPES[] = {"0-10 V", "4-20 mA"};
    const bool kNever = false;

    // Lista: el valor en uso de cada entrada.
    bool aiShow[4] = {};
    char sAi[4][16] = {"...", "...", "...", "..."};
    uint8_t tAi[4] = {};

    // 50/60 Hz, común a todas.
    int32_t dMains = 0;
    bool mainsDirty = false;
    bool mainsSame = true;
    bool mainsEdit = true;
    bool mainsFixed = false;
    char sMains[24] = "";
    char sAiCount[4] = "";

    // AI0.x / AJUSTES: borrador de la entrada abierta.
    int32_t aiCh = 0;
    int32_t dType = 0; // 0 = 0-10 V, 1 = 4-20 mA
    float dShunt = 500.0f;
    int32_t dFilter = 0;
    bool aiDirty = false;
    bool aiClean = true;
    bool typeEdit = true, typeFixed = false;
    bool shuntEdit = false, shuntFixed = false;
    bool filterEdit = true, filterFixed = false;
    bool askedStop = false; // la pregunta abierta en GUARDAR es la de detener el PLC
    bool noteRecal = false, noteShunt = false;
    char aiTitle[20] = "AI0.0 / AJUSTES";
    char aiSaveLabel[16] = "GUARDAR AI0.0";
    char aiCalLabel[20] = "CALIBRAR 0-10 V";
    char sType[24] = "", sShunt[24] = "", sFilter[24] = "", sAiUse[16] = "";
    uint8_t tAiUse = JWPLC_UI_MENU_TONE_NORMAL;
    const uint8_t tWarn = JWPLC_UI_MENU_TONE_WARN;
    const uint8_t tMuted = JWPLC_UI_MENU_TONE_MUTED;

    // Calibración AI. Un borrador por entrada y señal, en RAM: sobrevive al cierre de la sesión y de CONFIG por inactividad.
    constexpr uint8_t CAL_N = JWPLC_AI_CAL_POINTS;
    const char *const CAL_INPUTS[] = {"AI0.0", "AI0.1", "AI0.2", "AI0.3"};
    const char *const *const CAL_KINDS = AI_TYPES;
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
    char calTitle[20] = "PUNTOS";
    uint8_t calRows = 2; // filas visibles del personalizado
    bool calShow[CAL_N];
    bool calCanAdd = false;
    char calLabel[CAL_N][12];
    char sCalPoint[CAL_N][12];     // «PENDIENTE» o «OK 10.007»
    char calViewTitle[CAL_N][20];
    char calViewAction[CAL_N][24];
    JWPLC_UIMenuEditView calView[CAL_N];
    char sCalLive[16] = "...";     // lectura en la vista de medir un punto
    char sCalPrev[16] = "";        // la misma lectura con la tabla en borrador
    char calTableLabel[12] = "TABLA V";
    char calNewLabel[14] = "NUEVA TABLA";
    char sCalProgress[8] = "0/2 >";
    char sCalCount[8] = "0/2";
    char calRangeLabel[12] = "RANGO";
    char sCalRange[16] = "";
    float calNow = 0; // lectura actual: una fila vacía se empieza a editar desde aquí
    constexpr int32_t CAL_NOISE_UV = 30000;     // variación máxima en 640 ms para aceptar el punto
    constexpr int32_t CAL_MAX_OFFSET_UV = 300000; // diferencia creíble con la señal: 0,3 V + 10 %
    JWPLC_AICalTable calDraft[4][2];
    char sUsb[20] = "LIBRE (PIN 0000)"; // carga por USB (A22-16)
    uint8_t tUsb = JWPLC_UI_MENU_TONE_NORMAL;
    bool usbCanOpen = false;
    bool usbCanClose = false;
    bool calHasAi = true; // la placa tiene entradas analógicas (identidad de fábrica): si no, no se ofrece calibrar
    int32_t dCalKind = JWPLC_AI_CAL_V;
    bool calIsMa = false;
    float dCalPoint[CAL_N];        // valor real de cada punto: el registrado, el escrito o el nominal
    uint8_t tCalPoint[CAL_N];
    bool calDirty = false;
#endif

    char newPin[7] = "";
    bool plcRunning = true;   // lo informa el HAL de OpenPLC o el programa (notePlcRunning)
    bool plcNoted = false;
    bool sessionOpen = false; // hay sesión de administrador: se ofrece CERRAR SESION
    bool plcCanStop = false;
    bool plcCanRun = false;
    bool plcNotice = false;   // se pidió DETENER o ARRANCAR aquí: avisar cuando termine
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
        SY_AI, // lista con el valor en uso de cada entrada
        SY_AI_CH0,
        SY_MAINS = SY_AI_CH0 + 4,
        SY_MAINS_ALL,
        SY_MAINS_N,
        SY_MAINS_EDIT,
        SY_MAINS_FIX,
        SY_MAINS_SAVE,
        SY_MAINS_SAME,
        SY_CH, // AI0.x / AJUSTES: una sola vista para las cuatro entradas
        SY_CH_TYPE,
        SY_CH_TYPE_FIX,
        SY_CH_USE,
        SY_CH_SHUNT,
        SY_CH_SHUNT_FIX,
        SY_CH_FILTER,
        SY_CH_FILTER_FIX,
        SY_CH_SAVE,
        SY_CAL,
        SY_CH_RECAL,
        SY_CH_NOTE,
        SY_CAL_STATE,
        SY_CAL_READ,
        SY_CAL_RANGE,
        SY_CAL_TPL_V,
        SY_CAL_TPL_MA,
        SY_CAL_PTS,
        SY_CAL_FACTORY,
        SY_CAL_PREV,
        SY_CAL_V0,
        SY_CAL_ADD = SY_CAL_V0 + JWPLC_AI_CAL_POINTS,
        SY_CAL_SAVE,
#else
        SY_CAL,
        SY_CAL_STATE,
        SY_CAL_READ,
#endif
        SY_FIRMWARE,
        SY_SEC, // SEGURIDAD: carga por USB (v3), PIN y sesión
#if defined(JWPLC_BASIC_V3)
        SY_USB_STATE,
        SY_USB_ON,
        SY_USB_OFF,
#endif
        SY_PIN,
        SY_LOGOUT,
        SY_PLC_STOP,
        SY_PLC_RUN,
        SY_COUNT
    };
    static_assert(SY_COUNT <= 64, "una página del menú admite 64 filas");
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

    // Al entrar en una vista (más abajo).
    void openChannel(uint8_t node);
    void openMains(uint8_t node);
    void openCal(uint8_t node);
    void openCalPoints(uint8_t node);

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
            pages[PAGE_ROOT] = JWPLC_UIMenuBarStyle(m, nullptr);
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
    BUILD_STEP void buildSysAnalogList()
    {
        // Variante de la placa (A22_10): con 2 AI solo se ofrecen AI0.0 y AI0.1; sin AI la sección no aparece.
        const uint8_t aiN = jwplcIdentityAnalogInputs() > 4 ? 4 : jwplcIdentityAnalogInputs();
        calHasAi = aiN > 0;
        snprintf(sAiCount, sizeof(sAiCount), "%u", (unsigned)aiN);
        sysNodes[SY_AI] = JWPLC_UIMenuNodeShowIf(section(R, "ENTRADAS ANALOGICAS", "ENTRADAS ANALOGICAS"), &calHasAi, true);
        for (uint8_t i = 0; i < 4; ++i)
        {
            aiShow[i] = i < aiN;
            JWPLC_UIMenuNode &n = sysNodes[SY_AI_CH0 + i];
            n = JWPLC_UIMenuNodeShowIf(JWPLC_UIMenuNodeTone(JWPLC_UIMenuAction(SY_AI, CAL_INPUTS[i]), &tAi[i]), &aiShow[i], true);
            n.shownText = sAi[i];
            n.opens = SY_CH;
            n.beforeOpen = openChannel;
        }
    }

    BUILD_STEP void buildSysAnalogMains()
    {
        sysNodes[SY_MAINS] = section(SY_AI, "50/60 Hz PARA TODAS", "FILTRO 50/60 Hz", &mainsDirty);
        sysNodes[SY_MAINS].beforeOpen = openMains;
        sysNodes[SY_MAINS_ALL] = text(SY_MAINS, "AFECTA A TODAS", "", &tWarn);
        sysNodes[SY_MAINS_N] = text(SY_MAINS, "ENTRADAS", sAiCount);
        sysNodes[SY_MAINS_EDIT] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuEditEnum(SY_MAINS, "FILTRO", &dMains, AIF_MAINS, 3)), &mainsEdit, true);
        sysNodes[SY_MAINS_FIX] = JWPLC_UIMenuNodeShowIf(text(SY_MAINS, "FILTRO", sMains), &mainsFixed, true);
        sysNodes[SY_MAINS_SAVE] = JWPLC_UIMenuNodeShowIf(
            JWPLC_UIMenuNodeOkText(saveRow(SY_MAINS, "APLICAR A TODAS", &mainsDirty, CONFIRM_MAINS_SAVE), "APLICAR"), &mainsDirty, true);
        sysNodes[SY_MAINS_SAME] = JWPLC_UIMenuNodeShowIf(text(SY_MAINS, "SIN CAMBIOS", "", &tMuted), &mainsSame, true);
    }

    BUILD_STEP void buildSysAnalogChannel()
    {
        sysNodes[SY_CH] = JWPLC_UIMenuNodeShowIf(section(R, "AI", aiTitle, &aiDirty), &kNever, true); // se abre desde la lista
        sysNodes[SY_CH_TYPE] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuEditEnum(SY_CH, "TIPO DE ENTRADA", &dType, AI_TYPES, 2)), &typeEdit, true);
        sysNodes[SY_CH_TYPE_FIX] = JWPLC_UIMenuNodeShowIf(text(SY_CH, "TIPO", sType), &typeFixed, true);
        sysNodes[SY_CH_USE] = text(SY_CH, "EN USO", sAiUse, &tAiUse);
        sysNodes[SY_CH_SHUNT] = JWPLC_UIMenuNodeShowIf(
            JWPLC_UIMenuNodeDigits(prot(JWPLC_UIMenuEditNum(SY_CH, "SHUNT OHM", &dShunt, 10.0f, 999.999f, 0.001f, 3))), &shuntEdit, true);
        sysNodes[SY_CH_SHUNT_FIX] = JWPLC_UIMenuNodeShowIf(text(SY_CH, "SHUNT", sShunt), &shuntFixed, true);
        sysNodes[SY_CH_FILTER] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuEditEnum(SY_CH, "SUAVIZADO", &dFilter, AIF_FILTERS, 4)), &filterEdit, true);
        sysNodes[SY_CH_FILTER_FIX] = JWPLC_UIMenuNodeShowIf(text(SY_CH, "SUAV.", sFilter), &filterFixed, true);
    }

    BUILD_STEP void buildSysAnalogSave()
    {
        sysNodes[SY_CH_SAVE] = JWPLC_UIMenuNodeShowIf(saveRow(SY_CH, aiSaveLabel, &aiDirty, CONFIRM_AI_SAVE), &aiDirty, true);
        sysNodes[SY_CAL] = JWPLC_UIMenuNodeShowIf(section(SY_CH, aiCalLabel, aiCalLabel, &calDirty), &aiClean, true);
        sysNodes[SY_CAL].beforeOpen = openCal;
        sysNodes[SY_CH_RECAL] = JWPLC_UIMenuNodeShowIf(text(SY_CH, "RECALIBRAR mA", "", &tWarn), &noteRecal, true);
        sysNodes[SY_CH_NOTE] = JWPLC_UIMenuNodeShowIf(text(SY_CH, "SHUNT EXTERNO", "", &tMuted), &noteShunt, true);
    }

    BUILD_STEP void buildSysCal()
    {
        sysNodes[SY_CAL_STATE] = text(SY_CAL, calTableLabel, sCalState, &tCalState);
        sysNodes[SY_CAL_READ] = text(SY_CAL, "LECTURA", sAiUse, &tAiUse);
        sysNodes[SY_CAL_RANGE] = text(SY_CAL, calRangeLabel, sCalRange);
        sysNodes[SY_CAL_TPL_V] = JWPLC_UIMenuNodeShowIf(JWPLC_UIMenuEditEnum(SY_CAL, "PLANTILLA", &dCalTpl, CAL_TPL_NAMES[0], 5), &calIsMa, false);
        sysNodes[SY_CAL_TPL_MA] = JWPLC_UIMenuNodeShowIf(JWPLC_UIMenuEditEnum(SY_CAL, "PLANTILLA", &dCalTpl, CAL_TPL_NAMES[1], 4), &calIsMa, true);
        sysNodes[SY_CAL_PTS] = JWPLC_UIMenuNodeOkText(prot(section(SY_CAL, calNewLabel, calTitle)), "ABRIR");
        sysNodes[SY_CAL_PTS].draftFlag = &calDirty; // avisa SIN GUARDAR; al volver no pregunta: el borrador sigue en CALIBRAR
        sysNodes[SY_CAL_PTS].shownText = sCalProgress;
        sysNodes[SY_CAL_PTS].beforeOpen = openCalPoints;
        sysNodes[SY_CAL_FACTORY] = prot(JWPLC_UIMenuAction(SY_CAL, "VOLVER A FABRICA"), CONFIRM_CAL_FACTORY);
    }

    BUILD_STEP void buildSysCalPoint(uint8_t i)
    {
        JWPLC_UIMenuNode &n = sysNodes[SY_CAL_V0 + i];
        n = JWPLC_UIMenuNodeOkText(JWPLC_UIMenuNodeTone(prot(JWPLC_UIMenuNodeDigits(
                JWPLC_UIMenuEditNum(SY_CAL_PTS, calLabel[i], &dCalPoint[i], 0.0f, 10.0f, 0.001f, 3))), &tCalPoint[i]), "MEDIR");
        n = JWPLC_UIMenuNodeShowIf(n, &calShow[i], true);
        n.shownText = sCalPoint[i];
        n.emptyStart = &calNow;
        n.editView = &calView[i];
        calView[i].title = calViewTitle[i];
        calView[i].action = calViewAction[i];
        calView[i].liveLabel = "LECTURA";
        calView[i].live = sCalLive;
        calView[i].prompt = "VALOR DEL MULTIMETRO";
        calView[i].hint = "\x11 \x10 CIFRA     \x1E \x1F VALOR";
        calView[i].okText = "TOMAR";
    }

    BUILD_STEP void buildSysCalPoints()
    {
        sysNodes[SY_CAL_PREV] = text(SY_CAL_PTS, "PREVIA", sCalPrev, &tCalRead);
        for (uint8_t i = 0; i < CAL_N; ++i)
            buildSysCalPoint(i);
        sysNodes[SY_CAL_ADD] = JWPLC_UIMenuNodeShowIf(JWPLC_UIMenuNodeOkText(JWPLC_UIMenuAction(SY_CAL_PTS, "AÑADIR PUNTO"), "AÑADIR"), &calCanAdd, true);
        sysNodes[SY_CAL_SAVE] = saveRow(SY_CAL_PTS, "GUARDAR TABLA", &calDirty, CONFIRM_CAL_SAVE);
        sysNodes[SY_CAL_SAVE].shownText = sCalCount;
    }
#endif

    BUILD_STEP void buildSysRest()
    {
#if !defined(JWPLC_BASIC_V3)
        sysNodes[SY_CAL] = section(R, "ENTRADAS ANALOGICAS", "ANALOGICAS");
        sysNodes[SY_CAL_STATE] = text(SY_CAL, "ESTADO", sCalState, &tCalState);
        sysNodes[SY_CAL_READ] = text(SY_CAL, "LECTURA", sCalRead, &tCalRead);
#endif
        sysNodes[SY_FIRMWARE] = prot(JWPLC_UIMenuAction(R, "RESTAURAR FIRMWARE"), CONFIRM_FIRMWARE);
    }

    BUILD_STEP void buildSysSecurity()
    {
        sysNodes[SY_SEC] = section(R, "SEGURIDAD", "SEGURIDAD");
#if defined(JWPLC_BASIC_V3)
        sysNodes[SY_USB_STATE] = text(SY_SEC, "USB", sUsb, &tUsb);
        sysNodes[SY_USB_ON] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuNodeOkText(JWPLC_UIMenuAction(SY_SEC, "HABILITAR USB 10 MIN"), "HABILITAR")), &usbCanOpen, true);
        sysNodes[SY_USB_OFF] = JWPLC_UIMenuNodeShowIf(
            JWPLC_UIMenuNodeOkText(JWPLC_UIMenuAction(SY_SEC, "BLOQUEAR USB AHORA"), "BLOQUEAR"), &usbCanClose, true);
#endif
        sysNodes[SY_PIN] = prot(JWPLC_UIMenuEditPin(SY_SEC, "CAMBIAR PIN", newPin, 4), CONFIRM_PIN);
        sysNodes[SY_LOGOUT] = JWPLC_UIMenuNodeShowIf(
            JWPLC_UIMenuNodeOkText(JWPLC_UIMenuAction(SY_SEC, "CERRAR SESION"), "CERRAR"), &sessionOpen, true);
    }

    BUILD_STEP void buildSysPlc()
    {
        sysNodes[SY_PLC_STOP] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuNodeOkText(JWPLC_UIMenuAction(R, "DETENER PLC"), "DETENER"), CONFIRM_PLC_STOP), &plcCanStop, true);
        sysNodes[SY_PLC_RUN] = JWPLC_UIMenuNodeShowIf(
            prot(JWPLC_UIMenuNodeOkText(JWPLC_UIMenuAction(R, "ARRANCAR PLC"), "ARRANCAR"), CONFIRM_PLC_RUN), &plcCanRun, true);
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
        buildSysAnalogList();
        buildSysAnalogMains();
        buildSysAnalogChannel();
        buildSysAnalogSave();
        buildSysCal();
        buildSysCalPoints();
#endif
        buildSysRest();
        buildSysSecurity();
        buildSysPlc();
    }
#undef BUILD_STEP

    // El programa no está corriendo: detenido desde aquí, desde la web o por el propio programa.
    bool plcStopped()
    {
        return (jwplcPlcState != nullptr && jwplcPlcState() == JWPLC_PLC_STOP) || (plcNoted && !plcRunning);
    }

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
    uint16_t aiPin()
    {
        return (uint16_t)(AI0_0 + aiCh);
    }

    const char *aiModeName(uint8_t mode)
    {
        return mode == AI_0_10V ? "0-10 V" : mode == AI_0_20MA ? "0-20 mA" : "4-20 mA";
    }

    JWPLC_AICalTable &calTable()
    {
        return calDraft[aiCh & 3][dCalKind & 1];
    }

    // Tabla de corriente del usuario hecha con otro shunt.
    bool calOtherShunt(uint8_t ch, float ohm)
    {
        JWPLC_AICalTable u;
        return jwplcAnalogCalGetStored(ch, JWPLC_AI_CAL_MA, false, &u) && u.mask != 0 && !jwplcAnalogCalMatches(ch, &u, ohm);
    }

    struct AiChange
    {
        bool ma;     // con el borrador, la entrada queda en corriente
        bool type;
        bool shunt;  // solo si queda en corriente: en voltaje no se toca el valor guardado
        bool filter;
    };

    AiChange aiChange(const JWPLC_AIConfig &c)
    {
        const uint8_t ch = (uint8_t)(aiCh & 3);
        AiChange d;
        const bool fixed = jwplcAnalogModeFixed(ch);
        d.ma = fixed ? JWPLC_AI.mode(aiPin()) != AI_0_10V : dType == 1;
        d.type = !fixed && dType != (c.mode[ch] == AI_0_10V ? 0 : 1);
        d.shunt = d.ma && !jwplcAnalogShuntFixed(ch) && lroundf(dShunt * 1000.0f) != lroundf(c.shunt[ch] * 1000.0f);
        d.filter = !jwplcAnalogFilterFixed(ch) && dFilter != c.filter[ch];
        return d;
    }

    const CalTemplate &calTpl()
    {
        return CAL_TPLS[calIsMa ? 1 : 0][dCalTpl];
    }

    uint8_t calTarget()
    {
        return calTpl().n ? calTpl().n : calRows;
    }

    // Filas de puntos según la plantilla y lo ya registrado. seed: también los valores de partida.
    void showCalPoints(bool seed)
    {
        const JWPLC_AICalTable &t = calTable();
        const CalTemplate &p = calTpl();
        const uint8_t rows = calTarget();
        const char *unit = calIsMa ? "mA" : "V";
        snprintf(calTitle, sizeof(calTitle), "%s / PUNTOS %s", CAL_INPUTS[aiCh & 3], unit);
        calCanAdd = p.n == 0 && rows < CAL_N;
        for (uint8_t i = 0; i < CAL_N; ++i)
        {
            const bool set = (t.mask & (1u << i)) != 0;
            JWPLC_UIMenuNode &n = sysNodes[SY_CAL_V0 + i];
            calShow[i] = i < rows;
            snprintf(calViewTitle[i], sizeof(calViewTitle[i]), "%s / PUNTO %u", CAL_INPUTS[aiCh & 3], (unsigned)i + 1);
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
                snprintf(calLabel[i], sizeof(calLabel[i]), "%g %s", (double)p.nominal[i], unit);
                snprintf(calViewAction[i], sizeof(calViewAction[i]), "APLICA %g %s", (double)p.nominal[i], unit);
            }
            else
            {
                n.min = 0.0f;
                n.max = (calIsMa ? 20.0f : 10.0f) * 1.1f;
                snprintf(calLabel[i], sizeof(calLabel[i]), "PUNTO %u", (unsigned)i + 1);
                strcpy(calViewAction[i], "APLICA LA REFERENCIA");
            }
            if (set)
                dCalPoint[i] = t.real[i] / 1000.0f;
            else if (seed)
                dCalPoint[i] = p.n ? p.nominal[i] : NAN;
            if (set)
                snprintf(sCalPoint[i], sizeof(sCalPoint[i]), "OK %.3f", (double)dCalPoint[i]);
            else
                strcpy(sCalPoint[i], "PENDIENTE");
            tCalPoint[i] = set ? JWPLC_UI_MENU_TONE_OK : JWPLC_UI_MENU_TONE_NORMAL;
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

    // Puntos que faltan para poder guardar: todos los de la plantilla o dos en el personalizado.
    uint8_t calMissing()
    {
        const uint8_t n = jwplcAnalogCalCount(&calTable());
        const uint8_t need = calTpl().n ? calTpl().n : JWPLC_AI_CAL_MIN_POINTS;
        return n < need ? need - n : 0;
    }

    // Lectura con una tabla: valor en V o mA. Sin tabla de corriente que valga, el shunt exacto, como la lee el programa.
    float calRead(const JWPLC_AICalTable &t, int32_t uv)
    {
        const uint8_t ch = (uint8_t)(aiCh & 3);
        const uint16_t shunt = jwplcAnalogShunt(ch);
        if (calIsMa && (jwplcAnalogCalCount(&t) < JWPLC_AI_CAL_MIN_POINTS || t.shunt != shunt))
            return jwplcAnalogShuntMilliamps(ch, uv);
        uv = jwplcAnalogCalApply(&t, (uint8_t)dCalKind, shunt, uv);
        return calIsMa ? uv / 1000.0f / (float)shunt : uv / 1000000.0f;
    }

    void updateCal()
    {
        const uint8_t ch = (uint8_t)(aiCh & 3);
        const char *unit = calIsMa ? "mA" : "V";
        JWPLC_AICalTable t;
        jwplcAnalogCalGet(ch, (uint8_t)dCalKind, &t);
        tCalState = JWPLC_UI_MENU_TONE_MUTED;
        if (calIsMa && calOtherShunt(ch, JWPLC_AI.shunt(aiPin())))
        {
            strcpy(sCalState, "OTRO SHUNT");
            tCalState = JWPLC_UI_MENU_TONE_WARN;
        }
        else if (t.mask == 0)
            strcpy(sCalState, "SIN TABLA");
        else if (jwplcAnalogCalIsFactory(ch, (uint8_t)dCalKind))
            strcpy(sCalState, "DE FABRICA");
        else
        {
            snprintf(sCalState, sizeof(sCalState), "%u PUNTOS", (unsigned)jwplcAnalogCalCount(&t));
            tCalState = JWPLC_UI_MENU_TONE_OK;
        }
        snprintf(calTableLabel, sizeof(calTableLabel), "TABLA %s", unit);
        strcpy(calRangeLabel, calIsMa ? "SHUNT OHM" : "RANGO");
        if (calIsMa)
            snprintf(sCalRange, sizeof(sCalRange), "%.3f", (double)JWPLC_AI.shunt(aiPin()));
        else
            strcpy(sCalRange, "0-10 V");

        const uint8_t n = jwplcAnalogCalCount(&calTable());
        calDirty = n > 0;
        strcpy(calNewLabel, n > 0 ? "CONTINUAR" : "NUEVA TABLA");
        snprintf(sCalProgress, sizeof(sCalProgress), "%u/%u >", (unsigned)n, (unsigned)calTarget());
        snprintf(sCalCount, sizeof(sCalCount), "%u/%u", (unsigned)n, (unsigned)calTarget());
        // Con puntos tomados, otra plantilla los borra: se pregunta.
        sysNodes[SY_CAL_TPL_V].confirmPopupId = calDirty ? CONFIRM_CAL_TPL : 0xFFU;
        sysNodes[SY_CAL_TPL_MA].confirmPopupId = calDirty ? CONFIRM_CAL_TPL : 0xFFU;

        int32_t uv = 0, pp = 0;
        if (!jwplcAnalogCalSample(ch, &uv, &pp))
        {
            strcpy(sCalLive, JWPLC_AI.present() ? "..." : "SIN MODULO");
            strcpy(sCalPrev, sCalLive);
            tCalRead = JWPLC_UI_MENU_TONE_MUTED;
            return;
        }
        calNow = calRead(t, uv); // la tabla activa sigue en uso mientras se toman los puntos
        snprintf(sCalLive, sizeof(sCalLive), "%.3f %s", (double)calNow, unit);
        tCalRead = JWPLC_UI_MENU_TONE_MUTED;
        if (n < JWPLC_AI_CAL_MIN_POINTS)
            snprintf(sCalPrev, sizeof(sCalPrev), "FALTAN %u", (unsigned)(JWPLC_AI_CAL_MIN_POINTS - n));
        else
        {
            snprintf(sCalPrev, sizeof(sCalPrev), "%.3f %s", (double)calRead(calSorted(calTable()), uv), unit);
            tCalRead = pp > CAL_NOISE_UV ? JWPLC_UI_MENU_TONE_WARN : JWPLC_UI_MENU_TONE_NORMAL; // ámbar: aún inestable
        }
    }

    // Otra plantilla: el borrador empieza de cero; lo guardado sigue valiendo hasta GUARDAR TABLA.
    void selectCalTpl()
    {
        calTable() = JWPLC_AICalTable{};
        calRows = 2;
        showCalPoints(true);
        updateCal();
    }

    void openCal(uint8_t)
    {
        calIsMa = JWPLC_AI.mode(aiPin()) != AI_0_10V;
        dCalKind = calIsMa ? JWPLC_AI_CAL_MA : JWPLC_AI_CAL_V;
        JWPLC_AICalTable t = calTable();
        calRows = 2;
        if (t.mask == 0)
            jwplcAnalogCalGet((uint8_t)aiCh, (uint8_t)dCalKind, &t); // solo para proponer la misma plantilla
        else
            for (uint8_t i = 2; i < CAL_N; ++i)
                if (t.mask & (1u << i))
                    calRows = i + 1;
        dCalTpl = tplOf(t, (uint8_t)dCalKind);
        showCalPoints(true);
        updateCal();
    }

    void openCalPoints(uint8_t)
    {
        showCalPoints(true);
        updateCal();
    }

    // Después de registrar un punto: al siguiente pendiente o a GUARDAR TABLA.
    void nextCalPoint()
    {
        for (uint8_t i = 0; i < calTarget(); ++i)
            if ((calTable().mask & (1u << i)) == 0)
            {
                JWPLC_Display.systemSelect((uint8_t)(SY_CAL_V0 + i));
                return;
            }
        JWPLC_Display.systemSelect(SY_CAL_SAVE);
    }

    // OK sobre un punto: toma lo que está midiendo el ADC y lo asocia al valor real que escribió el usuario.
    // Devuelve nullptr si quedó registrado o el motivo del rechazo.
    const char *captureCalPoint(uint8_t i)
    {
        int32_t uv = 0, pp = 0;
        if (!JWPLC_AI.present())
            return "NO RESPONDE EL MODULO ANALOGICO";
        if (!jwplcAnalogCalSample((uint8_t)aiCh, &uv, &pp))
            return "ESPERE UN SEGUNDO Y REPITA";
        if (pp > CAL_NOISE_UV)
            return "SEÑAL INESTABLE: ESPERE Y REPITA";
        const uint16_t shunt = jwplcAnalogShunt((uint8_t)aiCh);
        const int32_t real = (int32_t)lroundf(dCalPoint[i] * 1000.0f);
        const int64_t expected = (int64_t)real * (calIsMa ? shunt : 1000);
        const int64_t diff = uv > expected ? uv - expected : expected - uv;
        if (diff > CAL_MAX_OFFSET_UV + expected / 10)
            return calIsMa ? "NO COINCIDE: REVISE SEÑAL Y SHUNT" : "NO COINCIDE CON LA SEÑAL";

        JWPLC_AICalTable t = calTable();
        if (calIsMa && t.mask != 0 && t.shunt != shunt)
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

    // Textos, avisos y filas visibles de la lista, del filtro común y de la entrada abierta.
    void updateAnalog()
    {
        JWPLC_AIConfig c;
        jwplcAnalogConfigGet(&c);
        const bool present = JWPLC_AI.present();
        for (uint8_t i = 0; i < 4; ++i)
        {
            if (!aiShow[i])
                continue;
            const uint16_t in = (uint16_t)(AI0_0 + i);
            const uint8_t fault = JWPLC_AI.fault(in);
            if (fault == AI_NO_MODULE)
            {
                strcpy(sAi[i], present ? "..." : "SIN MODULO");
                tAi[i] = present ? JWPLC_UI_MENU_TONE_MUTED : JWPLC_UI_MENU_TONE_ERROR;
                continue;
            }
            const bool ma = JWPLC_AI.mode(in) != AI_0_10V;
            snprintf(sAi[i], sizeof(sAi[i]), "%.3f %s", (double)(ma ? JWPLC_AI.milliamps(in) : JWPLC_AI.volts(in)), ma ? "mA" : "V");
            // Los mismos colores que la pantalla de inicio.
            tAi[i] = fault != AI_OK ? JWPLC_UI_MENU_TONE_ERROR : jwplcAnalogWarn(i) ? JWPLC_UI_MENU_TONE_WARN : JWPLC_UI_MENU_TONE_NORMAL;
        }

        mainsFixed = jwplcAnalogMainsFixed();
        mainsEdit = !mainsFixed;
        mainsDirty = mainsEdit && dMains != c.mains;
        mainsSame = mainsEdit && !mainsDirty;
        snprintf(sMains, sizeof(sMains), "%s (PROGRAMA)", AIF_MAINS[JWPLC_AI.mains()]);

        const uint8_t ch = (uint8_t)(aiCh & 3);
        const AiChange d = aiChange(c);
        const uint8_t mode = JWPLC_AI.mode(aiPin());
        strcpy(sAiUse, sAi[ch]);
        tAiUse = tAi[ch];
        aiDirty = d.type || d.shunt || d.filter;
        aiClean = !aiDirty;
        typeFixed = jwplcAnalogModeFixed(ch);
        typeEdit = !typeFixed;
        shuntFixed = d.ma && jwplcAnalogShuntFixed(ch);
        shuntEdit = d.ma && !shuntFixed;
        filterFixed = jwplcAnalogFilterFixed(ch);
        filterEdit = !filterFixed;
        noteRecal = aiClean && d.ma && calOtherShunt(ch, JWPLC_AI.shunt(aiPin()));
        noteShunt = aiClean && d.ma && !noteRecal;
        snprintf(aiTitle, sizeof(aiTitle), "%s / AJUSTES", CAL_INPUTS[ch]);
        snprintf(aiSaveLabel, sizeof(aiSaveLabel), "GUARDAR %s", CAL_INPUTS[ch]);
        snprintf(aiCalLabel, sizeof(aiCalLabel), "CALIBRAR %s", aiModeName(mode));
        snprintf(sType, sizeof(sType), "%s (PROGRAMA)", aiModeName(mode));
        snprintf(sShunt, sizeof(sShunt), "%g (PROGRAMA)", (double)JWPLC_AI.shunt(aiPin()));
        snprintf(sFilter, sizeof(sFilter), "%s (PROGRAMA)", AIF_FILTERS[JWPLC_AI.filter(aiPin())]);
        calIsMa = mode != AI_0_10V;
        dCalKind = calIsMa ? JWPLC_AI_CAL_MA : JWPLC_AI_CAL_V;
        updateCal();
    }

    void openChannel(uint8_t node)
    {
        aiCh = (node - SY_AI_CH0) & 3;
        JWPLC_AIConfig c;
        jwplcAnalogConfigGet(&c);
        dType = c.mode[aiCh] == AI_0_10V ? 0 : 1;
        dShunt = c.shunt[aiCh];
        dFilter = c.filter[aiCh];
        updateAnalog();
    }

    void openMains(uint8_t)
    {
        JWPLC_AIConfig c;
        jwplcAnalogConfigGet(&c);
        dMains = c.mains;
        updateAnalog();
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
        JWPLC_SysConfig.reload();
        loadNetDraft();
        loadRtuDraft();
        loadLcdDraft();
        loadRtcDraft();
#if defined(JWPLC_BASIC_V3)
        openMains(0);
        openChannel(SY_AI_CH0); // los borradores de calibración no se tocan: siguen donde quedaron
#endif
        memset(newPin, 0, sizeof(newPin));
    }

#if defined(JWPLC_BASIC_V3)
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

#endif

    // Borradores con cambios respecto a lo guardado (se recalcula en cada service()).
    void updateDirty()
    {
#if defined(JWPLC_BASIC_V3)
        updateAnalog();
        updateUsb();
#endif
        sessionOpen = !JWPLC_Display.systemLocked();
        const bool canPlc = jwplcPlcState != nullptr;
        const uint8_t plc = canPlc ? jwplcPlcState() : JWPLC_PLC_RUN;
        plcCanStop = canPlc && (plc == JWPLC_PLC_RUN || plc == JWPLC_PLC_STARTING);
        plcCanRun = canPlc && !plcCanStop;
        if (plcNotice && (plc == JWPLC_PLC_STOP || plc == JWPLC_PLC_RUN))
        {
            plcNotice = false;
            JWPLC_Display.systemNotice(plc == JWPLC_PLC_STOP ? "PLC DETENIDO" : "PLC EN MARCHA",
                                       plc == JWPLC_PLC_STOP ? "SALIDAS APAGADAS" : "SIGUE EL PROGRAMA", 2500);
        }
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
        const bool run = !plcStopped();
        strcpy(sMode, run ? "RUN" : "STOP");
        tMode = run ? JWPLC_UI_MENU_TONE_OK : JWPLC_UI_MENU_TONE_WARN;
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

    }

    // ------------------------------------------------------------------ confirmaciones
    char cLine1[28];
    char cLine2[28];
    char cLine3[28];
    char cLine4[28];
    char cTitle[20];
    char cReject[48];

    // Pedido de detener el PLC (requestStop). Lo escribe la tarea web y lo atiende la de la pantalla.
    volatile uint8_t stopNow = JWPLC_SysScreenClass::STOP_NONE;
    char stopWho[16] = "";
    constexpr uint32_t OUTPUTS_IDLE_MS = 3000;
    volatile bool outputsOffLong = false;

    void confirmText(uint8_t id, JWPLC_SysConfirmText *t)
    {
        cLine1[0] = '\0';
        cLine2[0] = '\0';
        cLine3[0] = '\0';
        cLine4[0] = '\0';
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
        case CONFIRM_AI_SAVE:
        {
            JWPLC_AIConfig c;
            jwplcAnalogConfigGet(&c);
            const AiChange d = aiChange(c);
            const uint8_t ch = (uint8_t)(aiCh & 3);
            if (d.ma && !jwplcAnalogShuntFixed(ch) && !jwplcAnalogShuntFits(dShunt))
            {
                // El mayor shunt que cabe, con el divisor de 120 kΩ en paralelo.
                const float eq = JWPLC_AI_SHUNT_MAX_V * 1000.0f / JWPLC_AI_SHUNT_MAX_MA;
                t->rejectTitle = "SHUNT FUERA DE RANGO";
                snprintf(cReject, sizeof(cReject), "20 mA SUPERA %.1f V\nMAXIMO %u OHM", (double)JWPLC_AI_SHUNT_MAX_V,
                         (unsigned)(eq * 120000.0f / (120000.0f - eq)));
                t->rejectText = cReject;
                break;
            }
            if ((d.type || d.shunt) && !plcStopped())
            {
                // Desde aquí mismo: ir a DETENER PLC obligaría a salir y perder el borrador. Empieza en CANCELAR.
                askedStop = true;
                t->question = "DETENER PLC?";
                strcpy(cLine1, "EL CAMBIO REQUIERE STOP");
                t->verb = "DETENER";
                t->stops = true;
                t->choose = true;
                break;
            }
            askedStop = false;
            snprintf(cTitle, sizeof(cTitle), "GUARDAR %s?", CAL_INPUTS[ch]);
            t->question = cTitle;
            t->verb = "GUARDAR";
            t->line3 = cLine3;
            t->line4 = cLine4;
            char *const rows[3] = {cLine2, cLine3, cLine4};
            uint8_t n = 0;
            if (d.type)
                snprintf(cLine1, sizeof(cLine1), "%s > %s", aiModeName(c.mode[ch]), AI_TYPES[dType]);
            else
                strcpy(cLine1, aiModeName(JWPLC_AI.mode(aiPin())));
            const bool recal = d.ma && calOtherShunt(ch, dShunt);
            if (d.ma)
                snprintf(rows[n++], sizeof(cLine2), "SHUNT %.3f OHM", (double)dShunt);
            if (d.filter)
                snprintf(rows[n++], sizeof(cLine2), "SUAVIZADO %s", AIF_FILTERS[dFilter]);
            if (recal && n < 3)
                strcpy(rows[n++], "!RECALIBRAR mA");
            if ((d.type || d.shunt) && n < 3)
                strcpy(rows[n++], d.ma ? "REVISA SHUNT EXTERNO" : "REVISA EL CABLEADO");
            break;
        }
        case CONFIRM_MAINS_SAVE:
            t->question = "APLICAR FILTRO?";
            t->verb = "APLICAR";
            snprintf(cLine1, sizeof(cLine1), "%s ENTRADAS", sAiCount);
            strcpy(cLine2, AIF_MAINS[dMains]);
            t->line3 = cLine3;
            break;
        case CONFIRM_CAL_TPL:
            t->question = "CAMBIAR PLANTILLA?";
            t->verb = "CAMBIAR";
            strcpy(cLine1, "BORRA LOS PUNTOS TOMADOS");
            strcpy(cLine2, "SIGUE LA TABLA ACTIVA");
            t->line3 = cLine3;
            break;
        case CONFIRM_CAL_SAVE:
        {
            const uint8_t missing = calMissing();
            if (missing > 0)
            {
                t->rejectTitle = missing == 1 ? "FALTA 1 PUNTO" : "FALTAN PUNTOS";
                t->rejectText = calTpl().n ? "COMPLETA LA LISTA" : "REGISTRA AL MENOS DOS";
                break;
            }
            t->question = "GUARDAR TABLA?";
            t->verb = "GUARDAR";
            snprintf(cLine1, sizeof(cLine1), "%s / %s", CAL_INPUTS[aiCh & 3], CAL_KINDS[dCalKind & 1]);
            snprintf(cLine2, sizeof(cLine2), "%u PUNTOS", (unsigned)jwplcAnalogCalCount(&calTable()));
            strcpy(cLine3, "REEMPLAZA LA ANTERIOR");
            strcpy(cLine4, "SOLO ESTA TABLA");
            t->line3 = cLine3;
            t->line4 = cLine4;
            break;
        }
        case CONFIRM_CAL_FACTORY:
        {
            const uint8_t ch = (uint8_t)(aiCh & 3);
            JWPLC_AICalTable u;
            if (calDirty)
            {
                t->rejectTitle = "HAY UN BORRADOR";
                t->rejectText = "TERMINA O DESCARTA";
                break;
            }
            if (!jwplcAnalogCalGetStored(ch, (uint8_t)dCalKind, false, &u) || u.mask == 0)
            {
                t->rejectTitle = "SIN CAMBIOS";
                t->rejectText = "NO HAY TABLA PROPIA QUE BORRAR";
                break;
            }
            t->question = "VOLVER A FABRICA?";
            t->verb = "BORRAR";
            snprintf(cLine1, sizeof(cLine1), "%s / %s", CAL_INPUTS[ch], CAL_KINDS[dCalKind & 1]);
            strcpy(cLine2, "BORRA LA TABLA PROPIA");
            strcpy(cLine3, jwplcAnalogCalHasFactory(ch, (uint8_t)dCalKind) ? "VUELVE LA DE FABRICA" : "!QUEDA SIN TABLA");
            t->line3 = cLine3;
            break;
        }
#endif
        case CONFIRM_PLC_STOP:
            t->question = "DETENER PLC?";
            strcpy(cLine1, "TERMINA SU VUELTA Y");
            strcpy(cLine2, "APAGA LAS SALIDAS");
            t->verb = "DETENER";
            t->stops = true;
            break;
        case CONFIRM_PLC_RUN:
            t->question = "ARRANCAR PLC?";
            strcpy(cLine1, "SIGUE EL PROGRAMA Y");
            strcpy(cLine2, "VUELVEN LAS SALIDAS");
            t->verb = "ARRANCAR";
            t->note = "SIN REINICIAR EL PLC";
            break;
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
            else if (node == SY_MAINS_SAVE)
            {
                JWPLC_AIConfig c;
                jwplcAnalogConfigGet(&c);
                c.mains = (uint8_t)dMains;
                const bool ok = jwplcAnalogConfigSave(&c);
                if (ok)
                    JWPLC_Display.systemBack(1);
                JWPLC_Display.systemNotice("FILTRO 50/60 Hz", ok ? "APLICADO A TODAS" : "NO SE PUDO GUARDAR", ok ? 1500 : 3000);
            }
            else if (node == SY_MAINS) // salió descartando
                openMains(node);
            else if (node == SY_CH)
                openChannel((uint8_t)(SY_AI_CH0 + aiCh));
            else if (node == SY_CH_SAVE)
            {
                JWPLC_AIConfig c;
                jwplcAnalogConfigGet(&c);
                const AiChange d = aiChange(c);
                if ((d.type || d.shunt) && !plcStopped())
                {
                    if (askedStop)
                    {
                        plcNotice = jwplcPlcStop(); // el borrador sigue: falta GUARDAR otra vez
                        return;
                    }
                    // Arrancó con la pregunta de guardar abierta.
                    JWPLC_Display.systemNotice("PLC EN RUN", "REQUIERE STOP\nBORRADOR CONSERVADO", 4000);
                    return;
                }
                if (d.type)
                    c.mode[aiCh] = dType == 0 ? AI_0_10V : AI_4_20MA;
                if (d.shunt)
                    c.shunt[aiCh] = lroundf(dShunt * 1000.0f) / 1000.0f;
                if (d.filter)
                    c.filter[aiCh] = (uint8_t)dFilter;
                const bool ok = jwplcAnalogConfigSave(&c); // si falla, sigue lo anterior y queda el borrador
                if (ok)
                {
                    if (d.shunt)
                        calDraft[aiCh][JWPLC_AI_CAL_MA] = JWPLC_AICalTable{}; // los puntos eran del shunt anterior
                    JWPLC_Display.systemBack(1);
                }
                JWPLC_Display.systemNotice(CAL_INPUTS[aiCh & 3], ok ? "AJUSTES GUARDADOS" : "NO SE PUDO GUARDAR", ok ? 1500 : 3000);
            }
            else if (node == SY_CAL || node == SY_CAL_TPL_V || node == SY_CAL_TPL_MA) // descartó u otra plantilla
                selectCalTpl();
            else if (node == SY_CAL_ADD)
            {
                if (calRows < CAL_N)
                    ++calRows;
                showCalPoints(false);
                JWPLC_Display.systemSelect((uint8_t)(SY_CAL_V0 + calRows - 1));
            }
            else if (node >= SY_CAL_V0 && node < SY_CAL_ADD)
            {
                const char *error = captureCalPoint((uint8_t)(node - SY_CAL_V0));
                showCalPoints(false); // si se rechaza, el valor escrito queda para repetir
                updateCal();
                if (error != nullptr)
                    JWPLC_Display.systemNotice("NO SE REGISTRO", error, 4000);
                else
                    nextCalPoint();
            }
            else if (node == SY_CAL_SAVE)
            {
                if (calMissing() > 0)
                    return;
                const JWPLC_AICalTable t = calSorted(calTable());
                const bool ok = jwplcAnalogCalSave((uint8_t)aiCh, (uint8_t)dCalKind, &t);
                if (ok)
                {
                    calTable() = JWPLC_AICalTable{};
                    JWPLC_Display.systemBack(2); // a AI0.x / AJUSTES
                }
                updateCal();
                JWPLC_Display.systemNotice("CALIBRACION", ok ? "TABLA GUARDADA" : "ERROR AL GUARDAR EN NVS", ok ? 1500 : 3000);
            }
            else if (node == SY_CAL_FACTORY)
            {
                const JWPLC_AICalTable empty = {};
                const bool ok = jwplcAnalogCalSave((uint8_t)aiCh, (uint8_t)dCalKind, &empty);
                openCal(node);
                JWPLC_Display.systemNotice("CALIBRACION", ok ? "TABLA PROPIA BORRADA" : "ERROR AL GUARDAR EN NVS", ok ? 1500 : 3000);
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
            else if (node == SY_PLC_STOP)
                plcNotice = jwplcPlcStop != nullptr && jwplcPlcStop();
            else if (node == SY_PLC_RUN)
                plcNotice = jwplcPlcRun != nullptr && jwplcPlcRun();
            else if (node == SY_LOGOUT)
            {
                JWPLC_Display.systemLock();
                JWPLC_Display.systemNotice("SESION CERRADA", "EL PIN SE PIDE OTRA VEZ", 1500);
            }
            else if (node == SY_PIN)
            {
                const bool ok = JWPLC_SysConfig.setPin(newPin);
                if (ok)
                    JWPLC_Display.systemLock(); // la sesión era del PIN anterior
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
