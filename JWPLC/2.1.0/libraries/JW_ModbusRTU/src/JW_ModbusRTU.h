#ifndef JW_MODBUS_RTU_H
#define JW_MODBUS_RTU_H

#include <Arduino.h>
#include <JW_RS485.h>

// Selector de motor del Master.
// ASYNC: request*() inicia la transaccion y retorna; task() la completa.
// SYNC: las funciones unificadas esperan la respuesta (bloqueante con timeout).
enum JWModbusMotor : uint8_t
{
    JW_MODBUS_SYNC = 0,
    JW_MODBUS_ASYNC = 1
};

#ifndef JW_MODBUS_RTU_DEFAULT_BAUD
#define JW_MODBUS_RTU_DEFAULT_BAUD 19200UL
#endif

#ifndef JW_MODBUS_RTU_DEFAULT_CONFIG
#define JW_MODBUS_RTU_DEFAULT_CONFIG SERIAL_8E1
#endif

#ifndef JW_MODBUS_RTU_DEFAULT_SLAVE_ID
#define JW_MODBUS_RTU_DEFAULT_SLAVE_ID 1
#endif

#ifndef JW_MODBUS_RTU_MAX_FRAME
#define JW_MODBUS_RTU_MAX_FRAME 256
#endif

enum JWModbusRTUError : uint8_t
{
    JW_MODBUS_OK = 0,
    JW_MODBUS_DISABLED,
    JW_MODBUS_NOT_STARTED,
    JW_MODBUS_INVALID_SLAVE_ID,
    JW_MODBUS_INVALID_REGISTER_MAP,
    JW_MODBUS_TIMEOUT,
    JW_MODBUS_CRC_ERROR,
    JW_MODBUS_EXCEPTION,
    JW_MODBUS_INVALID_RESPONSE,
    JW_MODBUS_BUFFER_OVERFLOW,
    JW_MODBUS_UNSUPPORTED_FUNCTION,
    JW_MODBUS_BUSY,
    JW_MODBUS_TRANSPORT_ERROR
};

enum JWModbusExceptionCode : uint8_t
{
    JW_MODBUS_EX_ILLEGAL_FUNCTION = 0x01,
    JW_MODBUS_EX_ILLEGAL_DATA_ADDRESS = 0x02,
    JW_MODBUS_EX_ILLEGAL_DATA_VALUE = 0x03,
    JW_MODBUS_EX_SLAVE_DEVICE_FAILURE = 0x04
};

enum JWModbusMasterState : uint8_t
{
    JW_MODBUS_MASTER_IDLE = 0,
    JW_MODBUS_MASTER_WAIT_RESPONSE,
    JW_MODBUS_MASTER_DONE,
    JW_MODBUS_MASTER_ERROR
};

struct JWModbusRTUStats
{
    uint32_t rxFrames;
    uint32_t txFrames;
    uint32_t requestsOk;
    uint32_t crcErrors;
    uint32_t exceptionsSent;
    uint32_t masterTimeouts;

    // H3B.3: contabilidad de transporte/framing para diagnostico.
    // Aditivo: no altera la semantica de los contadores historicos.
    uint64_t rxBytes;
    uint64_t txBytes;
    uint32_t serverDiscardedTails;
    uint64_t serverDiscardedBytes;

    // H3C.1: forma temporal de los tails descartados.
    uint32_t serverDiscardedLastLength;
    uint32_t serverDiscardedLastAgeUs;
    uint32_t serverDiscardedMaxAgeUs;
    uint32_t serverDiscardedLen1;
    uint32_t serverDiscardedLen2;
    uint32_t serverDiscardedLen3;
    uint32_t serverDiscardedLen4;
    uint32_t serverDiscardedLen5;
    uint32_t serverDiscardedLen6;
    uint32_t serverDiscardedLen7;
    uint32_t serverDiscardedLen8;
    uint32_t serverDiscardedLenGt8;
};

class JW_ModbusRTU
{
public:
    explicit JW_ModbusRTU(JW_RS485 &port);

    // Puerto RS-485 usado como transporte.

    /// Puerto RS-485 usado como transporte.
    JW_RS485 &port();

