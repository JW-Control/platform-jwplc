#ifndef JWPLC_RUNTIME_VIEW_H
#define JWPLC_RUNTIME_VIEW_H

#include <Arduino.h>

// Resultado de JWPLC_IO.fault(): por qué las E/S no están listas.
#ifndef JWPLC_IO_FAULT_NONE
#define JWPLC_IO_FAULT_NONE       0u  // E/S listas (o todavía arrancando)
#define JWPLC_IO_FAULT_I2C        1u  // el bus I2C no arrancó
#define JWPLC_IO_FAULT_TCA_INIT   2u  // el TCA6424A no responde
#define JWPLC_IO_FAULT_TCA_CONFIG 3u  // el TCA6424A no aceptó la configuración
#endif

// Fachadas livianas sobre snapshots ya mantenidos por el runtime.
// No realizan transacciones I2C/SPI adicionales.
class JWPLC_IOView
{
public:
    /// Las 8 entradas de una vez (bit 0 = I0_0).
    uint8_t inputs() const;
    /// Las 8 salidas de una vez (bit 0 = Q0_0).
    uint8_t outputs() const;

    /// Estado de la entrada index (0..7 = I0_0..I0_7).
    bool input(uint8_t index) const;
    /// Estado de la salida index (0..7 = Q0_0..Q0_7).
    bool output(uint8_t index) const;

    /// true cuando las entradas y salidas ya arrancaron.
    bool ready() const;

    /// JWPLC_IO_FAULT_NONE si las E/S arrancaron. Si el TCA6424A falló, el core
    /// deja EN_IO en 0 (relés deshabilitados) y reintenta cada segundo.
    uint8_t fault() const;
    /// millis() del último barrido de entradas y salidas.
    uint32_t lastScanMs() const;

    /// Escribe Q0_0..Q0_7 de una vez (bit 0 = Q0_0). Equivale a
    /// JWPLC_writeOutputs(bits), con la forma objeto.funcion() del package.
    void setOutputs(uint8_t bits) const;
};

class JWPLC_TimeView
{
public:
    /// true si el reloj (RTC) responde.
    bool present() const;
    /// true si la hora del RTC es válida.
    bool valid() const;
    /// true si el RTC perdió la hora (pila agotada o primer arranque).
    bool lostPower() const;

    /// Segundo actual (0..59).
    uint8_t second() const;
    /// Minuto actual (0..59).
    uint8_t minute() const;
    /// Hora actual (0..23).
    uint8_t hour() const;

    /// Día del mes (1..31).
    uint8_t day() const;
    /// Mes (1..12).
    uint8_t month() const;
    /// Año (por ejemplo 2026).
    uint16_t year() const;
    /// Día de la semana.
    uint8_t dayOfWeek() const;

    /// millis() de la última lectura del RTC.
    uint32_t lastUpdateMs() const;
};

extern JWPLC_IOView JWPLC_IO;
extern JWPLC_TimeView JWPLC_Time;

#endif // JWPLC_RUNTIME_VIEW_H
