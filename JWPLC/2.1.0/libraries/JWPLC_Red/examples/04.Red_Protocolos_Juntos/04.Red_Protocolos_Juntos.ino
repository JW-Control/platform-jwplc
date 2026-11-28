/*
  04.Red_Protocolos_Juntos

  Qué hace:
  - Una bomba con todos los protocolos de red a la vez, por el mismo cable:
    · Panel web (JWPLC_Web) en http://planta1.local (JWPLC_MDNS).
    · Órdenes y estado por MQTT (JWPLC_MQTT): "ON"/"OFF" en jwplc/bomba/orden.
    · Aviso por HTTP POST (JWPLC_HTTP) cuando se dispara el térmico (I0.1).
    · Hora de Internet (JWPLC_NTP): el aviso lleva la hora de la falla.
  - Cada librería trabaja en su propia tarea: el loop nunca espera a la red.
  - Cada 10 s imprime el estado de todo en una línea.

  Antes de subir:
  - Poner en BROKER y WEBHOOK las direcciones de la PC o del servidor
    (Mosquitto y Node-RED en la red local, por ejemplo).

  Qué conectar:
  - Cable Ethernet al router (DHCP).
  - I0.0 marcha local; I0.1 contacto NC del térmico; Q0.0 contactor.

  Qué mirar:
  - Monitor serie a 115200: la línea "Red: ..." cada 10 s.
  - Sockets del W5500 en uso: panel web 1 o 2, MQTT 1, mDNS 1, y HTTP y NTP
    solo mientras consultan. Son 8 en total: en la prueba del Sim, con cuatro
    navegadores abiertos a la vez, se usaron 4 como máximo.
  - En JWPLC Sim el broker y el webhook pueden estar en la PC (192.168.250.1).
*/

#include <JWPLC_HTTP.h>
#include <JWPLC_MDNS.h>
#include <JWPLC_MQTT.h>
#include <JWPLC_NTP.h>
#include <JWPLC_Web.h>

const char NOMBRE[] = "planta1";
const char BROKER[] = "192.168.250.1";
const char WEBHOOK[] = "http://192.168.250.1:1880/alarma";
const char SERVIDOR_HORA[] = "pool.ntp.org";
const float ZONA_HORARIA = -5; // Perú

bool ordenRemota = false;
bool marcha = false;
bool falla = false;
bool marchaAntes = false;
bool fallaAntes = false;
bool avisoPendiente = false;
uint32_t ultimoIntento = 0;
uint32_t ultimoEstado = 0;
long avisos = 0;

void setup()
{
    Serial.begin(115200);
    Serial.println("JWPLC Basic - 04.Red_Protocolos_Juntos");
    JWPLC_Red.useEthernet();

    JWPLC_Web.begin("Bomba 1");
    JWPLC_Web.publish("marcha", marcha).label("Bomba en marcha");
    JWPLC_Web.publish("falla", falla).label("Térmico disparado");
    JWPLC_Web.publish("avisos", avisos).label("Avisos enviados");
    JWPLC_MDNS.begin(NOMBRE);

    JWPLC_MQTT.setServer(BROKER, 1883);
    JWPLC_MQTT.setWill("jwplc/bomba/estado");
    JWPLC_MQTT.subscribe("jwplc/bomba/orden");
    JWPLC_MQTT.begin();

    JWPLC_NTP.begin(ZONA_HORARIA, SERVIDOR_HORA);
}

void loop()
{
    while (JWPLC_MQTT.received())
    {
        if (JWPLC_MQTT.topic() == "jwplc/bomba/orden")
        {
            ordenRemota = JWPLC_MQTT.message() == "ON";
            Serial.print("Orden MQTT: ");
            Serial.println(JWPLC_MQTT.message());
        }
    }

    falla = !digitalRead(I0_1);
    marcha = (ordenRemota || digitalRead(I0_0)) && !falla;
    digitalWrite(Q0_0, marcha);

    if (marcha != marchaAntes)
    {
        marchaAntes = marcha;
        JWPLC_MQTT.publish("jwplc/bomba/marcha", marcha, true);
    }

    // Aviso por HTTP al cambiar la falla, con la hora de Internet si ya la hay.
    if (falla != fallaAntes)
    {
        fallaAntes = falla;
        avisoPendiente = true;
        ultimoIntento = 0;
    }
    if (avisoPendiente && !JWPLC_HTTP.busy() && (ultimoIntento == 0 || millis() - ultimoIntento >= 10000))
    {
        ultimoIntento = millis();
        String json = "{\"equipo\":\"bomba1\",\"falla\":";
        json += falla ? "true" : "false";
        json += ",\"hora\":\"";
        json += JWPLC_NTP.isSynced() ? JWPLC_NTP.dateString() + " " + JWPLC_NTP.timeString() : String("sin hora");
        json += "\"}";
        JWPLC_HTTP.post(WEBHOOK, json);
    }
    if (JWPLC_HTTP.done())
    {
        if (JWPLC_HTTP.ok())
        {
            avisoPendiente = false;
            avisos++;
        }
        Serial.print("Aviso HTTP: ");
        Serial.println(JWPLC_HTTP.ok() ? String(JWPLC_HTTP.code()) : String(JWPLC_HTTP.errorString()));
    }

    if (millis() - ultimoEstado >= 10000)
    {
        ultimoEstado = millis();
        Serial.print("Red: web ");
        Serial.print(JWPLC_Web.url().length() > 0 ? "http://" + JWPLC_MDNS.hostname() : String("SIN RED"));
        Serial.print(" | MQTT ");
        Serial.print(JWPLC_MQTT.statusString());
        Serial.print(" | hora ");
        Serial.print(JWPLC_NTP.isSynced() ? JWPLC_NTP.timeString() : String(JWPLC_NTP.statusString()));
        Serial.print(" | mDNS ");
        Serial.print(JWPLC_MDNS.answerCount());
        Serial.print(" | avisos ");
        Serial.println(avisos);
    }
}
