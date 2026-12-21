#ifndef JW_RTC_H
#define JW_RTC_H

#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>

extern "C" {
  #include "jwplc_i2c_bridge.h"
}

class JW_RTC
{
public:
    static constexpr uint8_t DEFAULT_ADDRESS = 0x68;
    static constexpr uint8_t NVRAM_SIZE = 236;

    enum class Error : uint8_t
    {
        Ok = 0,
        DeviceNotFound,
        BusInitFailed,
        ReadFailed,
        WriteFailed,
        InvalidArgument,
        OutOfRange,
        NotReady
    };

    enum class SquareWaveMode : uint8_t
    {
        Off = 0,
        Hz1,
        Hz1024,
        Hz4096,
        Hz8192
    };

    enum class Alarm1Mode : uint8_t
    {
        EverySecond = 0,
        MatchSeconds,
        MatchMinutesSeconds,
        MatchHoursMinutesSeconds,
        MatchDateHoursMinutesSeconds,
        MatchDayHoursMinutesSeconds
    };

    enum class Alarm2Mode : uint8_t
    {
        EveryMinute = 0,
        MatchMinutes,
        MatchHoursMinutes,
        MatchDateHoursMinutes,
        MatchDayHoursMinutes
    };

    struct DateTime
    {
        uint16_t year = 2000;
        uint8_t month = 1;
        uint8_t day = 1;
        uint8_t hour = 0;
        uint8_t minute = 0;
        uint8_t second = 0;
        uint8_t dayOfWeek = 1; // 1=Sunday ... 7=Saturday
        bool valid = false;
    };

    struct Alarm1Config
    {
        Alarm1Mode mode = Alarm1Mode::EverySecond;
        uint8_t second = 0;
        uint8_t minute = 0;
        uint8_t hour = 0;
        uint8_t day = 1;       // day of month or day of week
        bool dayOfWeek = false;
    };

    struct Alarm2Config
    {
        Alarm2Mode mode = Alarm2Mode::EveryMinute;
        uint8_t minute = 0;
        uint8_t hour = 0;
        uint8_t day = 1;       // day of month or day of week
        bool dayOfWeek = false;
    };

    explicit JW_RTC(uint8_t address = DEFAULT_ADDRESS);

    /// Avanzado: arranca el reloj DS3231. En el JWPLC Basic, JWPLC_RTC ya viene iniciado por el core.
    bool begin();
    /// Avanzado: arranca el reloj en otros pines I2C (otras placas).
    bool beginWithPins(uint8_t sdaPin, uint8_t sclPin, uint32_t frequencyHz = 400000UL);
    /// Velocidad del bus I2C (Hz).
    bool setClock(uint32_t frequencyHz);

    /// true si el reloj responde.
    bool isPresent();

    /// Lee fecha y hora en dt. false si falla.
    bool read(DateTime& dt);
    /// Fecha y hora actuales (campo valid = false si falló).
    DateTime now();

    /// Pone la fecha y hora de dt en el reloj.
    bool write(const DateTime& dt);

    /// Lee la hora como segundos desde 1970.
    bool readUnix(uint32_t& unixTime);
    /// Pone la hora desde segundos desde 1970.
    bool writeUnix(uint32_t unixTime);

    /// true si la hora del reloj es válida (no se detuvo).
    bool isTimeValid();
    /// true si el reloj se detuvo (pila agotada o primer arranque).
    bool lostPower();
    /// Avanzado: borra el aviso de reloj detenido (después de ponerlo en hora).
    bool clearOscillatorStopFlag();

    /// Temperatura interna del reloj en °C.
    bool readTemperatureC(float& tempC);
    /// Temperatura interna en centésimas de °C.
    bool readTemperatureCentiC(int16_t& tempCenti);

    /// Avanzado: ajuste fino del oscilador.
    bool getAgingOffset(int8_t& offset);
    /// Avanzado: ajuste fino del oscilador (-128..127).
    bool setAgingOffset(int8_t offset);

    /// Avanzado: fuerza una medición de temperatura.
    bool forceTemperatureConversion();