    /// Arranca Modbus RTU por RS-485: begin() como maestro; begin(id) o begin(id, baudios, SERIAL_8N1) como esclavo.
    bool begin();
    /// Arranca Modbus RTU por RS-485: begin() como maestro; begin(id) o begin(id, baudios, SERIAL_8N1) como esclavo.
    bool begin(uint8_t slaveId);
    /// Arranca Modbus RTU por RS-485: begin() como maestro; begin(id) o begin(id, baudios, SERIAL_8N1) como esclavo.
    bool begin(uint8_t slaveId, uint32_t baud, uint32_t config);
    /// Detiene Modbus RTU.
    void end();

    /// true cuando Modbus RTU está listo.
    bool isReady() const;
    /// ID de esclavo configurado (0 = maestro).
    uint8_t slaveId() const;
    /// Velocidad configurada (baudios).
    uint32_t baudRate() const;
    /// Velocidad real del puerto (baudios).
    uint32_t effectiveBaudRate() const;
    /// Formato de trama (SERIAL_8N1…).
    uint32_t config() const;

    // Selector publico de motor. ASYNC es el default del package.
    // Retorna false si se intenta cambiar durante una transaccion activa.

    /// Motor de transacciones: ASYNC (por defecto, no bloquea) o SYNC. false si hay una transacción activa.
    bool motor(JWModbusMotor mode);
    /// Motor de transacciones: ASYNC (por defecto, no bloquea) o SYNC. false si hay una transacción activa.
    JWModbusMotor motor() const;
    /// true si el motor es ASYNC (no bloqueante).
    bool asyncMotor() const;

    // Compatibilidad historica en milisegundos.

    /// Silencio entre tramas en ms (compatibilidad).
    void setFrameGapMs(uint16_t gapMs);
    /// Silencio entre tramas en ms.
    uint16_t frameGapMs() const;

    // Timing fino; el motor interno de framing usa microsegundos.

    /// Silencio entre tramas en µs.
    void setFrameGapUs(uint32_t gapUs);
    /// Silencio entre tramas en µs.
    uint32_t frameGapUs() const;

    // F3: seleccion de transporte TX. El default sigue siendo bloqueante
    // para conservar compatibilidad hasta cerrar la qualification.

    /// Avanzado: envío por cola (desactivado por defecto).
    void setQueuedTxEnabled(bool enabled);
    /// true si el envío por cola está habilitado.
    bool queuedTxEnabled() const;
    /// true si el envío por cola está en uso.
    bool queuedTxActive() const;

    // H3B: ruta RX por bloques. Se mantiene desactivada por defecto hasta
    // cerrar qualification; la ruta byte-a-byte histórica sigue disponible.

    /// Avanzado: recepción por bloques (desactivada por defecto).
    void setBulkRxEnabled(bool enabled);
    /// true si la recepción por bloques está habilitada.
    bool bulkRxEnabled() const;

    // H3C: framing estructural del Slave. Permite despachar requests locales
    // completas sin esperar frameGap y conservar prefijos incompletos durante
    // una ventana de recuperacion. Desactivado por defecto hasta qualification.

    /// Avanzado: el esclavo responde sin esperar el silencio de fin de trama (desactivado por defecto).
    void setEarlyServerDispatchEnabled(bool enabled);
    /// true si el despacho temprano del esclavo está habilitado.
    bool earlyServerDispatchEnabled() const;

    // Mapas Slave. Coils y Discrete Inputs usan bits empaquetados LSB-first:
    // bit 0 del byte 0 = direccion 0, bit 1 = direccion 1, etc.

    /// Esclavo: mapa de bobinas (coils) en bits empaquetados; bit 0 del byte 0 = dirección 0.
    void setCoils(uint8_t *bits, uint16_t count);
    /// Esclavo: cantidad de bobinas del mapa.
    uint16_t coilCount() const;
    /// Esclavo: lee la bobina address del mapa en value. false si no existe.
    bool getCoil(uint16_t address, bool &value) const;
    /// Esclavo: escribe la bobina address del mapa. false si no existe.
    bool setCoil(uint16_t address, bool value);

