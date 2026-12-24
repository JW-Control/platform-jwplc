#ifndef JWPLC_MODBUS_RTU_H
#define JWPLC_MODBUS_RTU_H

#include <Arduino.h>
#include <JWPLC_RS485.h>
#include <JW_ModbusRTU.h>

// JWPLC_ModbusRTU es una instancia de JW_ModbusRTU sobre el puerto integrado
// (JWPLC_RS485). La API publica no cambia; engine() da acceso al motor generico.

// El core jwcontrol publica JWPLCModbusMotor. La placa ESP32 generica del
// package no expone ese header: se declara aqui con los mismos valores.
#if __has_include(<jwplc_modbus_motor.h>)
#include <jwplc_modbus_motor.h>
#elif !defined(JWPLC_MODBUS_MOTOR_H)
#define JWPLC_MODBUS_MOTOR_H
enum JWPLCModbusMotor : uint8_t
{
    SYNC = 0,
    ASYNC = 1
};
#endif

#ifndef JWPLC_MODBUS_RTU_DEFAULT_BAUD
#define JWPLC_MODBUS_RTU_DEFAULT_BAUD 19200UL
#endif

#ifndef JWPLC_MODBUS_RTU_DEFAULT_CONFIG
#define JWPLC_MODBUS_RTU_DEFAULT_CONFIG SERIAL_8E1
#endif

#ifndef JWPLC_MODBUS_RTU_DEFAULT_SLAVE_ID
#define JWPLC_MODBUS_RTU_DEFAULT_SLAVE_ID 1
#endif

#ifndef JWPLC_MODBUS_RTU_MAX_FRAME
#define JWPLC_MODBUS_RTU_MAX_FRAME 256
#endif

enum JWPLCModbusRTUError : uint8_t
{
    JWPLC_MODBUS_OK = 0,
    JWPLC_MODBUS_DISABLED,
    JWPLC_MODBUS_NOT_STARTED,
    JWPLC_MODBUS_INVALID_SLAVE_ID,
    JWPLC_MODBUS_INVALID_REGISTER_MAP,
    JWPLC_MODBUS_TIMEOUT,
    JWPLC_MODBUS_CRC_ERROR,
    JWPLC_MODBUS_EXCEPTION,
    JWPLC_MODBUS_INVALID_RESPONSE,
    JWPLC_MODBUS_BUFFER_OVERFLOW,
    JWPLC_MODBUS_UNSUPPORTED_FUNCTION,
    JWPLC_MODBUS_BUSY,
    JWPLC_MODBUS_TRANSPORT_ERROR
};

enum JWPLCModbusExceptionCode : uint8_t
{
    JWPLC_MODBUS_EX_ILLEGAL_FUNCTION = 0x01,
    JWPLC_MODBUS_EX_ILLEGAL_DATA_ADDRESS = 0x02,
    JWPLC_MODBUS_EX_ILLEGAL_DATA_VALUE = 0x03,
    JWPLC_MODBUS_EX_SLAVE_DEVICE_FAILURE = 0x04
};

enum JWPLCModbusMasterState : uint8_t
{
    JWPLC_MODBUS_MASTER_IDLE = 0,
    JWPLC_MODBUS_MASTER_WAIT_RESPONSE,
    JWPLC_MODBUS_MASTER_DONE,
    JWPLC_MODBUS_MASTER_ERROR
};

// Mismo layout que JWModbusRTUStats.
typedef JWModbusRTUStats JWPLCModbusRTUStats;

class JWPLC_ModbusRTUClass;