    /// Avanzado: salida de onda cuadrada SQW (Off, Hz1, Hz1024…).
    bool setSquareWave(SquareWaveMode mode, bool batteryBacked = false);
    /// Avanzado: activa o apaga la salida de 32 kHz.
    bool set32kHzOutput(bool enable);
    /// Avanzado: lee si la salida de 32 kHz está activa.
    bool get32kHzOutput(bool& enable);

    /// Avanzado: bajo nivel: registro de control.
    bool readControl(uint8_t& value);
    /// Avanzado: bajo nivel: escribe el registro de control.
    bool writeControl(uint8_t value);
    /// Avanzado: bajo nivel: cambia bits (mask) del registro de control.
    bool updateControl(uint8_t mask, uint8_t value);

    /// Avanzado: bajo nivel: registro de estado.
    bool readStatus(uint8_t& value);
    /// Avanzado: bajo nivel: escribe el registro de estado.
    bool writeStatus(uint8_t value);
    /// Avanzado: bajo nivel: cambia bits (mask) del registro de estado.
    bool updateStatus(uint8_t mask, uint8_t value);

    /// Configura la alarma 1 (con segundos).
    bool setAlarm1(const Alarm1Config& cfg);
    /// Configura la alarma 2 (al minuto).
    bool setAlarm2(const Alarm2Config& cfg);
    /// Avanzado: habilita la señal de interrupción de las alarmas 1 y 2.
    bool enableAlarmInterrupts(bool alarm1Enable, bool alarm2Enable);

    /// Lee si la alarma 1 se disparó.
    bool getAlarm1Flag(bool& fired);
    /// Lee si la alarma 2 se disparó.
    bool getAlarm2Flag(bool& fired);
    /// Borra el aviso de la alarma 1.
    bool clearAlarm1Flag();
    /// Borra el aviso de la alarma 2.
    bool clearAlarm2Flag();
    /// Borra los avisos de ambas alarmas.
    bool clearAlarmFlags();

    /// Lee len bytes de la memoria del reloj (236 bytes con pila).
    bool nvramRead(uint8_t addr, uint8_t* data, size_t len);
    /// Escribe len bytes en la memoria del reloj (236 bytes con pila).
    bool nvramWrite(uint8_t addr, const uint8_t* data, size_t len);

    /// Lee un byte de la memoria del reloj.
    bool nvramReadByte(uint8_t addr, uint8_t& value);
    /// Escribe un byte en la memoria del reloj.
    bool nvramWriteByte(uint8_t addr, uint8_t value);

    /// Lee una variable guardada en la memoria del reloj.
    template <typename T>
    bool nvramReadObject(uint8_t addr, T& value)
    {
        return nvramRead(addr, reinterpret_cast<uint8_t*>(&value), sizeof(T));
    }

    /// Guarda una variable en la memoria del reloj.
    template <typename T>
    bool nvramWriteObject(uint8_t addr, const T& value)
    {
        return nvramWrite(addr, reinterpret_cast<const uint8_t*>(&value), sizeof(T));
    }

    /// Último error.
    Error lastError() const;
    /// Borra el último error.
    void clearError();

    /// Avanzado: texto de un error.
    static const __FlashStringHelper* errorToString(Error error);

    /// Texto del último error, sin escribir «JW_RTC::» en el sketch:
    ///   Serial.println(rtc.lastErrorString());
    const __FlashStringHelper* lastErrorString() const { return errorToString(_lastError); }

    /// Pone el RTC en la fecha y hora en que se compiló el sketch. __DATE__ y
    /// __TIME__ se expanden en el archivo que llama (el sketch), no en la
    /// librería, así que es la hora de esa compilación:
    ///   if (!rtc.isTimeValid()) rtc.setFromBuildTime();
    bool setFromBuildTime(const char* buildDate = __DATE__, const char* buildTime = __TIME__);

    /// true si el año es bisiesto.
    static bool isLeapYear(uint16_t year);
    /// Días del mes (28..31).
    static uint8_t daysInMonth(uint16_t year, uint8_t month);
    /// true si la fecha y hora de dt existen.
    static bool isValidDateTime(const DateTime& dt);

