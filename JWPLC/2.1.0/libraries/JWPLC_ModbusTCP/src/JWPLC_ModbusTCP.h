#ifndef JWPLC_MODBUS_TCP_H
#define JWPLC_MODBUS_TCP_H

#include <Arduino.h>
#include <IPAddress.h>
#include <JWPLC_Ethernet.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "JWPLC_ModbusTCP_Client.h"
#include <type_traits>


// Orden de las dos palabras de un valor de 32 bits (float, int32, uint32).
// ABCD: palabra alta primero (Modbus clasico, la mayoria de SCADA).
// CDAB: palabra baja primero (LOGO! y algunos SCADA).
enum JWPLCModbusWordOrder : uint8_t
{
    ABCD = 0,
    CDAB = 1
};

// Variables vinculadas con holding()/input()/coil()/discrete().
#ifndef JWPLC_MODBUS_TCP_MAX_BINDINGS
#define JWPLC_MODBUS_TCP_MAX_BINDINGS 64
#endif

#ifndef JWPLC_MODBUS_TCP_DEFAULT_PORT
#define JWPLC_MODBUS_TCP_DEFAULT_PORT 502
#endif

#ifndef JWPLC_MODBUS_TCP_DEFAULT_UNIT_ID
#define JWPLC_MODBUS_TCP_DEFAULT_UNIT_ID 1
#endif

#ifndef JWPLC_MODBUS_TCP_MAX_ADU
#define JWPLC_MODBUS_TCP_MAX_ADU 260
#endif

#ifndef JWPLC_MODBUS_TCP_FRAME_TIMEOUT_MS
#define JWPLC_MODBUS_TCP_FRAME_TIMEOUT_MS 1000UL
#endif

// Servidor con varios clientes: entre tramas, el cliente que lleva este tiempo
// sin enviar nada deja paso a otro socket con una petición esperando. La
// conexión no se cierra: vuelve a atenderse cuando envíe su próxima petición.
#ifndef JWPLC_MODBUS_TCP_HANDOVER_IDLE_MS
#define JWPLC_MODBUS_TCP_HANDOVER_IDLE_MS 10UL
#endif

// Una conexión sin peticiones durante este tiempo se cierra para liberar su
// socket del W5500 (cliente colgado, cable cortado del lado del SCADA o
// conexión medio abierta). 0 = no cerrar nunca por inactividad.
#ifndef JWPLC_MODBUS_TCP_CLIENT_IDLE_TIMEOUT_MS
#define JWPLC_MODBUS_TCP_CLIENT_IDLE_TIMEOUT_MS 60000UL
#endif

#ifndef JWPLC_MODBUS_TCP_RX_BUDGET
#define JWPLC_MODBUS_TCP_RX_BUDGET 64
#endif

// Candidato Alpha14 G3: scheduler RX guiado por INTn del W5500.
// Permanece OFF hasta superar el A/B Modbus real y la regresión full-runtime.
// No cambia EthernetClient ni las APIs Arduino legacy.
#ifndef JWPLC_MODBUS_TCP_INT_GUIDED_RX
#define JWPLC_MODBUS_TCP_INT_GUIDED_RX 0
#endif

// Ventana adaptativa de polling posterior a RX útil.
// 0 = INT puro. G3B-D2 la evalúa mediante build override; no es default aún.
#ifndef JWPLC_MODBUS_TCP_INT_HOT_POLL_US
#define JWPLC_MODBUS_TCP_INT_HOT_POLL_US 0UL
#endif

// Candidato D3 load-adaptive. OFF por defecto: sólo los gates Alpha14 lo
// activan hasta cerrar D3-B/D3-C y decidir promoción.
#ifndef JWPLC_MODBUS_TCP_INT_LOAD_ADAPTIVE
#define JWPLC_MODBUS_TCP_INT_LOAD_ADAPTIVE 0
#endif

// Hooks de observabilidad exclusivos para benchmarks internos. No forman parte
// del build productivo normal.
#ifndef JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
#define JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS 0
#endif

// D3-C2 candidate-only knob. Default preserves D3-C1 behavior; benchmark
// overrides may extend only ACTIVE_POLL hard-idle exit without changing
// WARM/COOLDOWN idle behavior.
#ifndef JWPLC_MODBUS_TCP_ACTIVE_IDLE_EXIT_US
#define JWPLC_MODBUS_TCP_ACTIVE_IDLE_EXIT_US 5000UL
#endif