/// Maestro Modbus RTU: el JWPLC pregunta a otros equipos del bus RS-485.
/// Se usa como `JWPLC_ModbusRTU.master.readHoldingRegisters(...)`.
class JWPLC_ModbusRTUMaster
{
public:
    /// Lee `quantity` bobinas (FC01) del esclavo `slaveId` desde `start` en `bits` (8 por byte).
    /// Con motor ASYNC solo la inicia: mire done()/succeeded(). Con SYNC espera la respuesta.
    bool readCoils(uint8_t slaveId, uint16_t start, uint16_t quantity, uint8_t *bits, uint32_t timeoutMs = 1000);
    /// Lee entradas discretas (FC02) en `bits` (8 por byte).
    bool readDiscreteInputs(uint8_t slaveId, uint16_t start, uint16_t quantity, uint8_t *bits, uint32_t timeoutMs = 1000);
    /// Lee registros holding (FC03) en el arreglo `registers`.
    bool readHoldingRegisters(uint8_t slaveId, uint16_t start, uint16_t quantity, uint16_t *registers, uint32_t timeoutMs = 1000);
    /// Lee registros de entrada (FC04) en el arreglo `registers`.
    bool readInputRegisters(uint8_t slaveId, uint16_t start, uint16_t quantity, uint16_t *registers, uint32_t timeoutMs = 1000);
    /// Escribe una bobina (FC05).
    bool writeSingleCoil(uint8_t slaveId, uint16_t address, bool value, uint32_t timeoutMs = 1000);
    /// Escribe un registro holding (FC06).
    bool writeSingleRegister(uint8_t slaveId, uint16_t address, uint16_t value, uint32_t timeoutMs = 1000);
    /// Escribe varias bobinas (FC15) desde `bits` (8 por byte).
    bool writeMultipleCoils(uint8_t slaveId, uint16_t start, uint16_t quantity, const uint8_t *bits, uint32_t timeoutMs = 1000);
    /// Escribe varios registros holding (FC16) desde el arreglo `registers`.
    bool writeMultipleRegisters(uint8_t slaveId, uint16_t start, uint16_t quantity, const uint16_t *registers, uint32_t timeoutMs = 1000);
    /// true mientras espera la respuesta de una petición.
    bool busy() const;
    /// true cuando terminó la última petición (bien o con error): luego clearResult().
    bool done() const;
    /// true si la última petición terminó bien.
    bool succeeded() const;
    /// Estado: JWPLC_MODBUS_MASTER_IDLE, _WAIT_RESPONSE, _DONE o _ERROR.
    JWPLCModbusMasterState state() const;
    /// Resultado de la última petición (JWPLC_MODBUS_OK, JWPLC_MODBUS_TIMEOUT…).
    JWPLCModbusRTUError result() const;
    /// Deja el maestro listo para la siguiente petición.
    void clearResult();

private:
    friend class JWPLC_ModbusRTUClass;
    explicit JWPLC_ModbusRTUMaster(JWPLC_ModbusRTUClass &owner) : _owner(owner) {}
    JWPLC_ModbusRTUMaster(const JWPLC_ModbusRTUMaster &) = delete;
    JWPLC_ModbusRTUMaster &operator=(const JWPLC_ModbusRTUMaster &) = delete;
    JWPLC_ModbusRTUClass &_owner;
};

