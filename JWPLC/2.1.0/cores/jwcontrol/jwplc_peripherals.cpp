#include <Arduino.h>
#include "esp32-hal-gpio.h"
#include "rom/ets_sys.h"
#include "jwplc_hardware_config.h"

extern "C"
{
#include "jwplc_peripherals.h"
#include "peripheral-tca6424a.h"
#include "jwplc_i2c_bridge.h"
#include "jwplc_spi_bus.h"
}

// Esta unidad se compila por FQBN en JWPLC Basic Core.
// El archive Ethernet es unico y contiene un default weak habilitado para
// JWPLC Basic; la implementacion strong en Basic Core impide todo acceso W5500.
// Nunca se exige configuracion ni cambio de pines desde el sketch.
#if !JWPLC_HAS_ETHERNET
extern "C" bool jwplcEthernetProfileAvailable(void)
{
    return false;
}
#endif

extern "C" void ARDUINO_ISR_ATTR __pinMode(uint8_t pin, uint8_t mode);
extern "C" void ARDUINO_ISR_ATTR __digitalWrite(uint8_t pin, uint8_t val);
extern "C" int ARDUINO_ISR_ATTR __digitalRead(uint8_t pin);
extern "C" void __attachInterruptArg(uint8_t pin, void (*handler)(void *), void *arg, int mode);
// Leer una entrada, un botón o una AI desde loop()/loop1() cuenta para el vigilante como «esperando» (v3,
// main.cpp): un while que espera un sensor sin delay() es normal en Arduino y no debe reiniciar el equipo.
extern "C" void jwplcLoopYieldHook(void);
extern "C" uint32_t jwplcDisplayDesiredPeriod_ms(void);

static JWPLC_IOState g_ioState = {};
static JWPLC_RTCState g_rtcState = {};

static bool g_displayInitialized = false;
static uint32_t g_lastDisplayBeginAttemptMs = 0;

static constexpr uint32_t JWPLC_DISPLAY_REFRESH_FALLBACK_PERIOD_MS = 1000u;
static constexpr uint32_t JWPLC_DISPLAY_REFRESH_MIN_PERIOD_MS = 20u;
static constexpr uint32_t JWPLC_DISPLAY_REFRESH_MAX_PERIOD_MS = 60000u;

static inline uint32_t jwplc_clampDisplayRefreshPeriodMs(uint32_t periodMs)
{
    if (periodMs == 0u)
    {
        return JWPLC_DISPLAY_REFRESH_FALLBACK_PERIOD_MS;
    }

    if (periodMs < JWPLC_DISPLAY_REFRESH_MIN_PERIOD_MS)
    {
        return JWPLC_DISPLAY_REFRESH_MIN_PERIOD_MS;
    }

    if (periodMs > JWPLC_DISPLAY_REFRESH_MAX_PERIOD_MS)
    {
        return JWPLC_DISPLAY_REFRESH_MAX_PERIOD_MS;
    }

    return periodMs;
}

static inline bool jwplc_isExpanderPin(uint16_t pin)
{
    return (pin & 0xFF00u) == 0x2200u;
}

// EN_IO (GPIO27 en el JWPLC Basic) habilita las senales del TCA6424A hacia los
// reles. Lo maneja solo el core (gpio_set_level en peripherals_init.cpp): si el
// sketch lo reconfigura o lo pone en 0, los reles dejan de responder sin aviso.
static inline bool jwplc_isEnablePin(uint16_t pin)
{
#if defined(JWPLC_BASIC)
    return pin == (uint16_t)EN_IO;
#else
    (void)pin;
    return false;
#endif
}

static bool g_warnPinModeDir = false;
static bool g_warnWriteInput = false;

// Un aviso por tipo de error: el loop() puede repetir la llamada miles de veces.
static void jwplc_warnOnce(bool *flag, const char *fmt, unsigned value)
{
    if (*flag)
    {
        return;
    }
    *flag = true;
    ets_printf(fmt, value);
}

static void jwplc_warnEnablePin(const char *fn)
{
#if defined(JWPLC_BASIC)
    static bool warned = false;
    if (!warned)
    {
        warned = true;
        ets_printf("\r\n[JWPLC] %s(%d) ignorado: GPIO%d es EN_IO (habilita los reles) y lo"
                       " maneja el core.\r\n",
                       fn, (int)EN_IO, (int)EN_IO);
    }
#else
    (void)fn;
#endif
}