// D3-C3 candidate-only hysteresis for leaving ACTIVE_POLL because of slow
// complete-frame gaps. Default preserves the original D3 value.
#ifndef JWPLC_MODBUS_TCP_ACTIVE_SLOW_STREAK
#define JWPLC_MODBUS_TCP_ACTIVE_SLOW_STREAK 2U
#endif

#if (JWPLC_MODBUS_TCP_ACTIVE_SLOW_STREAK < 1) || \
    (JWPLC_MODBUS_TCP_ACTIVE_SLOW_STREAK > 255)
#error "JWPLC_MODBUS_TCP_ACTIVE_SLOW_STREAK must be 1..255"
#endif

// G3B-E1: candidato final INT para v2. INTn sólo despierta el servicio y RX
// se drena por estado real Sn_RX_RSR. RECV se reconoce únicamente al observar
// RX vacío y se valida otra vez RSR para cerrar la carrera de rearmado.
#ifndef JWPLC_MODBUS_TCP_INT_RSR_DRAIN
#define JWPLC_MODBUS_TCP_INT_RSR_DRAIN 0
#endif

#if JWPLC_MODBUS_TCP_INT_LOAD_ADAPTIVE && !JWPLC_MODBUS_TCP_INT_GUIDED_RX
#error "JWPLC_MODBUS_TCP_INT_LOAD_ADAPTIVE requires INT guided RX"
#endif

#if JWPLC_MODBUS_TCP_INT_RSR_DRAIN && !JWPLC_MODBUS_TCP_INT_GUIDED_RX
#error "JWPLC_MODBUS_TCP_INT_RSR_DRAIN requires INT guided RX"
#endif

#if JWPLC_MODBUS_TCP_INT_LOAD_ADAPTIVE && (JWPLC_MODBUS_TCP_INT_HOT_POLL_US > 0)
#error "Load-adaptive D3 and fixed D2 hot-poll cannot be enabled together"
#endif

#if JWPLC_MODBUS_TCP_INT_RSR_DRAIN && \
    (JWPLC_MODBUS_TCP_INT_LOAD_ADAPTIVE || (JWPLC_MODBUS_TCP_INT_HOT_POLL_US > 0))
#error "RSR-drain E1 is exclusive with D2/D3 policies"
#endif

// Tarea propia del servidor (alpha.21, OPCIONAL, apagada por defecto).
// Con beginTask() el servidor deja de atenderse antes/después de loop() y pasa
// a una tarea FreeRTOS: responde aunque loop() tarde. Ver beginTask().
// Núcleo 1 (el de loop()): en el núcleo 0 choca con un JW-Bus continuo de prioridad 3 y el watchdog de la tarea
// ociosa reinicia la placa (JWC17 b/e). Prioridad 3: por encima de la tarea del sistema (2) y de loop() (1);
// la tarea se bloquea entre revisiones (JWC17 c: 922 req/s, 0 errores, con runtime completo + JW-Bus).
#ifndef JWPLC_MODBUS_TCP_TASK_CORE
#define JWPLC_MODBUS_TCP_TASK_CORE 1
#endif

#ifndef JWPLC_MODBUS_TCP_TASK_PRIORITY
#define JWPLC_MODBUS_TCP_TASK_PRIORITY 3
#endif

#ifndef JWPLC_MODBUS_TCP_TASK_STACK
#define JWPLC_MODBUS_TCP_TASK_STACK 4096
#endif

// Con tráfico reciente la tarea revisa el W5500 cada HOT_POLL_US (temporizador
// esp_timer, sin espera activa); sin tráfico durante HOT_WINDOW_MS pasa a
// revisar cada IDLE_POLL_US. 1500 µs se eligió con el barrido del 24/12/2026
// (WiFi + JW-Bus): ~364 req/s y casi sin huecos de loop() > 20 ms; con 200 µs
// daba ~600 req/s pero ~226 huecos > 20 ms por minuto.
#ifndef JWPLC_MODBUS_TCP_TASK_HOT_POLL_US
#define JWPLC_MODBUS_TCP_TASK_HOT_POLL_US 1500UL
#endif

