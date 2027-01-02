#include "JWPLC_W5500_SafeAccess.h"
#include "JWPLC_ModbusTCP.h"

#include <string.h>

#include "jwplc_spi_bus.h"
#include "esp_timer.h"

static constexpr uint8_t JWPLC_MODBUS_TCP_LOAD_IDLE_INT = 0U;
static constexpr uint8_t JWPLC_MODBUS_TCP_LOAD_WARM = 1U;
static constexpr uint8_t JWPLC_MODBUS_TCP_LOAD_ACTIVE_POLL = 2U;
static constexpr uint8_t JWPLC_MODBUS_TCP_LOAD_COOLDOWN = 3U;

#if JWPLC_MODBUS_TCP_INT_LOAD_ADAPTIVE
static constexpr uint32_t JWPLC_MODBUS_TCP_LOAD_FAST_GAP_US = 1600U;
static constexpr uint8_t JWPLC_MODBUS_TCP_LOAD_FAST_STREAK = 3U;
static constexpr uint32_t JWPLC_MODBUS_TCP_LOAD_SLOW_GAP_US = 1800U;
static constexpr uint8_t JWPLC_MODBUS_TCP_LOAD_SLOW_STREAK =
    (uint8_t)JWPLC_MODBUS_TCP_ACTIVE_SLOW_STREAK;
static constexpr uint32_t JWPLC_MODBUS_TCP_LOAD_IDLE_EXIT_US = 5000U;
static constexpr uint32_t JWPLC_MODBUS_TCP_LOAD_IDLE_EXIT_MS =
    (JWPLC_MODBUS_TCP_LOAD_IDLE_EXIT_US + 999U) / 1000U;
static constexpr uint32_t JWPLC_MODBUS_TCP_LOAD_ACTIVE_IDLE_EXIT_MS =
    (JWPLC_MODBUS_TCP_ACTIVE_IDLE_EXIT_US + 999U) / 1000U;
#endif

#if JWPLC_MODBUS_TCP_INT_GUIDED_RX
#include <SPI.h>
#include <utility/w5100.h>

static volatile bool g_jwplcModbusTcpIntPending = false;

static void IRAM_ATTR jwplcModbusTcpEthernetIntISR()
{
    g_jwplcModbusTcpIntPending = true;
}

static constexpr uint8_t JWPLC_MODBUS_TCP_INT_MASK =
    SnIR::RECV | SnIR::DISCON | SnIR::TIMEOUT;

// Safety net: INT es la ruta normal, pero un poll acotado evita que una
// interrupción perdida o una condición eléctrica transitoria deje el socket
// sin servicio indefinidamente.
static constexpr uint32_t JWPLC_MODBUS_TCP_INT_FALLBACK_MS = 10U;
#endif

JWPLC_ModbusTCPClass JWPLC_ModbusTCP;

// Las del core: en la v3 attachInterrupt()/detachInterrupt() están cerradas al sketch (A22-15).
extern "C" void __attachInterrupt(uint8_t pin, void (*handler)(void), int mode);
extern "C" void __detachInterrupt(uint8_t pin);

extern "C" void jwplcModbusTCPLoopServiceCallback(void)
{
    JWPLC_ModbusTCP.task();
}

JWPLC_ModbusTCPClass::JWPLC_ModbusTCPClass()
    : _serverEnabled(false),
      _serverListening(false),
      _clientActive(false),
      _unitId(JWPLC_MODBUS_TCP_DEFAULT_UNIT_ID),
      _port(JWPLC_MODBUS_TCP_DEFAULT_PORT),
      _frameTimeoutMs(JWPLC_MODBUS_TCP_FRAME_TIMEOUT_MS),
      _clientIdleTimeoutMs(JWPLC_MODBUS_TCP_CLIENT_IDLE_TIMEOUT_MS),
      _strictUnitId(false),
      _lastRxMs(0),
      _lastListenAttemptMs(0),
      _rxIntConfigured(false),
      _rxIntSocket(MAX_SOCK_NUM),
      _rxIntLastServiceMs(0),
      _rxIntDrainActive(false),
      _rxIntHotPolling(false),
      _rxIntHotUntilUs(0),
      _rxLoadState(JWPLC_MODBUS_TCP_LOAD_IDLE_INT),
      _rxLoadFastStreak(0),
      _rxLoadSlowStreak(0),
      _rxLoadLastFrameUs(0),
      _rxLoadLastFrameMs(0),
      _server(JWPLC_MODBUS_TCP_DEFAULT_PORT),
      _client(),
      _coils(nullptr),
      _coilCount(0),
      _discreteInputs(nullptr),
      _discreteInputCount(0),
      _holdingRegisters(nullptr),
      _holdingCount(0),
      _inputRegisters(nullptr),
      _inputCount(0),
      _rxLength(0),
      _expectedLength(0),
      _serverState(JWPLC_MODBUS_TCP_SERVER_STOPPED),
      _lastError(JWPLC_MODBUS_TCP_OK)
{
    memset(_rxBuffer, 0, sizeof(_rxBuffer));
    memset(_txBuffer, 0, sizeof(_txBuffer));
    memset(&_stats, 0, sizeof(_stats));
    memset(_peerPort, 0, sizeof(_peerPort));
    memset(_peerLastRxMs, 0, sizeof(_peerLastRxMs));
    _peerSocket = MAX_SOCK_NUM;
    _peerMask = 0;
#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
    memset(&_rxLoadProfile, 0, sizeof(_rxLoadProfile));
    _rxLoadProfile.state = _rxLoadState;
#endif
}

bool JWPLC_ModbusTCPClass::beginServer(uint8_t unitId, uint16_t port)
{
    if (port == 0)
    {
        setError(JWPLC_MODBUS_TCP_TRANSPORT_ERROR);
        return false;
    }

    // A14.1 mantiene configuración de una sola vez para no dejar sockets de
    // escucha huérfanos: el backend Ethernet actual todavía no expone stop()
    // de servidor. A14.2 cerrará ese contrato junto al Client cooperativo.
    if (_serverEnabled)
    {
        if (_unitId == unitId && _port == port)
        {
            return true;
        }

        setError(JWPLC_MODBUS_TCP_BUSY);
        return false;
    }

    _unitId = unitId;
    _port = port;
    _server = EthernetServer(_port);
    _serverEnabled = true;
    _serverListening = false;
    _clientActive = false;
    _client = EthernetClient();
    forgetAllPeers();
    _lastListenAttemptMs = 0;
    resetRx();
    resetRxIntSoftware();

    if (JWPLC_Ethernet.isReady())
    {
        ensureServerListening();
    }
    else
    {
        _serverState = JWPLC_MODBUS_TCP_SERVER_WAIT_ETHERNET;
        setError(JWPLC_MODBUS_TCP_ETHERNET_NOT_READY);
    }

    // Copia de trabajo lista antes de la primera petición.
    syncData(true);

    // Motor ASYNC (por defecto): el servidor pasa a su propia tarea.
    if (_motor == ASYNC)
    {
        beginTask();
    }

    // true significa configuración aceptada. La red puede seguir en DHCP y
    // serverReady() permite saber cuándo el socket 502 ya quedó operativo.
    return true;
}

void JWPLC_ModbusTCPClass::task()
{
    // El core llama a task() antes y después de cada loop(): es el borde de la
    // vuelta, donde se sincroniza la copia de trabajo con las variables.
    // En ASYNC el servidor lo atiende su tarea y aquí solo se sincroniza (sin
    // esperar: si el servidor está respondiendo, se sincroniza en el próximo borde).
    if (_taskMode)
    {
        if (syncDue())
        {
            syncData(false);
        }
        return;
    }

    if (syncDue())
    {
        syncData(true);
    }
    serviceOnce();
    if (_scadaWrote)
    {
        syncData(true);
    }
}

bool JWPLC_ModbusTCPClass::syncDue()
{
    // Una escritura del SCADA o un mapa nuevo se sincronizan en el primer borde.
    // Lo que cambia el programa sube a la copia como mucho cada
    // JWPLC_MODBUS_TCP_SYNC_PERIOD_US: con un loop() muy rápido no se copian
    // las tablas miles de veces por segundo (saltarse un borde no rompe la
    // coherencia; solo retrasa un valor nuevo un poco).
    if (_scadaWrote || _layoutDirty)
    {
        return true;
    }
    return (uint32_t)(micros() - _lastSyncUs) >= JWPLC_MODBUS_TCP_SYNC_PERIOD_US;
}

void JWPLC_ModbusTCPClass::serviceOnce()
{
    // El cierre pendiente se atiende incluso si Ethernet deja de READY.
    if (_jwplcDropPending && !serviceDeferredDrop()) return;
    if (!_serverEnabled)
    {
        return;
    }

    if (!JWPLC_Ethernet.isReady())
    {
        // Un reset/reinicio del W5500 invalida los handles de sockets previos.
        // No se llama stop() aquí porque el propio backend Ethernet puede estar
        // reconstruyendo el chip y el mutex SPI pertenece al runtime común.
        if (_clientActive || (bool)_client) {
            dropClient();
            if (_jwplcDropPending) return;
        }
        _serverListening = false;
        _clientActive = false;
        _client = EthernetClient();
        forgetAllPeers(); // los handles de sockets anteriores ya no valen
        resetRx();
        resetRxIntSoftware();
        _serverState = JWPLC_MODBUS_TCP_SERVER_WAIT_ETHERNET;
        setError(JWPLC_MODBUS_TCP_ETHERNET_NOT_READY);
        return;
    }

    ensureServerListening();

    if (!_serverListening)
    {
        return;
    }

    serviceServer();
}

void JWPLC_ModbusTCPClass::poll()
{
    task();
}

// =====================================================
// Modo tarea (alpha.21, opcional)
// =====================================================

static portMUX_TYPE g_jwplcModbusTcpDataMux = portMUX_INITIALIZER_UNLOCKED;