/// Esclavo Modbus RTU: otro equipo (SCADA, HMI, PLC) lee y escribe datos del JWPLC.
/// Se usa como `JWPLC_ModbusRTU.slave.setHoldingRegisters(...)`.
class JWPLC_ModbusRTUSlave
{
public:
    /// Publica el arreglo `bits` como bobinas (FC01/05/15; 8 por byte).
    void setCoils(uint8_t *bits, uint16_t count);
    /// Publica el arreglo `bits` como entradas discretas (FC02; solo lectura).
    void setDiscreteInputs(const uint8_t *bits, uint16_t count);
    /// Publica el arreglo `registers` como registros holding (FC03/06/16).
    void setHoldingRegisters(uint16_t *registers, uint16_t count);
    /// Publica el arreglo `registers` como registros de entrada (FC04; solo lectura).
    void setInputRegisters(const uint16_t *registers, uint16_t count);
    /// Lee la bobina `address` en `value`. false si no existe.
    bool getCoil(uint16_t address, bool &value) const;
    /// Cambia la bobina `address`. false si no existe.
    bool setCoil(uint16_t address, bool value);
    /// Lee la entrada discreta `address` en `value`.
    bool getDiscreteInput(uint16_t address, bool &value) const;
    /// Lee el registro holding `address` en `value`.
    bool getHoldingRegister(uint16_t address, uint16_t &value) const;
    /// Cambia el registro holding `address`.
    bool setHoldingRegister(uint16_t address, uint16_t value);
    /// Lee el registro de entrada `address` en `value`.
    bool getInputRegister(uint16_t address, uint16_t &value) const;
    /// Cantidad de bobinas publicadas.
    uint16_t coilCount() const;
    /// Cantidad de entradas discretas publicadas.
    uint16_t discreteInputCount() const;
    /// Cantidad de registros holding publicados.
    uint16_t holdingRegisterCount() const;
    /// Cantidad de registros de entrada publicados.
    uint16_t inputRegisterCount() const;
    /// true si ya llegó alguna petición válida del maestro.
    bool hasValidRequest() const;
    /// millis() de la última petición válida (para detectar maestro caído).
    uint32_t lastValidRequestMs() const;
    /// true si el maestro escribió alguna bobina.
    bool hasCoilWrite() const;
    /// millis() de la última escritura de bobinas del maestro.
    uint32_t lastCoilWriteMs() const;

private:
    friend class JWPLC_ModbusRTUClass;
    explicit JWPLC_ModbusRTUSlave(JWPLC_ModbusRTUClass &owner) : _owner(owner) {}
    JWPLC_ModbusRTUSlave(const JWPLC_ModbusRTUSlave &) = delete;
    JWPLC_ModbusRTUSlave &operator=(const JWPLC_ModbusRTUSlave &) = delete;
    JWPLC_ModbusRTUClass &_owner;
};

class JWPLC_ModbusRTUClass
{
public:
    JWPLC_ModbusRTUClass();

    bool begin();
    bool begin(uint8_t slaveId);
    bool begin(uint8_t slaveId, uint32_t baud, uint32_t config);
    void end();

    bool isReady() const;
    uint8_t slaveId() const;
    uint32_t baudRate() const;
    uint32_t effectiveBaudRate() const;
    uint32_t config() const;

    // Selector publico de motor. ASYNC es el default del package.
    // Retorna false si se intenta cambiar durante una transaccion activa.
    bool motor(JWPLCModbusMotor mode);
    JWPLCModbusMotor motor() const;
    bool asyncMotor() const;

    // Compatibilidad historica en milisegundos.
    void setFrameGapMs(uint16_t gapMs);
    uint16_t frameGapMs() const;

    // Timing fino; el motor interno de framing usa microsegundos.
    void setFrameGapUs(uint32_t gapUs);
    uint32_t frameGapUs() const;

    // F3: seleccion de transporte TX. El default sigue siendo bloqueante
    // para conservar compatibilidad hasta cerrar la qualification.
    void setQueuedTxEnabled(bool enabled);
    bool queuedTxEnabled() const;
    bool queuedTxActive() const;

    // H3B: ruta RX por bloques. Se mantiene desactivada por defecto hasta
    // cerrar qualification; la ruta byte-a-byte histórica sigue disponible.
    void setBulkRxEnabled(bool enabled);
    bool bulkRxEnabled() const;

    // H3C: framing estructural del Slave. Permite despachar requests locales
    // completas sin esperar frameGap y conservar prefijos incompletos durante
    // una ventana de recuperacion. Desactivado por defecto hasta qualification.
    void setEarlyServerDispatchEnabled(bool enabled);
    bool earlyServerDispatchEnabled() const;

    // Mapas Slave. Coils y Discrete Inputs usan bits empaquetados LSB-first:
    // bit 0 del byte 0 = direccion 0, bit 1 = direccion 1, etc.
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

    // Actividad Slave util para Remote I/O / fail-safe.
    bool hasValidRequest() const;
    uint32_t lastValidRequestMs() const;
    bool hasCoilWrite() const;
    uint32_t lastCoilWriteMs() const;

    // Motor cooperativo. En modo Master debe llamarse con alta frecuencia
    // mientras haya una transaccion pendiente.
    void task();
    void poll();