#if defined(JWPLC_BASIC_V3)
// =====================================================
// Pines internos de la v3 (A22-15, jwplc_pin_guard.h)
// =====================================================
extern "C" bool jwplcPinReject(int pin, const char *fn)
{
    static volatile uint64_t avisados = 0;
    const uint64_t bit = 1ULL << (pin & 63);
    if ((avisados & bit) == 0)
    {
        avisados |= bit;
        ets_printf("\r\n[JWPLC] %s ignorado: el GPIO%d es interno de la placa. Use I0_x, Q0_x o AI0_x.\r\n", fn, pin);
    }
    return false;
}

// El sketch no toma interrupciones de GPIO: estas reemplazan a los alias débiles de esp32-hal-gpio.c. El package llama a
// __attachInterrupt()/__attachInterruptArg()/__detachInterrupt().
extern "C" void attachInterrupt(uint8_t pin, void (*)(void), int)
{
    jwplcPinReject(pin, "attachInterrupt()");
}

extern "C" void attachInterruptArg(uint8_t pin, void (*)(void *), void *, int)
{
    jwplcPinReject(pin, "attachInterruptArg()");
}

extern "C" void detachInterrupt(uint8_t pin)
{
    jwplcPinReject(pin, "detachInterrupt()");
}

extern "C" bool jwplcBusPinAllowed(int pin, peripheral_bus_type_t type, int num, const char *fn)
{
    if (pin < 0)
        return true;
    bool ok = false;
    switch (type)
    {
    case ESP32_BUS_TYPE_INIT:
    case ESP32_BUS_TYPE_GPIO: // quién lo pide se filtra en Arduino.h
        ok = true;
        break;
    case ESP32_BUS_TYPE_UART_RX: // UART2 = RS-485; UART0/UART1 = JW-Bus
        ok = pin == (num == 2 ? JWPLC_RS485_RX_PIN : JWPLC_JWBUS_RX_PIN);
        break;
    case ESP32_BUS_TYPE_UART_TX:
        ok = pin == (num == 2 ? JWPLC_RS485_TX_PIN : JWPLC_JWBUS_TX_PIN);
        break;
    case ESP32_BUS_TYPE_LEDC:
        ok = pin == JWPLC_TFT_BL || pin == JWPLC_BUZZER_PIN;
        break;
    case ESP32_BUS_TYPE_I2C_MASTER_SDA:
        ok = pin == JWPLC_I2C_SDA_PIN;
        break;
    case ESP32_BUS_TYPE_I2C_MASTER_SCL:
        ok = pin == JWPLC_I2C_SCL_PIN;
        break;
    case ESP32_BUS_TYPE_SPI_MASTER_SCK: // SPI 0 (FSPI) = W5500; SPI 1 (HSPI) = TFT y FRAM
        ok = pin == (num == 0 ? JWPLC_SPI_SCK : JWPLC_PANEL_SPI_SCK);
        break;
    case ESP32_BUS_TYPE_SPI_MASTER_MISO:
        ok = pin == (num == 0 ? JWPLC_SPI_MISO : JWPLC_PANEL_SPI_MISO);
        break;
    case ESP32_BUS_TYPE_SPI_MASTER_MOSI:
        ok = pin == (num == 0 ? JWPLC_SPI_MOSI : JWPLC_PANEL_SPI_MOSI);
        break;
    case ESP32_BUS_TYPE_SPI_MASTER_SS:
        ok = num == 0 ? pin == JWPLC_ETH_CS : (pin == JWPLC_TFT_CS || pin == JWPLC_FRAM_CS);
        break;
    case ESP32_BUS_TYPE_SDMMC_CLK:
        ok = pin == 16;
        break;
    case ESP32_BUS_TYPE_SDMMC_CMD:
        ok = pin == 17;
        break;
    case ESP32_BUS_TYPE_SDMMC_D0:
        ok = pin == 18;
        break;
#if SOC_USB_SERIAL_JTAG_SUPPORTED || SOC_USB_OTG_SUPPORTED // como en esp32-hal-periman.h
    case ESP32_BUS_TYPE_USB_DM:
        ok = pin == 19;
        break;
    case ESP32_BUS_TYPE_USB_DP:
        ok = pin == 20;
        break;
#endif
    default: // ADC, táctil, RMT, I2S, sigma-delta, I2C esclavo, CTS/RTS...: ningún pin de la placa
        break;
    }
    return ok || jwplcPinReject(pin, fn);
}
#endif

