#include "JWPLC_GlobalPeripherals.h"

#include <SPI.h>

#include "jwplc_hardware_config.h"
#include "jwplc_spi_bus.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

extern "C"
{
#include "jwplc_peripherals.h"
}

// Modo recuperación (A21, partición factory): sin RTC ni FRAM. No se crean sus objetos globales, así no se enlazan
// JW_RTC, JW_FRAM, Adafruit_BusIO ni el I2C que arrastran.
#if defined(JWPLC_RECOVERY_BUILD)
#define JWPLC_GP_RTC 0
#define JWPLC_GP_FRAM 0
#else
#define JWPLC_GP_RTC JWPLC_HAS_RTC
#define JWPLC_GP_FRAM JWPLC_HAS_FRAM
#endif

// =====================================================
// RTC global del ecosistema JWPLC
// =====================================================
// Esta instancia queda accesible desde el sketch a través del header.
// La inicialización real del RTC se hace por callback cuando el runtime
// del package lo solicita.
#if !defined(JWPLC_RECOVERY_BUILD)
JW_RTC JWPLC_RTC;
#endif

// RTC está habilitado cuando JWPLC_HAS_RTC=1; no existe flag interno configurable.

// =====================================================
// FRAM global del ecosistema JWPLC
// =====================================================
// Esta instancia queda accesible desde el sketch a través del header.
// La inicialización se realiza automáticamente si JWPLC_HAS_FRAM=1.
#if !defined(JWPLC_RECOVERY_BUILD)
#if defined(JWPLC_BASIC_V3)
// v3: la FRAM comparte con la TFT el bus SPI3 (JWPLC_SPI_PANEL); el SPI global es del W5500.
JW_FRAM JWPLC_FRAM(JWPLC_FRAM_CS, &JWPLC_SPI_PANEL, JWPLC_SPI_FRAM_HZ);
#else
JW_FRAM JWPLC_FRAM(JWPLC_FRAM_CS, &SPI, JWPLC_SPI_FRAM_HZ);
#endif
#endif

static bool g_framReady = false;
static bool g_framBeginAttempted = false;

// =====================================================
// microSD global del ecosistema JWPLC
// =====================================================
// La SD se inicializa automáticamente si JWPLC_HAS_SD=1.
// Las operaciones de archivo deben hacerse mediante JWPLC_SD.open(...)
// para usar el wrapper protegido JWPLCFile.

JW_SD JWPLC_SD(JWPLC_SD_CS, &SPI, JWPLC_SPI_SD_HZ);

static bool g_sdReady = false;
static bool g_sdBeginAttempted = false;

// =====================================================
// Botonera global del ecosistema JWPLC
// =====================================================
// La botonera ya no pertenece al display. El display solo la consume.

JW_MatrixButtons JWPLC_Buttons;

static const uint8_t ROWS[JWPLC_BTN_ROWS] = {JWPLC_BTN_ROW0_PIN, JWPLC_BTN_ROW1_PIN};
static const uint8_t COLS[JWPLC_BTN_COLS] = {JWPLC_BTN_COL0_PIN, JWPLC_BTN_COL1_PIN, JWPLC_BTN_COL2_PIN};

static const JW_MatrixButtons::BtnMapItem BUTTON_MAP[] = {
    {BTN_LEFT, 0, 0},
    {BTN_UP, 0, 1},
    {BTN_RIGHT, 0, 2},
    {BTN_ESC, 1, 0},
    {BTN_OK, 1, 1},
    {BTN_DOWN, 1, 2}};

static bool g_buttonsReady = false;
static TaskHandle_t g_buttonTaskHandle = nullptr;

// El scanner debe poder adelantarse al loop del usuario cuando este consulta
// pressed()/released() de forma intensiva. Con prioridad 2, si el scanner
// despierta mientras el loop (prioridad Arduino habitual 1) posee el mutex,
// la herencia de prioridad permite liberar el lock y completar el scan sin
// exigir delay()/Serial en el sketch.
static constexpr UBaseType_t BUTTON_SCAN_TASK_PRIORITY = 2;