    /// Esclavo: mapa de entradas discretas en bits empaquetados; bit 0 del byte 0 = dirección 0.
    void setDiscreteInputs(const uint8_t *bits, uint16_t count);
    /// Esclavo: cantidad de entradas discretas del mapa.
    uint16_t discreteInputCount() const;
    /// Esclavo: lee la entrada discreta address del mapa en value.
    bool getDiscreteInput(uint16_t address, bool &value) const;

    /// Esclavo: mapa de registros holding (el maestro los lee y escribe).
    void setHoldingRegisters(uint16_t *registers, uint16_t count);
    /// Esclavo: cantidad de registros holding del mapa.
    uint16_t holdingRegisterCount() const;
    /// Esclavo: lee el registro holding address en value (p. ej. lo que escribió el maestro).
    bool getHoldingRegister(uint16_t address, uint16_t &value) const;
    /// Esclavo: escribe el registro holding address. false si no existe.
    bool setHoldingRegister(uint16_t address, uint16_t value);

    /// Esclavo: mapa de registros de entrada (el maestro solo los lee).
    void setInputRegisters(const uint16_t *registers, uint16_t count);
    /// Esclavo: cantidad de registros de entrada del mapa.
    uint16_t inputRegisterCount() const;
    /// Esclavo: lee el registro de entrada address en value.
    bool getInputRegister(uint16_t address, uint16_t &value) const;

    // Actividad Slave util para Remote I/O / fail-safe.

    /// Esclavo: true si ya llegó alguna petición válida del maestro.
    bool hasValidRequest() const;
    /// Esclavo: millis() de la última petición válida (para detectar maestro caído).
    uint32_t lastValidRequestMs() const;
    /// Esclavo: true si el maestro escribió alguna bobina.
    bool hasCoilWrite() const;
    /// Esclavo: millis() de la última escritura de bobinas.
    uint32_t lastCoilWriteMs() const;

    // Motor cooperativo. En modo Master debe llamarse con alta frecuencia
    // mientras haya una transaccion pendiente.

    /// Atiende Modbus RTU: llamarlo en cada vuelta de loop(), sin delay().
    void task();
    /// Igual que task() (compatibilidad).
    void poll();

    // API Master principal: inicia la transaccion y retorna de inmediato.
    // true = solicitud aceptada/iniciada, no significa que ya termino.
    // Destinos/sources de bits son buffers empaquetados LSB-first.

    /// Maestro (FC01): pide leer quantity bobinas desde startAddress; no espera. Termina cuando masterDone() da true.
    bool requestReadCoils(uint8_t targetSlaveId,
                          uint16_t startAddress,
                          uint16_t quantity,
                          uint8_t *destinationPacked,
                          uint32_t timeoutMs = 1000);

    /// Maestro (FC02): pide leer entradas discretas; no espera.
    bool requestReadDiscreteInputs(uint8_t targetSlaveId,
                                   uint16_t startAddress,
                                   uint16_t quantity,
                                   uint8_t *destinationPacked,
                                   uint32_t timeoutMs = 1000);

    /// Maestro (FC03): pide leer quantity registros holding desde startAddress en destination; no espera.
    bool requestReadHoldingRegisters(uint8_t targetSlaveId,
                                     uint16_t startAddress,
                                     uint16_t quantity,
                                     uint16_t *destination,
                                     uint32_t timeoutMs = 1000);

    /// Maestro (FC04): pide leer registros de entrada; no espera.
    bool requestReadInputRegisters(uint8_t targetSlaveId,
                                   uint16_t startAddress,
                                   uint16_t quantity,
                                   uint16_t *destination,
                                   uint32_t timeoutMs = 1000);

    /// Maestro (FC05): pide escribir una bobina; no espera.
    bool requestWriteSingleCoil(uint8_t targetSlaveId,
                                uint16_t address,
                                bool value,
                                uint32_t timeoutMs = 1000);

    /// Maestro (FC06): pide escribir un registro holding; no espera.
    bool requestWriteSingleRegister(uint8_t targetSlaveId,
                                    uint16_t address,
                                    uint16_t value,
                                    uint32_t timeoutMs = 1000);