static inline uint8_t jwplc_virtualChannel(uint16_t pin)
{
    return (uint8_t)(pin & 0x00FFu);
}

static inline uint8_t jwplc_reverseBits8(uint8_t x)
{
    x = (uint8_t)(((x & 0xF0u) >> 4) | ((x & 0x0Fu) << 4));
    x = (uint8_t)(((x & 0xCCu) >> 2) | ((x & 0x33u) << 2));
    x = (uint8_t)(((x & 0xAAu) >> 1) | ((x & 0x55u) << 1));
    return x;
}

static inline bool jwplc_isInputChannel(uint8_t channel)
{
    return channel <= 7;
}

static inline bool jwplc_isOutputBank1Channel(uint8_t channel)
{
    return (channel >= 8) && (channel <= 15);
}

static inline bool jwplc_isOutputBank2Channel(uint8_t channel)
{
    return (channel >= 16) && (channel <= 23);
}

static inline bool jwplc_isI0Block(const uint16_t *pins, uint8_t count)
{
    if (pins == nullptr || count != 8)
    {
        return false;
    }

    for (uint8_t i = 0; i < 8; i++)
    {
        if (pins[i] != (uint16_t)(0x2207u - i))
        {
            return false;
        }
    }

    return true;
}

static inline bool jwplc_isQ0Block(const uint16_t *pins, uint8_t count)
{
    if (pins == nullptr || count != 8)
    {
        return false;
    }

    for (uint8_t i = 0; i < 8; i++)
    {
        if (pins[i] != (uint16_t)(0x2208u + i))
        {
            return false;
        }
    }

    return true;
}

static inline uint8_t jwplc_clampBlockCount(uint8_t count)
{
    return (count > 8) ? 8 : count;
}

// Hooks débiles por defecto
bool jwplcDisplayBeginCallback(void) __attribute__((weak));
bool jwplcDisplayBeginCallback(void)
{
    return false;
}

void jwplcDisplayFirstFrameCallback(const JWPLC_IOState *io, const JWPLC_RTCState *rtc) __attribute__((weak));
void jwplcDisplayFirstFrameCallback(const JWPLC_IOState *io, const JWPLC_RTCState *rtc)
{
    (void)io;
    (void)rtc;
}

void jwplcDisplayRefreshCallback(const JWPLC_IOState *io, const JWPLC_RTCState *rtc) __attribute__((weak));
void jwplcDisplayRefreshCallback(const JWPLC_IOState *io, const JWPLC_RTCState *rtc)
{
    (void)io;
    (void)rtc;
}

bool jwplcRTCBeginCallback(void) __attribute__((weak));
bool jwplcRTCBeginCallback(void)
{
    return false;
}

bool jwplcRTCReadCallback(JWPLC_RTCState *rtc) __attribute__((weak));
bool jwplcRTCReadCallback(JWPLC_RTCState *rtc)
{
    (void)rtc;
    return false;
}

bool jwplcFRAMBeginCallback(void) __attribute__((weak));
bool jwplcFRAMBeginCallback(void)
{
    return false;
}

bool jwplcSDBeginCallback(void) __attribute__((weak));
bool jwplcSDBeginCallback(void)
{
    return false;
}

bool jwplcButtonsBeginCallback(void) __attribute__((weak));
bool jwplcButtonsBeginCallback(void)
{
    return false;
}

void jwplcEthernetTickCallback(void) __attribute__((weak));
void jwplcEthernetTickCallback(void)
{
}

#if JWPLC_HAS_SD
void jwplcDataLogTickCallback(void) __attribute__((weak));
void jwplcDataLogTickCallback(void)
{
}
#endif

const JWPLC_IOState *jwplcGetIOState(void)
{
    return &g_ioState;
}

const JWPLC_RTCState *jwplcGetRTCState(void)
{
    return &g_rtcState;
}