// Sin clientes no tiene sentido revisar más seguido que con tráfico: cada
// revisión ocupa el bus SPI que comparten TFT, FRAM y SD.
#ifndef JWPLC_MODBUS_TCP_TASK_IDLE_POLL_US
#define JWPLC_MODBUS_TCP_TASK_IDLE_POLL_US JWPLC_MODBUS_TCP_TASK_HOT_POLL_US
#endif

#ifndef JWPLC_MODBUS_TCP_TASK_HOT_WINDOW_MS
#define JWPLC_MODBUS_TCP_TASK_HOT_WINDOW_MS 20UL
#endif

// Cuánto espera el servidor (en modo tarea) a que el programa suelte las tablas
// (lockData). Si no las suelta, responde la excepción 0x06 (Server Device Busy).
#ifndef JWPLC_MODBUS_TCP_SYNC_PERIOD_US
#define JWPLC_MODBUS_TCP_SYNC_PERIOD_US 1000UL // máx. espera de un valor de loop() hacia el SCADA
#endif

#ifndef JWPLC_MODBUS_TCP_DATA_LOCK_TIMEOUT_MS
#define JWPLC_MODBUS_TCP_DATA_LOCK_TIMEOUT_MS 100UL
#endif

enum JWPLCModbusTCPError : uint8_t
{
    JWPLC_MODBUS_TCP_OK = 0,
    JWPLC_MODBUS_TCP_NOT_STARTED,
    JWPLC_MODBUS_TCP_ETHERNET_NOT_READY,
    JWPLC_MODBUS_TCP_BUS_LOCK_TIMEOUT,
    JWPLC_MODBUS_TCP_INVALID_MBAP,
    JWPLC_MODBUS_TCP_INVALID_LENGTH,
    JWPLC_MODBUS_TCP_UNIT_ID_MISMATCH,
    JWPLC_MODBUS_TCP_INVALID_REGISTER_MAP,
    JWPLC_MODBUS_TCP_EXCEPTION,
    JWPLC_MODBUS_TCP_TIMEOUT,
    JWPLC_MODBUS_TCP_TRANSPORT_ERROR,
    JWPLC_MODBUS_TCP_BUSY
};

enum JWPLCModbusTCPServerState : uint8_t
{
    JWPLC_MODBUS_TCP_SERVER_STOPPED = 0,
    JWPLC_MODBUS_TCP_SERVER_WAIT_ETHERNET,
    JWPLC_MODBUS_TCP_SERVER_LISTENING,
    JWPLC_MODBUS_TCP_SERVER_CLIENT_ACTIVE,
    JWPLC_MODBUS_TCP_SERVER_ERROR
};

enum JWPLCModbusTCPExceptionCode : uint8_t
{
    JWPLC_MODBUS_TCP_EX_ILLEGAL_FUNCTION = 0x01,
    JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_ADDRESS = 0x02,
    JWPLC_MODBUS_TCP_EX_ILLEGAL_DATA_VALUE = 0x03,
    JWPLC_MODBUS_TCP_EX_SERVER_DEVICE_FAILURE = 0x04,
    JWPLC_MODBUS_TCP_EX_SERVER_DEVICE_BUSY = 0x06
};

struct JWPLCModbusTCPStats
{
    uint32_t clientConnections;
    uint32_t rxFrames;
    uint32_t txFrames;
    uint32_t requestsOk;
    uint32_t exceptionsSent;
    uint32_t protocolErrors;
    uint32_t frameTimeouts;
    uint32_t busLockTimeouts;
    uint32_t dataLockTimeouts; // modo tarea: tablas retenidas por el programa
};

#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
struct JWPLCModbusTCPSchedulerProfile
{
    uint8_t state;
    uint32_t completeFrames;
    uint32_t toWarm;
    uint32_t toActivePoll;
    uint32_t toCooldown;
    uint32_t toIdleInt;
    uint32_t activePollPasses;
    uint32_t fallbackPasses;
    uint32_t idleFallbackRealigns;
    uint32_t activeIdleExits;
    uint32_t nonActiveIdleExits;
    uint32_t lastFrameGapUs;
};
#endif

