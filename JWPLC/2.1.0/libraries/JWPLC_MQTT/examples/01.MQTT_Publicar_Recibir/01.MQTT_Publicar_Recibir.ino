/*
  01.MQTT_Publicar_Recibir

  Qué hace:
  - Una bomba que se maneja por MQTT: el broker manda "ON" u "OFF" al tema
    jwplc/bomba/orden y el JWPLC enciende o apaga Q0.0. El selector local
    I0.0 también la enciende.
  - Publica el estado de la bomba apenas cambia (jwplc/bomba/marcha, 1 o 0) y
    cada 10 s los segundos de marcha (jwplc/bomba/segundos).
  - Último deseo: si el JWPLC se desconecta sin avisar, el broker publica
    "offline" en jwplc/bomba/estado (y "online" al volver).
  - El loop nunca espera a la red: JWPLC_MQTT conecta y envía desde una
    tarea aparte, y reconecta solo si se cae.

  Antes de subir:
  - Poner en BROKER la IP de la PC o del servidor con el broker MQTT
    (Mosquitto, Node-RED con Aedes, EMQX...).

  Qué conectar:
  - Cable Ethernet a la misma red del broker (DHCP).
  - I0.0 selector de marcha local; Q0.0 contactor de la bomba.

  Qué mirar:
  - Monitor serie a 115200: "MQTT: CONECTADO" y cada orden recibida.
  - En la PC: mosquitto_sub -h <broker> -t "jwplc/#" -v
    y mosquitto_pub -h <broker> -t jwplc/bomba/orden -m ON
  - En JWPLC Sim el broker puede estar en la misma PC: BROKER "192.168.250.1".

  Para WiFi: agregar #include <JWPLC_WiFi.h>, conectar la red y llamar
  JWPLC_Red.useAuto(): el resto del sketch no cambia.
*/

#include <JWPLC_MQTT.h>

const char BROKER[] = "192.168.250.1";
const uint16_t PUERTO = 1883;

bool ordenRemota = false;
bool marchaAntes = false;
uint32_t segundosMarcha = 0;
uint32_t ultimoSegundo = 0;
uint32_t ultimoEnvio = 0;
uint8_t estadoAntes = 255;

void setup()
{
    Serial.begin(115200);
    Serial.println("JWPLC Basic - 01.MQTT_Publicar_Recibir");
    JWPLC_Red.useEthernet();

    JWPLC_MQTT.setServer(BROKER, PUERTO);
    JWPLC_MQTT.setWill("jwplc/bomba/estado");
    JWPLC_MQTT.subscribe("jwplc/bomba/orden");
    JWPLC_MQTT.begin();
}

void loop()
{
    // Órdenes que llegaron del broker.
    while (JWPLC_MQTT.received())
    {
        Serial.print("Orden recibida: ");
        Serial.print(JWPLC_MQTT.topic());
        Serial.print(" = ");
        Serial.println(JWPLC_MQTT.message());
        if (JWPLC_MQTT.topic() == "jwplc/bomba/orden")
        {
            if (JWPLC_MQTT.message() == "ON")
                ordenRemota = true;
            if (JWPLC_MQTT.message() == "OFF")
                ordenRemota = false;
        }
    }

    const bool marcha = ordenRemota || digitalRead(I0_0);
    digitalWrite(Q0_0, marcha);

    // Estado: solo cuando cambia (retenido: quien se suscriba después lo ve igual).
    if (marcha != marchaAntes)
    {
        marchaAntes = marcha;
        JWPLC_MQTT.publish("jwplc/bomba/marcha", marcha, true);
    }

    if (millis() - ultimoSegundo >= 1000)
    {
        ultimoSegundo += 1000;
        if (marcha)
            segundosMarcha++;
    }
    if (millis() - ultimoEnvio >= 10000)
    {
        ultimoEnvio = millis();
        JWPLC_MQTT.publish("jwplc/bomba/segundos", segundosMarcha);
    }

    if (JWPLC_MQTT.status() != estadoAntes)
    {
        estadoAntes = JWPLC_MQTT.status();
        Serial.print("MQTT: ");
        Serial.println(JWPLC_MQTT.statusString());
    }
}
