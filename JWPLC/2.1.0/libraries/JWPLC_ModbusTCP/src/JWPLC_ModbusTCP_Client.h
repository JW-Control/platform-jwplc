#ifndef JWPLC_MODBUS_TCP_CLIENT_H
#define JWPLC_MODBUS_TCP_CLIENT_H

#include <Arduino.h>
#include <IPAddress.h>
#include <JWPLC_Ethernet.h>
#include <jwplc_ethernet_async_tx.h>

#ifndef JWPLC_MODBUS_TCP_CLIENT_DEFAULT_PORT
#define JWPLC_MODBUS_TCP_CLIENT_DEFAULT_PORT 502
#endif

#ifndef JWPLC_MODBUS_TCP_CLIENT_DEFAULT_UNIT_ID
#define JWPLC_MODBUS_TCP_CLIENT_DEFAULT_UNIT_ID 1
#endif

#ifndef JWPLC_MODBUS_TCP_CLIENT_MAX_ADU
#define JWPLC_MODBUS_TCP_CLIENT_MAX_ADU 260
#endif

#ifndef JWPLC_MODBUS_TCP_CLIENT_RX_BUDGET
#define JWPLC_MODBUS_TCP_CLIENT_RX_BUDGET 64
#endif

enum JWPLCModbusTCPClientError : uint8_t
{
    JWPLC_MODBUS_TCP_CLIENT_OK = 0,
    JWPLC_MODBUS_TCP_CLIENT_NOT_CONFIGURED,
    JWPLC_MODBUS_TCP_CLIENT_ETHERNET_NOT_READY,
    JWPLC_MODBUS_TCP_CLIENT_BUS_LOCK_TIMEOUT,
    JWPLC_MODBUS_TCP_CLIENT_INVALID_ARGUMENT,
    JWPLC_MODBUS_TCP_CLIENT_BUSY,
    JWPLC_MODBUS_TCP_CLIENT_TIMEOUT,
    JWPLC_MODBUS_TCP_CLIENT_TRANSPORT_ERROR,
    JWPLC_MODBUS_TCP_CLIENT_INVALID_MBAP,
    JWPLC_MODBUS_TCP_CLIENT_TRANSACTION_MISMATCH,
    JWPLC_MODBUS_TCP_CLIENT_UNIT_ID_MISMATCH,
    JWPLC_MODBUS_TCP_CLIENT_FUNCTION_MISMATCH,
    JWPLC_MODBUS_TCP_CLIENT_EXCEPTION,
    JWPLC_MODBUS_TCP_CLIENT_INVALID_RESPONSE
};

enum JWPLCModbusTCPClientState : uint8_t
{
    JWPLC_MODBUS_TCP_CLIENT_IDLE = 0,
    JWPLC_MODBUS_TCP_CLIENT_WAIT_ETHERNET,
    JWPLC_MODBUS_TCP_CLIENT_CONNECTING,
    JWPLC_MODBUS_TCP_CLIENT_SENDING,
    JWPLC_MODBUS_TCP_CLIENT_WAIT_RESPONSE,
    JWPLC_MODBUS_TCP_CLIENT_DONE,
    JWPLC_MODBUS_TCP_CLIENT_ERROR
};

struct JWPLCModbusTCPClientStats
{
    uint32_t connections;
    uint32_t txFrames;
    uint32_t rxFrames;
    uint32_t requestsOk;
    uint32_t exceptions;
    uint32_t timeouts;
    uint32_t transportErrors;
    uint32_t protocolErrors;
    uint32_t busLockTimeouts;
};

class JWPLC_ModbusTCPClientClass
{
public:
    JWPLC_ModbusTCPClientClass();

    // Configura el endpoint remoto. La conexión se abre de forma lazy al
    // iniciar la primera request y luego se conserva para requests sucesivas.

    /// Configura el servidor remoto: IP, Unit ID (1) y puerto (502). La conexión se abre con la primera petición.
    bool begin(IPAddress serverIP,
               uint8_t unitId = JWPLC_MODBUS_TCP_CLIENT_DEFAULT_UNIT_ID,
               uint16_t port = JWPLC_MODBUS_TCP_CLIENT_DEFAULT_PORT);
    /// Cierra la conexión y olvida el servidor.
    void end();

    // Motor cooperativo. Debe llamarse con alta frecuencia mientras busy().

    /// Atiende el cliente: llamarlo en cada vuelta de loop(), sin delay().
    void task();
    /// Avanzado: igual que task() (compatibilidad).
    void poll();

    // Lecturas de bits. Igual que JWPLC_ModbusRTU, el destino usa bytes
    // empaquetados LSB-first y los bits sobrantes del último byte se limpian.

    /// Cliente (FC01): pide leer quantity bobinas desde startAddress; no espera. Termina cuando done() da true.
    bool requestReadCoils(uint16_t startAddress,
                          uint16_t quantity,
                          uint8_t *destinationPacked,
                          uint32_t timeoutMs = 1000);

    /// Cliente (FC02): pide leer entradas discretas; no espera.
    bool requestReadDiscreteInputs(uint16_t startAddress,
                                   uint16_t quantity,
                                   uint8_t *destinationPacked,
                                   uint32_t timeoutMs = 1000);

    // Lecturas de registros. FC03/FC04 comparten forma de respuesta.

    /// Cliente (FC03): pide leer quantity registros holding desde startAddress en destination; no espera.
    bool requestReadHoldingRegisters(uint16_t startAddress,
                                     uint16_t quantity,
                                     uint16_t *destination,
                                     uint32_t timeoutMs = 1000);