bool JWPLC_ModbusTCPClass::ensureDataMutex()
{
    if (_dataMutex != nullptr)
    {
        return true;
    }

    // Se crea una sola vez aunque dos tareas lleguen a la vez.
    SemaphoreHandle_t created = xSemaphoreCreateRecursiveMutex();
    if (created == nullptr)
    {
        return false;
    }

    bool keep = false;
    portENTER_CRITICAL(&g_jwplcModbusTcpDataMux);
    if (_dataMutex == nullptr)
    {
        _dataMutex = created;
        keep = true;
    }
    portEXIT_CRITICAL(&g_jwplcModbusTcpDataMux);

    if (!keep)
    {
        vSemaphoreDelete(created);
    }
    return true;
}

bool JWPLC_ModbusTCPClass::lockData(uint32_t timeoutMs)
{
    if (!ensureDataMutex())
    {
        return false;
    }

    const TickType_t ticks =
        timeoutMs == 0xFFFFFFFFUL ? portMAX_DELAY : pdMS_TO_TICKS(timeoutMs);
    return xSemaphoreTakeRecursive(_dataMutex, ticks) == pdTRUE;
}

void JWPLC_ModbusTCPClass::unlockData()
{
    if (_dataMutex != nullptr)
    {
        xSemaphoreGiveRecursive(_dataMutex);
    }
}

bool JWPLC_ModbusTCPClass::taskRunning() const
{
    return _taskMode;
}

void JWPLC_ModbusTCPClass::hotTimerCallback(void *arg)
{
    TaskHandle_t handle = static_cast<TaskHandle_t>(arg);
    if (handle != nullptr)
    {
        xTaskNotifyGive(handle);
    }
}

void JWPLC_ModbusTCPClass::taskEntry(void *arg)
{
    static_cast<JWPLC_ModbusTCPClass *>(arg)->taskLoop();
}

bool JWPLC_ModbusTCPClass::beginTask(uint8_t core, uint8_t priority)
{
    if (_taskMode)
    {
        return true;
    }

    // El servidor se configura antes (beginServer) para que la tarea nunca
    // corra a la vez que esa configuración.
    if (!_serverEnabled)
    {
        setError(JWPLC_MODBUS_TCP_NOT_STARTED);
        return false;
    }

    if (!ensureDataMutex())
    {
        setError(JWPLC_MODBUS_TCP_BUSY);
        return false;
    }

    // Las tablas se toman desde ya: así la tarea arranca con el contrato puesto.
    _motor = ASYNC;
    _taskMode = true;

    const BaseType_t pinned =
        core > 1 ? tskNO_AFFINITY : (BaseType_t)core;
    TaskHandle_t handle = nullptr;
    const BaseType_t created = xTaskCreatePinnedToCore(
        taskEntry,
        "jwplc_mbtcp",
        JWPLC_MODBUS_TCP_TASK_STACK,
        this,
        priority,
        &handle,
        pinned);

    if (created != pdPASS)
    {
        _taskMode = false;
        setError(JWPLC_MODBUS_TCP_BUSY);
        return false;
    }

    _taskHandle = handle;
    return true;
}

void JWPLC_ModbusTCPClass::waitPoll(uint32_t us)
{
    esp_timer_handle_t timer = static_cast<esp_timer_handle_t>(_hotTimer);
    if (timer == nullptr)
    {
        vTaskDelay(1);
        return;
    }

    (void)esp_timer_stop(timer); // por si el anterior venció por el tick de respaldo
    if (esp_timer_start_once(timer, us) != ESP_OK)
    {
        vTaskDelay(1);
        return;
    }

    // Respaldo: aunque el temporizador falle, la tarea despierta 2 ticks
    // después del plazo pedido.
    (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(us / 1000UL) + 2);
}

void JWPLC_ModbusTCPClass::taskLoop()
{
    // El temporizador de sondeo rápido notifica a esta tarea.
    esp_timer_create_args_t args = {};
    args.callback = hotTimerCallback;
    args.arg = xTaskGetCurrentTaskHandle();
    args.dispatch_method = ESP_TIMER_TASK;
    args.name = "jwplc_mbtcp_hot";
    esp_timer_handle_t timer = nullptr;
    if (esp_timer_create(&args, &timer) == ESP_OK)
    {
        _hotTimer = timer;
    }

    uint32_t lastFrames = _stats.rxFrames;
    uint32_t lastActivityMs = millis();
    bool hot = false;

    for (;;)
    {
        serviceOnce();

        const uint32_t now = millis();
        const uint32_t frames = _stats.rxFrames;
        if (frames != lastFrames || _rxLength > 0)
        {
            // Trama atendida o a medio llegar: seguir revisando seguido.
            lastFrames = frames;
            lastActivityMs = now;
            hot = true;
        }
        else if (hot &&
                 (uint32_t)(now - lastActivityMs) >= JWPLC_MODBUS_TCP_TASK_HOT_WINDOW_MS)
        {
            hot = false;
        }

        waitPoll(hot ? JWPLC_MODBUS_TCP_TASK_HOT_POLL_US
                     : JWPLC_MODBUS_TCP_TASK_IDLE_POLL_US);
    }
}

bool JWPLC_ModbusTCPClass::serverEnabled() const
{
    return _serverEnabled;
}

bool JWPLC_ModbusTCPClass::serverReady() const
{
    return _serverEnabled && _serverListening && JWPLC_Ethernet.isReady();
}

bool JWPLC_ModbusTCPClass::clientConnected() const
{
    // Con varios clientes, el Server atiende uno por trama y deja los demás en
    // espera sin cerrarlos: hay cliente mientras quede alguna conexión.
    return _clientActive || _peerMask != 0;
}

uint8_t JWPLC_ModbusTCPClass::unitId() const
{
    return _unitId;
}

uint16_t JWPLC_ModbusTCPClass::port() const
{
    return _port;
}

JWPLCModbusTCPServerState JWPLC_ModbusTCPClass::serverState() const
{
    return _serverState;
}

void JWPLC_ModbusTCPClass::setFrameTimeoutMs(uint32_t timeoutMs)
{
    _frameTimeoutMs = timeoutMs == 0 ? 1 : timeoutMs;
}

uint32_t JWPLC_ModbusTCPClass::frameTimeoutMs() const
{
    return _frameTimeoutMs;
}

void JWPLC_ModbusTCPClass::setClientIdleTimeoutMs(uint32_t timeoutMs)
{
    _clientIdleTimeoutMs = timeoutMs;
}

uint32_t JWPLC_ModbusTCPClass::clientIdleTimeoutMs() const
{
    return _clientIdleTimeoutMs;
}

void JWPLC_ModbusTCPClass::setStrictUnitId(bool strict)
{
    _strictUnitId = strict;
}

bool JWPLC_ModbusTCPClass::strictUnitId() const
{
    return _strictUnitId;
}

bool JWPLC_ModbusTCPClass::unitIdAccepted(uint8_t unitId) const
{
    if (unitId == _unitId)
    {
        return true;
    }

    return !_strictUnitId && (unitId == 0x00U || unitId == 0xFFU);
}

void JWPLC_ModbusTCPClass::setCoils(uint8_t *bits, uint16_t count)
{
    _coils = bits;
    _coilCount = bits != nullptr ? count : 0;
    _layoutDirty = true;
}

uint16_t JWPLC_ModbusTCPClass::coilCount() const
{
    return _coilCount;
}

bool JWPLC_ModbusTCPClass::getCoil(uint16_t address, bool &value) const
{
    if (_coils == nullptr || address >= _coilCount)
    {
        return false;
    }

    // Las tablas del sketch solo se tocan desde loop() y desde la sincronización
    // en el borde de loop(): no hace falta candado.
    value = getPackedBit(_coils, address);
    return true;
}

bool JWPLC_ModbusTCPClass::setCoil(uint16_t address, bool value)
{
    if (_coils == nullptr || address >= _coilCount)
    {
        return false;
    }

    setPackedBit(_coils, address, value);
    return true;
}

void JWPLC_ModbusTCPClass::setDiscreteInputs(const uint8_t *bits, uint16_t count)
{
    _discreteInputs = bits;
    _discreteInputCount = bits != nullptr ? count : 0;
    _layoutDirty = true;
}

uint16_t JWPLC_ModbusTCPClass::discreteInputCount() const
{
    return _discreteInputCount;
}

bool JWPLC_ModbusTCPClass::getDiscreteInput(uint16_t address, bool &value) const
{
    if (_discreteInputs == nullptr || address >= _discreteInputCount)
    {
        return false;
    }

    value = getPackedBit(_discreteInputs, address);
    return true;
}

void JWPLC_ModbusTCPClass::setHoldingRegisters(uint16_t *registers, uint16_t count)
{
    _holdingRegisters = registers;
    _holdingCount = registers != nullptr ? count : 0;
    _layoutDirty = true;
}

uint16_t JWPLC_ModbusTCPClass::holdingRegisterCount() const
{
    return _holdingCount;
}

bool JWPLC_ModbusTCPClass::getHoldingRegister(uint16_t address, uint16_t &value) const
{
    if (_holdingRegisters == nullptr || address >= _holdingCount)
    {
        return false;
    }

    value = _holdingRegisters[address];
    return true;
}

bool JWPLC_ModbusTCPClass::setHoldingRegister(uint16_t address, uint16_t value)
{
    if (_holdingRegisters == nullptr || address >= _holdingCount)
    {
        return false;
    }

    _holdingRegisters[address] = value;
    return true;
}

void JWPLC_ModbusTCPClass::setInputRegisters(const uint16_t *registers, uint16_t count)
{
    _inputRegisters = registers;
    _inputCount = registers != nullptr ? count : 0;
    _layoutDirty = true;
}

uint16_t JWPLC_ModbusTCPClass::inputRegisterCount() const
{
    return _inputCount;
}

bool JWPLC_ModbusTCPClass::getInputRegister(uint16_t address, uint16_t &value) const
{
    if (_inputRegisters == nullptr || address >= _inputCount)
    {
        return false;
    }

    value = _inputRegisters[address];
    return true;
}

JWPLCModbusTCPError JWPLC_ModbusTCPClass::lastError() const
{
    return _lastError;
}