    /// Maestro (FC15): pide escribir varias bobinas (bits empaquetados); no espera.
    bool requestWriteMultipleCoils(uint8_t targetSlaveId,
                                   uint16_t startAddress,
                                   uint16_t quantity,
                                   const uint8_t *sourcePacked,
                                   uint32_t timeoutMs = 1000);

    /// Maestro (FC16): pide escribir varios registros holding; no espera.
    bool requestWriteMultipleRegisters(uint8_t targetSlaveId,
                                       uint16_t startAddress,
                                       uint16_t quantity,
                                       const uint16_t *source,
                                       uint32_t timeoutMs = 1000);

    /// Maestro: true mientras hay una transacción en curso.
    bool masterBusy() const;
    /// Maestro: true una vez cuando termina la transacción (bien o mal).
    bool masterDone() const;
    /// Maestro: true si la última transacción salió bien.
    bool masterSucceeded() const;
    /// Maestro: estado de la transacción.
    JWModbusMasterState masterState() const;
    /// Maestro: resultado de la última transacción (error o sin error).
    JWModbusRTUError masterResult() const;
    /// Maestro: borra el resultado de la última transacción.
    void clearMasterResult();

    // API Master bloqueante explicita. Implementada sobre el mismo motor
    // cooperativo para evitar dos parsers/semanticas internas divergentes.

    /// Maestro (FC01) bloqueante: lee bobinas y espera la respuesta.
    bool readCoilsSync(uint8_t targetSlaveId,
                       uint16_t startAddress,
                       uint16_t quantity,
                       uint8_t *destinationPacked,
                       uint32_t timeoutMs = 1000);

    /// Maestro (FC02) bloqueante: lee entradas discretas y espera la respuesta.
    bool readDiscreteInputsSync(uint8_t targetSlaveId,
                                uint16_t startAddress,
                                uint16_t quantity,
                                uint8_t *destinationPacked,
                                uint32_t timeoutMs = 1000);

    /// Maestro (FC03) bloqueante: lee registros holding y espera la respuesta.
    bool readHoldingRegistersSync(uint8_t targetSlaveId,
                                  uint16_t startAddress,
                                  uint16_t quantity,
                                  uint16_t *destination,
                                  uint32_t timeoutMs = 1000);

    /// Maestro (FC04) bloqueante: lee registros de entrada y espera la respuesta.
    bool readInputRegistersSync(uint8_t targetSlaveId,
                                uint16_t startAddress,
                                uint16_t quantity,
                                uint16_t *destination,
                                uint32_t timeoutMs = 1000);

    /// Maestro (FC05) bloqueante: escribe una bobina y espera la respuesta.
    bool writeSingleCoilSync(uint8_t targetSlaveId,
                             uint16_t address,
                             bool value,
                             uint32_t timeoutMs = 1000);

    /// Maestro (FC06) bloqueante: escribe un registro y espera la respuesta.
    bool writeSingleRegisterSync(uint8_t targetSlaveId,
                                 uint16_t address,
                                 uint16_t value,
                                 uint32_t timeoutMs = 1000);

    /// Maestro (FC15) bloqueante: escribe varias bobinas y espera la respuesta.
    bool writeMultipleCoilsSync(uint8_t targetSlaveId,
                                uint16_t startAddress,
                                uint16_t quantity,
                                const uint8_t *sourcePacked,
                                uint32_t timeoutMs = 1000);

    /// Maestro (FC16) bloqueante: escribe varios registros y espera la respuesta.
    bool writeMultipleRegistersSync(uint8_t targetSlaveId,
                                    uint16_t startAddress,
                                    uint16_t quantity,
                                    const uint16_t *source,
                                    uint32_t timeoutMs = 1000);

    // API unificada por funcion. El nombre no cambia entre motores:
    // ASYNC -> inicia la transaccion y retorna si fue aceptada.
    // SYNC  -> retorna al completar la transaccion.

    /// Maestro (FC01): lee bobinas. Con motor ASYNC inicia y vuelve; con SYNC espera.
    bool readCoils(uint8_t targetSlaveId,
                   uint16_t startAddress,
                   uint16_t quantity,
                   uint8_t *destinationPacked,
                   uint32_t timeoutMs = 1000);