void jwplcSystemMarkDisplayDirty(void)
{
    g_ioState.display_dirty = true;
}

void jwplcSystemForceDisplayRefresh(void)
{
    g_ioState.display_dirty = true;
    g_ioState.last_display_refresh_ms = 0;
}

bool jwplcSystemConsumeDisplayDirty(void)
{
    bool dirty = g_ioState.display_dirty;
    g_ioState.display_dirty = false;
    return dirty;
}

void jwplcSystemInitState(void)
{
    g_ioState.di_raw_bank0 = 0;
    g_ioState.di_logical_bank0 = 0;
    g_ioState.do_bank1 = 0;
    g_ioState.do_bank2 = 0;
    // El snapshot existe desde este punto, pero las E/S todavia no estan
    // listas hasta que initPeripherals() complete I2C/TCA y habilite EN_IO.
    g_ioState.initialized = false;
    g_ioState.display_dirty = true;
    g_ioState.last_scan_ms = millis();
    g_ioState.last_display_refresh_ms = 0;

    g_rtcState.present = false;
    g_rtcState.valid = false;
    g_rtcState.lost_power = false;
    g_rtcState.status = 0xFF;
    g_rtcState.day_of_week = 0;
    g_rtcState.second = 0;
    g_rtcState.minute = 0;
    g_rtcState.hour = 0;
    g_rtcState.day = 0;
    g_rtcState.month = 0;
    g_rtcState.year = 0;
    g_rtcState.last_update_ms = 0;

    g_displayInitialized = false;
    g_lastDisplayBeginAttemptMs = 0;
}

void jwplcSystemSetIOReady(bool ready)
{
    g_ioState.initialized = ready;
}

void jwplcSystemSetOutputShadow(uint8_t bank1, uint8_t bank2)
{
    if (jwplcI2C_transactionBegin() != 0)
    {
        return;
    }

    if ((g_ioState.do_bank1 != bank1) || (g_ioState.do_bank2 != bank2))
    {
        g_ioState.do_bank1 = bank1;
        g_ioState.do_bank2 = bank2;
        jwplcSystemMarkDisplayDirty();
    }

    jwplcI2C_transactionEnd();
}

void jwplcSystemClearOutputShadow(void)
{
    jwplcSystemSetOutputShadow(0, 0);
}

uint8_t JWPLC_readInputs(void)
{
    return g_ioState.di_logical_bank0;
}

uint8_t JWPLC_readOutputs(void)
{
    return g_ioState.do_bank1;
}

void JWPLC_writeOutputs(uint8_t bitmap)
{
    if (jwplcI2C_transactionBegin() != 0)
    {
        return;
    }

    if (TCA6424A_writeBank(TCA6424A_DEFAULT_ADDRESS, 1, bitmap))
    {
        jwplcSystemSetOutputShadow(bitmap, g_ioState.do_bank2);
    }

    jwplcI2C_transactionEnd();
}

uint8_t jwplc_digitalReadBlock(const uint16_t *pins, uint8_t count)
{
    jwplcLoopYieldHook();
    if (pins == nullptr || count == 0)
    {
        return 0;
    }

    if (jwplc_isI0Block(pins, count))
    {
        return JWPLC_readInputs();
    }

    if (jwplc_isQ0Block(pins, count))
    {
        return JWPLC_readOutputs();
    }

    uint8_t bitmap = 0;
    uint8_t safeCount = jwplc_clampBlockCount(count);

    for (uint8_t i = 0; i < safeCount; i++)
    {
#if defined(JWPLC_BASIC_V3)
        if (pins[i] < JWPLC_GPIO_COUNT && !jwplcPinReject(pins[i], "digitalReadBlock()"))
            continue;
#endif
        if (jwplc_digitalRead(pins[i]) == HIGH)
        {
            bitmap |= (uint8_t)(1u << i);
        }
    }

    return bitmap;
}