class JWPLC_ModbusTCPClass
{
public:
    JWPLC_ModbusTCPClass();

    // Server Modbus TCP. beginServer() no fuerza una inicialización Ethernet
    // síncrona: si el autoload todavía está obteniendo DHCP, task() espera
    // cooperativamente hasta que JWPLC_Ethernet esté READY.
    // Contrato actual: configurar una vez. Una llamada repetida con los mismos
    // parámetros es idempotente; intentar cambiarlos con servidor habilitado
    // devuelve BUSY. EthernetServer todavía no ofrece stop() del listener.
    bool beginServer(uint8_t unitId = JWPLC_MODBUS_TCP_DEFAULT_UNIT_ID,
                     uint16_t port = JWPLC_MODBUS_TCP_DEFAULT_PORT);

    // Debe llamarse con alta frecuencia desde loop() mientras el servicio esté
    // habilitado. Cada pasada limita el trabajo de RX para no monopolizar SPI.
    void task();
    void poll();

    // Motor del servidor, el mismo selector que JWPLC_ModbusRTU:
    //   ASYNC (por defecto): el servidor corre en su propia tarea (núcleo 1,
    //     prioridad 3) y responde aunque loop() esté ocupado.
    //   SYNC: el servidor responde entre vueltas de loop(), como hasta alpha.20.
    // En los dos motores el servidor responde desde una copia de trabajo de las
    // tablas que se sincroniza con las variables del sketch entre vueltas de
    // loop(): el SCADA nunca ve un valor de varios registros a medio escribir y
    // lo que escribe el SCADA llega al sketch al terminar la vuelta. Si el SCADA
    // y el sketch cambian el mismo registro en la misma vuelta, gana el SCADA.
    // SYNC se elige antes de beginServer(); ASYNC se puede pedir en cualquier momento.
    bool motor(JWPLCModbusMotor mode);
    JWPLCModbusMotor motor() const;

    // Orden de palabras de los valores de 32 bits vinculados (ABCD por defecto).
    void wordOrder(JWPLCModbusWordOrder order);
    JWPLCModbusWordOrder wordOrder() const;

    // Vinculación de variables: la dirección Modbus (offset desde 0) y la variable
    // o arreglo del sketch. Sirven bool, enteros de 8/16/32 bits y float; los de
    // 32 bits y float ocupan dos registros. Ejemplo:
    //   JWPLC_ModbusTCP.holding(2, temperatura);   // HR 2 y 3
    //   JWPLC_ModbusTCP.holding(10, consignas);    // float consignas[4] -> HR 10..17
    //   JWPLC_ModbusTCP.coil(0, marcha);           // bool
    // holding() y coil(): el SCADA lee y escribe. input() y discrete(): solo lee.
    template <typename T>
    bool holding(uint16_t address, T &variable) { return bind(BIND_HOLDING, address, (void *)&variable, typeOf<T>(), 1); }
    template <typename T, size_t N>
    bool holding(uint16_t address, T (&values)[N]) { return bind(BIND_HOLDING, address, (void *)values, typeOf<T>(), (uint16_t)N); }
    template <typename T>
    bool input(uint16_t address, T &variable) { return bind(BIND_INPUT, address, (void *)&variable, typeOf<T>(), 1); }
    template <typename T, size_t N>
    bool input(uint16_t address, T (&values)[N]) { return bind(BIND_INPUT, address, (void *)values, typeOf<T>(), (uint16_t)N); }
    template <typename T>
    bool coil(uint16_t address, T &variable) { return bind(BIND_COIL, address, (void *)&variable, bitTypeOf<T>(), 1); }
    template <typename T, size_t N>
    bool coil(uint16_t address, T (&values)[N]) { return bind(BIND_COIL, address, (void *)values, bitTypeOf<T>(), (uint16_t)N); }
    template <typename T>
    bool discrete(uint16_t address, T &variable) { return bind(BIND_DISCRETE, address, (void *)&variable, bitTypeOf<T>(), 1); }
    template <typename T, size_t N>
    bool discrete(uint16_t address, T (&values)[N]) { return bind(BIND_DISCRETE, address, (void *)values, bitTypeOf<T>(), (uint16_t)N); }

