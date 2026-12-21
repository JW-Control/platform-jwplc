#ifndef JWPLC_MODBUS_TCP_H
#define JWPLC_MODBUS_TCP_H

#include <Arduino.h>
#include <IPAddress.h>
#include <JWPLC_Ethernet.h>
#include "JWPLC_ModbusTCP_Client.h"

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
    JWPLC_MODBUS_TCP_EX_SERVER_DEVICE_FAILURE = 0x04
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

    /// Arranca el servidor Modbus TCP (por defecto Unit ID 1, puerto 502). Se atiende solo: loop() no necesita task().
    bool beginServer(uint8_t unitId = JWPLC_MODBUS_TCP_DEFAULT_UNIT_ID,
                     uint16_t port = JWPLC_MODBUS_TCP_DEFAULT_PORT);

    // Debe llamarse con alta frecuencia desde loop() mientras el servicio esté
    // habilitado. Cada pasada limita el trabajo de RX para no monopolizar SPI.

    /// Uso interno: el package atiende el servidor solo.
    void task();
    /// Uso interno: igual que task().
    void poll();

    /// true si se llamó beginServer().
    bool serverEnabled() const;
    /// true cuando el servidor escucha (red lista).
    bool serverReady() const;
    /// true si hay un cliente conectado (SCADA, HMI, PC…).
    bool clientConnected() const;
    /// Unit ID del servidor.
    uint8_t unitId() const;
    /// Puerto TCP del servidor (502 por defecto).
    uint16_t port() const;
    /// Avanzado: estado del servidor.
    JWPLCModbusTCPServerState serverState() const;

    /// Avanzado: tiempo máximo para recibir una trama completa (ms).
    void setFrameTimeoutMs(uint32_t timeoutMs);
    /// Avanzado: tiempo máximo para recibir una trama completa (ms).
    uint32_t frameTimeoutMs() const;

    // Cierre de conexiones inactivas (0 = nunca). Ver
    // JWPLC_MODBUS_TCP_CLIENT_IDLE_TIMEOUT_MS.

    /// Cierra la conexión de un cliente inactivo tras este tiempo (ms; 0 = nunca).
    void setClientIdleTimeoutMs(uint32_t timeoutMs);
    /// Tiempo de inactividad antes de cerrar la conexión (ms).
    uint32_t clientIdleTimeoutMs() const;

    // Unit ID. Por defecto el Server responde a su Unit ID y también a 0 y
    // 255, los valores que usan muchos clientes Modbus TCP para un equipo
    // conectado directamente (Modbus Messaging on TCP/IP, §4.4.2).
    // setStrictUnitId(true) responde solo al Unit ID configurado.

    /// true: responde solo a su Unit ID. Por defecto también responde a 0 y 255.
    void setStrictUnitId(bool strict);
    /// true si responde solo a su Unit ID.
    bool strictUnitId() const;

    // Mapas Server. Coils y Discrete Inputs usan bits empaquetados LSB-first:
    // bit 0 del byte 0 = dirección 0, bit 1 = dirección 1, etc.

    /// Servidor: mapa de bobinas (coils) en bits empaquetados; bit 0 del byte 0 = dirección 0.
    void setCoils(uint8_t *bits, uint16_t count);
    /// Servidor: cantidad de bobinas del mapa.
    uint16_t coilCount() const;
    /// Servidor: lee la bobina address del mapa en value. false si no existe.
    bool getCoil(uint16_t address, bool &value) const;
    /// Servidor: escribe la bobina address del mapa. false si no existe.
    bool setCoil(uint16_t address, bool value);

    /// Servidor: mapa de entradas discretas en bits empaquetados; bit 0 del byte 0 = dirección 0.
    void setDiscreteInputs(const uint8_t *bits, uint16_t count);
    /// Servidor: cantidad de entradas discretas del mapa.
    uint16_t discreteInputCount() const;
    /// Servidor: lee la entrada discreta address del mapa en value.
    bool getDiscreteInput(uint16_t address, bool &value) const;

    /// Servidor: mapa de registros holding (el cliente los lee y escribe).
    void setHoldingRegisters(uint16_t *registers, uint16_t count);
    /// Servidor: cantidad de registros holding del mapa.
    uint16_t holdingRegisterCount() const;
    /// Servidor: lee el registro holding address en value (p. ej. lo que escribió el cliente).
    bool getHoldingRegister(uint16_t address, uint16_t &value) const;
    /// Servidor: escribe el registro holding address. false si no existe.
    bool setHoldingRegister(uint16_t address, uint16_t value);

    /// Servidor: mapa de registros de entrada (el cliente solo los lee).
    void setInputRegisters(const uint16_t *registers, uint16_t count);
    /// Servidor: cantidad de registros de entrada del mapa.
    uint16_t inputRegisterCount() const;
    /// Servidor: lee el registro de entrada address en value.
    bool getInputRegister(uint16_t address, uint16_t &value) const;

    /// Último error.
    JWPLCModbusTCPError lastError() const;
    /// Último error en texto.
    const char *lastErrorString() const;
    /// Contadores de tramas, errores y tiempos.
    const JWPLCModbusTCPStats &stats() const;
    /// Pone en cero los contadores de stats().
    void resetStats();

#if JWPLC_MODBUS_TCP_ENABLE_PROFILE_HOOKS
    /// Avanzado: diagnóstico interno de tiempos.
    JWPLCModbusTCPSchedulerProfile jwplcSchedulerProfile() const;
    /// Avanzado: diagnóstico interno: reinicia los tiempos.
    void jwplcSchedulerProfileReset();
#endif

    /// Imprime el estado, p. ej. printStatus(Serial).
    void printStatus(Print &out) const;

private:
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
};

extern JWPLC_ModbusTCPClass JWPLC_ModbusTCP;

#endif // JWPLC_MODBUS_TCP_H