    // API Master principal: inicia la transaccion y retorna de inmediato.
    // true = solicitud aceptada/iniciada, no significa que ya termino.
    // Destinos/sources de bits son buffers empaquetados LSB-first.
    bool requestReadCoils(uint8_t targetSlaveId,
                          uint16_t startAddress,
                          uint16_t quantity,
                          uint8_t *destinationPacked,
                          uint32_t timeoutMs = 1000);

    bool requestReadDiscreteInputs(uint8_t targetSlaveId,
                                   uint16_t startAddress,
                                   uint16_t quantity,
                                   uint8_t *destinationPacked,
                                   uint32_t timeoutMs = 1000);

    bool requestReadHoldingRegisters(uint8_t targetSlaveId,
                                     uint16_t startAddress,
                                     uint16_t quantity,
                                     uint16_t *destination,
                                     uint32_t timeoutMs = 1000);

    bool requestReadInputRegisters(uint8_t targetSlaveId,
                                   uint16_t startAddress,
                                   uint16_t quantity,
                                   uint16_t *destination,
                                   uint32_t timeoutMs = 1000);

    bool requestWriteSingleCoil(uint8_t targetSlaveId,
                                uint16_t address,
                                bool value,
                                uint32_t timeoutMs = 1000);

    bool requestWriteSingleRegister(uint8_t targetSlaveId,
                                    uint16_t address,
                                    uint16_t value,
                                    uint32_t timeoutMs = 1000);

    bool requestWriteMultipleCoils(uint8_t targetSlaveId,
                                   uint16_t startAddress,
                                   uint16_t quantity,
                                   const uint8_t *sourcePacked,
                                   uint32_t timeoutMs = 1000);

    bool requestWriteMultipleRegisters(uint8_t targetSlaveId,
                                       uint16_t startAddress,
                                       uint16_t quantity,
                                       const uint16_t *source,
                                       uint32_t timeoutMs = 1000);

    bool masterBusy() const;
    bool masterDone() const;
    bool masterSucceeded() const;
    JWPLCModbusMasterState masterState() const;
    JWPLCModbusRTUError masterResult() const;
    void clearMasterResult();

    // API Master bloqueante explicita. Implementada sobre el mismo motor
    // cooperativo para evitar dos parsers/semanticas internas divergentes.
    bool readCoilsSync(uint8_t targetSlaveId,
                       uint16_t startAddress,
                       uint16_t quantity,
                       uint8_t *destinationPacked,
                       uint32_t timeoutMs = 1000);

    bool readDiscreteInputsSync(uint8_t targetSlaveId,
                                uint16_t startAddress,
                                uint16_t quantity,
                                uint8_t *destinationPacked,
                                uint32_t timeoutMs = 1000);

    bool readHoldingRegistersSync(uint8_t targetSlaveId,
                                  uint16_t startAddress,
                                  uint16_t quantity,
                                  uint16_t *destination,
                                  uint32_t timeoutMs = 1000);

    bool readInputRegistersSync(uint8_t targetSlaveId,
                                uint16_t startAddress,
                                uint16_t quantity,
                                uint16_t *destination,
                                uint32_t timeoutMs = 1000);

    bool writeSingleCoilSync(uint8_t targetSlaveId,
                             uint16_t address,
                             bool value,
                             uint32_t timeoutMs = 1000);

    bool writeSingleRegisterSync(uint8_t targetSlaveId,
                                 uint16_t address,
                                 uint16_t value,
                                 uint32_t timeoutMs = 1000);

    bool writeMultipleCoilsSync(uint8_t targetSlaveId,
                                uint16_t startAddress,
                                uint16_t quantity,
                                const uint8_t *sourcePacked,
                                uint32_t timeoutMs = 1000);

    bool writeMultipleRegistersSync(uint8_t targetSlaveId,
                                    uint16_t startAddress,
                                    uint16_t quantity,
                                    const uint16_t *source,
                                    uint32_t timeoutMs = 1000);