    // Avanzado: arranca la tarea con otro núcleo o prioridad. Con motor(ASYNC)
    // (por defecto) beginServer() ya la arranca en el núcleo 1, prioridad 3;
    // para elegir otros valores: motor(SYNC), beginServer() y luego beginTask().
    // El servidor atiende sus propias copias de las tablas y las sincroniza con
    // las del programa (y las variables vinculadas) al borde de cada loop(): el
    // programa no necesita lockData() para escribir desde loop(), solo para
    // tocar las tablas desde otra tarea suya. No se puede apagar sin reiniciar.
    bool beginTask(uint8_t core = JWPLC_MODBUS_TCP_TASK_CORE,
                   uint8_t priority = JWPLC_MODBUS_TCP_TASK_PRIORITY);
    bool taskRunning() const;
    bool lockData(uint32_t timeoutMs = JWPLC_MODBUS_TCP_DATA_LOCK_TIMEOUT_MS);
    void unlockData();

    bool serverEnabled() const;
    bool serverReady() const;
    bool clientConnected() const;
    uint8_t unitId() const;
    uint16_t port() const;
    JWPLCModbusTCPServerState serverState() const;

    void setFrameTimeoutMs(uint32_t timeoutMs);
    uint32_t frameTimeoutMs() const;

    // Cierre de conexiones inactivas (0 = nunca). Ver
    // JWPLC_MODBUS_TCP_CLIENT_IDLE_TIMEOUT_MS.
    void setClientIdleTimeoutMs(uint32_t timeoutMs);
    uint32_t clientIdleTimeoutMs() const;

    // Unit ID. Por defecto el Server responde a su Unit ID y también a 0 y
    // 255, los valores que usan muchos clientes Modbus TCP para un equipo
    // conectado directamente (Modbus Messaging on TCP/IP, §4.4.2).
    // setStrictUnitId(true) responde solo al Unit ID configurado.
    void setStrictUnitId(bool strict);
    bool strictUnitId() const;

    // Mapas Server. Coils y Discrete Inputs usan bits empaquetados LSB-first:
    // bit 0 del byte 0 = dirección 0, bit 1 = dirección 1, etc.
    void setCoils(uint8_t *bits, uint16_t count);
    uint16_t coilCount() const;
    bool getCoil(uint16_t address, bool &value) const;
    bool setCoil(uint16_t address, bool value);

    void setDiscreteInputs(const uint8_t *bits, uint16_t count);
    uint16_t discreteInputCount() const;
    bool getDiscreteInput(uint16_t address, bool &value) const;

    void setHoldingRegisters(uint16_t *registers, uint16_t count);
    uint16_t holdingRegisterCount() const;
    bool getHoldingRegister(uint16_t address, uint16_t &value) const;
    bool setHoldingRegister(uint16_t address, uint16_t value);

    void setInputRegisters(const uint16_t *registers, uint16_t count);
    uint16_t inputRegisterCount() const;
    bool getInputRegister(uint16_t address, uint16_t &value) const;

    JWPLCModbusTCPError lastError() const;
    const char *lastErrorString() const;
    const JWPLCModbusTCPStats &stats() const;
    void resetStats();

#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
    JWPLCModbusTCPSchedulerProfile jwplcSchedulerProfile() const;
    void jwplcSchedulerProfileReset();
#endif