    /// Maestro (FC02): lee entradas discretas. ASYNC inicia y vuelve; SYNC espera.
    bool readDiscreteInputs(uint8_t targetSlaveId,
                            uint16_t startAddress,
                            uint16_t quantity,
                            uint8_t *destinationPacked,
                            uint32_t timeoutMs = 1000);

    /// Maestro (FC03): lee registros holding. ASYNC inicia y vuelve; SYNC espera.
    bool readHoldingRegisters(uint8_t targetSlaveId,
                              uint16_t startAddress,
                              uint16_t quantity,
                              uint16_t *destination,
                              uint32_t timeoutMs = 1000);

    /// Maestro (FC04): lee registros de entrada. ASYNC inicia y vuelve; SYNC espera.
    bool readInputRegisters(uint8_t targetSlaveId,
                            uint16_t startAddress,
                            uint16_t quantity,
                            uint16_t *destination,
                            uint32_t timeoutMs = 1000);

    /// Maestro (FC05): escribe una bobina. ASYNC inicia y vuelve; SYNC espera.
    bool writeSingleCoil(uint8_t targetSlaveId,
                         uint16_t address,
                         bool value,
                         uint32_t timeoutMs = 1000);

    /// Maestro (FC06): escribe un registro. ASYNC inicia y vuelve; SYNC espera.
    bool writeSingleRegister(uint8_t targetSlaveId,
                             uint16_t address,
                             uint16_t value,
                             uint32_t timeoutMs = 1000);

    /// Maestro (FC15): escribe varias bobinas. ASYNC inicia y vuelve; SYNC espera.
    bool writeMultipleCoils(uint8_t targetSlaveId,
                            uint16_t startAddress,
                            uint16_t quantity,
                            const uint8_t *sourcePacked,
                            uint32_t timeoutMs = 1000);

    /// Maestro (FC16): escribe varios registros. ASYNC inicia y vuelve; SYNC espera.
    bool writeMultipleRegisters(uint8_t targetSlaveId,
                                uint16_t startAddress,
                                uint16_t quantity,
                                const uint16_t *source,
                                uint32_t timeoutMs = 1000);

    // H3D: selector CRC para qualification. BITWISE sigue siendo el
    // default hasta cerrar el A/B de rendimiento.

    /// Avanzado: CRC por tabla en lugar de bit a bit.
    static void setCrcLookupEnabled(bool enabled);
    /// true si el CRC usa tabla.
    static bool crcLookupEnabled();

    /// Calcula el CRC16 Modbus de data.
    static uint16_t crc16(const uint8_t *data, size_t length);
    /// true si el CRC al final de frame es correcto.
    static bool checkCRC(const uint8_t *frame, size_t length);
    /// Agrega el CRC16 al final de frame.
    static void appendCRC(uint8_t *frame, size_t payloadLength);

    /// Último error.
    JWModbusRTUError lastError() const;
    /// Último error en texto.
    const char *lastErrorString() const;
    /// Configuración en texto (p. ej. "115200 8N1").
    const char *configString() const;
    /// Contadores de tramas, errores y tiempos.
    const JWModbusRTUStats &stats() const;
    /// Pone en cero los contadores de stats().
    void resetStats();
    /// Imprime el estado, p. ej. printStatus(Serial).
    void printStatus(Print &out) const;

private:
    enum JWModbusMasterOperation : uint8_t
    {
        JW_MODBUS_MASTER_OP_NONE = 0,
        JW_MODBUS_MASTER_OP_READ_COILS,
        JW_MODBUS_MASTER_OP_READ_DISCRETE_INPUTS,
        JW_MODBUS_MASTER_OP_READ_HOLDING_REGISTERS,
        JW_MODBUS_MASTER_OP_READ_INPUT_REGISTERS,
        JW_MODBUS_MASTER_OP_WRITE_SINGLE_COIL,
        JW_MODBUS_MASTER_OP_WRITE_SINGLE_REGISTER,
        JW_MODBUS_MASTER_OP_WRITE_MULTIPLE_COILS,
        JW_MODBUS_MASTER_OP_WRITE_MULTIPLE_REGISTERS
    };