    // API unificada por funcion. El nombre no cambia entre motores:
    // ASYNC -> inicia la transaccion y retorna si fue aceptada.
    // SYNC  -> retorna al completar la transaccion.
    bool readCoils(uint8_t targetSlaveId,
                   uint16_t startAddress,
                   uint16_t quantity,
                   uint8_t *destinationPacked,
                   uint32_t timeoutMs = 1000);

    bool readDiscreteInputs(uint8_t targetSlaveId,
                            uint16_t startAddress,
                            uint16_t quantity,
                            uint8_t *destinationPacked,
                            uint32_t timeoutMs = 1000);

    bool readHoldingRegisters(uint8_t targetSlaveId,
                              uint16_t startAddress,
                              uint16_t quantity,
                              uint16_t *destination,
                              uint32_t timeoutMs = 1000);

    bool readInputRegisters(uint8_t targetSlaveId,
                            uint16_t startAddress,
                            uint16_t quantity,
                            uint16_t *destination,
                            uint32_t timeoutMs = 1000);

    bool writeSingleCoil(uint8_t targetSlaveId,
                         uint16_t address,
                         bool value,
                         uint32_t timeoutMs = 1000);

    bool writeSingleRegister(uint8_t targetSlaveId,
                             uint16_t address,
                             uint16_t value,
                             uint32_t timeoutMs = 1000);

    bool writeMultipleCoils(uint8_t targetSlaveId,
                            uint16_t startAddress,
                            uint16_t quantity,
                            const uint8_t *sourcePacked,
                            uint32_t timeoutMs = 1000);

    bool writeMultipleRegisters(uint8_t targetSlaveId,
                                uint16_t startAddress,
                                uint16_t quantity,
                                const uint16_t *source,
                                uint32_t timeoutMs = 1000);

    // H3D: selector CRC para qualification. BITWISE sigue siendo el
    // default hasta cerrar el A/B de rendimiento.
    static void setCrcLookupEnabled(bool enabled);
    static bool crcLookupEnabled();

    static uint16_t crc16(const uint8_t *data, size_t length);
    static bool checkCRC(const uint8_t *frame, size_t length);
    static void appendCRC(uint8_t *frame, size_t payloadLength);

    JWPLCModbusRTUError lastError() const;
    const char *lastErrorString() const;
    const char *configString() const;
    const JWPLCModbusRTUStats &stats() const;
    void resetStats();
    void printStatus(Print &out) const;

    // Instancia generica JW_ModbusRTU que ejecuta el motor.
    JW_ModbusRTU &engine();

    /// Funciones de maestro: `JWPLC_ModbusRTU.master.readHoldingRegisters(...)`.
    JWPLC_ModbusRTUMaster master;
    /// Funciones de esclavo: `JWPLC_ModbusRTU.slave.setHoldingRegisters(...)`.
    JWPLC_ModbusRTUSlave slave;

private:
    JW_ModbusRTU _impl;
};