void jwplc_digitalWriteBlock(const uint16_t *pins, uint8_t count, uint8_t bitmap)
{
    if (pins == nullptr || count == 0)
    {
        return;
    }

    if (jwplc_isQ0Block(pins, count))
    {
        JWPLC_writeOutputs(bitmap);
        return;
    }

    uint8_t safeCount = jwplc_clampBlockCount(count);

    for (uint8_t i = 0; i < safeCount; i++)
    {
#if defined(JWPLC_BASIC_V3)
        if (pins[i] < JWPLC_GPIO_COUNT && !jwplcPinReject(pins[i], "digitalWriteBlock()"))
            continue;
#endif
        jwplc_digitalWrite(pins[i], (bitmap & (uint8_t)(1u << i)) ? HIGH : LOW);
    }
}

#if defined(JWPLC_BASIC_V3)
// =====================================================
// Entradas por interrupcion (v3)
// =====================================================
// TCA-INT baja a los pocos microsegundos de cambiar una entrada y vuelve a subir al leer el puerto. No dice cual
// cambio: hay que leer el banco por I2C, y eso no se puede hacer en la ISR. La ISR solo despierta a jwplcDI.
static constexpr uint32_t JWPLC_DI_TASK_STACK = 3072;
static constexpr UBaseType_t JWPLC_DI_TASK_PRIORITY = 5; // sobre jwplcSystemTask y jwplcTFT (2): casi siempre duerme
static constexpr uint8_t JWPLC_DI_MAX_BURST = 8;         // lecturas seguidas antes de ceder el I2C a las salidas

static TaskHandle_t g_diTask = nullptr;
static volatile uint8_t g_diFilterMs = 5;
static uint8_t g_diRaw = 0;           // ultima lectura del banco, sin filtrar
static bool g_diPrimed = false;       // la primera lectura se acepta sin esperar al filtro
static uint32_t g_diChangedUs[8] = {};
static volatile bool g_diSettling = false; // hay un cambio que aun no cumple el filtro

void jwplcSystemSetInputFilter_ms(uint8_t ms)
{
    g_diFilterMs = ms;
}

uint8_t jwplcSystemInputFilter_ms(void)
{
    return g_diFilterMs;
}

// Se llama con el bus I2C tomado: las dos tareas que leen no se mezclan.
static uint8_t jwplc_filterInputs(uint8_t raw)
{
    const uint8_t accepted = g_ioState.di_raw_bank0;
    const uint32_t filterUs = (uint32_t)g_diFilterMs * 1000u;

    if (!g_diPrimed || filterUs == 0)
    {
        g_diPrimed = true;
        g_diRaw = raw;
        g_diSettling = false;
        return raw;
    }

    const uint32_t now = micros();
    const uint8_t moved = raw ^ g_diRaw;
    const uint8_t pending = raw ^ accepted;
    uint8_t result = accepted;
    g_diRaw = raw;

    for (uint8_t bit = 0; bit < 8; bit++)
    {
        const uint8_t mask = (uint8_t)(1u << bit);
        if (moved & mask)
        {
            g_diChangedUs[bit] = now;
        }
        else if ((pending & mask) && (uint32_t)(now - g_diChangedUs[bit]) >= filterUs)
        {
            result ^= mask;
        }
    }

    g_diSettling = (raw != result);
    return result;
}

static void ARDUINO_ISR_ATTR jwplc_onInputInterrupt(void *)
{
    if (g_diTask == nullptr)
    {
        return; // la tarea arranca mas tarde y hace una lectura inicial
    }

    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(g_diTask, &woken);
    if (woken == pdTRUE)
    {
        portYIELD_FROM_ISR();
    }
}

static void jwplc_inputTask(void *)
{
    for (;;)
    {
        // Con un cambio a medio filtrar se revisa cada 1 ms; si no, duerme hasta la siguiente interrupcion.
        (void)ulTaskNotifyTake(pdTRUE, g_diSettling ? 1 : portMAX_DELAY);

        uint8_t burst = 0;
        uint8_t same = 0;
        do
        {
            const uint8_t before = g_diRaw;
            jwplcSystemScanIO();
            same = (g_diRaw == before) ? (uint8_t)(same + 1) : 0;

            if (++burst >= JWPLC_DI_MAX_BURST)
            {
                burst = 0;
                vTaskDelay(1);
            }
            // INT sigue abajo = hubo otro cambio durante la lectura. Si no se ve ninguno (I2C sin respuesta), se deja a la
            // lectura periodica, que al leer vuelve a soltar INT.
        } while (gpio_get_level((gpio_num_t)JWPLC_TCA_INT_PIN) == 0 && same < 3);
    }
}