const char *JWPLC_ModbusTCPClass::lastErrorString() const
{
    switch (_lastError)
    {
    case JWPLC_MODBUS_TCP_OK:
        return "OK";
    case JWPLC_MODBUS_TCP_NOT_STARTED:
        return "Not started";
    case JWPLC_MODBUS_TCP_ETHERNET_NOT_READY:
        return "Ethernet not ready";
    case JWPLC_MODBUS_TCP_BUS_LOCK_TIMEOUT:
        return "SPI bus lock timeout";
    case JWPLC_MODBUS_TCP_INVALID_MBAP:
        return "Invalid MBAP";
    case JWPLC_MODBUS_TCP_INVALID_LENGTH:
        return "Invalid length";
    case JWPLC_MODBUS_TCP_UNIT_ID_MISMATCH:
        return "Unit ID mismatch";
    case JWPLC_MODBUS_TCP_INVALID_REGISTER_MAP:
        return "Invalid register map";
    case JWPLC_MODBUS_TCP_EXCEPTION:
        return "Modbus exception";
    case JWPLC_MODBUS_TCP_TIMEOUT:
        return "Frame timeout";
    case JWPLC_MODBUS_TCP_TRANSPORT_ERROR:
        return "Transport error";
    case JWPLC_MODBUS_TCP_BUSY:
        return "Busy";
    default:
        return "Unknown error";
    }
}

const JWPLCModbusTCPStats &JWPLC_ModbusTCPClass::stats() const
{
    return _stats;
}

void JWPLC_ModbusTCPClass::resetStats()
{
    memset(&_stats, 0, sizeof(_stats));
}

#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
JWPLCModbusTCPSchedulerProfile JWPLC_ModbusTCPClass::jwplcSchedulerProfile() const
{
    JWPLCModbusTCPSchedulerProfile profile = _rxLoadProfile;
    profile.state = _rxLoadState;
    return profile;
}

void JWPLC_ModbusTCPClass::jwplcSchedulerProfileReset()
{
    memset(&_rxLoadProfile, 0, sizeof(_rxLoadProfile));
    _rxLoadProfile.state = _rxLoadState;
}
#endif

void JWPLC_ModbusTCPClass::printStatus(Print &out) const
{
    out.print("ModbusTCP server: ");
    out.println(serverReady() ? "READY" : (serverEnabled() ? "WAIT" : "STOPPED"));
    out.print("Port: ");
    out.println(_port);
    out.print("Unit ID: ");
    out.println(_unitId);
    out.print("Client: ");
    out.println(_clientActive ? "ACTIVE" : "NONE");
    out.print("Last error: ");
    out.println(lastErrorString());
    out.print("RX/TX: ");
    out.print(_stats.rxFrames);
    out.print('/');
    out.println(_stats.txFrames);
    out.print("OK/EX: ");
    out.print(_stats.requestsOk);
    out.print('/');
    out.println(_stats.exceptionsSent);
    out.print("Task: ");
    out.println(_taskMode ? "ON" : "OFF (loop)");
}

bool JWPLC_ModbusTCPClass::acquireBus(uint32_t timeoutMs)
{
    if (!jwplc_w5500_candidate::enter(timeoutMs))
    {
        _stats.busLockTimeouts++;
        setError(JWPLC_MODBUS_TCP_BUS_LOCK_TIMEOUT);
        return false;
    }

    // enter() deselects on first acquire only.
    return true;
}

void JWPLC_ModbusTCPClass::releaseBus()
{
    jwplc_w5500_candidate::leave();
}

void JWPLC_ModbusTCPClass::setError(JWPLCModbusTCPError error)
{
    _lastError = error;
}

void JWPLC_ModbusTCPClass::clearError()
{
    _lastError = JWPLC_MODBUS_TCP_OK;
}

void JWPLC_ModbusTCPClass::resetRx()
{
    _rxLength = 0;
    _expectedLength = 0;
    _lastRxMs = 0;
}

void JWPLC_ModbusTCPClass::resetRxLoadAdaptiveState()
{
    _rxLoadState = JWPLC_MODBUS_TCP_LOAD_IDLE_INT;
    _rxLoadFastStreak = 0;
    _rxLoadSlowStreak = 0;
    _rxLoadLastFrameUs = 0;
    _rxLoadLastFrameMs = 0;

#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
    _rxLoadProfile.state = _rxLoadState;
#endif
}

void JWPLC_ModbusTCPClass::setRxLoadState(uint8_t state)
{
    if (_rxLoadState == state)
    {
        return;
    }

    _rxLoadState = state;

#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
    _rxLoadProfile.state = state;

    switch (state)
    {
    case JWPLC_MODBUS_TCP_LOAD_WARM:
        _rxLoadProfile.toWarm++;
        break;
    case JWPLC_MODBUS_TCP_LOAD_ACTIVE_POLL:
        _rxLoadProfile.toActivePoll++;
        break;
    case JWPLC_MODBUS_TCP_LOAD_COOLDOWN:
        _rxLoadProfile.toCooldown++;
        break;
    case JWPLC_MODBUS_TCP_LOAD_IDLE_INT:
        _rxLoadProfile.toIdleInt++;
        break;
    default:
        break;
    }
#endif
}

bool JWPLC_ModbusTCPClass::configureRxIntLocked(uint8_t socket)
{
#if !JWPLC_MODBUS_TCP_INT_GUIDED_RX
    (void)socket;
    return false;
#else
    if (socket >= MAX_SOCK_NUM || W5100.getChip() != 55)
    {
        return false;
    }

    if (_rxIntConfigured)
    {
        disableRxIntLocked();
    }

    pinMode(JWPLC_ETH_INT_PIN, INPUT);

    // Instalar primero la ISR. Si la línea ya estuviera LOW, el chequeo
    // posterior de RSR/pin recupera igualmente el estado sin depender de un
    // nuevo flanco.
    g_jwplcModbusTcpIntPending = false;
    __attachInterrupt(
        digitalPinToInterrupt(JWPLC_ETH_INT_PIN),
        jwplcModbusTcpEthernetIntISR,
        FALLING);

    SPI.beginTransaction(SPI_ETHERNET_SETTINGS);

    W5100.writeSnIMR(socket, 0);

    uint8_t simr =
        W5100.readSIMR_W5500();

    W5100.writeSIMR_W5500(
        (uint8_t)(simr & ~(1U << socket)));

    W5100.writeSnIR(
        socket,
        JWPLC_MODBUS_TCP_INT_MASK);

    W5100.writeSnIMR(
        socket,
        JWPLC_MODBUS_TCP_INT_MASK);

    W5100.writeSIMR_W5500(
        (uint8_t)(simr | (1U << socket)));

    uint16_t rsr = 0;
    (void)W5100.readSnRX_RSRStable(
        socket,
        rsr);

    SPI.endTransaction();

    _rxIntConfigured = true;
    _rxIntSocket = socket;
    _rxIntLastServiceMs = millis();
    _rxIntDrainActive = false;
    _rxIntHotPolling = false;
    _rxIntHotUntilUs = 0;
    resetRxLoadAdaptiveState();

    if (rsr > 0 ||
        digitalRead(JWPLC_ETH_INT_PIN) == LOW)
    {
        g_jwplcModbusTcpIntPending = true;
    }

    return true;
#endif
}

void JWPLC_ModbusTCPClass::disableRxIntLocked()
{
#if JWPLC_MODBUS_TCP_INT_GUIDED_RX
    if (!_rxIntConfigured)
    {
        return;
    }

    if (_rxIntSocket < MAX_SOCK_NUM &&
        W5100.getChip() == 55)
    {
        SPI.beginTransaction(SPI_ETHERNET_SETTINGS);

        W5100.writeSnIMR(
            _rxIntSocket,
            0);

        const uint8_t simr =
            W5100.readSIMR_W5500();

        W5100.writeSIMR_W5500(
            (uint8_t)(
                simr &
                ~(1U << _rxIntSocket)));

        W5100.writeSnIR(
            _rxIntSocket,
            JWPLC_MODBUS_TCP_INT_MASK);

        SPI.endTransaction();
    }

    __detachInterrupt(
        digitalPinToInterrupt(JWPLC_ETH_INT_PIN));

    _rxIntConfigured = false;
    _rxIntSocket = MAX_SOCK_NUM;
    _rxIntLastServiceMs = 0;
    _rxIntDrainActive = false;
    _rxIntHotPolling = false;
    _rxIntHotUntilUs = 0;
    resetRxLoadAdaptiveState();
    g_jwplcModbusTcpIntPending = false;
#endif
}

void JWPLC_ModbusTCPClass::resetRxIntSoftware()
{
#if JWPLC_MODBUS_TCP_INT_GUIDED_RX
    if (_rxIntConfigured)
    {
        __detachInterrupt(
            digitalPinToInterrupt(JWPLC_ETH_INT_PIN));
    }

    g_jwplcModbusTcpIntPending = false;
#endif

    _rxIntConfigured = false;
    _rxIntSocket = MAX_SOCK_NUM;
    _rxIntLastServiceMs = 0;
    _rxIntDrainActive = false;
    _rxIntHotPolling = false;
    _rxIntHotUntilUs = 0;
    resetRxLoadAdaptiveState();
}