// Las funciones de .master y .slave llaman a las de siempre (que siguen
// disponibles con su nombre largo, por compatibilidad con sketches y OpenPLC).
inline bool JWPLC_ModbusRTUMaster::readCoils(uint8_t s, uint16_t a, uint16_t n, uint8_t *b, uint32_t t) { return _owner.readCoils(s, a, n, b, t); }
inline bool JWPLC_ModbusRTUMaster::readDiscreteInputs(uint8_t s, uint16_t a, uint16_t n, uint8_t *b, uint32_t t) { return _owner.readDiscreteInputs(s, a, n, b, t); }
inline bool JWPLC_ModbusRTUMaster::readHoldingRegisters(uint8_t s, uint16_t a, uint16_t n, uint16_t *r, uint32_t t) { return _owner.readHoldingRegisters(s, a, n, r, t); }
inline bool JWPLC_ModbusRTUMaster::readInputRegisters(uint8_t s, uint16_t a, uint16_t n, uint16_t *r, uint32_t t) { return _owner.readInputRegisters(s, a, n, r, t); }
inline bool JWPLC_ModbusRTUMaster::writeSingleCoil(uint8_t s, uint16_t a, bool v, uint32_t t) { return _owner.writeSingleCoil(s, a, v, t); }
inline bool JWPLC_ModbusRTUMaster::writeSingleRegister(uint8_t s, uint16_t a, uint16_t v, uint32_t t) { return _owner.writeSingleRegister(s, a, v, t); }
inline bool JWPLC_ModbusRTUMaster::writeMultipleCoils(uint8_t s, uint16_t a, uint16_t n, const uint8_t *b, uint32_t t) { return _owner.writeMultipleCoils(s, a, n, b, t); }
inline bool JWPLC_ModbusRTUMaster::writeMultipleRegisters(uint8_t s, uint16_t a, uint16_t n, const uint16_t *r, uint32_t t) { return _owner.writeMultipleRegisters(s, a, n, r, t); }
inline bool JWPLC_ModbusRTUMaster::busy() const { return _owner.masterBusy(); }
inline bool JWPLC_ModbusRTUMaster::done() const { return _owner.masterDone(); }
inline bool JWPLC_ModbusRTUMaster::succeeded() const { return _owner.masterSucceeded(); }
inline JWPLCModbusMasterState JWPLC_ModbusRTUMaster::state() const { return _owner.masterState(); }
inline JWPLCModbusRTUError JWPLC_ModbusRTUMaster::result() const { return _owner.masterResult(); }
inline void JWPLC_ModbusRTUMaster::clearResult() { _owner.clearMasterResult(); }

inline void JWPLC_ModbusRTUSlave::setCoils(uint8_t *b, uint16_t n) { _owner.setCoils(b, n); }
inline void JWPLC_ModbusRTUSlave::setDiscreteInputs(const uint8_t *b, uint16_t n) { _owner.setDiscreteInputs(b, n); }
inline void JWPLC_ModbusRTUSlave::setHoldingRegisters(uint16_t *r, uint16_t n) { _owner.setHoldingRegisters(r, n); }
inline void JWPLC_ModbusRTUSlave::setInputRegisters(const uint16_t *r, uint16_t n) { _owner.setInputRegisters(r, n); }
inline bool JWPLC_ModbusRTUSlave::getCoil(uint16_t a, bool &v) const { return _owner.getCoil(a, v); }
inline bool JWPLC_ModbusRTUSlave::setCoil(uint16_t a, bool v) { return _owner.setCoil(a, v); }
inline bool JWPLC_ModbusRTUSlave::getDiscreteInput(uint16_t a, bool &v) const { return _owner.getDiscreteInput(a, v); }
inline bool JWPLC_ModbusRTUSlave::getHoldingRegister(uint16_t a, uint16_t &v) const { return _owner.getHoldingRegister(a, v); }
inline bool JWPLC_ModbusRTUSlave::setHoldingRegister(uint16_t a, uint16_t v) { return _owner.setHoldingRegister(a, v); }
inline bool JWPLC_ModbusRTUSlave::getInputRegister(uint16_t a, uint16_t &v) const { return _owner.getInputRegister(a, v); }
inline uint16_t JWPLC_ModbusRTUSlave::coilCount() const { return _owner.coilCount(); }
inline uint16_t JWPLC_ModbusRTUSlave::discreteInputCount() const { return _owner.discreteInputCount(); }
inline uint16_t JWPLC_ModbusRTUSlave::holdingRegisterCount() const { return _owner.holdingRegisterCount(); }
inline uint16_t JWPLC_ModbusRTUSlave::inputRegisterCount() const { return _owner.inputRegisterCount(); }
inline bool JWPLC_ModbusRTUSlave::hasValidRequest() const { return _owner.hasValidRequest(); }
inline uint32_t JWPLC_ModbusRTUSlave::lastValidRequestMs() const { return _owner.lastValidRequestMs(); }
inline bool JWPLC_ModbusRTUSlave::hasCoilWrite() const { return _owner.hasCoilWrite(); }
inline uint32_t JWPLC_ModbusRTUSlave::lastCoilWriteMs() const { return _owner.lastCoilWriteMs(); }

extern JWPLC_ModbusRTUClass JWPLC_ModbusRTU;

#endif // JWPLC_MODBUS_RTU_H