void jwplcSystemStartInputInterrupt(void)
{
    if (g_diTask != nullptr)
    {
        return;
    }

    if (xTaskCreatePinnedToCore(jwplc_inputTask, "jwplcDI", JWPLC_DI_TASK_STACK, nullptr,
                                JWPLC_DI_TASK_PRIORITY, &g_diTask, ARDUINO_RUNNING_CORE) != pdPASS)
    {
        g_diTask = nullptr; // sin tarea sigue la lectura periodica
        return;
    }

    xTaskNotifyGive(g_diTask); // si INT ya estaba abajo no habria flanco
}

void jwplcSystemPrepareInputInterrupt(void)
{
    // La primera interrupcion de GPIO hace que ESP-IDF la registre desde la tarea ipc1, que tenía 1024 B de pila (hoy 2048, jwplc_ipc_stack.c) y
    // corre con la prioridad de quien llama. Con el I2C, el DMA de la TFT y las tareas del runtime ya activos, un cambio
    // de tarea en ese momento desbordaba la pila («Stack canary watchpoint triggered (ipc1)») y la placa se reiniciaba.
    // Por eso se registra al inicio del arranque, justo despues de un tick y con la prioridad maxima.
    __pinMode(JWPLC_TCA_INT_PIN, INPUT_PULLUP);
    const UBaseType_t priority = uxTaskPriorityGet(nullptr);
    vTaskPrioritySet(nullptr, configMAX_PRIORITIES - 1);
    vTaskDelay(1);
    __attachInterruptArg(JWPLC_TCA_INT_PIN, jwplc_onInputInterrupt, nullptr, FALLING);
    vTaskPrioritySet(nullptr, priority);
}
#endif

void jwplcSystemScanIO(void)
{
#if defined(JWPLC_BASIC_V3)
    // Leer y guardar con el bus tomado: si no, la lectura periodica podria pisar con un dato viejo el de jwplcDI.
    if (jwplcI2C_transactionBegin() != 0)
    {
        return;
    }
#endif
    uint8_t bank0 = 0;

    if (TCA6424A_readBank(TCA6424A_DEFAULT_ADDRESS, 0, &bank0))
    {
#if defined(JWPLC_BASIC_V3)
        bank0 = jwplc_filterInputs(bank0);
#endif
        uint8_t logical = jwplc_reverseBits8(bank0);

        if ((g_ioState.di_raw_bank0 != bank0) || (g_ioState.di_logical_bank0 != logical))
        {
            g_ioState.di_raw_bank0 = bank0;
            g_ioState.di_logical_bank0 = logical;
            jwplcSystemMarkDisplayDirty();
        }

        g_ioState.last_scan_ms = millis();
    }
#if defined(JWPLC_BASIC_V3)
    jwplcI2C_transactionEnd();
#endif
}

void jwplcSystemShowFirstFrame(void)
{
    // jwplcSystemTask todavia espera a que termine setup(): nadie mas lee entradas, reloj ni dibuja la IDLE.
    jwplcSystemScanIO();
    jwplcSystemTickRTC();
    jwplcDisplayFirstFrameCallback(&g_ioState, &g_rtcState);
}

