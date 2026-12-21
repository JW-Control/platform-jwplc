#ifndef JWPLC_RS485_H
#define JWPLC_RS485_H

#include <Arduino.h>
#include "jwplc_hardware_config.h"
#include <JW_RS485.h>

// JWPLC_RS485 es una instancia de JW_RS485 preconfigurada para el puerto
// integrado del JWPLC (Serial2, pines y AutoDirection de jwplc_hardware_config.h).
// La API publica no cambia; port() da acceso a la instancia generica.

#ifndef JWPLC_RS485_DEFAULT_BAUD
#define JWPLC_RS485_DEFAULT_BAUD 115200UL
#endif

#ifndef JWPLC_RS485_DEFAULT_CONFIG
#define JWPLC_RS485_DEFAULT_CONFIG SERIAL_8N1
#endif

// ESP32 clasico: REF_TICK produce un error medido de +0.6441 % a
// 230400 baud. La policy del puerto RS-485 JWPLC fuerza APB antes de begin().
// Otros SoC conservan la seleccion del core hasta qualification propia.
#ifndef JWPLC_RS485_FORCE_APB_CLOCK
#if defined(CONFIG_IDF_TARGET_ESP32)
#define JWPLC_RS485_FORCE_APB_CLOCK 1
#else
#define JWPLC_RS485_FORCE_APB_CLOCK 0
#endif
#endif

enum JWPLCRS485Error : uint8_t
{
    JWPLC_RS485_OK = 0,
    JWPLC_RS485_DISABLED,
    JWPLC_RS485_NOT_STARTED,
    JWPLC_RS485_INVALID_SERIAL,
    JWPLC_RS485_UNKNOWN_ERROR,
    JWPLC_RS485_CLOCK_SOURCE_FAILED
};

class JWPLC_RS485Class : public Stream
{
public:
    JWPLC_RS485Class();

    /// Abre el RS-485 (A/B). Sin argumentos 115200 8N1; begin(baudios) o begin(baudios, SERIAL_8N1).
    bool begin();
    /// Abre el RS-485 (A/B). Sin argumentos 115200 8N1; begin(baudios) o begin(baudios, SERIAL_8N1).
    bool begin(uint32_t baud);
    /// Abre el RS-485 (A/B). Sin argumentos 115200 8N1; begin(baudios) o begin(baudios, SERIAL_8N1).
    bool begin(uint32_t baud, uint32_t config);
    /// Cierra el RS-485.
    void end();

    /// true si el RS-485 está abierto.
    bool isEnabled() const;
    /// true cuando el RS-485 está listo.
    bool isReady() const;

    /// Velocidad configurada (baudios).
    uint32_t baudRate() const;
    /// Avanzado: velocidad real del puerto (baudios).
    uint32_t effectiveBaudRate() const;
    /// Formato de trama (SERIAL_8N1…).
    uint32_t config() const;
    /// Avanzado: true si el transceptor cambia de dirección solo (hardware AutoDirection).
    bool autoDirection() const;
    /// Avanzado: diagnóstico: true si el UART usa el reloj APB.
    bool apbClockForced() const;
    /// Avanzado: diagnóstico: reloj del UART en texto.
    const char *clockSourceString() const;
    /// Avanzado: tamaño del búfer de envío (bytes).
    size_t txBufferSize() const;
    /// Avanzado: true si writeQueued() puede encolar sin esperar.
    bool queuedWriteSupported() const;

    /// millis() del último byte enviado o recibido.
    uint32_t lastActivityMs() const;
    /// Avanzado: millis() del último byte recibido.
    uint32_t lastRxActivityMs() const;
    /// Avanzado: millis() del último byte enviado.
    uint32_t lastTxActivityMs() const;
    /// true si hubo tráfico en los últimos windowMs ms.
    bool hasRecentActivity(uint32_t windowMs) const;

    /// Avanzado: pin RX del UART del RS-485.
    int8_t rxPin() const;
    /// Avanzado: pin TX del UART del RS-485.
    int8_t txPin() const;

    /// Bytes recibidos esperando lectura.
    int available();
    /// Próximo byte recibido sin sacarlo (-1 si no hay).
    int peek();
    /// Lee un byte recibido (-1 si no hay).
    int read();

    // Ruta RX por bloques. Lee hasta maxSize bytes actualmente disponibles
    // y agrupa la telemetria de actividad en una sola actualizacion.

    /// Avanzado: lee hasta maxSize bytes de lo recibido en buffer; devuelve cuántos leyó.
    size_t readAvailable(uint8_t *buffer, size_t maxSize);

    /// Envía un byte o un bloque por RS-485 (espera a que salga).
    size_t write(uint8_t data) override;
    /// Envía un byte o un bloque por RS-485 (espera a que salga).
    size_t write(const uint8_t *buffer, size_t size) override;

    // Ruta aditiva para hardware AutoDirection. Encola y retorna sin flush.
    // Si el hardware no la soporta, cae de forma segura al write bloqueante.

    /// Avanzado: encola bytes para enviar sin esperar (si el hardware no puede, envía como write()).
    size_t writeQueued(uint8_t data);
    /// Avanzado: encola bytes para enviar sin esperar (si el hardware no puede, envía como write()).
    size_t writeQueued(const uint8_t *buffer, size_t size);

    using Print::write;

    /// Espera a que salga todo lo enviado.
    void flush();

    /// Avanzado: el puerto como Stream.
    Stream &stream();
    /// Avanzado: el HardwareSerial interno.
    HardwareSerial &serial();

    /// Último error.
    JWPLCRS485Error lastError() const;
    /// Último error en texto.
    const char *lastErrorString() const;
    /// Estado en texto.
    const char *statusString() const;
    /// Configuración en texto (p. ej. "9600 8N1").
    const char *configString() const;

    /// Imprime el estado, p. ej. JWPLC_RS485.printStatus(Serial).
    void printStatus(Print &out);

    // Instancia generica usada como transporte (p. ej. por JWPLC_ModbusRTU).

    /// Avanzado: transporte JW_RS485 interno (lo usa JWPLC_ModbusRTU).
    JW_RS485 &port();

private:
    JW_RS485 &_port;
    uint32_t _baud;
    uint32_t _config;
    JWPLCRS485Error _disabledError;
};

extern JWPLC_RS485Class JWPLC_RS485;

// Instancia JW_RS485 del puerto integrado (la misma que usa JWPLC_RS485).
JW_RS485 &jwplcRs485Port();

// Hooks weak para transceptores futuros con DE/RE manual.
// En JWPLC Basic actual, MAX13487EESA+ usa auto-dirección y estos hooks no hacen nada.
extern "C" void jwplcRs485PreTransmitCallback(void);
extern "C" void jwplcRs485PostTransmitCallback(void);
extern "C" void jwplcRs485ActivityCallback(void);

#endif // JWPLC_RS485_H