bool JWPLC_ModbusTCPClass::shouldServiceRxInt(uint32_t nowMs)
{
#if !JWPLC_MODBUS_TCP_INT_GUIDED_RX
    (void)nowMs;
    return true;
#else
    if (!_rxIntConfigured ||
        _rxIntSocket >= MAX_SOCK_NUM)
    {
        return true;
    }

#if JWPLC_MODBUS_TCP_INT_RSR_DRAIN
    if (_rxIntDrainActive)
    {
        _rxIntLastServiceMs = nowMs;
        return true;
    }
#endif

#if JWPLC_MODBUS_TCP_INT_LOAD_ADAPTIVE
    // D3-B-R1: el hot path ya recibe nowMs desde serviceServer(). Evitar
    // micros() en cada pasada ACTIVE_POLL; los gaps rápidos/lentos siguen
    // midiéndose en noteRxIntFrameActivity(), una vez por ADU completa.
    const uint32_t idleExitMs =
        (_rxLoadState == JWPLC_MODBUS_TCP_LOAD_ACTIVE_POLL)
            ? JWPLC_MODBUS_TCP_LOAD_ACTIVE_IDLE_EXIT_MS
            : JWPLC_MODBUS_TCP_LOAD_IDLE_EXIT_MS;

    if (_rxLoadState != JWPLC_MODBUS_TCP_LOAD_IDLE_INT &&
        _rxLoadLastFrameUs != 0 &&
        (uint32_t)(nowMs - _rxLoadLastFrameMs) >= idleExitMs)
    {
#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
        if (_rxLoadState == JWPLC_MODBUS_TCP_LOAD_ACTIVE_POLL)
        {
            _rxLoadProfile.activeIdleExits++;
        }
        else
        {
            _rxLoadProfile.nonActiveIdleExits++;
        }
#endif

        _rxLoadFastStreak = 0;
        _rxLoadSlowStreak = 0;
        setRxLoadState(JWPLC_MODBUS_TCP_LOAD_IDLE_INT);

        // El fallback es una red de seguridad, no parte del selector de carga.
        // Al entrar deliberadamente en IDLE_INT, su fase debe comenzar aquí y
        // no desde el último servicio RX. Evita que FALLBACK=10 ms se alinee
        // con una carga periódica de 100 req/s (también 10 ms).
        _rxIntLastServiceMs = nowMs;

#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
        _rxLoadProfile.idleFallbackRealigns++;
#endif
    }

    if (_rxLoadState == JWPLC_MODBUS_TCP_LOAD_ACTIVE_POLL)
    {
        _rxIntLastServiceMs = nowMs;
#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
        _rxLoadProfile.activePollPasses++;
#endif
        return true;
    }
#endif

#if JWPLC_MODBUS_TCP_INT_HOT_POLL_US > 0
    if (_rxIntHotPolling)
    {
        const uint32_t nowUs = micros();
        const int32_t remainingUs =
            (int32_t)(_rxIntHotUntilUs - nowUs);

        if (remainingUs > 0)
        {
            _rxIntLastServiceMs = nowMs;
            return true;
        }

        _rxIntHotPolling = false;
        g_jwplcModbusTcpIntPending = true;
    }
#endif

    if (g_jwplcModbusTcpIntPending ||
        digitalRead(JWPLC_ETH_INT_PIN) == LOW)
    {
        _rxIntLastServiceMs = nowMs;
#if JWPLC_MODBUS_TCP_INT_RSR_DRAIN
        _rxIntDrainActive = true;
#endif
        return true;
    }

    if ((uint32_t)(
            nowMs -
            _rxIntLastServiceMs) >=
        JWPLC_MODBUS_TCP_INT_FALLBACK_MS)
    {
        _rxIntLastServiceMs = nowMs;
#if JWPLC_MODBUS_TCP_INT_RSR_DRAIN
        _rxIntDrainActive = true;
#endif
#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
        _rxLoadProfile.fallbackPasses++;
#endif
        return true;
    }

    return false;
#endif
}

void JWPLC_ModbusTCPClass::ackRxIntLocked()
{
#if JWPLC_MODBUS_TCP_INT_GUIDED_RX
    if (!_rxIntConfigured ||
        _rxIntSocket >= MAX_SOCK_NUM ||
        W5100.getChip() != 55)
    {
        return;
    }

    // G3B-D1: reconocer RECV al inicio de la pasada, antes de drenar RX.
    // Así, cualquier RECV que llegue durante el servicio vuelve a generar
    // estado pendiente sin necesitar readSnIR()+readSnRX_RSRStable() al final.
    // DISCON/TIMEOUT NO se limpian aquí: deben mantener INTn activo para que
    // el lifecycle normal los observe en la siguiente pasada.
    g_jwplcModbusTcpIntPending = false;

    SPI.beginTransaction(SPI_ETHERNET_SETTINGS);
    W5100.writeSnIR(
        _rxIntSocket,
        SnIR::RECV);
    SPI.endTransaction();
#endif
}

void JWPLC_ModbusTCPClass::finishRxIntRsrDrainLocked()
{
#if JWPLC_MODBUS_TCP_INT_GUIDED_RX && JWPLC_MODBUS_TCP_INT_RSR_DRAIN
    if (!_rxIntConfigured ||
        _rxIntSocket >= MAX_SOCK_NUM)
    {
        _rxIntDrainActive = false;
        return;
    }

    // RX se observó vacío antes de entrar aquí. Reconocer RECV recién ahora.
    // ackRxIntLocked() limpia el flag software antes del W5500 write; una ISR
    // posterior vuelve a levantarlo y no se pierde.
    ackRxIntLocked();

    // Cerrar la carrera: si llegaron bytes justo antes/durante el ACK, RECV
    // pudo quedar solapado. Sn_RX_RSR es la verdad para decidir si seguimos
    // drenando, tal como recomienda WIZnet para hosts que no procesan cada
    // evento RECV individualmente.
    const int postAckAvailable = _client.available();
    const bool intStillPending =
        g_jwplcModbusTcpIntPending ||
        digitalRead(JWPLC_ETH_INT_PIN) == LOW;

    if (postAckAvailable > 0 || intStillPending)
    {
        _rxIntDrainActive = true;
        g_jwplcModbusTcpIntPending = true;
        return;
    }

    // No escribir el flag software aquí: si una ISR ocurre después del check
    // anterior, debe conservarse para la siguiente pasada.
    _rxIntDrainActive = false;
#else
    // El helper sólo se usa por E1.
#endif
}

void JWPLC_ModbusTCPClass::noteRxIntChunkActivity()
{
#if JWPLC_MODBUS_TCP_INT_GUIDED_RX && JWPLC_MODBUS_TCP_INT_HOT_POLL_US > 0
    _rxIntHotPolling = true;
    _rxIntHotUntilUs =
        micros() +
        (uint32_t)JWPLC_MODBUS_TCP_INT_HOT_POLL_US;

    g_jwplcModbusTcpIntPending = false;
#endif
}

void JWPLC_ModbusTCPClass::noteRxIntFrameActivity(uint32_t nowMs)
{
#if JWPLC_MODBUS_TCP_INT_GUIDED_RX && JWPLC_MODBUS_TCP_INT_LOAD_ADAPTIVE
    const uint32_t nowUs = micros();
    uint32_t gapUs = 0;

    if (_rxLoadLastFrameUs != 0)
    {
        gapUs = (uint32_t)(nowUs - _rxLoadLastFrameUs);
    }

    _rxLoadLastFrameUs = nowUs;
    _rxLoadLastFrameMs = nowMs;

#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
    _rxLoadProfile.completeFrames++;
    _rxLoadProfile.lastFrameGapUs = gapUs;
#endif

    if (_rxLoadState == JWPLC_MODBUS_TCP_LOAD_IDLE_INT)
    {
        _rxLoadFastStreak = 0;
        _rxLoadSlowStreak = 0;
        setRxLoadState(JWPLC_MODBUS_TCP_LOAD_WARM);
        return;
    }

    if (gapUs == 0)
    {
        return;
    }

    if (_rxLoadState == JWPLC_MODBUS_TCP_LOAD_ACTIVE_POLL)
    {
        if (gapUs >= JWPLC_MODBUS_TCP_LOAD_SLOW_GAP_US)
        {
            if (_rxLoadSlowStreak < 0xFFU)
            {
                _rxLoadSlowStreak++;
            }

            if (_rxLoadSlowStreak >= JWPLC_MODBUS_TCP_LOAD_SLOW_STREAK)
            {
                _rxLoadSlowStreak = 0;
                _rxLoadFastStreak = 0;
                setRxLoadState(JWPLC_MODBUS_TCP_LOAD_COOLDOWN);
            }
        }
        else
        {
            _rxLoadSlowStreak = 0;
        }

        return;
    }

    if (gapUs <= JWPLC_MODBUS_TCP_LOAD_FAST_GAP_US)
    {
        _rxLoadSlowStreak = 0;

        if (_rxLoadFastStreak < 0xFFU)
        {
            _rxLoadFastStreak++;
        }

        if (_rxLoadFastStreak >= JWPLC_MODBUS_TCP_LOAD_FAST_STREAK)
        {
            _rxLoadFastStreak = 0;
            setRxLoadState(JWPLC_MODBUS_TCP_LOAD_ACTIVE_POLL);
        }

        return;
    }

    _rxLoadFastStreak = 0;

    if (gapUs >= JWPLC_MODBUS_TCP_LOAD_SLOW_GAP_US)
    {
        _rxLoadSlowStreak = 0;
    }
#else
    (void)nowMs;
#endif
}

void JWPLC_ModbusTCPClass::finishRxIntService(bool rxDataKnownPending)
{
#if JWPLC_MODBUS_TCP_INT_GUIDED_RX
    if (!_rxIntConfigured)
    {
        return;
    }

#if JWPLC_MODBUS_TCP_INT_RSR_DRAIN
    // Una pasada con datos mantiene el drain activo aunque el snapshot local
    // haya llegado a cero. La siguiente pasada confirma RX vacío y recién allí
    // reconoce RECV, evitando depender de un evento por cada DATA packet.
    (void)rxDataKnownPending;
    _rxIntDrainActive = true;
    return;
#endif

#if JWPLC_MODBUS_TCP_INT_HOT_POLL_US > 0
    if (_rxIntHotPolling)
    {
        return;
    }
#endif

    if (rxDataKnownPending ||
        digitalRead(JWPLC_ETH_INT_PIN) == LOW)
    {
        g_jwplcModbusTcpIntPending = true;
    }
#else
    (void)rxDataKnownPending;
#endif
}

void JWPLC_ModbusTCPClass::forgetPeer(uint8_t socket)
{
    if (socket >= MAX_SOCK_NUM)
    {
        return;
    }

    _peers[socket] = EthernetClient();
    _peerPort[socket] = 0;
    _peerLastRxMs[socket] = 0;
    _peerMask = (uint8_t)(_peerMask & ~(1U << socket));
}

void JWPLC_ModbusTCPClass::forgetAllPeers()
{
    for (uint8_t i = 0; i < MAX_SOCK_NUM; ++i)
    {
        forgetPeer(i);
    }

    _peerSocket = MAX_SOCK_NUM;
}

void JWPLC_ModbusTCPClass::notePeerActivity(uint32_t nowMs)
{
    if (_peerSocket < MAX_SOCK_NUM)
    {
        _peerLastRxMs[_peerSocket] = nowMs;
    }
}

