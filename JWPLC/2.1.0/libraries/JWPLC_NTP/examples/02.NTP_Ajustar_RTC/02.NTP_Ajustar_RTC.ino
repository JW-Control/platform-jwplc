/*
  02.NTP_Ajustar_RTC

  Qué hace:
  - Cuando llega la hora de Internet, ajusta el reloj del equipo (RTC
    DS3231 de JW_RTC) y lo vuelve a ajustar una vez al día.
  - Si se corta Internet o se apaga el equipo, el RTC sigue con la hora
    correcta: los programas horarios y los registros no dependen de la red.

  Qué conectar:
  - Cable Ethernet a un router con Internet (DHCP).

  Qué mirar:
  - Monitor serie a 115200: "RTC ajustado con la hora de Internet: 28/11/2026 18:30:05"
    y cada 10 s la hora que tiene el RTC.

  Para WiFi: agregar #include <JWPLC_WiFi.h>, conectar la red y llamar
  JWPLC_Red.useAuto(): el resto del sketch no cambia.
*/

#include <JWPLC_NTP.h>
#include <JW_RTC.h>

const float ZONA_HORARIA = -5; // Perú

JW_RTC rtc;
uint32_t sincronizacionesUsadas = 0;
uint32_t ultimoAjuste = 0;
uint32_t ultimoAviso = 0;
bool rtcListo = false;

void setup()
{
    Serial.begin(115200);
    Serial.println("JWPLC Basic - 02.NTP_Ajustar_RTC");
    rtcListo = rtc.begin();
    if (!rtcListo)
        Serial.println("RTC no encontrado");
    JWPLC_Red.useEthernet();
    JWPLC_NTP.begin(ZONA_HORARIA);
}

void loop()
{
    // Ajusta con cada hora nueva de Internet, como máximo una vez al día.
    const bool horaNueva = JWPLC_NTP.syncCount() != sincronizacionesUsadas;
    const bool toca = ultimoAjuste == 0 || millis() - ultimoAjuste >= 86400000UL;
    if (rtcListo && horaNueva && toca)
    {
        sincronizacionesUsadas = JWPLC_NTP.syncCount();
        if (rtc.writeUnix(JWPLC_NTP.localEpoch()))
        {
            ultimoAjuste = millis();
            Serial.print("RTC ajustado con la hora de Internet: ");
            Serial.print(JWPLC_NTP.dateString());
            Serial.print(" ");
            Serial.println(JWPLC_NTP.timeString());
        }
    }

    if (rtcListo && millis() - ultimoAviso >= 10000)
    {
        ultimoAviso = millis();
        JWRTCDateTime t = rtc.now();
        char texto[40];
        snprintf(texto, sizeof(texto), "%02u/%02u/%04u %02u:%02u:%02u", t.day, t.month, t.year, t.hour,
                 t.minute, t.second);
        Serial.print("RTC: ");
        Serial.println(texto);
    }
}