    JW_RS485 *_port;
    bool _ready;
    uint8_t _slaveId;
    uint32_t _baud;
    uint32_t _config;
    uint16_t _frameGapMs;
    uint32_t _frameGapUs;
    JWModbusMotor _motor;
    bool _queuedTxEnabled;
    bool _bulkRxEnabled;
    bool _earlyServerDispatchEnabled;

    uint8_t *_coils;
    uint16_t _coilCount;
    const uint8_t *_discreteInputs;
    uint16_t _discreteInputCount;
    uint16_t *_holdingRegisters;
    uint16_t _holdingCount;
    const uint16_t *_inputRegisters;
    uint16_t _inputCount;

    bool _validRequestSeen;
    uint32_t _lastValidRequestMs;
    bool _coilWriteSeen;
    uint32_t _lastCoilWriteMs;

    uint8_t _rxBuffer[JW_MODBUS_RTU_MAX_FRAME];
    uint16_t _rxLength;
    uint32_t _lastByteUs;

    JWModbusRTUError _lastError;
    JWModbusRTUStats _stats;

    JWModbusMasterState _masterState;
    JWModbusMasterOperation _masterOperation;
    JWModbusRTUError _masterResult;
    uint8_t _masterTargetSlaveId;
    uint8_t _masterExpectedFunction;
    uint16_t _masterStartAddress;
    uint16_t _masterQuantity;
    uint16_t *_masterRegisterDestination;
    uint8_t *_masterBitDestination;
    uint16_t _masterWriteValue;
    uint32_t _masterStartMs;
    uint32_t _masterTimeoutMs;

    void clearRxBuffer();
    size_t writeTransport(const uint8_t *buffer, size_t size);
    void setError(JWModbusRTUError error);
    void clearError();

    void pollServer();
    void pollMaster();
    void resetMasterContext();
    void completeMasterTransaction(JWModbusRTUError result);
    bool processMasterFrame(const uint8_t *frame, uint16_t length);
    void drainRs485();
    bool finishSyncRequest(bool started);

    bool startReadBitsRequest(uint8_t functionCode,
                              JWModbusMasterOperation operation,
                              uint8_t targetSlaveId,
                              uint16_t startAddress,
                              uint16_t quantity,
                              uint8_t *destinationPacked,
                              uint32_t timeoutMs);

    bool startReadRegistersRequest(uint8_t functionCode,
                                   JWModbusMasterOperation operation,
                                   uint8_t targetSlaveId,
                                   uint16_t startAddress,
                                   uint16_t quantity,
                                   uint16_t *destination,
                                   uint32_t timeoutMs);

    bool startWriteSingleRequest(uint8_t functionCode,
                                 JWModbusMasterOperation operation,
                                 uint8_t targetSlaveId,
                                 uint16_t address,
                                 uint16_t value,
                                 uint32_t timeoutMs);

    bool processServerFrame(const uint8_t *frame, uint16_t length);
    void sendException(uint8_t functionCode, uint8_t exceptionCode);
    void sendFrame(uint8_t *frame, uint16_t payloadLength);

    bool handleReadBits(const uint8_t *frame,
                        uint16_t length,
                        bool broadcast,
                        uint8_t functionCode,
                        const uint8_t *map,
                        uint16_t count);

    bool handleReadRegisters(const uint8_t *frame,
                             uint16_t length,
                             bool broadcast,
                             uint8_t functionCode,
                             const uint16_t *map,
                             uint16_t count);

    bool handleWriteSingleCoil(const uint8_t *frame,
                               uint16_t length,
                               bool broadcast);
    bool handleWriteSingleRegister(const uint8_t *frame,
                                   uint16_t length,
                                   bool broadcast);
    bool handleWriteMultipleCoils(const uint8_t *frame,
                                  uint16_t length,
                                  bool broadcast);
    bool handleWriteMultipleRegisters(const uint8_t *frame,
                                      uint16_t length,
                                      bool broadcast);

    static bool packedBit(const uint8_t *map, uint16_t address);
    static void setPackedBit(uint8_t *map, uint16_t address, bool value);

    static bool _crcLookupEnabled;
    static uint16_t crc16Bitwise(const uint8_t *data, size_t length);
    static uint16_t crc16Lookup(const uint8_t *data, size_t length);
};


#endif // JW_MODBUS_RTU_H