// Cierra una conexión en espera que lleva _clientIdleTimeoutMs sin peticiones.
// Usa el mismo cierre cooperativo que dropClient(): el handle conserva el token
// de lease, así que si el socket ya se cerró o pertenece a otra conexión no se
// toca. Devuelve true si inició un cierre (la pasada termina ahí).
bool JWPLC_ModbusTCPClass::reapIdlePeer(uint32_t nowMs)
{
    if (_clientIdleTimeoutMs == 0 || _peerMask == 0)
    {
        return false;
    }

    for (uint8_t i = 0; i < MAX_SOCK_NUM; ++i)
    {
        if ((_peerMask & (1U << i)) == 0 ||
            (uint32_t)(nowMs - _peerLastRxMs[i]) < _clientIdleTimeoutMs)
        {
            continue;
        }

        _client = _peers[i];
        _peerSocket = i;
        _clientActive = true;
        dropClient();
        return true;
    }

    return false;
}

// Olvida las conexiones en espera que el Client ya cerró. EthernetServer
// desconecta solo el socket en CLOSE_WAIT sin datos, pero la máscara de peers
// seguía con ese bit hasta el plazo de inactividad (60 s) y clientConnected()
// decía que había un Client. Se revisa cada 250 ms, con el bus ya tomado.
void JWPLC_ModbusTCPClass::forgetClosedPeersLocked(uint32_t nowMs)
{
    if (_peerMask == 0 || (uint32_t)(nowMs - _lastPeerSweepMs) < 250U)
    {
        return;
    }
    _lastPeerSweepMs = nowMs;

    for (uint8_t i = 0; i < MAX_SOCK_NUM; ++i)
    {
        if ((_peerMask & (1U << i)) == 0)
        {
            continue;
        }

        uint8_t status = 0;
        const auto probe = _peers[i].jwplcProbeSocketStatus(status);
        if (probe == jwplc_w5500_candidate::StatusReadOutcome::BusBusy)
        {
            return; // se reintenta en la próxima pasada
        }
        if (probe == jwplc_w5500_candidate::StatusReadOutcome::Stale ||
            (status != 0x17U /* SnSR::ESTABLISHED */ &&
             status != 0x1CU /* SnSR::CLOSE_WAIT */))
        {
            forgetPeer(i);
        }
    }
}

void JWPLC_ModbusTCPClass::dropClient()
{
    forgetPeer(_peerSocket);
    _peerSocket = MAX_SOCK_NUM;
    // No perder la identidad del socket mientras falte mutex.
    _jwplcDropPending = _jwplcDropPending || (bool)_client;
    _clientActive = false;
    resetRx();
    if (_jwplcDropPending && !serviceDeferredDrop()) {
        return; // must be serviced before accepting any new socket
    }
    if (_serverEnabled && JWPLC_Ethernet.isReady())
        _serverState = JWPLC_MODBUS_TCP_SERVER_LISTENING;
    else if (_serverEnabled)
        _serverState = JWPLC_MODBUS_TCP_SERVER_WAIT_ETHERNET;
    else
        _serverState = JWPLC_MODBUS_TCP_SERVER_STOPPED;
}

void JWPLC_ModbusTCPClass::ensureServerListening()
{
    if (_serverListening)
    {
        return;
    }

    const uint32_t now = millis();
    if (_lastListenAttemptMs != 0 &&
        (uint32_t)(now - _lastListenAttemptMs) < 500UL)
    {
        return;
    }

    _lastListenAttemptMs = now;

    if (!acquireBus(20))
    {
        return;
    }

    // Si el socket LISTEN sobrevivió a una reentrada, no crear otro.
    bool listening = false;
    auto probe = _server.jwplcProbeListening(listening);
    if (probe == jwplc_w5500_candidate::StatusReadOutcome::BusBusy) {
        releaseBus();
        return; // unknown: keep the listener operation pending
    }
    if (probe != jwplc_w5500_candidate::StatusReadOutcome::Read || !listening)
    {
        _server.begin();
        probe = _server.jwplcProbeListening(listening);
    }

    releaseBus();
    if (probe == jwplc_w5500_candidate::StatusReadOutcome::BusBusy)
        return; // do not report a false listener failure

    if (probe != jwplc_w5500_candidate::StatusReadOutcome::Read || !listening)
    {
        _serverListening = false;
        _serverState = JWPLC_MODBUS_TCP_SERVER_ERROR;
        setError(JWPLC_MODBUS_TCP_TRANSPORT_ERROR);
        return;
    }

    _serverListening = true;
    _serverState = _clientActive ? JWPLC_MODBUS_TCP_SERVER_CLIENT_ACTIVE
                                 : JWPLC_MODBUS_TCP_SERVER_LISTENING;
    clearError();
}

void JWPLC_ModbusTCPClass::serviceServer()
{
    const uint32_t now = millis();
    if (_jwplcDropPending && !serviceDeferredDrop())
        return;


    if (_clientActive && _rxLength > 0 &&
        (uint32_t)(now - _lastRxMs) >= _frameTimeoutMs)
    {
        _stats.frameTimeouts++;
        setError(JWPLC_MODBUS_TCP_TIMEOUT);
        dropClient();
        return;
    }

    if (!_clientActive)
    {
        if (reapIdlePeer(now))
        {
            return;
        }

        if (!acquireBus(20))
        {
            return;
        }

        EthernetClient candidate = _server.available();
        forgetClosedPeersLocked(now);

        bool intConfigured = false;
        uint16_t peerPort = 0;
        if (candidate)
        {
            intConfigured =
                configureRxIntLocked(
                    candidate.getSocketNumber());
            peerPort = candidate.remotePort();
        }

        releaseBus();

        if (candidate)
        {
            // Un socket con datos puede ser una conexión nueva o una que quedó
            // en espera entre tramas: solo la nueva cuenta en clientConnections.
            const uint8_t socket = candidate.getSocketNumber();
            bool newConnection = true;
            if (socket < MAX_SOCK_NUM)
            {
                newConnection = (_peerMask & (1U << socket)) == 0 ||
                                _peerPort[socket] != peerPort;
                _peers[socket] = candidate;
                _peerPort[socket] = peerPort;
                _peerLastRxMs[socket] = now;
                _peerMask = (uint8_t)(_peerMask | (1U << socket));
            }
            _peerSocket = socket;
            _lastRxMs = now;

            _client = candidate;
            _clientActive = true;
            if (newConnection)
            {
                _stats.clientConnections++;
            }
            _serverState = JWPLC_MODBUS_TCP_SERVER_CLIENT_ACTIVE;
            resetRx();

            // INT es una optimización interna. Si el W5500/pin no permite
            // armarla, el scheduler continúa en polling sin degradar servicio.
            if (!intConfigured)
            {
                resetRxIntSoftware();
            }
        }
        else
        {
            _serverState = JWPLC_MODBUS_TCP_SERVER_LISTENING;
            return;
        }
    }

    if (!shouldServiceRxInt(now))
    {
        return;
    }

    if (!acquireBus(20))
    {
        return;
    }

    uint8_t observedStatus = 0;
    const auto probe = _client.jwplcProbeSocketStatus(observedStatus);
    if (probe == jwplc_w5500_candidate::StatusReadOutcome::BusBusy) {
        releaseBus();
        return; // ownership unknown: retry without changing session
    }
    if (probe == jwplc_w5500_candidate::StatusReadOutcome::Stale) {
        releaseBus();
        dropClient(); // no W5500 access through the old handle
        return;
    }

    bool fatalFrame = false;
    JWPLCModbusTCPError fatalError = JWPLC_MODBUS_TCP_OK;

#if JWPLC_MODBUS_TCP_INT_GUIDED_RX && JWPLC_MODBUS_TCP_INT_RSR_DRAIN
    // E1 conserva RECV latched mientras drena. El ACK se hace únicamente al
    // observar RX vacío y se valida de nuevo Sn_RX_RSR después del ACK.
#elif JWPLC_MODBUS_TCP_INT_GUIDED_RX && JWPLC_MODBUS_TCP_INT_LOAD_ADAPTIVE
    if (_rxLoadState != JWPLC_MODBUS_TCP_LOAD_ACTIVE_POLL ||
        g_jwplcModbusTcpIntPending ||
        digitalRead(JWPLC_ETH_INT_PIN) == LOW)
    {
        ackRxIntLocked();
    }
#elif JWPLC_MODBUS_TCP_INT_GUIDED_RX && JWPLC_MODBUS_TCP_INT_HOT_POLL_US > 0
    if (!_rxIntHotPolling)
    {
        ackRxIntLocked();
    }
#else
    ackRxIntLocked();
#endif

    int availableBytes = _client.available();
    const bool connected = _client.connected() != 0;

    if (availableBytes <= 0)
    {
        // Entre tramas y sin actividad reciente, el cliente deja paso a otros
        // sockets con peticiones esperando: queda en espera sin cerrarse y se
        // vuelve a atender cuando envíe algo (EthernetServer::available()).
        const bool park =
            connected && _rxLength == 0 &&
            (uint32_t)(now - _lastRxMs) >= JWPLC_MODBUS_TCP_HANDOVER_IDLE_MS;

        if (!connected || park)
        {
            disableRxIntLocked();
        }
        else
        {
#if JWPLC_MODBUS_TCP_INT_GUIDED_RX && JWPLC_MODBUS_TCP_INT_RSR_DRAIN
            finishRxIntRsrDrainLocked();
#else
            finishRxIntService(false);
#endif
        }

        releaseBus();

        if (!connected)
        {
            dropClient(); // owns valid token or defers safely
            if (_jwplcDropPending) return;
        }
        else if (park)
        {
            _client = EthernetClient();
            _clientActive = false;
            _peerSocket = MAX_SOCK_NUM;
            resetRxIntSoftware();
            _serverState = JWPLC_MODBUS_TCP_SERVER_LISTENING;
        }
        return;
    }

    uint16_t budget = JWPLC_MODBUS_TCP_RX_BUDGET;

    while (budget > 0 && availableBytes > 0)
    {
        uint16_t target = _expectedLength != 0 ? _expectedLength : 6;

        if (_rxLength >= target)
        {
            if (_expectedLength == 0 && _rxLength == 6)
            {
                const uint16_t protocolId = readU16BE(&_rxBuffer[2]);
                const uint16_t declaredLength = readU16BE(&_rxBuffer[4]);

                if (protocolId != 0)
                {
                    fatalFrame = true;
                    fatalError = JWPLC_MODBUS_TCP_INVALID_MBAP;
                    break;
                }

                // Length incluye Unit ID + PDU. Mínimo: Unit ID + Function.
                if (declaredLength < 2 || declaredLength > 254)
                {
                    fatalFrame = true;
                    fatalError = JWPLC_MODBUS_TCP_INVALID_LENGTH;
                    break;
                }

                _expectedLength = (uint16_t)(6 + declaredLength);
                if (_expectedLength > JWPLC_MODBUS_TCP_MAX_ADU)
                {
                    fatalFrame = true;
                    fatalError = JWPLC_MODBUS_TCP_INVALID_LENGTH;
                    break;
                }

                target = _expectedLength;
            }
            else
            {
                break;
            }
        }

        uint16_t room = (uint16_t)(target - _rxLength);
        uint16_t chunk = (uint16_t)availableBytes;
        if (chunk > room)
            chunk = room;
        if (chunk > budget)
            chunk = budget;

        if (chunk == 0)
        {
            break;
        }

        const int received = _client.read(&_rxBuffer[_rxLength], chunk);
        if (received <= 0)
        {
            break;
        }

        _rxLength = (uint16_t)(_rxLength + received);
        budget = (uint16_t)(budget - received);
        _lastRxMs = now;
        noteRxIntChunkActivity();

#if JWPLC_MODBUS_TCP_INT_GUIDED_RX
        // availableBytes es la cantidad conocida antes de este read().
        // Mantenerla localmente evita una lectura RSR extra al cerrar una
        // trama completa y permite rearmar inmediatamente si ya había bytes
        // adicionales (por ejemplo, requests TCP pipelined).
        if (received >= availableBytes)
        {
            availableBytes = 0;
        }
        else
        {
            availableBytes -= received;
        }
#endif

        if (_expectedLength == 0 && _rxLength == 6)
        {
            const uint16_t protocolId = readU16BE(&_rxBuffer[2]);
            const uint16_t declaredLength = readU16BE(&_rxBuffer[4]);

            if (protocolId != 0)
            {
                fatalFrame = true;
                fatalError = JWPLC_MODBUS_TCP_INVALID_MBAP;
                break;
            }

            if (declaredLength < 2 || declaredLength > 254)
            {
                fatalFrame = true;
                fatalError = JWPLC_MODBUS_TCP_INVALID_LENGTH;
                break;
            }

            _expectedLength = (uint16_t)(6 + declaredLength);
            if (_expectedLength > JWPLC_MODBUS_TCP_MAX_ADU)
            {
                fatalFrame = true;
                fatalError = JWPLC_MODBUS_TCP_INVALID_LENGTH;
                break;
            }
        }

        if (_expectedLength != 0 && _rxLength >= _expectedLength)
        {
            break;
        }

        availableBytes = _client.available();
    }

    if (fatalFrame)
    {
        disableRxIntLocked();
    }
    else
    {
        finishRxIntService(availableBytes > 0);
    }

    releaseBus();

    if (fatalFrame)
    {
        _stats.protocolErrors++;
        setError(fatalError);
        dropClient();
        return;
    }

    if (_expectedLength == 0 || _rxLength < _expectedLength)
    {
        return;
    }

    _stats.rxFrames++;
    notePeerActivity(now);
    noteRxIntFrameActivity(now);

    uint16_t responseLength = 0;
    const bool responseReady = processRequest(_expectedLength, responseLength);
    resetRx();

    if (!responseReady)
    {
        return;
    }

    (void)sendResponse(responseLength);
}