void jwplcSystemTickRTC(void)
{
#if JWPLC_HAS_RTC
    JWPLC_RTCState snapshot = {};
    snapshot.status = 0xFF;

    if (jwplcRTCReadCallback(&snapshot))
    {
        bool changed =
            (g_rtcState.present != snapshot.present) ||
            (g_rtcState.valid != snapshot.valid) ||
            (g_rtcState.lost_power != snapshot.lost_power) ||
            (g_rtcState.status != snapshot.status) ||
            (g_rtcState.day_of_week != snapshot.day_of_week) ||
            (g_rtcState.second != snapshot.second) ||
            (g_rtcState.minute != snapshot.minute) ||
            (g_rtcState.hour != snapshot.hour) ||
            (g_rtcState.day != snapshot.day) ||
            (g_rtcState.month != snapshot.month) ||
            (g_rtcState.year != snapshot.year);

        snapshot.last_update_ms = millis();
        g_rtcState = snapshot;

        if (changed)
        {
            jwplcSystemMarkDisplayDirty();
        }
    }
    else
    {
        bool changed =
            g_rtcState.present ||
            g_rtcState.valid ||
            g_rtcState.lost_power ||
            (g_rtcState.status != 0xFFu) ||
            (g_rtcState.day_of_week != 0u) ||
            (g_rtcState.second != 0u) ||
            (g_rtcState.minute != 0u) ||
            (g_rtcState.hour != 0u) ||
            (g_rtcState.day != 0u) ||
            (g_rtcState.month != 0u) ||
            (g_rtcState.year != 0u);

        g_rtcState.present = false;
        g_rtcState.valid = false;
        g_rtcState.lost_power = false;
        g_rtcState.status = 0xFF;
        g_rtcState.day_of_week = 0;
        g_rtcState.second = 0;
        g_rtcState.minute = 0;
        g_rtcState.hour = 0;
        g_rtcState.day = 0;
        g_rtcState.month = 0;
        g_rtcState.year = 0;
        g_rtcState.last_update_ms = millis();

        if (changed)
        {
            jwplcSystemMarkDisplayDirty();
        }
    }
#else
    bool changed =
        g_rtcState.present ||
        g_rtcState.valid ||
        g_rtcState.lost_power ||
        (g_rtcState.status != 0xFFu) ||
        (g_rtcState.day_of_week != 0u) ||
        (g_rtcState.second != 0u) ||
        (g_rtcState.minute != 0u) ||
        (g_rtcState.hour != 0u) ||
        (g_rtcState.day != 0u) ||
        (g_rtcState.month != 0u) ||
        (g_rtcState.year != 0u);

    g_rtcState.present = false;
    g_rtcState.valid = false;
    g_rtcState.lost_power = false;
    g_rtcState.status = 0xFF;
    g_rtcState.day_of_week = 0;
    g_rtcState.second = 0;
    g_rtcState.minute = 0;
    g_rtcState.hour = 0;
    g_rtcState.day = 0;
    g_rtcState.month = 0;
    g_rtcState.year = 0;
    g_rtcState.last_update_ms = millis();

    if (changed)
    {
        jwplcSystemMarkDisplayDirty();
    }
#endif
}

void jwplcSystemDisplayHook(void)
{
    uint32_t now = millis();

    if (!g_displayInitialized)
    {
        if ((uint32_t)(now - g_lastDisplayBeginAttemptMs) >= 500u)
        {
            g_lastDisplayBeginAttemptMs = now;

            if (jwplcDisplayBeginCallback())
            {
                g_displayInitialized = true;
                jwplcSystemForceDisplayRefresh();
            }
        }
        return;
    }

    bool dirty = jwplcSystemConsumeDisplayDirty();
    uint32_t displayPeriodMs = jwplc_clampDisplayRefreshPeriodMs(jwplcDisplayDesiredPeriod_ms());
    bool periodicRefresh = ((uint32_t)(now - g_ioState.last_display_refresh_ms) >= displayPeriodMs);

    if (!dirty && !periodicRefresh)
    {
        return;
    }

    jwplcDisplayRefreshCallback(&g_ioState, &g_rtcState);
    g_ioState.last_display_refresh_ms = now;
}

void jwplc_pinMode(uint16_t pin, uint8_t mode)
{
    if (jwplc_isExpanderPin(pin))
    {
        // La dirección de cada pin del TCA6424A la fija el core al arrancar
        // (banco 0 = I0_x entradas, banco 1 = Q0_x salidas) y no se cambia desde
        // el sketch: un I0_x como salida empujaría la línea de la entrada y un Q0_x
        // como entrada soltaría el relé. pinMode() en la dirección correcta no
        // hace nada; en la contraria se ignora con un aviso.
        const uint8_t channel = jwplc_virtualChannel(pin);
        const bool wantsOutput = (mode == OUTPUT);
        if ((jwplc_isInputChannel(channel) && wantsOutput) ||
            (!jwplc_isInputChannel(channel) && !wantsOutput))
        {
            jwplc_warnOnce(&g_warnPinModeDir,
                           "\r\n[JWPLC] pinMode(0x%04X) ignorado: I0_x son entradas y Q0_x salidas.\r\n",
                           (unsigned)pin);
        }
        return;
    }

    if (jwplc_isEnablePin(pin))
    {
        jwplc_warnEnablePin("pinMode");
        return;
    }

#if defined(JWPLC_BASIC_V3)
    // AI0_x (0x48xx) y cualquier otro número: al recortarlo a 8 bits caería en un GPIO de la placa (AI0_1 -> GPIO1).
    if (pin >= JWPLC_GPIO_COUNT)
        return;
#endif
    __pinMode((uint8_t)pin, mode);
}

