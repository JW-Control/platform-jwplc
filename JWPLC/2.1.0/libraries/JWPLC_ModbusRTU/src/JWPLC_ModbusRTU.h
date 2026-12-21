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

class JWPLC_ModbusRTUClass
{
public:
    JWPLC_ModbusRTUClass();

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
    /// Avanzado: velocidad real del puerto (baudios).
    uint32_t effectiveBaudRate() const;
    /// Formato de trama (SERIAL_8N1…).
    uint32_t config() const;

    // Selector publico de motor. ASYNC es el default del package.
    // Retorna false si se intenta cambiar durante una transaccion activa.

    /// Avanzado: motor de transacciones: ASYNC (por defecto, no bloquea) o SYNC. false si hay una transacción activa.
    bool motor(JWPLCModbusMotor mode);
    /// Avanzado: motor de transacciones: ASYNC (por defecto, no bloquea) o SYNC. false si hay una transacción activa.
    JWPLCModbusMotor motor() const;
    /// Avanzado: true si el motor es ASYNC (no bloqueante).
    bool asyncMotor() const;

    // Compatibilidad historica en milisegundos.

    /// Avanzado: silencio entre tramas en ms (compatibilidad).
    void setFrameGapMs(uint16_t gapMs);
    /// Avanzado: silencio entre tramas en ms.
    uint16_t frameGapMs() const;

    // Timing fino; el motor interno de framing usa microsegundos.

    /// Avanzado: silencio entre tramas en µs.
    void setFrameGapUs(uint32_t gapUs);
    /// Avanzado: silencio entre tramas en µs.
    uint32_t frameGapUs() const;

    // F3: seleccion de transporte TX. El default sigue siendo bloqueante
    // para conservar compatibilidad hasta cerrar la qualification.

    /// Avanzado: envío por cola (desactivado por defecto).
    void setQueuedTxEnabled(bool enabled);
    /// Avanzado: true si el envío por cola está habilitado.
    bool queuedTxEnabled() const;
    /// Avanzado: true si el envío por cola está en uso.
    bool queuedTxActive() const;

    // H3B: ruta RX por bloques. Se mantiene desactivada por defecto hasta
    // cerrar qualification; la ruta byte-a-byte histórica sigue disponible.

    /// Avanzado: recepción por bloques (desactivada por defecto).
    void setBulkRxEnabled(bool enabled);
    /// Avanzado: true si la recepción por bloques está habilitada.
    bool bulkRxEnabled() const;

    // H3C: framing estructural del Slave. Permite despachar requests locales
    // completas sin esperar frameGap y conservar prefijos incompletos durante
    // una ventana de recuperacion. Desactivado por defecto hasta qualification.

    /// Avanzado: el esclavo responde sin esperar el silencio de fin de trama (desactivado por defecto).
    void setEarlyServerDispatchEnabled(bool enabled);
    /// Avanzado: true si el despacho temprano del esclavo está habilitado.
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
    /// Avanzado: igual que task() (compatibilidad).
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
    /// Avanzado: maestro: estado de la transacción.
    JWPLCModbusMasterState masterState() const;
    /// Maestro: resultado de la última transacción (error o sin error).
    JWPLCModbusRTUError masterResult() const;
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
    /// Avanzado: true si el CRC usa tabla.
    static bool crcLookupEnabled();

    /// Avanzado: calcula el CRC16 Modbus de data.
    static uint16_t crc16(const uint8_t *data, size_t length);
    /// Avanzado: true si el CRC al final de frame es correcto.
    static bool checkCRC(const uint8_t *frame, size_t length);
    /// Avanzado: agrega el CRC16 al final de frame.
    static void appendCRC(uint8_t *frame, size_t payloadLength);

    /// Último error.
    JWPLCModbusRTUError lastError() const;
    /// Último error en texto.
    const char *lastErrorString() const;
    /// Configuración en texto (p. ej. "115200 8N1").
    const char *configString() const;
    /// Contadores de tramas, errores y tiempos.
    const JWPLCModbusRTUStats &stats() const;
    /// Pone en cero los contadores de stats().
    void resetStats();
    /// Imprime el estado, p. ej. printStatus(Serial).
    void printStatus(Print &out) const;

    // Instancia generica JW_ModbusRTU que ejecuta el motor.

    /// Avanzado: motor JW_ModbusRTU interno.
    JW_ModbusRTU &engine();

private:
    JW_ModbusRTU _impl;
};

extern JWPLC_ModbusRTUClass JWPLC_ModbusRTU;

#endif // JWPLC_MODBUS_RTU_H