    void printStatus(Print &out) const;

private:
    enum : uint8_t
    {
        BIND_COIL = 0,
        BIND_DISCRETE = 1,
        BIND_HOLDING = 2,
        BIND_INPUT = 3
    };
    enum : uint8_t
    {
        BIND_BOOL = 0,
        BIND_U8,
        BIND_S8,
        BIND_U16,
        BIND_S16,
        BIND_U32,
        BIND_S32,
        BIND_F32
    };
    template <typename T>
    static constexpr uint8_t typeOf()
    {
        typedef typename std::remove_cv<T>::type U;
        static_assert(std::is_same<U, bool>::value || std::is_same<U, float>::value ||
                          (std::is_integral<U>::value && (sizeof(U) == 1 || sizeof(U) == 2 || sizeof(U) == 4)),
                      "JWPLC_ModbusTCP: usa bool, enteros de 8/16/32 bits o float");
        return std::is_same<U, bool>::value    ? (uint8_t)BIND_BOOL
               : std::is_same<U, float>::value ? (uint8_t)BIND_F32
               : sizeof(U) == 1                ? (std::is_signed<U>::value ? (uint8_t)BIND_S8 : (uint8_t)BIND_U8)
               : sizeof(U) == 2                ? (std::is_signed<U>::value ? (uint8_t)BIND_S16 : (uint8_t)BIND_U16)
                                               : (std::is_signed<U>::value ? (uint8_t)BIND_S32 : (uint8_t)BIND_U32);
    }
    template <typename T>
    static constexpr uint8_t bitTypeOf()
    {
        static_assert(std::is_same<typename std::remove_cv<T>::type, bool>::value,
                      "JWPLC_ModbusTCP: coil() y discrete() vinculan variables bool");
        return BIND_BOOL;
    }
    struct Binding
    {
        void *ptr;
        uint16_t address;
        uint16_t count;
        uint8_t area;
        uint8_t type;
    };
    bool bind(uint8_t area, uint16_t address, void *ptr, uint8_t type, uint16_t count);
    bool rebuildLayout();
    void syncData(bool wait);
    bool syncDue();
    void syncBinding(const Binding &b, bool scadaWrote);
    static uint8_t regsPerItem(uint8_t type);

    uint8_t _bindingCount = 0;
    JWPLCModbusMotor _motor = ASYNC;
    JWPLCModbusWordOrder _wordOrder = ABCD;
    volatile bool _layoutDirty = true;
    volatile bool _scadaWrote = false;
    uint32_t _lastSyncUs = 0;
    // Copia de trabajo: lo que lee y escribe el servidor.
    uint8_t *_svCoils = nullptr;
    uint16_t _svCoilCount = 0;
    uint8_t *_svDiscrete = nullptr;
    uint16_t _svDiscreteCount = 0;
    uint16_t *_svHolding = nullptr;
    uint16_t _svHoldingCount = 0;
    uint16_t *_svInput = nullptr;
    uint16_t _svInputCount = 0;
    uint8_t *_wrCoils = nullptr;   // bits que escribió el SCADA desde la última sincronización
    uint8_t *_wrHolding = nullptr; // un bit por holding register

    // Modo tarea (alpha.21).
    volatile bool _taskMode = false;
    TaskHandle_t _taskHandle = nullptr;
    SemaphoreHandle_t _dataMutex = nullptr;
    void *_hotTimer = nullptr; // esp_timer_handle_t
    bool ensureDataMutex();
    void serviceOnce();
    void taskLoop();
    void waitPoll(uint32_t us);
    static void taskEntry(void *arg);
    static void hotTimerCallback(void *arg);
    bool processFunction(uint8_t functionCode,
                         const uint8_t *pdu,
                         uint16_t pduLength,
                         uint16_t &responseLength);

    bool _serverEnabled;
    bool _serverListening;
    bool _clientActive;
    bool _jwplcDropPending = false; // G10-I overlay only
    uint8_t _unitId;
    uint16_t _port;
    uint32_t _frameTimeoutMs;
    uint32_t _clientIdleTimeoutMs;
    bool _strictUnitId;
    uint32_t _lastRxMs;
    uint32_t _lastListenAttemptMs;

    bool _rxIntConfigured;
    uint8_t _rxIntSocket;
    uint32_t _rxIntLastServiceMs;
    bool _rxIntDrainActive;
    bool _rxIntHotPolling;
    uint32_t _rxIntHotUntilUs;

    uint8_t _rxLoadState;
    uint8_t _rxLoadFastStreak;
    uint8_t _rxLoadSlowStreak;
    uint32_t _rxLoadLastFrameUs;
    uint32_t _rxLoadLastFrameMs;

#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
    JWPLCModbusTCPSchedulerProfile _rxLoadProfile;
#endif

    EthernetServer _server;
    EthernetClient _client;

    // Conexiones conocidas por socket del W5500: el handle (con su token de
    // lease, para cerrarlas solo si siguen siendo las mismas), el puerto
    // remoto para contar conexiones nuevas y la última petición recibida.
    EthernetClient _peers[MAX_SOCK_NUM];
    uint16_t _peerPort[MAX_SOCK_NUM];
    uint32_t _peerLastRxMs[MAX_SOCK_NUM];
    uint32_t _lastPeerSweepMs = 0;
    uint8_t _peerSocket;
    uint8_t _peerMask;

