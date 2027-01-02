#include "JWPLC_Runtime.h"

#include <JWPLC_Display.h>
#include <JWPLC_GlobalPeripherals.h>
#include <JWPLC_IdleScreen.h>
#include <string.h>

#include "rt/RtCore.h"
#include "ui/RtUI.h"

extern "C"
{
#include "jwplc_peripherals.h"
}

JWPLC_RuntimeClass JWPLC_Runtime;

namespace jwrt
{

Core core;

namespace
{
struct QueuedCommand
{
    uint8_t cmd;
    uint32_t seq;
    CommandArgs args;
};

QueueHandle_t g_queue = nullptr;
TaskHandle_t g_task = nullptr;
volatile uint32_t g_postSeq = 0;
portMUX_TYPE g_seqMux = portMUX_INITIALIZER_UNLOCKED;

#if defined(JWPLC_BASIC_V3)
const uint32_t FREE_CYCLE_MS = 1; // ciclo libre: pausa entre scans, para que corran loop() y la pantalla
#else
const uint32_t FREE_CYCLE_MS = 10; // v2: leer las entradas por I2C toma más
#endif
const uint32_t STOP_PERIOD_MS = 10;
const uint32_t RETAIN_PERIOD_MS = 500;

uint8_t g_lastQ = 0xFF;
uint32_t g_alarmSeq = 0;              // último core.engine.alarmSeq() revisado
uint8_t g_alarmOn[MAX_BLOCKS / 8];     // avisos ya registrados como activos
uint32_t g_lastScanMs = 0;
uint32_t g_lastScanUs = 0;
bool g_scanned = false; // hubo un scan desde que está en RUN
Retained *g_retained = nullptr;
char g_alarmCode[5] = ""; // primer aviso activo
char g_lastErr[6] = "";   // ERR mostrado
uint32_t g_lastRetainSave = 0;
bool g_retainPending = false;

// Día de la semana de una fecha (0 = lunes).
uint8_t weekday(uint16_t y, uint8_t m, uint8_t d)
{
    static const uint8_t T[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3)
    {
        y -= 1;
    }
    const uint8_t sunday0 = (uint8_t)((y + y / 4 - y / 100 + y / 400 + T[(m - 1) % 12] + d) % 7);
    return (uint8_t)((sunday0 + 6) % 7);
}

void logEvent(uint8_t code, uint16_t arg)
{
    // Historial común con el HMI (JWPLC_UI_EventLog); la hora la pone el historial.
    core.store.addEvent(code, arg);
}

void setResult(bool ok, const char text[])
{
    strncpy(core.resultText, text, sizeof(core.resultText) - 1);
    core.resultText[sizeof(core.resultText) - 1] = 0;
    core.result = ok ? RESULT_OK : RESULT_FAIL;
}

void writeOutputs(uint8_t q)
{
    if (q != g_lastQ)
    {
        JWPLC_writeOutputs(q);
        g_lastQ = q;
    }
}

bool isRetained(const Block &b) { return b.flags & BF_RETAIN; }

void saveRetainedNow()
{
    const Program &p = core.engine.program();
    memset(g_retained->mask, 0, sizeof(g_retained->mask));
    uint16_t n = 0;
    for (uint16_t b = 0; b < p.count && n < RETAIN_MAX; b++)
    {
        if (isRetained(p.blocks[b]))
        {
            g_retained->mask[b >> 3] |= (uint8_t)(1 << (b & 7));
            g_retained->value[n++] = core.engine.retained(b);
        }
    }
    core.engine.clearRetainedDirty();
    core.store.saveRetained(*g_retained);
    g_retainPending = false;
    g_lastRetainSave = millis();
}

void restoreRetained()
{
    if (core.store.loadRetained(*g_retained))
    {
        uint16_t n = 0;
        for (uint16_t b = 0; b < MAX_BLOCKS; b++)
        {
            if ((g_retained->mask[b >> 3] >> (b & 7)) & 1)
            {
                core.engine.setRetained(b, g_retained->value[n++]);
            }
        }
    }
}

void enterRun()
{
    core.engine.reset();
    restoreRetained();
    core.testMode = false;
    g_scanned = false;
    core.mode = MODE_RUN;
    JWPLC_Display.setRunLed(true);
    if (!core.store.config().lastRun)
    {
        core.store.config().lastRun = 1;
        core.store.saveConfig();
    }
    logEvent(EV_RUN, 0);
}

void enterStop()
{
    if (core.mode == MODE_RUN)
    {
        saveRetainedNow();
    }
    core.mode = MODE_STOP;
    writeOutputs(0);
    JWPLC_Display.setRunLed(false);
    g_alarmCode[0] = 0;
    memset(g_alarmOn, 0, sizeof(g_alarmOn));
    if (core.store.config().lastRun)
    {
        core.store.config().lastRun = 0;
        core.store.saveConfig();
    }
    logEvent(EV_STOP, 0);
}

// Validación mínima antes de cargar: tipos conocidos y fuentes válidas.
bool validate(const Program &p, char why[], size_t size)
{
    if (p.count > MAX_BLOCKS)
    {
        snprintf(why, size, "Demasiados bloques");
        return false;
    }
    uint16_t retained = 0;
    for (uint16_t b = 0; b < p.count; b++)
    {
        retained += isRetained(p.blocks[b]);
        if (!typeInfo(p.blocks[b].type))
        {
            snprintf(why, size, "B%02u: tipo desconocido", b + 1);
            return false;
        }
        for (uint8_t k = 0; k < MAX_PINS; k++)
        {
            const uint16_t s = p.blocks[b].in[k];
            if (srcIsBlock(s) && srcBlock(s) >= p.count)
            {
                snprintf(why, size, "B%02u: fuente invalida", b + 1);
                return false;
            }
        }
    }
    for (uint8_t o = 0; o < NUM_OUT; o++)
    {
        const uint16_t s = outSource(p, o);
        if (srcIsBlock(s) && srcBlock(s) >= p.count)
        {
            char n[8];
            outName(o, n, sizeof(n));
            snprintf(why, size, "%s: fuente invalida", n);
            return false;
        }
    }
    if (retained > RETAIN_MAX)
    {
        snprintf(why, size, "Maximo %u retentivos", (unsigned)RETAIN_MAX);
        return false;
    }
    if (encodeProgram(p, nullptr, 0) > Store::programCapacity())
    {
        snprintf(why, size, "El programa no entra en la FRAM");
        return false;
    }
    return true;
}

// Puesta en marcha de los módulos: bloquea la tarea (hasta ~6 s al buscar),
// por eso solo con el programa detenido.
void doExpansion(uint8_t cmd, const CommandArgs &a)
{
    Expansion &x = core.expansion;
    char why[40] = "";
    if (core.mode == MODE_RUN && cmd != CMD_X_PROBE)
    {
        setResult(false, "Detenga el programa");
        return;
    }
    const uint8_t sv = (uint8_t)a.p1, sh = (uint8_t)(a.p1 >> 8), wd = (uint8_t)(a.p1 >> 16);
    switch (cmd)
    {
    case CMD_X_PROBE:
        if (x.probe(a.aux, a.flags & 1, x.lastProbe))
        {
            setResult(true, "");
        }
        else
        {
            snprintf(why, sizeof(why), "Sin respuesta en ID %u", a.aux);
            setResult(false, why);
        }
        break;
    case CMD_X_ADD:
    case CMD_X_LINK:
    {
        const int8_t m = cmd == CMD_X_ADD ? x.addFactory(a.aux, sv, sh, wd, why, sizeof(why))
                                          : x.linkExisting(a.aux, why, sizeof(why));
        core.xLastModule = m;
        if (m >= 0)
        {
            logEvent(EV_X_ADDED, (uint8_t)(m + 1));
            snprintf(why, sizeof(why), "Modulo %d en el ID %u", m + 1, x.link((uint8_t)m).id);
        }
        setResult(m >= 0, why);
        break;
    }
    case CMD_X_SCAN:
    {
        core.xFoundCount = x.scan(core.xFound, X_FOUND_MAX);
        snprintf(why, sizeof(why), "%u modulo(s)", core.xFoundCount);
        setResult(true, why);
        break;
    }
    case CMD_X_SAFE:
    {
        const bool ok = x.setSafe(a.block, sv, sh, wd, why, sizeof(why));
        setResult(ok, ok ? "Guardado en el modulo" : why);
        break;
    }
    case CMD_X_REMOVE:
        if (x.remove(a.block))
        {
            logEvent(EV_X_REMOVED, (uint8_t)(a.block + 1));
            setResult(true, "Modulo quitado");
        }
        else
        {
            setResult(false, "No se pudo quitar");
        }
        break;
    case CMD_X_BUS:
        setResult(x.setBus((uint8_t)a.p1, (uint8_t)a.p2),
                  x.count() ? "Quite los modulos primero" : "");
        break;
    default:
        break;
    }
}

void doCommand(const QueuedCommand &qc)
{
    const CommandArgs &a = qc.args;
    switch (qc.cmd)
    {
    case CMD_RUN:
        if (core.mode != MODE_RUN)
        {
            enterRun();
        }
        setResult(true, "RUN");
        break;
    case CMD_STOP:
        if (core.mode != MODE_STOP)
        {
            enterStop();
        }
        setResult(true, "STOP");
        break;
    case CMD_APPLY_DRAFT:
    {
        char why[40];
        if (!validate(core.draft(), why, sizeof(why)))
        {
            setResult(false, why);
            break;
        }
        const bool wasRun = core.mode == MODE_RUN;
        if (!core.store.saveProgram(core.draft()))
        {
            setResult(false, "No se pudo escribir la FRAM");
            break;
        }
        if (wasRun)
        {
            saveRetainedNow();
        }
        core.engine.load(core.draft());
        restoreRetained();
        logEvent(EV_PROGRAM_SAVED, core.draft().count);
        setResult(true, "Programa guardado en FRAM");
        break;
    }
    case CMD_SET_PARAM:
    {
        core.engine.setParam(a.block, a.p1, a.p2, a.aux);
        Program &p = core.draft();
        p = core.engine.program();
        if (core.store.saveProgram(p))
        {
            logEvent(EV_PARAM, (uint16_t)(a.block + 1));
            setResult(true, "Parametro guardado");
        }
        else
        {
            setResult(false, "No se pudo escribir la FRAM");
        }
        break;
    }
    case CMD_ERASE_PROGRAM:
        clearProgram(core.draft(), "Sin nombre");
        if (core.mode == MODE_RUN)
        {
            enterStop();
        }
        core.store.saveProgram(core.draft());
        core.store.clearRetained();
        core.engine.load(core.draft());
        logEvent(EV_PROGRAM_ERASED, 0);
        setResult(true, "Programa borrado");
        break;
    case CMD_LOAD_DEMO:
        demoProgram(core.draft(), core.demo);
        core.store.saveProgram(core.draft());
        core.store.clearRetained();
        core.engine.load(core.draft());
        logEvent(EV_PROGRAM_SAVED, core.draft().count);
        setResult(true, "Programa de ejemplo cargado");
        break;
    case CMD_SD_SAVE:
    {
        char path[48];
        if (core.store.sdSave(core.engine.program(), path, sizeof(path)))
        {
            logEvent(EV_SD_SAVED, 0);
            setResult(true, path);
        }
        else
        {
            setResult(false, "Sin tarjeta o error de escritura");
        }
        break;
    }
    case CMD_SD_LIST:
        core.sdFileCount = core.store.sdList(core.sdFiles, 12);
        setResult(core.store.sdReady(), core.store.sdReady() ? "" : "Sin tarjeta");
        break;
    case CMD_SD_LOAD:
    {
        Program *loaded = (Program *)bigAlloc(sizeof(Program));
        char why[40] = "Archivo invalido";
        if (loaded == nullptr || !core.store.sdLoad(a.text, *loaded) || !validate(*loaded, why, sizeof(why)))
        {
            free(loaded);
            setResult(false, why);
            break;
        }
        if (core.mode == MODE_RUN)
        {
            enterStop();
        }
        core.draft() = *loaded;
        free(loaded);
        const Program &p = core.draft();
        core.store.saveProgram(p);
        core.store.clearRetained();
        core.engine.load(p);
        logEvent(EV_SD_LOADED, p.count);
        setResult(true, "Programa cargado (STOP)");
        break;
    }
    case CMD_SD_EXPORT:
    {
        char path[48];
        const bool ok = core.store.sdExportEvents(path, sizeof(path));
        setResult(ok, ok ? path : "Sin tarjeta o error de escritura");
        break;
    }
    case CMD_SET_CLOCK:
    {
        JW_RTC::DateTime dt;
        dt.year = (uint16_t)(a.p1 / 10000);
        dt.month = (uint8_t)((a.p1 / 100) % 100);
        dt.day = (uint8_t)(a.p1 % 100);
        dt.hour = (uint8_t)(a.p2 / 10000);
        dt.minute = (uint8_t)((a.p2 / 100) % 100);
        dt.second = (uint8_t)(a.p2 % 100);
        dt.dayOfWeek = (uint8_t)((weekday(dt.year, dt.month, dt.day) + 1) % 7 + 1); // 1 = domingo
        const bool ok = JWPLC_RTC.write(dt);
        if (ok)
        {
            JWPLC_RTC.clearOscillatorStopFlag();
            jwplcSystemTickRTC();
            logEvent(EV_CLOCK_SET, 0);
        }
        setResult(ok, ok ? "Reloj ajustado" : "El RTC no responde");
        break;
    }
    case CMD_SAVE_CONFIG:
        setResult(core.store.saveConfig(), "Configuracion guardada");
        break;
    case CMD_CLEAR_EVENTS:
        core.store.clearEvents();
        setResult(true, "Eventos borrados");
        break;
    case CMD_CLEAR_RETAIN:
        core.store.clearRetained();
        core.engine.reset();
        setResult(true, "Retentivos en cero");
        break;
    case CMD_EVENT:
        logEvent(a.block, a.aux);
        setResult(true, "");
        break;
    case CMD_TEST_Q:
        if (core.mode == MODE_STOP)
        {
            core.testMode = true;
            core.testQ = a.aux;
            writeOutputs(a.aux);
        }
        setResult(core.mode == MODE_STOP, "");
        break;
    case CMD_TEST_END:
        core.testMode = false;
        if (core.mode == MODE_STOP)
        {
            writeOutputs(0);
        }
        setResult(true, "");
        break;
    case CMD_NET_REFRESH:
    {
        core.linkUp = JWPLC_Ethernet.isReady() && JWPLC_Ethernet.linkUp();
        if (JWPLC_Ethernet.isReady())
        {
            snprintf(core.ip, sizeof(core.ip), "%s", JWPLC_Ethernet.localIP().toString().c_str());
            snprintf(core.mask, sizeof(core.mask), "%s", JWPLC_Ethernet.subnetMask().toString().c_str());
            snprintf(core.gateway, sizeof(core.gateway), "%s", JWPLC_Ethernet.gatewayIP().toString().c_str());
        }
        else
        {
            strcpy(core.ip, "-");
            strcpy(core.mask, "-");
            strcpy(core.gateway, "-");
        }
        setResult(true, "");
        break;
    }
    case CMD_X_PROBE:
    case CMD_X_ADD:
    case CMD_X_SCAN:
    case CMD_X_LINK:
    case CMD_X_SAFE:
    case CMD_X_REMOVE:
    case CMD_X_BUS:
        doExpansion(qc.cmd, a);
        break;
    default:
        break;
    }
    core.doneSeq = qc.seq;
}

// ERR de la pantalla RUN: aviso "Axx" o, si no hay, módulo "Xn"/"XUn".
void showErr(const char alarm[])
{
    char code[6];
    snprintf(code, sizeof(code), "%s", alarm);
    if (!code[0])
    {
        core.expansion.errCode(code, sizeof(code));
    }
    if (strcmp(code, g_lastErr) != 0)
    {
        strcpy(g_lastErr, code);
        JWPLC_Display.setErrCode(code);
    }
}

void updateAlarms()
{
    uint8_t xm, xs;
    while (core.expansion.takeChange(xm, xs))
    {
        logEvent(xs == XS_ONLINE ? EV_X_ONLINE : (xs == XS_WRONG ? EV_X_WRONG : EV_X_OFFLINE), (uint8_t)(xm + 1));
    }
    const bool run = core.mode == MODE_RUN;
    if (!run || core.engine.alarmSeq() == g_alarmSeq)
    {
        showErr(g_alarmCode);
        return;
    }
    g_alarmSeq = core.engine.alarmSeq();
    // Aviso de la pantalla: "A" + número del primer aviso activo.
    g_alarmCode[0] = 0;
    for (uint16_t b = 0; b < MAX_BLOCKS; b++)
    {
        const bool on = core.engine.alarm(b);
        const uint8_t bit = (uint8_t)(1 << (b & 7));
        if (on != (bool)(g_alarmOn[b >> 3] & bit))
        {
            g_alarmOn[b >> 3] ^= bit;
            logEvent(on ? EV_ALARM_ON : EV_ALARM_OFF, (uint16_t)(b + 1));
        }
        if (on && !g_alarmCode[0])
        {
            snprintf(g_alarmCode, sizeof(g_alarmCode), "A%02u", (unsigned)(b + 1));
        }
    }
    showErr(g_alarmCode);
}

uint32_t cyclePeriod()
{
    const uint8_t ms = core.store.config().cycleMs;
    return ms ? ms : FREE_CYCLE_MS;
}

void scanOnce()
{
    g_lastScanMs = millis();
    const uint32_t t0 = micros();
    if (g_scanned && t0 - g_lastScanUs > core.scanGapUsMax)
    {
        core.scanGapUsMax = t0 - g_lastScanUs;
    }
    g_lastScanUs = t0;
    g_scanned = true;
    for (uint8_t x = 0; x < NUM_X; x++)
    {
        core.engine.setRemoteInputs(x, core.expansion.inputs(x));
    }
    const uint8_t fm = core.forceMask;
    const uint8_t raw = JWPLC_readInputs();
    core.rawIn = raw;
    const uint8_t in = (uint8_t)((raw & ~fm) | (core.forceVal & fm));
    core.engine.scan(in, millis(), clockNow());
    writeOutputs(core.engine.outputs());
    for (uint8_t x = 0; x < NUM_X; x++)
    {
        core.expansion.setOutputs(x, core.engine.remoteOutputs(x));
    }
    const uint32_t us = micros() - t0;
    core.scanUsLast = us;
    if (us > core.scanUsMax)
    {
        core.scanUsMax = us;
    }
    core.scanUsAvg = core.scanCount == 0 ? us : (core.scanUsAvg * 15 + us) / 16;
    core.scanCount = core.scanCount + 1;
}

// Entre los trozos de una escritura larga en la FRAM, para que guardar un programa grande no atrase el scan.
void scanIfDue()
{
    if (g_task != nullptr && core.mode == MODE_RUN && !jwplcPlcHold() && millis() - g_lastScanMs >= cyclePeriod())
    {
        scanOnce();
    }
}

// Prioridades de la tarea del Runtime: la de siempre es igual a la de la tarea del sistema. Con ciclo fijo, solo el scan corre
// una más arriba, para empezar a su hora aunque la pantalla esté trabajando.
constexpr UBaseType_t TASK_PRIO = 2;
bool g_scanFirst = false;

void setScanFirst(bool on)
{
    if (g_scanFirst != on)
    {
        g_scanFirst = on;
        vTaskPrioritySet(nullptr, on ? TASK_PRIO + 1 : TASK_PRIO);
    }
}

void task(void *)
{
    TickType_t last = xTaskGetTickCount();
    for (;;)
    {
        QueuedCommand qc;
        while (xQueueReceive(g_queue, &qc, 0) == pdTRUE)
        {
            setScanFirst(false);
            doCommand(qc);
        }

        if (jwplcPlcHold())
        {
            writeOutputs(0); // PLC detenido en CONFIG: el modo del Runtime no cambia y sigue al arrancar
        }
        else if (core.mode == MODE_RUN)
        {
            scanOnce();
            setScanFirst(false);
            if (core.engine.retainedDirty())
            {
                g_retainPending = true;
                core.engine.clearRetainedDirty();
            }
            if (g_retainPending && millis() - g_lastRetainSave >= RETAIN_PERIOD_MS)
            {
                saveRetainedNow();
            }
        }
        else if (!core.testMode)
        {
            writeOutputs(0);
        }
        if (core.mode != MODE_RUN)
        {
            for (uint8_t x = 0; x < NUM_X; x++)
            {
                core.engine.setRemoteInputs(x, core.expansion.inputs(x));
            }
        }
        core.expansion.service(millis(), core.mode == MODE_RUN && !jwplcPlcHold());
        updateAlarms();

        // Vuelta a la pantalla RUN (fuera del batch de pantalla).
        if (rtui::takeIdleRequest())
        {
            JWPLC_Display.goIdle();
        }
        else if (!JWPLC_Display.isIdleMode() && !rtui::editing && !rtui::hmiActive() && core.store.config().idleMinutes &&
                 millis() - rtui::lastKeyMs() > core.store.config().idleMinutes * 60000UL)
        {
            JWPLC_Display.goIdle();
        }
        const bool run = core.mode == MODE_RUN;
        setScanFirst(run && core.store.config().cycleMs != 0);
        if (run && core.store.config().cycleMs == 0 && FREE_CYCLE_MS == 1)
        {
            vTaskDelay(1);
            last = xTaskGetTickCount();
        }
        else if (xTaskDelayUntil(&last, pdMS_TO_TICKS(run ? cyclePeriod() : STOP_PERIOD_MS)) == pdFALSE)
        {
            // El scan tardó más que el ciclo: esa vuelta sale más larga y el ciclo sigue desde aquí, sin ráfagas para
            // recuperar. La pausa deja correr a loop() y la pantalla.
            vTaskDelay(1);
            last = xTaskGetTickCount();
        }
    }
}
} // namespace

uint32_t post(Command cmd, const CommandArgs &args)
{
    QueuedCommand qc;
    qc.cmd = cmd;
    qc.args = args;
    portENTER_CRITICAL(&g_seqMux);
    qc.seq = ++g_postSeq;
    portEXIT_CRITICAL(&g_seqMux);
    core.result = 0;
    if (!g_queue || xQueueSend(g_queue, &qc, 0) != pdTRUE)
    {
        core.doneSeq = qc.seq; // cola llena: la orden se descarta
        core.result = RESULT_FAIL;
    }
    return qc.seq;
}

uint32_t post(Command cmd)
{
    CommandArgs a;
    memset(&a, 0, sizeof(a));
    return post(cmd, a);
}

bool done(uint32_t seq)
{
    return (int32_t)(core.doneSeq - seq) >= 0;
}

ClockNow clockNow()
{
    ClockNow c = {false, 0, 0};
    const JWPLC_RTCState *rtc = jwplcGetRTCState();
    if (rtc && rtc->valid && rtc->year >= 2000)
    {
        c.valid = true;
        c.weekday = weekday(rtc->year, rtc->month, rtc->day);
        c.minute = (uint16_t)(rtc->hour * 60 + rtc->minute);
    }
    return c;
}

bool clockText(char out[], size_t size)
{
    const JWPLC_RTCState *rtc = jwplcGetRTCState();
    if (!rtc || !rtc->valid)
    {
        snprintf(out, size, "--:--");
        return false;
    }
    snprintf(out, size, "%02u:%02u", rtc->hour, rtc->minute);
    return true;
}

bool dateText(char out[], size_t size)
{
    static const char *const DAYS[7] = {"Lu", "Ma", "Mi", "Ju", "Vi", "Sa", "Do"};
    const JWPLC_RTCState *rtc = jwplcGetRTCState();
    if (!rtc || !rtc->valid || rtc->year < 2000)
    {
        snprintf(out, size, "--/--/--");
        return false;
    }
    snprintf(out, size, "%s %02u/%02u/%02u", DAYS[weekday(rtc->year, rtc->month, rtc->day)],
             rtc->day, rtc->month, (unsigned)(rtc->year % 100));
    return true;
}

} // namespace jwrt