bool JWPLC_ModbusTCPClass::processRequest(uint16_t aduLength, uint16_t &responseLength)
{
    responseLength = 0;

    if (aduLength < 8 || aduLength > JWPLC_MODBUS_TCP_MAX_ADU)
    {
        _stats.protocolErrors++;
        setError(JWPLC_MODBUS_TCP_INVALID_LENGTH);
        return false;
    }

    const uint16_t protocolId = readU16BE(&_rxBuffer[2]);
    const uint16_t declaredLength = readU16BE(&_rxBuffer[4]);

    if (protocolId != 0 || (uint16_t)(6 + declaredLength) != aduLength)
    {
        _stats.protocolErrors++;
        setError(JWPLC_MODBUS_TCP_INVALID_MBAP);
        return false;
    }

    const uint8_t requestUnitId = _rxBuffer[6];
    if (!unitIdAccepted(requestUnitId))
    {
        setError(JWPLC_MODBUS_TCP_UNIT_ID_MISMATCH);
        return false;
    }

    // MBAP de respuesta: Transaction ID se conserva, Protocol ID = 0 y
    // Unit ID se ecoa. Length se completa al terminar de construir el PDU.
    _txBuffer[0] = _rxBuffer[0];
    _txBuffer[1] = _rxBuffer[1];
    _txBuffer[2] = 0;
    _txBuffer[3] = 0;
    _txBuffer[4] = 0;
    _txBuffer[5] = 0;
    _txBuffer[6] = requestUnitId;

    const uint8_t *pdu = &_rxBuffer[7];
    const uint16_t pduLength = (uint16_t)(aduLength - 7);
    const uint8_t functionCode = pdu[0];

    bool ok = false;

    // Modo tarea: la petición puede llegar en medio de loop(); las tablas se
    // leen/escriben con el candado tomado (el programa usa lockData()).
    if (_taskMode)
    {
        if (lockData(JWPLC_MODBUS_TCP_DATA_LOCK_TIMEOUT_MS))
        {
            ok = processFunction(functionCode, pdu, pduLength, responseLength);
            unlockData();
        }
        else
        {
            _stats.dataLockTimeouts++;
            ok = buildException(functionCode,
                                JWPLC_MODBUS_TCP_EX_SERVER_DEVICE_BUSY,
                                responseLength);
        }
    }
    else
    {
        ok = processFunction(functionCode, pdu, pduLength, responseLength);
    }

    if (!ok)
    {
        return false;
    }

    if (responseLength < 8 || responseLength > JWPLC_MODBUS_TCP_MAX_ADU)
    {
        _stats.protocolErrors++;
        setError(JWPLC_MODBUS_TCP_INVALID_LENGTH);
        return false;
    }

    writeU16BE(&_txBuffer[4], (uint16_t)(responseLength - 6));

    if ((_txBuffer[7] & 0x80U) == 0)
    {
        _stats.requestsOk++;
        clearError();
    }

    return true;
}

bool JWPLC_ModbusTCPClass::processFunction(uint8_t functionCode,
                                           const uint8_t *pdu,
                                           uint16_t pduLength,
                                           uint16_t &responseLength)
{
    bool ok = false;

    switch (functionCode)
    {
    case 0x01:
        ok = processReadBits(functionCode,
                             _svCoils,
                             _svCoilCount,
                             pdu,
                             pduLength,
                             responseLength);
        break;

    case 0x02:
        ok = processReadBits(functionCode,
                             _svDiscrete,
                             _svDiscreteCount,
                             pdu,
                             pduLength,
                             responseLength);
        break;

    case 0x03:
        ok = processReadRegisters(functionCode,
                                  _svHolding,
                                  _svHoldingCount,
                                  pdu,
                                  pduLength,
                                  responseLength);
        break;

    case 0x04:
        ok = processReadRegisters(functionCode,
                                  _svInput,
                                  _svInputCount,
                                  pdu,
                                  pduLength,
                                  responseLength);
        break;

    case 0x05:
        ok = processWriteSingleCoil(pdu, pduLength, responseLength);
        break;

    case 0x06:
        ok = processWriteSingleRegister(pdu, pduLength, responseLength);
        break;

    case 0x0F:
        ok = processWriteMultipleCoils(pdu, pduLength, responseLength);
        break;

    case 0x10:
        ok = processWriteMultipleRegisters(pdu, pduLength, responseLength);
        break;

    default:
        ok = buildException(functionCode,
                            JWPLC_MODBUS_TCP_EX_ILLEGAL_FUNCTION,
                            responseLength);
        break;
    }

    return ok;
}

bool JWPLC_ModbusTCPClass::buildException(
    uint8_t functionCode,
    JWPLCModbusTCPExceptionCode exceptionCode,
    uint16_t &responseLength)
{
    _txBuffer[7] = (uint8_t)(functionCode | 0x80U);
    _txBuffer[8] = (uint8_t)exceptionCode;
    responseLength = 9;
    writeU16BE(&_txBuffer[4], 3); // Unit ID + 2-byte exception PDU.
    _stats.exceptionsSent++;
    setError(JWPLC_MODBUS_TCP_EXCEPTION);
    return true;
}

bool JWPLC_ModbusTCPClass::sendResponse(uint16_t responseLength)
{
    if (!_clientActive || responseLength == 0 ||
        responseLength > JWPLC_MODBUS_TCP_MAX_ADU)
    {
        setError(JWPLC_MODBUS_TCP_TRANSPORT_ERROR);
        return false;
    }

    if (!acquireBus(20))
    {
        return false;
    }

    const size_t written = _client.write(_txBuffer, responseLength);
    releaseBus();

    if (written != responseLength)
    {
        setError(JWPLC_MODBUS_TCP_TRANSPORT_ERROR);
        return false;
    }

    _stats.txFrames++;
    return true;
}