    /// Cliente (FC04): pide leer registros de entrada; no espera.
    bool requestReadInputRegisters(uint16_t startAddress,
                                   uint16_t quantity,
                                   uint16_t *destination,
                                   uint32_t timeoutMs = 1000);

    // Writes single. FC05/FC06 comparten respuesta echo address + value.

    /// Cliente (FC05): pide escribir una bobina; no espera.
    bool requestWriteSingleCoil(uint16_t address,
                                bool value,
                                uint32_t timeoutMs = 1000);

    /// Cliente (FC06): pide escribir un registro holding; no espera.
    bool requestWriteSingleRegister(uint16_t address,
                                    uint16_t value,
                                    uint32_t timeoutMs = 1000);

    // Writes múltiples. Los bits de FC15 se reciben empaquetados LSB-first.

    /// Cliente (FC15): pide escribir varias bobinas (bits empaquetados); no espera.
    bool requestWriteMultipleCoils(uint16_t startAddress,
                                   uint16_t quantity,
                                   const uint8_t *sourcePacked,
                                   uint32_t timeoutMs = 1000);

    /// Cliente (FC16): pide escribir varios registros holding; no espera.
    bool requestWriteMultipleRegisters(uint16_t startAddress,
                                       uint16_t quantity,
                                       const uint16_t *source,
                                       uint32_t timeoutMs = 1000);

    /// true si se llamó begin().
    bool configured() const;
    /// true si la conexión TCP con el servidor está abierta.
    bool sessionConnected() const;
    /// true mientras hay una petición en curso.
    bool busy() const;
    /// true una vez cuando termina la petición (bien o mal).
    bool done() const;
    /// true si la última petición salió bien.
    bool succeeded() const;
    /// Estado del cliente.
    JWPLCModbusTCPClientState state() const;
    /// Resultado de la última petición.
    JWPLCModbusTCPClientError result() const;
    /// Código de excepción Modbus de la última respuesta (0 = ninguna).
    uint8_t exceptionCode() const;
    /// Avanzado: ID de la última transacción.
    uint16_t transactionId() const;
    /// IP del servidor configurado.
    IPAddress serverIP() const;
    /// Puerto del servidor configurado.
    uint16_t serverPort() const;
    /// Unit ID del servidor configurado.
    uint8_t unitId() const;
    /// Borra el resultado de la última petición.
    void clearResult();

    /// Contadores de tramas, errores y tiempos.
    const JWPLCModbusTCPClientStats &stats() const;
    /// Pone en cero los contadores de stats().
    void resetStats();
    /// Resultado de la última petición en texto.
    const char *resultString() const;
    /// Imprime el estado, p. ej. printStatus(Serial).
    void printStatus(Print &out) const;

private:
    enum Operation : uint8_t
    {
        OP_NONE = 0,
        OP_READ_BITS,
        OP_READ_HOLDING_REGISTERS,
        OP_WRITE_SINGLE_REGISTER,
        OP_WRITE_MULTIPLE_COILS,
        OP_WRITE_MULTIPLE_REGISTERS
    };

    bool _configured;
    IPAddress _serverIP;
    uint16_t _serverPort;
    uint8_t _unitId;

    EthernetClient _tcpClient;
    JWPLC_EthernetAsyncTx _asyncTx;
    bool _sessionConnected;
    bool _connectStarted;
    bool _sendStarted;
    // G10-I: retener el objeto/socket hasta CLOSE o STALE real.
    bool _jwplcClosePending = false;

    JWPLCModbusTCPClientState _state;
    JWPLCModbusTCPClientError _result;
    Operation _operation;
    uint8_t _exceptionCode;

    uint16_t _nextTransactionId;
    uint16_t _activeTransactionId;
    uint8_t _expectedFunction;
    uint16_t _startAddress;
    uint16_t _quantity;
    uint16_t _writeValue;
    uint16_t *_registerDestination;
    uint8_t *_bitDestination;

    uint32_t _requestStartMs;
    uint32_t _timeoutMs;

    uint8_t _txBuffer[JWPLC_MODBUS_TCP_CLIENT_MAX_ADU];
    uint16_t _txLength;
    uint8_t _rxBuffer[JWPLC_MODBUS_TCP_CLIENT_MAX_ADU];
    uint16_t _rxLength;
    uint16_t _expectedRxLength;

    JWPLCModbusTCPClientStats _stats;

    bool acquireBus(uint32_t timeoutMs);
    void releaseBus();
    void resetRx();
    void resetTransactionContext();
    void closeSession();
    bool serviceDeferredClose();
    void fail(JWPLCModbusTCPClientError error, bool closeTransport);
    void completeSuccess();

    bool startRequest(Operation operation,
                      uint8_t functionCode,
                      uint16_t startAddress,
                      uint16_t quantity,
                      uint16_t writeValue,
                      uint16_t *destination,
                      uint32_t timeoutMs);

    bool startWriteMultipleRequest(Operation operation,
                                   uint8_t functionCode,
                                   uint16_t startAddress,
                                   uint16_t quantity,
                                   uint8_t byteCount,
                                   uint32_t timeoutMs);

    void serviceConnection();
    void serviceSend();
    void serviceResponse();
    bool processResponse();

    void buildReadHoldingRequest();
    void buildWriteSingleRegisterRequest();

    static uint16_t readU16BE(const uint8_t *p);
    static void writeU16BE(uint8_t *p, uint16_t value);
};

extern JWPLC_ModbusTCPClientClass JWPLC_ModbusTCPClient;

#endif // JWPLC_MODBUS_TCP_CLIENT_H