    /// Convierte segundos desde 1970 a fecha y hora.
    static bool fromUnix(uint32_t unixTime, DateTime& dt);
    /// Convierte fecha y hora a segundos desde 1970.
    static uint32_t toUnix(const DateTime& dt);

    /// Fecha y hora de compilación en dt.
    static bool fromBuildTime(const char* buildDate, const char* buildTime, DateTime& dt);

private:
    uint8_t _address;
    bool _ready;
    Error _lastError;

    static constexpr uint8_t REG_SECONDS   = 0x00;
    static constexpr uint8_t REG_MINUTES   = 0x01;
    static constexpr uint8_t REG_HOURS     = 0x02;
    static constexpr uint8_t REG_DAY       = 0x03;
    static constexpr uint8_t REG_DATE      = 0x04;
    static constexpr uint8_t REG_MONTH     = 0x05;
    static constexpr uint8_t REG_YEAR      = 0x06;

    static constexpr uint8_t REG_ALARM1_SEC  = 0x07;
    static constexpr uint8_t REG_ALARM1_MIN  = 0x08;
    static constexpr uint8_t REG_ALARM1_HOUR = 0x09;
    static constexpr uint8_t REG_ALARM1_DAY  = 0x0A;

    static constexpr uint8_t REG_ALARM2_MIN  = 0x0B;
    static constexpr uint8_t REG_ALARM2_HOUR = 0x0C;
    static constexpr uint8_t REG_ALARM2_DAY  = 0x0D;

    static constexpr uint8_t REG_CONTROL   = 0x0E;
    static constexpr uint8_t REG_STATUS    = 0x0F;
    static constexpr uint8_t REG_AGING     = 0x10;
    static constexpr uint8_t REG_TEMP_MSB  = 0x11;
    static constexpr uint8_t REG_TEMP_LSB  = 0x12;
    static constexpr uint8_t REG_NVRAM     = 0x14;

    static constexpr uint8_t CTRL_EOSC   = 0x80;
    static constexpr uint8_t CTRL_BBSQW  = 0x40;
    static constexpr uint8_t CTRL_CONV   = 0x20;
    static constexpr uint8_t CTRL_RS2    = 0x10;
    static constexpr uint8_t CTRL_RS1    = 0x08;
    static constexpr uint8_t CTRL_INTCN  = 0x04;
    static constexpr uint8_t CTRL_A2IE   = 0x02;
    static constexpr uint8_t CTRL_A1IE   = 0x01;

    static constexpr uint8_t STAT_OSF     = 0x80;
    static constexpr uint8_t STAT_BB32KHZ = 0x40;
    static constexpr uint8_t STAT_CRATE1  = 0x20;
    static constexpr uint8_t STAT_CRATE0  = 0x10;
    static constexpr uint8_t STAT_EN32KHZ = 0x08;
    static constexpr uint8_t STAT_BSY     = 0x04;
    static constexpr uint8_t STAT_A2F     = 0x02;
    static constexpr uint8_t STAT_A1F     = 0x01;

    static uint8_t bcdEncode(uint8_t value);
    static uint8_t bcdDecode(uint8_t value);
    static uint8_t computeDayOfWeek(uint16_t year, uint8_t month, uint8_t day);

    bool readRegister(uint8_t reg, uint8_t& value);
    bool writeRegister(uint8_t reg, uint8_t value);

    bool readBytes(uint8_t reg, uint8_t* data, size_t len);
    bool writeBytes(uint8_t reg, const uint8_t* data, size_t len);

    void setError(Error error);
};

// =====================================================
// Aliases amigables tipo Arduino / JW
// =====================================================
using JWRTCDateTime       = JW_RTC::DateTime;
using JWRTCAlarm1Config   = JW_RTC::Alarm1Config;
using JWRTCAlarm2Config   = JW_RTC::Alarm2Config;
using JWRTCError          = JW_RTC::Error;
using JWRTCSquareWaveMode = JW_RTC::SquareWaveMode;
using JWRTCAlarm1Mode     = JW_RTC::Alarm1Mode;
using JWRTCAlarm2Mode     = JW_RTC::Alarm2Mode;

#endif