bool JWPLC_ModbusTCPClass::processReadBits(
    uint8_t functionCode,
    const uint8_t *map,
    uint16_t mapCount,
    const uint8_t *pdu,
    uint16_t pduLength,
    uint16_t &responseLength)
{
    if (pduLength != 5)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_VALUE,
                              responseLength);
    }

    const uint16_t start = readU16BE(&pdu[1]);
    const uint16_t quantity = readU16BE(&pdu[3]);

    if (quantity < 1 || quantity > 2000)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_VALUE,
                              responseLength);
    }

    if (map == nullptr || !rangeValid(start, quantity, mapCount))
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_ADDRESS,
                              responseLength);
    }

    const uint8_t byteCount = (uint8_t)((quantity + 7U) / 8U);
    const uint16_t pduResponseLength = (uint16_t)(2 + byteCount);
    responseLength = (uint16_t)(7 + pduResponseLength);

    if (responseLength > JWPLC_MODBUS_TCP_MAX_ADU)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_SERVER_DEVICE_FAILURE,
                              responseLength);
    }

    _txBuffer[7] = functionCode;
    _txBuffer[8] = byteCount;
    memset(&_txBuffer[9], 0, byteCount);

    for (uint16_t i = 0; i < quantity; ++i)
    {
        if (getPackedBit(map, (uint16_t)(start + i)))
        {
            _txBuffer[9 + (i >> 3)] |= (uint8_t)(1U << (i & 0x07U));
        }
    }

    return true;
}

bool JWPLC_ModbusTCPClass::processReadRegisters(
    uint8_t functionCode,
    const uint16_t *map,
    uint16_t mapCount,
    const uint8_t *pdu,
    uint16_t pduLength,
    uint16_t &responseLength)
{
    if (pduLength != 5)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_VALUE,
                              responseLength);
    }

    const uint16_t start = readU16BE(&pdu[1]);
    const uint16_t quantity = readU16BE(&pdu[3]);

    if (quantity < 1 || quantity > 125)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_VALUE,
                              responseLength);
    }

    if (map == nullptr || !rangeValid(start, quantity, mapCount))
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_ADDRESS,
                              responseLength);
    }

    const uint16_t byteCount = (uint16_t)(quantity * 2U);
    responseLength = (uint16_t)(9 + byteCount);

    if (responseLength > JWPLC_MODBUS_TCP_MAX_ADU)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_SERVER_DEVICE_FAILURE,
                              responseLength);
    }

    _txBuffer[7] = functionCode;
    _txBuffer[8] = (uint8_t)byteCount;

    for (uint16_t i = 0; i < quantity; ++i)
    {
        writeU16BE(&_txBuffer[9 + (i * 2U)], map[start + i]);
    }

    return true;
}

bool JWPLC_ModbusTCPClass::processWriteSingleCoil(
    const uint8_t *pdu,
    uint16_t pduLength,
    uint16_t &responseLength)
{
    const uint8_t functionCode = 0x05;

    if (pduLength != 5)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_VALUE,
                              responseLength);
    }

    const uint16_t address = readU16BE(&pdu[1]);
    const uint16_t rawValue = readU16BE(&pdu[3]);

    if (rawValue != 0xFF00U && rawValue != 0x0000U)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_VALUE,
                              responseLength);
    }

    if (_svCoils == nullptr || address >= _svCoilCount)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_ADDRESS,
                              responseLength);
    }

    setPackedBit(_svCoils, address, rawValue == 0xFF00U);
    setPackedBit(_wrCoils, address, true);
    _scadaWrote = true;
    memcpy(&_txBuffer[7], pdu, 5);
    responseLength = 12;
    return true;
}

bool JWPLC_ModbusTCPClass::processWriteSingleRegister(
    const uint8_t *pdu,
    uint16_t pduLength,
    uint16_t &responseLength)
{
    const uint8_t functionCode = 0x06;

    if (pduLength != 5)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_VALUE,
                              responseLength);
    }

    const uint16_t address = readU16BE(&pdu[1]);
    const uint16_t value = readU16BE(&pdu[3]);

    if (_svHolding == nullptr || address >= _svHoldingCount)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_ADDRESS,
                              responseLength);
    }

    _svHolding[address] = value;
    setPackedBit(_wrHolding, address, true);
    _scadaWrote = true;
    memcpy(&_txBuffer[7], pdu, 5);
    responseLength = 12;
    return true;
}

bool JWPLC_ModbusTCPClass::processWriteMultipleCoils(
    const uint8_t *pdu,
    uint16_t pduLength,
    uint16_t &responseLength)
{
    const uint8_t functionCode = 0x0F;

    if (pduLength < 6)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_VALUE,
                              responseLength);
    }

    const uint16_t start = readU16BE(&pdu[1]);
    const uint16_t quantity = readU16BE(&pdu[3]);
    const uint8_t byteCount = pdu[5];
    const uint16_t expectedBytes = (uint16_t)((quantity + 7U) / 8U);

    if (quantity < 1 || quantity > 1968 ||
        byteCount != expectedBytes ||
        pduLength != (uint16_t)(6 + byteCount))
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_VALUE,
                              responseLength);
    }

    if (_svCoils == nullptr || !rangeValid(start, quantity, _svCoilCount))
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_ADDRESS,
                              responseLength);
    }

    for (uint16_t i = 0; i < quantity; ++i)
    {
        const bool value = (pdu[6 + (i >> 3)] &
                            (uint8_t)(1U << (i & 0x07U))) != 0;
        setPackedBit(_svCoils, (uint16_t)(start + i), value);
        setPackedBit(_wrCoils, (uint16_t)(start + i), true);
    }
    _scadaWrote = true;

    _txBuffer[7] = functionCode;
    writeU16BE(&_txBuffer[8], start);
    writeU16BE(&_txBuffer[10], quantity);
    responseLength = 12;
    return true;
}

bool JWPLC_ModbusTCPClass::processWriteMultipleRegisters(
    const uint8_t *pdu,
    uint16_t pduLength,
    uint16_t &responseLength)
{
    const uint8_t functionCode = 0x10;

    if (pduLength < 6)
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_VALUE,
                              responseLength);
    }

    const uint16_t start = readU16BE(&pdu[1]);
    const uint16_t quantity = readU16BE(&pdu[3]);
    const uint8_t byteCount = pdu[5];
    const uint16_t expectedBytes = (uint16_t)(quantity * 2U);

    if (quantity < 1 || quantity > 123 ||
        byteCount != expectedBytes ||
        pduLength != (uint16_t)(6 + byteCount))
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_VALUE,
                              responseLength);
    }

    if (_svHolding == nullptr ||
        !rangeValid(start, quantity, _svHoldingCount))
    {
        return buildException(functionCode,
                              JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_ADDRESS,
                              responseLength);
    }

    for (uint16_t i = 0; i < quantity; ++i)
    {
        _svHolding[start + i] = readU16BE(&pdu[6 + (i * 2U)]);
        setPackedBit(_wrHolding, (uint16_t)(start + i), true);
    }
    _scadaWrote = true;

    _txBuffer[7] = functionCode;
    writeU16BE(&_txBuffer[8], start);
    writeU16BE(&_txBuffer[10], quantity);
    responseLength = 12;
    return true;
}

uint16_t JWPLC_ModbusTCPClass::readU16BE(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

void JWPLC_ModbusTCPClass::writeU16BE(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)(value & 0xFFU);
}

bool JWPLC_ModbusTCPClass::rangeValid(
    uint16_t start,
    uint16_t quantity,
    uint16_t count)
{
    if (quantity == 0 || start >= count)
    {
        return false;
    }

    return quantity <= (uint16_t)(count - start);
}

// =====================================================
// Motor, vinculación y copia de trabajo (alpha.21)
// =====================================================

bool JWPLC_ModbusTCPClass::motor(JWPLCModbusMotor mode)
{
    if (mode == ASYNC)
    {
        _motor = ASYNC;
        return _serverEnabled ? beginTask() : true;
    }

    // La tarea no se puede detener: SYNC se elige antes de beginServer().
    if (_taskMode)
    {
        setError(JWPLC_MODBUS_TCP_BUSY);
        return false;
    }
    _motor = SYNC;
    return true;
}

JWPLCModbusMotor JWPLC_ModbusTCPClass::motor() const
{
    return _taskMode ? ASYNC : _motor;
}

void JWPLC_ModbusTCPClass::wordOrder(JWPLCModbusWordOrder order)
{
    _wordOrder = order;
}

JWPLCModbusWordOrder JWPLC_ModbusTCPClass::wordOrder() const
{
    return _wordOrder;
}

uint8_t JWPLC_ModbusTCPClass::regsPerItem(uint8_t type)
{
    return (type == BIND_U32 || type == BIND_S32 || type == BIND_F32) ? 2 : 1;
}

bool JWPLC_ModbusTCPClass::bind(uint8_t area, uint16_t address, void *ptr, uint8_t type, uint16_t count)
{
    const uint32_t end = (uint32_t)address + (uint32_t)count * regsPerItem(type);
    if (ptr == nullptr || count == 0 || end > 0xFFFFUL)
    {
        setError(JWPLC_MODBUS_TCP_INVALID_REGISTER_MAP);
        return false;
    }

    // Se agrega con la copia tomada: la tarea puede estar respondiendo.
    const bool locked = _taskMode ? lockData() : true;
    if (!locked)
    {
        setError(JWPLC_MODBUS_TCP_BUSY);
        return false;
    }

    bool ok = false;
    if (_bindingCount < JWPLC_MODBUS_TCP_MAX_BINDINGS)
    {
        Binding &b = _bindings[_bindingCount++];
        b.ptr = ptr;
        b.address = address;
        b.count = count;
        b.area = area;
        b.type = type;
        _layoutDirty = true;
        ok = true;
    }
    else
    {
        setError(JWPLC_MODBUS_TCP_BUSY);
    }

    if (_taskMode)
    {
        unlockData();
    }
    return ok;
}

static bool jwplcGrowBuffer(void **buffer, size_t bytes)
{
    void *fresh = bytes != 0 ? calloc(1, bytes) : nullptr;
    if (bytes != 0 && fresh == nullptr)
    {
        return false;
    }
    free(*buffer);
    *buffer = fresh;
    return true;
}