void jwplc_digitalWrite(uint16_t pin, uint8_t val)
{
    if (jwplc_isExpanderPin(pin))
    {
        if (jwplc_isInputChannel(jwplc_virtualChannel(pin)))
        {
            // I0_x es una entrada: escribir su registro de salida no mueve nada
            // hoy, pero deja un valor latente en el TCA. Se ignora con aviso.
            jwplc_warnOnce(&g_warnWriteInput,
                           "\r\n[JWPLC] digitalWrite(0x%04X) ignorado: I0_x es una entrada.\r\n",
                           (unsigned)pin);
            return;
        }

#if defined(JWPLC_RECOVERY_BUILD)
        // La factory mínima no usa el TCA6424A (relés apagados por EN_IO=0):
        // sin esta rama el driver I2C completo queda enlazado.
        return;
#else
        // Protege en una misma región el registro físico y el shadow de
        // JWPLC_IO; el driver TCA usa el mismo mutex recursivo del puente.
        if (jwplcI2C_transactionBegin() != 0)
        {
            return;
        }

        const uint8_t channel = jwplc_virtualChannel(pin);
        const bool high = (val != LOW);

        if (TCA6424A_writePin(TCA6424A_DEFAULT_ADDRESS, channel, high))
        {
            if (jwplc_isOutputBank1Channel(channel))
            {
                const uint8_t bit = (uint8_t)(channel - 8);
                const uint8_t oldVal = g_ioState.do_bank1;

                if (high)
                    g_ioState.do_bank1 |= (uint8_t)(1u << bit);
                else
                    g_ioState.do_bank1 &= (uint8_t)~(1u << bit);

                if (g_ioState.do_bank1 != oldVal)
                {
                    jwplcSystemMarkDisplayDirty();
                }
            }
            else if (jwplc_isOutputBank2Channel(channel))
            {
                const uint8_t bit = (uint8_t)(channel - 16);
                const uint8_t oldVal = g_ioState.do_bank2;

                if (high)
                    g_ioState.do_bank2 |= (uint8_t)(1u << bit);
                else
                    g_ioState.do_bank2 &= (uint8_t)~(1u << bit);

                if (g_ioState.do_bank2 != oldVal)
                {
                    jwplcSystemMarkDisplayDirty();
                }
            }
        }

        jwplcI2C_transactionEnd();
        return;
#endif
    }

    if (jwplc_isEnablePin(pin))
    {
        jwplc_warnEnablePin("digitalWrite");
        return;
    }

#if defined(JWPLC_BASIC_V3)
    if (pin >= JWPLC_GPIO_COUNT)
        return;
#endif
    __digitalWrite((uint8_t)pin, val);
}

int jwplc_digitalRead(uint16_t pin)
{
    if (jwplc_isExpanderPin(pin))
    {
        uint8_t channel = jwplc_virtualChannel(pin);

        if (jwplc_isInputChannel(channel))
        {
            jwplcLoopYieldHook();
            uint8_t logicalBit = (uint8_t)(7u - channel);
            return (g_ioState.di_logical_bank0 & (1u << logicalBit)) ? HIGH : LOW;
        }

        if (jwplc_isOutputBank1Channel(channel))
        {
            uint8_t bit = (uint8_t)(channel - 8);
            return (g_ioState.do_bank1 & (1u << bit)) ? HIGH : LOW;
        }

        if (jwplc_isOutputBank2Channel(channel))
        {
            uint8_t bit = (uint8_t)(channel - 16);
            return (g_ioState.do_bank2 & (1u << bit)) ? HIGH : LOW;
        }

        return LOW;
    }

#if defined(JWPLC_BASIC_V3)
    if (pin >= JWPLC_GPIO_COUNT)
        return LOW;
#endif
    return __digitalRead((uint8_t)pin);
}