    uint8_t *_coils;
    uint16_t _coilCount;
    const uint8_t *_discreteInputs;
    uint16_t _discreteInputCount;
    uint16_t *_holdingRegisters;
    uint16_t _holdingCount;
    const uint16_t *_inputRegisters;
    uint16_t _inputCount;

    uint8_t _rxBuffer[JWPLC_MODBUS_TCP_MAX_ADU];
    uint16_t _rxLength;
    uint16_t _expectedLength;
    uint8_t _txBuffer[JWPLC_MODBUS_TCP_MAX_ADU];

    JWPLCModbusTCPServerState _serverState;
    JWPLCModbusTCPError _lastError;
    JWPLCModbusTCPStats _stats;

    bool acquireBus(uint32_t timeoutMs);
    void releaseBus();
    void setError(JWPLCModbusTCPError error);
    void clearError();
    void resetRx();

    // Política interna W5500 INTn. Estas funciones no forman parte de la API
    // pública y sólo afectan al scheduler JWPLC_ModbusTCP.
    bool configureRxIntLocked(uint8_t socket);
    void disableRxIntLocked();
    void resetRxIntSoftware();
    bool shouldServiceRxInt(uint32_t nowMs);
    void ackRxIntLocked();
    void finishRxIntRsrDrainLocked();
    void noteRxIntChunkActivity();
    void noteRxIntFrameActivity(uint32_t nowMs);
    void finishRxIntService(bool rxDataKnownPending);
    void resetRxLoadAdaptiveState();
    void setRxLoadState(uint8_t state);

    void dropClient();
    void forgetPeer(uint8_t socket);
    void forgetAllPeers();
    void notePeerActivity(uint32_t nowMs);
    bool reapIdlePeer(uint32_t nowMs);
    void forgetClosedPeersLocked(uint32_t nowMs);
    bool unitIdAccepted(uint8_t unitId) const;
    bool serviceDeferredDrop();
    void ensureServerListening();
    void serviceServer();

    bool processRequest(uint16_t aduLength, uint16_t &responseLength);
    bool buildException(uint8_t functionCode,
                        JWPLCModbusTCPExceptionCode exceptionCode,
                        uint16_t &responseLength);
    bool sendResponse(uint16_t responseLength);

    bool processReadBits(uint8_t functionCode,
                         const uint8_t *map,
                         uint16_t mapCount,
                         const uint8_t *pdu,
                         uint16_t pduLength,
                         uint16_t &responseLength);
    bool processReadRegisters(uint8_t functionCode,
                              const uint16_t *map,
                              uint16_t mapCount,
                              const uint8_t *pdu,
                              uint16_t pduLength,
                              uint16_t &responseLength);
    bool processWriteSingleCoil(const uint8_t *pdu,
                                uint16_t pduLength,
                                uint16_t &responseLength);
    bool processWriteSingleRegister(const uint8_t *pdu,
                                    uint16_t pduLength,
                                    uint16_t &responseLength);
    bool processWriteMultipleCoils(const uint8_t *pdu,
                                   uint16_t pduLength,
                                   uint16_t &responseLength);
    bool processWriteMultipleRegisters(const uint8_t *pdu,
                                       uint16_t pduLength,
                                       uint16_t &responseLength);

    static uint16_t readU16BE(const uint8_t *p);
    static void writeU16BE(uint8_t *p, uint16_t value);
    static bool rangeValid(uint16_t start, uint16_t quantity, uint16_t count);
    static bool getPackedBit(const uint8_t *bits, uint16_t address);
    static void setPackedBit(uint8_t *bits, uint16_t address, bool value);

    // Al final de la clase: el arreglo (768 B) no debe alejar los miembros que usa
    // el camino de cada petición (rx/tx, stats, tablas) del rango de offset corto
    // de las cargas de Xtensa (l32i llega a 1020 B).
    Binding _bindings[JWPLC_MODBUS_TCP_MAX_BINDINGS];
};

extern JWPLC_ModbusTCPClass JWPLC_ModbusTCP;

#endif // JWPLC_MODBUS_TCP_H