// Snapshot fisico privado para notificar cambios al Display sin consumir
// pressed()/released() ni depender de la cola de eventos del usuario.
static uint8_t g_lastButtonDownMask = 0;

static constexpr uint32_t g_buttonRefreshThrottleMs = 25;
static uint32_t g_lastButtonRefreshRequestMs = 0;

// Fuerza un refresh del display, pero respetando un intervalo mínimo
// para que la botonera no dispare redibujados masivos demasiado seguido.
static uint8_t readButtonDownMask()
{
    if (!g_buttonsReady)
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

static void requestDisplayRefreshThrottled()
{
    uint32_t now = millis();

    if ((uint32_t)(now - g_lastButtonRefreshRequestMs) >= g_buttonRefreshThrottleMs)
    {
        g_lastButtonRefreshRequestMs = now;
        jwplcSystemForceDisplayRefresh();
    }
}

// Tarea dedicada de escaneo. Mantiene la lectura de la matriz desacoplada
// del loop del usuario y del refresco gráfico.
static void buttonScanTask(void *pvParameters)
{
    (void)pvParameters;

    for (;;)
    {
        if (g_buttonsReady)
        {
            JWPLC_Buttons.update();

            const uint8_t currentMask = readButtonDownMask();

            if (currentMask != g_lastButtonDownMask)
            {
                g_lastButtonDownMask = currentMask;
                requestDisplayRefreshThrottled();
            }
        }

        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

namespace JWPLCButtons
{
    bool begin()
    {
        if (g_buttonsReady)
        {
            return true;
        }

        bool ok = JWPLC_Buttons.begin(
            ROWS, JWPLC_BTN_ROWS,
            COLS, JWPLC_BTN_COLS,
            BUTTON_MAP, sizeof(BUTTON_MAP) / sizeof(BUTTON_MAP[0]),
            BTN_COUNT,
            false,
            20);

        if (!ok)
        {
            g_buttonsReady = false;
            return false;
        }

        JWPLC_Buttons.setRepeatEnabled(BTN_LEFT, true);
        JWPLC_Buttons.setRepeatEnabled(BTN_UP, true);
        JWPLC_Buttons.setRepeatEnabled(BTN_RIGHT, true);
        JWPLC_Buttons.setRepeatEnabled(BTN_DOWN, true);
        JWPLC_Buttons.setRepeatEnabled(BTN_OK, false);
        JWPLC_Buttons.setRepeatEnabled(BTN_ESC, false);

        JWPLC_Buttons.setRepeatInitialDelay(220);
        JWPLC_Buttons.setRepeatProfile(6, 12, 20, 1, 1, 1, 1, 120, 90, 70, 50);

        JWPLC_Buttons.clearPendingInput();

        g_lastButtonRefreshRequestMs = 0;
        g_buttonsReady = true;

        if (g_buttonTaskHandle == nullptr)
        {
            const BaseType_t created = xTaskCreatePinnedToCore(
                buttonScanTask,
                "jwplcBtnScan",
                4096,
                nullptr,
                BUTTON_SCAN_TASK_PRIORITY,
                &g_buttonTaskHandle,
                ARDUINO_RUNNING_CORE);

            if (created != pdPASS || g_buttonTaskHandle == nullptr)
            {
                g_buttonTaskHandle = nullptr;
                g_buttonsReady = false;
                return false;
            }
        }

        return true;
    }

    bool isReady()
    {
        return g_buttonsReady;
    }

    bool anyPressed()
    {
        if (!g_buttonsReady)
        {
            return false;
        }

        return JWPLC_Buttons.isDown(BTN_LEFT) ||
               JWPLC_Buttons.isDown(BTN_UP) ||
               JWPLC_Buttons.isDown(BTN_RIGHT) ||
               JWPLC_Buttons.isDown(BTN_ESC) ||
               JWPLC_Buttons.isDown(BTN_OK) ||
               JWPLC_Buttons.isDown(BTN_DOWN);
    }

    bool escPressed()
    {
        if (!g_buttonsReady)
        {
            return false;
        }

        return JWPLC_Buttons.pressed(BTN_ESC);
    }

    bool anyPressedOrRepeated()
    {
        if (!g_buttonsReady)
        {
            return false;
        }

        const uint8_t count = JWPLC_Buttons.eventCount();

        for (uint8_t i = 0; i < count; ++i)
        {
            JW_MatrixButtons::BtnEvent event;

            if (!JWPLC_Buttons.getEvent(i, event))
            {
                continue;
            }

            if (event.type == JW_MatrixButtons::EV_PRESS ||
                event.type == JW_MatrixButtons::EV_REPEAT)
            {
                return true;
            }
        }

        return false;
    }

    void clearPendingInput()
    {
        if (g_buttonsReady)
        {
            JWPLC_Buttons.clearPendingInput();
        }
    }

    void clearPendingInputUntilRelease()
    {
        if (g_buttonsReady)
        {
            JWPLC_Buttons.clearPendingInputUntilRelease();
        }
    }
}

extern "C" bool jwplcButtonsBeginCallback(void)
{
    return JWPLCButtons::begin();
}

// =====================================================
// FRAM provider interno
// =====================================================
// JW_FRAM sigue siendo una librería reusable. Aquí solo se le inyecta
// el control del bus SPI compartido del ecosistema JWPLC.

#if JWPLC_GP_FRAM
static bool jwplcFRAMLockBus(uint32_t timeoutMs, void *userData)
{
    (void)userData;

#if defined(JWPLC_BASIC_V3)
    // v3: la FRAM va con la TFT en el SPI3, con candado propio.
    if (!jwplcPanelSPI_acquire(timeoutMs))
    {
        return false;
    }

    jwplcPanelSPI_deselectAll();
#else
    if (!jwplcSPI_acquire(timeoutMs))
    {
        return false;
    }

    jwplcSPI_deselectAll();
#endif
    return true;
}

static void jwplcFRAMUnlockBus(void *userData)
{
    (void)userData;
#if defined(JWPLC_BASIC_V3)
    jwplcPanelSPI_release();
#else
    jwplcSPI_release();
#endif
}
#endif

static bool initFRAM()
{
#if JWPLC_GP_FRAM
    if (g_framBeginAttempted)
    {
        return g_framReady;
    }

    g_framBeginAttempted = true;

    // SPI.begin() se llama aquí porque este módulo sí tiene acceso a la
    // librería Arduino SPI. Esto permite inicializar FRAM antes de que
    // el sketch del usuario la consulte.
#if defined(JWPLC_BASIC_V3)
    JWPLC_SPI_PANEL.begin(JWPLC_PANEL_SPI_SCK, JWPLC_PANEL_SPI_MISO, JWPLC_PANEL_SPI_MOSI);
#else
    SPI.begin(JWPLC_SPI_SCK, JWPLC_SPI_MISO, JWPLC_SPI_MOSI);
#endif

    if (!jwplcSPI_begin())
    {
        g_framReady = false;
        return false;
    }

    JWPLC_FRAM.setBusLockCallbacks(
        jwplcFRAMLockBus,
        jwplcFRAMUnlockBus,
        nullptr,
        50);

    g_framReady = JWPLC_FRAM.begin(JWPLC_FRAM_SIZE_BYTES);

    return g_framReady;
#else
    g_framBeginAttempted = true;
    g_framReady = false;
    return false;
#endif
}

extern "C" bool jwplcFRAMBeginCallback(void)
{
    return initFRAM();
}

// =====================================================
// SD provider interno
// =====================================================

#if JWPLC_SD_USES_SDMMC
// v3: la microSD va por SDMMC, no por el SPI compartido. Sus operaciones se serializan con un candado propio;
// tomar el del SPI dejaba a la TFT, la FRAM y el W5500 esperando mientras la FAT escribía (huecos de hasta
// 280 ms en el banco del JW-Bus con la v3 de maestro, 28/12).
static SemaphoreHandle_t g_sdMutex = nullptr;

// Un guardado puede retener la tarjeta más de 100 ms y ahora loop() sigue corriendo mientras tanto: una lectura del
// sketch espera su turno en vez de fallar.
static constexpr uint32_t JWPLC_SD_LOCK_MS = 500;

static bool jwplcSDLockBus(uint32_t timeoutMs, void *userData)
{
    (void)userData;

    if (g_sdMutex == nullptr)
    {
        g_sdMutex = xSemaphoreCreateRecursiveMutex();
        if (g_sdMutex == nullptr)
        {
            return false;
        }
    }

    return xSemaphoreTakeRecursive(g_sdMutex, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

static void jwplcSDUnlockBus(void *userData)
{
    (void)userData;
    if (g_sdMutex != nullptr)
    {
        xSemaphoreGiveRecursive(g_sdMutex);
    }
}
#else
static constexpr uint32_t JWPLC_SD_LOCK_MS = 100;

static bool jwplcSDLockBus(uint32_t timeoutMs, void *userData)
{
    (void)userData;

    if (!jwplcSPI_acquire(timeoutMs))
    {
        return false;
    }

    jwplcSPI_deselectAll();
    return true;
}

static void jwplcSDUnlockBus(void *userData)
{
    (void)userData;
    jwplcSPI_release();
}
#endif

static bool initSD()
{
#if JWPLC_HAS_SD
    if (g_sdBeginAttempted)
    {
        return g_sdReady;
    }

    g_sdBeginAttempted = true;
    g_sdReady = false;

    JWPLC_SD.setEnabled(true);

#if !JWPLC_SD_USES_SDMMC
    // SPI compartido del ecosistema JWPLC.
    SPI.begin(JWPLC_SPI_SCK, JWPLC_SPI_MISO, JWPLC_SPI_MOSI);
#endif

    if (!jwplcSPI_begin())
    {
        return false;
    }

    JWPLC_SD.configure(JWPLC_SD_CS, &SPI, JWPLC_SPI_SD_HZ);

    JWPLC_SD.setDetectPin(
        JWPLC_SD_DETECT_PIN,
        JWPLC_SD_DETECT_ACTIVE_LOW != 0,
        false);

    JWPLC_SD.setBusLockCallbacks(
        jwplcSDLockBus,
        jwplcSDUnlockBus,
        nullptr,
        JWPLC_SD_LOCK_MS);

    JWPLC_SD.setOperationTimeout(JWPLC_SD_LOCK_MS);

    g_sdReady = JWPLC_SD.begin();

    return g_sdReady;
#else
    g_sdBeginAttempted = true;
    g_sdReady = false;

    JWPLC_SD.setEnabled(false);

    return false;
#endif
}

namespace JWPLCSD
{
    bool begin()
    {
        return initSD();
    }

    bool isEnabled()
    {
#if JWPLC_HAS_SD
        return true;
#else
        return false;
#endif
    }

    bool isReady()
    {
#if JWPLC_HAS_SD
        return JWPLC_SD.isReady();
#else
        return false;
#endif
    }

    bool isCardPresent()
    {
#if JWPLC_HAS_SD
        return JWPLC_SD.isCardPresent();
#else
        return false;
#endif
    }

    const char *lastErrorString()
    {
#if JWPLC_HAS_SD
        return JWPLC_SD.lastErrorString();
#else
        return "SD disabled";
#endif
    }
}

#if JWPLC_HAS_SD && JWPLC_SD_USES_SDMMC
static bool startSdTask();
#endif

extern "C" bool jwplcSDBeginCallback(void)
{
    const bool ready = initSD();
#if JWPLC_HAS_SD && JWPLC_SD_USES_SDMMC && !defined(JWPLC_RECOVERY_BUILD) // la recuperación graba directo
    startSdTask(); // antes de setup(): asi ya la primera escritura del sketch se graba por detras
#endif
    return ready;
}

#if JWPLC_HAS_SD
// Servicio de los DataLogs registrados y del montaje de la tarjeta.
// El core llama este hook automaticamente desde jwplcSystemTask().
#if JWPLC_SD_USES_SDMMC
// v3: el driver SDMMC consulta la tarjeta sin dormir hasta 100 ms mientras esta termina de grabar. Dentro de la tarea
// del sistema eso detenia loop() y la lectura de E/S, asi que va en una tarea propia: nucleo 0 y la prioridad mas baja.
static void sdServiceTask(void *)
{
    for (;;)
    {
        // Con trabajo pendiente graba varias partes seguidas y cede 1 ms: así un corte de energía encuentra menos sin grabar.
        // El WiFi tiene más prioridad y pasa antes sin esperar esa pausa.
        const uint32_t start = millis();
        bool more;
        do
        {
            JWPLC_SD.serviceDataLogs();
            more = JWPLC_SD.fileJobsPending() || JWPLC_SD.writesPending();
        } while (more && millis() - start < 10);
        vTaskDelay(more ? 1 : pdMS_TO_TICKS(10));
    }
}

static bool startSdTask()
{
    static bool started = false;
    static bool failed = false;

    if (!started && !failed)
    {
        started = xTaskCreatePinnedToCore(sdServiceTask, "jwplcSD", 6144, nullptr, 1, nullptr, 0) == pdPASS;
        failed = !started;
    }
    return started;
}

extern "C" void jwplcDataLogTickCallback(void)
{
    JWPLC_SD.sampleDataLogs();
    if (!startSdTask())
    {
        JWPLC_SD.serviceDataLogs(); // sin RAM para la tarea: se atiende aqui, como en la v2
    }
}
#else
extern "C" void jwplcDataLogTickCallback(void)
{
    JWPLC_SD.sampleDataLogs();
    JWPLC_SD.serviceDataLogs();
}
#endif
#endif

// =====================================================
// Hooks RTC provider
// =====================================================
// Estos callbacks permiten que el runtime/core no dependa directamente
// de JW_RTC. Este módulo actúa como proveedor del snapshot RTC.

extern "C" bool jwplcRTCBeginCallback(void)
{
#if !JWPLC_GP_RTC
    return false;
#else
    return JWPLC_RTC.begin();
#endif
}

extern "C" bool jwplcRTCReadCallback(JWPLC_RTCState *rtc)
{
#if !JWPLC_GP_RTC
    (void)rtc;
    return false;
#else
    if (rtc == nullptr)
    {
        return false;
    }

    JWRTCDateTime dt = {};
    if (!JWPLC_RTC.read(dt))
    {
        return false;
    }

    // read() ya consulta el estado para saber si la hora es valida. El registro completo se vuelve a leer solo si no lo es,
    // o una vez por minuto: asi el I2C queda libre para las entradas.
    static uint8_t status = 0xFF;
    static bool statusOk = false;
    static uint8_t readsLeft = 0;
    const bool lostPower = (status & 0x80u) != 0u; // al poner la hora se borra: hay que volver a leerlo
    if (!dt.valid || !statusOk || lostPower || readsLeft == 0)
    {
        statusOk = JWPLC_RTC.readStatus(status);
        readsLeft = 60;
    }
    readsLeft--;

    rtc->present = true;
    rtc->valid = dt.valid;
    rtc->lost_power = statusOk ? ((status & 0x80u) != 0u) : false;
    rtc->status = status;
    rtc->day_of_week = dt.dayOfWeek;
    rtc->second = dt.second;
    rtc->minute = dt.minute;
    rtc->hour = dt.hour;
    rtc->day = dt.day;
    rtc->month = dt.month;
    rtc->year = dt.year;
    rtc->last_update_ms = millis();

    return true;
#endif
}

// =====================================================
// Vistas cacheadas de runtime
// =====================================================
// Se implementan en este mismo TU para no añadir una compilacion adicional
// al cold build. La API publica sigue expuesta por JWPLC_RuntimeView.h.

JWPLC_IOView JWPLC_IO;
JWPLC_TimeView JWPLC_Time;

uint8_t JWPLC_IOView::inputs() const
{
    const JWPLC_IOState *state = jwplcGetIOState();
    return (state != nullptr) ? state->di_logical_bank0 : 0;
}

uint8_t JWPLC_IOView::outputs() const
{
    const JWPLC_IOState *state = jwplcGetIOState();
    return (state != nullptr) ? state->do_bank1 : 0;
}

bool JWPLC_IOView::input(uint8_t index) const
{
    if (index >= 8)
    {
        return false;
    }

    return (inputs() & (uint8_t)(1u << index)) != 0;
}

bool JWPLC_IOView::output(uint8_t index) const
{
    if (index >= 8)
    {
        return false;
    }

    return (outputs() & (uint8_t)(1u << index)) != 0;
}

bool JWPLC_IOView::ready() const
{
    const JWPLC_IOState *state = jwplcGetIOState();
    return state != nullptr && state->initialized;
}

// Definida en cores/jwcontrol/peripherals_init.cpp.
extern "C" uint8_t jwplcSystemIOFault(void);

uint8_t JWPLC_IOView::fault() const
{
    return jwplcSystemIOFault();
}

uint32_t JWPLC_IOView::lastScanMs() const
{
    const JWPLC_IOState *state = jwplcGetIOState();
    return (state != nullptr) ? state->last_scan_ms : 0;
}

void JWPLC_IOView::setOutputs(uint8_t bits) const
{
    JWPLC_writeOutputs(bits);
}

// Débil: el core precompilado de la v2 no la tiene hasta que se regenere al cierre de la alpha.
extern "C" void jwplcSetMinimumCycle(uint16_t ms) __attribute__((weak));

JWPLC_CycleView JWPLC_Cycle;

void JWPLC_CycleView::setMinimum(uint16_t ms)
{
    if (jwplcSetMinimumCycle != nullptr)
    {
        jwplcSetMinimumCycle(ms);
        _minimumMs = ms;
    }
}

uint16_t JWPLC_CycleView::minimum() const
{
    return _minimumMs;
}

void JWPLC_IOView::setInputFilter(uint8_t ms) const
{
#if defined(JWPLC_BASIC_V3)
    jwplcSystemSetInputFilter_ms(ms);
#else
    (void)ms;
#endif
}

uint8_t JWPLC_IOView::inputFilter() const
{
#if defined(JWPLC_BASIC_V3)
    return jwplcSystemInputFilter_ms();
#else
    return 0;
#endif
}

bool JWPLC_TimeView::present() const
{
    const JWPLC_RTCState *state = jwplcGetRTCState();
    return state != nullptr && state->present;
}

bool JWPLC_TimeView::valid() const
{
    const JWPLC_RTCState *state = jwplcGetRTCState();
    return state != nullptr && state->valid;
}

bool JWPLC_TimeView::lostPower() const
{
    const JWPLC_RTCState *state = jwplcGetRTCState();
    return state != nullptr && state->lost_power;
}

uint8_t JWPLC_TimeView::second() const
{
    const JWPLC_RTCState *state = jwplcGetRTCState();
    return (state != nullptr) ? state->second : 0;
}

uint8_t JWPLC_TimeView::minute() const
{
    const JWPLC_RTCState *state = jwplcGetRTCState();
    return (state != nullptr) ? state->minute : 0;
}

uint8_t JWPLC_TimeView::hour() const
{
    const JWPLC_RTCState *state = jwplcGetRTCState();
    return (state != nullptr) ? state->hour : 0;
}

uint8_t JWPLC_TimeView::day() const
{
    const JWPLC_RTCState *state = jwplcGetRTCState();
    return (state != nullptr) ? state->day : 0;
}

uint8_t JWPLC_TimeView::month() const
{
    const JWPLC_RTCState *state = jwplcGetRTCState();
    return (state != nullptr) ? state->month : 0;
}

uint16_t JWPLC_TimeView::year() const
{
    const JWPLC_RTCState *state = jwplcGetRTCState();
    return (state != nullptr) ? state->year : 0;
}

uint8_t JWPLC_TimeView::dayOfWeek() const
{
    const JWPLC_RTCState *state = jwplcGetRTCState();
    return (state != nullptr) ? state->day_of_week : 0;
}

uint32_t JWPLC_TimeView::lastUpdateMs() const
{
    const JWPLC_RTCState *state = jwplcGetRTCState();
    return (state != nullptr) ? state->last_update_ms : 0;
}