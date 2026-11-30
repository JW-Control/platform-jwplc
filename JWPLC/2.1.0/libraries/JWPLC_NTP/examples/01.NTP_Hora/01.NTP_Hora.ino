/*
  01.NTP_Hora

  Qué hace:
  - Pide la hora exacta a Internet (pool.ntp.org) y la muestra cada 5 s con
    la fecha, en hora de Perú (UTC-5).
  - Horario: enciende Q0.0 (iluminación) de 18:00 a 06:00, todos los días.
  - El loop nunca espera a la red: JWPLC_NTP consulta desde una tarea aparte
    y entre consultas la hora sigue con el reloj interno.

  Qué conectar:
  - Cable Ethernet a un router con Internet (DHCP).
  - Q0.0 contactor de la iluminación (o solo mirar el LED de la salida).

  Qué mirar:
  - Monitor serie a 115200: "28/11/2026 18:30:05 EN HORA | iluminación: SÍ".
  - En JWPLC Sim la consulta sale a Internet por la PC.

  Para WiFi: agregar #include <JWPLC_WiFi.h>, conectar la red y llamar
  JWPLC_Red.useAuto(): el resto del sketch no cambia.
*/

#include <JWPLC_NTP.h>

const float ZONA_HORARIA = -5; // Perú
const uint8_t HORA_ENCENDER = 18;
const uint8_t HORA_APAGAR = 6;

uint32_t ultimoAviso = 0;

void setup()
{
    Serial.begin(115200);
    Serial.println("JWPLC Basic - 01.NTP_Hora");
    JWPLC_Red.useEthernet();
    JWPLC_NTP.begin(ZONA_HORARIA);
}

void loop()
{
    // Sin hora todavía, la iluminación queda apagada.
    const uint8_t h = JWPLC_NTP.hour();
    const bool noche = JWPLC_NTP.isSynced() && (h >= HORA_ENCENDER || h < HORA_APAGAR);
    digitalWrite(Q0_0, noche);

    if (millis() - ultimoAviso >= 5000)
    {
        ultimoAviso = millis();
        Serial.print(JWPLC_NTP.dateString());
        Serial.print(" ");
        Serial.print(JWPLC_NTP.timeString());
        Serial.print(" ");
        Serial.print(JWPLC_NTP.statusString());
        Serial.print(" | iluminación: ");
        Serial.println(noche ? "SÍ" : "NO");
    }
}