bool JWPLC_ModbusTCPClass::rebuildLayout()
{
    // Cada área de la copia cubre el arreglo del sketch y todas las variables vinculadas.
    uint32_t coils = _coils != nullptr ? _coilCount : 0;
    uint32_t discrete = _discreteInputs != nullptr ? _discreteInputCount : 0;
    uint32_t holding = _holdingRegisters != nullptr ? _holdingCount : 0;
    uint32_t input = _inputRegisters != nullptr ? _inputCount : 0;
    for (uint8_t i = 0; i < _bindingCount; ++i)
    {
        const Binding &b = _bindings[i];
        const uint32_t end = (uint32_t)b.address + (uint32_t)b.count * regsPerItem(b.type);
        uint32_t *target = b.area == BIND_COIL       ? &coils
                           : b.area == BIND_DISCRETE ? &discrete
                           : b.area == BIND_HOLDING  ? &holding
                                                     : &input;
        if (end > *target)
        {
            *target = end;
        }
    }

    _layoutDirty = false;
    if (coils != _svCoilCount)
    {
        if (!jwplcGrowBuffer((void **)&_svCoils, (coils + 7U) / 8U) ||
            !jwplcGrowBuffer((void **)&_wrCoils, (coils + 7U) / 8U))
        {
            _svCoilCount = 0;
            setError(JWPLC_MODBUS_TCP_BUSY);
            return false;
        }
        _svCoilCount = (uint16_t)coils;
    }
    if (discrete != _svDiscreteCount)
    {
        if (!jwplcGrowBuffer((void **)&_svDiscrete, (discrete + 7U) / 8U))
        {
            _svDiscreteCount = 0;
            setError(JWPLC_MODBUS_TCP_BUSY);
            return false;
        }
        _svDiscreteCount = (uint16_t)discrete;
    }
    if (holding != _svHoldingCount)
    {
        if (!jwplcGrowBuffer((void **)&_svHolding, holding * 2U) ||
            !jwplcGrowBuffer((void **)&_wrHolding, (holding + 7U) / 8U))
        {
            _svHoldingCount = 0;
            setError(JWPLC_MODBUS_TCP_BUSY);
            return false;
        }
        _svHoldingCount = (uint16_t)holding;
    }
    if (input != _svInputCount)
    {
        if (!jwplcGrowBuffer((void **)&_svInput, input * 2U))
        {
            _svInputCount = 0;
            setError(JWPLC_MODBUS_TCP_BUSY);
            return false;
        }
        _svInputCount = (uint16_t)input;
    }
    return true;
}

static bool jwplcAnyBit(const uint8_t *bits, uint16_t start, uint16_t count)
{
    for (uint16_t i = 0; i < count; ++i)
    {
        const uint16_t a = (uint16_t)(start + i);
        if (bits[a >> 3] & (uint8_t)(1U << (a & 7U)))
        {
            return true;
        }
    }
    return false;
}

void JWPLC_ModbusTCPClass::syncBinding(const Binding &b, bool scadaWrote)
{
    const uint8_t rpi = regsPerItem(b.type);

    if (b.area == BIND_COIL || b.area == BIND_DISCRETE)
    {
        bool *vars = static_cast<bool *>(b.ptr);
        uint8_t *sv = b.area == BIND_COIL ? _svCoils : _svDiscrete;
        for (uint16_t e = 0; e < b.count; ++e)
        {
            const uint16_t a = (uint16_t)(b.address + e);
            if (b.area == BIND_COIL && scadaWrote && getPackedBit(_wrCoils, a))
            {
                vars[e] = getPackedBit(sv, a);
            }
            else
            {
                setPackedBit(sv, a, vars[e]);
            }
        }
        return;
    }

    uint16_t *sv = b.area == BIND_HOLDING ? _svHolding : _svInput;
    uint8_t *base = static_cast<uint8_t *>(b.ptr);
    const size_t itemBytes = b.type == BIND_BOOL || b.type == BIND_U8 || b.type == BIND_S8 ? 1
                             : rpi == 1                                                     ? 2
                                                                                            : 4;
    for (uint16_t e = 0; e < b.count; ++e)
    {
        const uint16_t a = (uint16_t)(b.address + e * rpi);
        void *item = base + e * itemBytes;
        const bool fromScada = b.area == BIND_HOLDING && scadaWrote && jwplcAnyBit(_wrHolding, a, rpi);

        if (rpi == 2)
        {
            const uint8_t hiIdx = _wordOrder == ABCD ? 0 : 1;
            uint32_t raw;
            if (fromScada)
            {
                raw = ((uint32_t)sv[a + hiIdx] << 16) | sv[a + (1 - hiIdx)];
                memcpy(item, &raw, 4); // una sola escritura de 32 bits
            }
            else
            {
                memcpy(&raw, item, 4);
                sv[a + hiIdx] = (uint16_t)(raw >> 16);
                sv[a + (1 - hiIdx)] = (uint16_t)(raw & 0xFFFFU);
            }
            continue;
        }

        if (fromScada)
        {
            const uint16_t v = sv[a];
            switch (b.type)
            {
            case BIND_BOOL: *static_cast<bool *>(item) = v != 0; break;
            case BIND_U8: *static_cast<uint8_t *>(item) = (uint8_t)v; break;
            case BIND_S8: *static_cast<int8_t *>(item) = (int8_t)v; break;
            case BIND_S16: *static_cast<int16_t *>(item) = (int16_t)v; break;
            default: *static_cast<uint16_t *>(item) = v; break;
            }
        }
        else
        {
            switch (b.type)
            {
            case BIND_BOOL: sv[a] = *static_cast<bool *>(item) ? 1U : 0U; break;
            case BIND_U8: sv[a] = *static_cast<uint8_t *>(item); break;
            case BIND_S8: sv[a] = (uint16_t)(int16_t)*static_cast<int8_t *>(item); break;
            case BIND_S16: sv[a] = (uint16_t)*static_cast<int16_t *>(item); break;
            default: sv[a] = *static_cast<uint16_t *>(item); break;
            }
        }
    }
}

void JWPLC_ModbusTCPClass::syncData(bool wait)
{
    // En ASYNC la copia se comparte con la tarea del servidor. Sin esperar: si el
    // servidor está respondiendo, la sincronización queda para el próximo borde.
    if (_taskMode && !lockData(wait ? JWPLC_MODBUS_TCP_DATA_LOCK_TIMEOUT_MS : 0))
    {
        return;
    }

    _lastSyncUs = micros();
    if (_layoutDirty)
    {
        rebuildLayout();
    }

    const bool wrote = _scadaWrote;

    // Holding registers del arreglo: los que escribió el SCADA bajan al sketch;
    // el resto sube del sketch a la copia.
    if (_holdingRegisters != nullptr && _svHolding != nullptr)
    {
        const uint16_t n = _holdingCount < _svHoldingCount ? _holdingCount : _svHoldingCount;
        if (!wrote)
        {
            memcpy(_svHolding, _holdingRegisters, (size_t)n * 2U);
        }
        else
        {
            for (uint16_t i = 0; i < n; ++i)
            {
                if (getPackedBit(_wrHolding, i))
                {
                    _holdingRegisters[i] = _svHolding[i];
                }
                else
                {
                    _svHolding[i] = _holdingRegisters[i];
                }
            }
        }
    }

    if (_inputRegisters != nullptr && _svInput != nullptr)
    {
        const uint16_t n = _inputCount < _svInputCount ? _inputCount : _svInputCount;
        memcpy(_svInput, _inputRegisters, (size_t)n * 2U);
    }

    if (_coils != nullptr && _svCoils != nullptr)
    {
        const uint16_t n = _coilCount < _svCoilCount ? _coilCount : _svCoilCount;
        for (uint16_t i = 0; i < n; ++i)
        {
            if (wrote && getPackedBit(_wrCoils, i))
            {
                setPackedBit(_coils, i, getPackedBit(_svCoils, i));
            }
            else
            {
                setPackedBit(_svCoils, i, getPackedBit(_coils, i));
            }
        }
    }

    if (_discreteInputs != nullptr && _svDiscrete != nullptr)
    {
        const uint16_t n = _discreteInputCount < _svDiscreteCount ? _discreteInputCount : _svDiscreteCount;
        const uint16_t fullBytes = n / 8U;
        memcpy(_svDiscrete, _discreteInputs, fullBytes);
        for (uint16_t i = (uint16_t)(fullBytes * 8U); i < n; ++i)
        {
            setPackedBit(_svDiscrete, i, getPackedBit(_discreteInputs, i));
        }
    }

    // Variables vinculadas (después de los arreglos: si se pisan, manda la variable).
    for (uint8_t i = 0; i < _bindingCount; ++i)
    {
        syncBinding(_bindings[i], wrote);
    }

    if (wrote)
    {
        if (_wrHolding != nullptr)
        {
            memset(_wrHolding, 0, (_svHoldingCount + 7U) / 8U);
        }
        if (_wrCoils != nullptr)
        {
            memset(_wrCoils, 0, (_svCoilCount + 7U) / 8U);
        }
        _scadaWrote = false;
    }

    if (_taskMode)
    {
        unlockData();
    }
}

bool JWPLC_ModbusTCPClass::getPackedBit(const uint8_t *bits, uint16_t address)
{
    return (bits[address >> 3] &
            (uint8_t)(1U << (address & 0x07U))) != 0;
}

void JWPLC_ModbusTCPClass::setPackedBit(
    uint8_t *bits,
    uint16_t address,
    bool value)
{
    const uint8_t mask = (uint8_t)(1U << (address & 0x07U));
    uint8_t &target = bits[address >> 3];

    if (value)
    {
        target |= mask;
    }
    else
    {
        target &= (uint8_t)~mask;
    }
}


// G10-I server cooperative cleanup. Never close an index without lease.
bool JWPLC_ModbusTCPClass::serviceDeferredDrop()
{
    if (!_jwplcDropPending) return true;
    if (!acquireBus(20)) return false;
    // The configured INT socket can no longer belong to this client.
    // Only touch W5500 INT state if the token is CURRENT.
    uint8_t observedStatus = 0;
    const auto outcome = _client.jwplcProbeSocketStatus(observedStatus);
    if (outcome == jwplc_w5500_candidate::StatusReadOutcome::Read &&
        _rxIntConfigured && _rxIntSocket == _client.getSocketNumber())
        disableRxIntLocked();
    _client.cancelStopAsync();  // nested scope checks token before close
    const bool released = !(bool)_client;
    releaseBus();
    if (released) {
        _client = EthernetClient();
        _jwplcDropPending = false;
        resetRx();
        resetRxIntSoftware();
    }
    return released;
}