using namespace jwrt;

void JWPLC_RuntimeClass::loadDemoIfEmpty(bool enable, uint8_t demo)
{
    _demoIfEmpty = enable;
    core.demo = demo == RUNTIME_DEMO_INTERMITENTE ? DEMO_INTERMITENTE
                : demo == RUNTIME_DEMO_ESCALONADO  ? DEMO_ESCALONADO
                                                   : DEMO_FERIA;
}

void JWPLC_RuntimeClass::loadDemo(uint8_t demo)
{
    loadDemoIfEmpty(true, demo);
    _demoReplace = true;
}

bool JWPLC_RuntimeClass::begin()
{
    if (g_task)
    {
        return true;
    }
    core.framOk = core.store.begin();

    core.draftMem = (Program *)bigAlloc(sizeof(Program));
    g_retained = (Retained *)bigAlloc(sizeof(Retained));
    if (core.draftMem == nullptr || g_retained == nullptr || !core.engine.begin())
    {
        free(core.draftMem);
        free(g_retained);
        core.draftMem = nullptr;
        g_retained = nullptr;
        return false; // sin memoria
    }
    core.store.between = scanIfDue;

    Program &p = core.draft();
    bool have = core.framOk && core.store.loadProgram(p);
    char name[NAME_LEN] = "";
    if (_demoReplace || !have)
    {
        // loadDemo(): si la FRAM tiene otro programa, se reemplaza por el ejemplo.
        if (have)
        {
            memcpy(name, p.name, sizeof(name));
        }
        if (_demoIfEmpty)
        {
            demoProgram(p, core.demo);
        }
        else
        {
            clearProgram(p, "Sin nombre");
        }
        if (have && strncmp(p.name, name, NAME_LEN) == 0)
        {
            core.store.loadProgram(p); // ya era ese: se conserva tal cual
        }
        else if (core.framOk)
        {
            core.store.saveProgram(p);
            core.store.clearRetained();
        }
    }
    core.engine.load(p);
    logEvent(EV_POWER_ON, 0);
    core.expansion.begin(core.store);

    // Pantalla: la RUN es la IDLE de siempre, con el título del Runtime.
    JWPLCIdleScreen::setTitle("Runtime v" JWPLC_RUNTIME_VERSION); // cabe en el recuadro del título
    JWPLC_Display.setIdleWakeMode(IDLE_WAKE_ANY_BUTTON);
    JWPLC_Display.setIdleReturnMode(IDLE_RETURN_DISABLED); // la UI decide
    JWPLC_Display.setUserRefreshPeriodMs(40);
    JWPLC_Display.setRunLed(false);
    JWPLC_Display.clearPendingInput();
    rtui::begin();
    jwplcRuntimeHMISetup(); // página HMI del Designer, si el sketch la incluye

    g_queue = xQueueCreate(8, sizeof(QueuedCommand));
    JWPLC_writeOutputs(0);
    g_lastQ = 0;

    const Config &cfg = core.store.config();
    const bool start = p.count > 0 &&
                       (cfg.startMode == START_RUN || (cfg.startMode == START_LAST && cfg.lastRun));
    if (start)
    {
        enterRun();
    }

    xTaskCreatePinnedToCore(task, "jwplc_runtime", 6144, nullptr, TASK_PRIO, &g_task, 1);
    return g_task != nullptr;
}

