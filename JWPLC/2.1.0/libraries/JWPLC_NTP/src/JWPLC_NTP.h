// JWPLC_NTP: hora exacta por Internet, por cable o WiFi.
//
//   #include <JWPLC_NTP.h>
//
//   void setup()
//   {
//       JWPLC_NTP.begin(-5);                     // zona horaria en horas (Perú: -5)
//   }
//
//   void loop()
//   {
//       if (JWPLC_NTP.isSynced() && JWPLC_NTP.hour() == 18 && JWPLC_NTP.minute() == 30)
//           digitalWrite(Q0_0, HIGH);            // encender la iluminación a las 18:30
//   }
//
// - Una tarea aparte pide la hora a pool.ntp.org al tener red y luego cada hora (setInterval()).
//   Entre pedidos la hora sigue con el reloj interno: hour(), minute()... nunca esperan a la red.
// - Sale por la red activa de JWPLC_Red (cable por defecto; WiFi con JWPLC_WiFi y useWiFi/useAuto).
// - También ajusta la hora del sistema: time() y localtime() de C devuelven la hora correcta.
// - Para guardar la hora en el RTC del equipo (JW_RTC): rtc.writeUnix(JWPLC_NTP.localEpoch()).
// - En JWPLC Sim la consulta sale a Internet por la PC (o se guiona en las pruebas).
#pragma once

#include <Arduino.h>
#include <JWPLC_Red.h>

// Estado (status()).
const uint8_t NTP_OFF = 0;        // sin begin()
const uint8_t NTP_WAITING = 1;    // todavía no hay hora (sin red o esperando respuesta)
const uint8_t NTP_SYNCED = 2;     // hora válida, la última consulta respondió
const uint8_t NTP_NO_ANSWER = 3;  // hay hora de antes, pero la última consulta no respondió

struct JWPLC_NTPState;

class JWPLC_NTPClass
{
public:
    // Zona horaria en horas respecto de UTC (Perú -5, Chile -3/-4, México -6). Admite medias
    // horas (5.5 para India). Servidor: pool.ntp.org salvo que se indique otro.

    /// Arranca la hora por internet. utcOffsetHours: Perú -5, Chile -3/-4, México -6 (admite 5.5). Servidor pool.ntp.org por defecto.
    void begin(float utcOffsetHours = 0, const char server[] = "pool.ntp.org");
    /// Deja de consultar la hora.
    void end();

    /// Cada cuánto se vuelve a pedir la hora (1 min a 24 h; 1 h por defecto).
    void setInterval(uint32_t ms);
    /// Cambia la zona horaria (horas respecto de UTC, p. ej. -5).
    void setTimeZone(float utcOffsetHours);
    /// Pide la hora ahora (sin esperar: la tarea la consulta en el siguiente segundo).
    void update();

    /// true cuando ya hay hora de internet.
    bool isSynced();
    /// Estado como número (ver statusString()).
    uint8_t status();
    /// Estado en texto.
    const char *statusString();

    // Hora local (0 si todavía no hay hora).

    /// Hora local (0..23; 0 si todavía no hay hora).
    uint8_t hour();
    /// Minuto (0..59).
    uint8_t minute();
    /// Segundo (0..59).
    uint8_t second();
    /// Día del mes (1..31).
    uint8_t day();        // 1..31
    /// Mes (1..12).
    uint8_t month();      // 1..12
    /// Año (por ejemplo 2026).
    uint16_t year();
    /// Día de la semana: 1 = domingo … 7 = sábado (como JW_RTC).
    uint8_t weekday();    // 1 = domingo ... 7 = sábado (como JW_RTC)

    // "14:05:09" y "28/11/2026".

    /// Hora en texto: "14:05:09".
    String timeString();
    /// Fecha en texto: "28/11/2026".
    String dateString();

    // Segundos desde 1970: epoch() en UTC, localEpoch() con la zona horaria aplicada.

    /// Segundos desde 1970 en UTC.
    uint32_t epoch();
    /// Segundos desde 1970 con la zona horaria aplicada.
    uint32_t localEpoch();

    // Consultas que respondieron desde begin(), y hace cuántos ms fue la última.

    /// Consultas que respondieron desde begin().
    uint32_t syncCount();
    /// Milisegundos desde la última respuesta del servidor.
    uint32_t msSinceSync();

private:
    JWPLC_NTPState *st();
    JWPLC_NTPState *state_ = nullptr;
};

extern JWPLC_NTPClass JWPLC_NTP;