void JWPLC_RuntimeClass::run()
{
    post(CMD_RUN);
}

void JWPLC_RuntimeClass::stop()
{
    post(CMD_STOP);
}

void JWPLC_RuntimeClass::setCycle(uint8_t ms)
{
    if (core.store.config().cycleMs != ms)
    {
        core.store.config().cycleMs = ms > 100 ? 100 : ms;
        post(CMD_SAVE_CONFIG);
    }
}

uint8_t JWPLC_RuntimeClass::cycle() const
{
    return core.store.config().cycleMs;
}

bool JWPLC_RuntimeClass::isRunning() const
{
    return core.mode == MODE_RUN;
}

bool JWPLC_RuntimeClass::input(uint8_t number) const
{
    return number >= 1 && number <= NUM_I && ((core.engine.inputs() >> (number - 1)) & 1);
}

bool JWPLC_RuntimeClass::block(uint16_t number) const
{
    return number >= 1 && core.engine.blockOut((uint16_t)(number - 1));
}

float JWPLC_RuntimeClass::blockSeconds(uint16_t number) const
{
    if (number < 1)
    {
        return 0.0f;
    }
    return core.engine.elapsedMs((uint16_t)(number - 1), millis()) / 1000.0f;
}

int32_t JWPLC_RuntimeClass::counter(uint16_t number) const
{
    return number >= 1 ? core.engine.count((uint16_t)(number - 1)) : 0;
}

void JWPLC_RuntimeClass::setHMI(const JWPLC_UIField fields[], uint8_t count, uint8_t pages)
{
    rtui::setHMI(fields, count, pages);
}

bool JWPLC_RuntimeClass::hasHMI() const
{
    return rtui::hasHMI();
}

bool JWPLC_RuntimeClass::output(uint8_t number) const
{
    return number >= 1 && number <= NUM_Q && ((core.engine.outputs() >> (number - 1)) & 1);
}

bool JWPLC_RuntimeClass::marker(uint8_t number) const
{
    return number >= 1 && number <= NUM_M && ((core.engine.markers() >> (number - 1)) & 1);
}

uint16_t JWPLC_RuntimeClass::blockCount() const
{
    return core.engine.blockCount();
}
