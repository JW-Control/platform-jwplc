/*
  02.MQTTS_Usuario_Clave

  Qué hace:
  - Se conecta a un broker MQTT en Internet con TLS (MQTTS, puerto 8883),
    usuario y clave: lo normal en HiveMQ Cloud, EMQX Cloud o un Mosquitto
    propio con certificado.
  - Cuenta piezas con el sensor I0.0 y publica cada 5 s el total
    (planta/linea/piezas). Recibe la meta del turno (planta/linea/meta): la
    banda Q0.0 corre hasta llegar a la meta y la lámpara Q0.1 avisa que se
    cumplió.

  Antes de subir:
  - BROKER, USUARIO y CLAVE del broker. El certificado se verifica con las
    raíces de Let's Encrypt; si el broker usa otra CA, pegar su PEM y llamar
    JWPLC_MQTT.setCACert(CA) antes de begin().

  Qué conectar:
  - Cable Ethernet a un router con Internet (DHCP).
  - I0.0 sensor de piezas; Q0.0 contactor de la banda; Q0.1 lámpara.

  Qué mirar:
  - Monitor serie a 115200: estado de la conexión y cada meta recibida.
  - En el panel del broker (o MQTT Explorer) el tema planta/linea/piezas.

  Nota: TLS usa unos 40 KB de RAM mientras conecta.
*/

#include <JWPLC_MQTT.h>

const char BROKER[] = "tu-broker.ejemplo.com";
const char USUARIO[] = "usuario";
const char CLAVE[] = "clave-del-broker";

long meta = 100;
long piezas = 0;
bool sensorAntes = false;
uint32_t ultimoEnvio = 0;
uint8_t estadoAntes = 255;

void setup()
{
    Serial.begin(115200);
    Serial.println("JWPLC Basic - 02.MQTTS_Usuario_Clave");
    JWPLC_Red.useEthernet();

    JWPLC_MQTT.setServer(BROKER, 8883, true);
    JWPLC_MQTT.setCredentials(USUARIO, CLAVE);
    JWPLC_MQTT.setWill("planta/linea/estado");
    JWPLC_MQTT.subscribe("planta/linea/meta");
    JWPLC_MQTT.begin();
}

void loop()
{
    while (JWPLC_MQTT.received())
    {
        meta = JWPLC_MQTT.messageInt();
        Serial.print("Meta nueva: ");
        Serial.println(meta);
    }

    const bool sensor = digitalRead(I0_0);
    if (sensor && !sensorAntes)
        piezas++;
    sensorAntes = sensor;

    const bool cumplida = piezas >= meta;
    digitalWrite(Q0_0, !cumplida);
    digitalWrite(Q0_1, cumplida);

    if (millis() - ultimoEnvio >= 5000)
    {
        ultimoEnvio = millis();
        JWPLC_MQTT.publish("planta/linea/piezas", piezas);
    }

    if (JWPLC_MQTT.status() != estadoAntes)
    {
        estadoAntes = JWPLC_MQTT.status();
        Serial.print("MQTT: ");
        Serial.println(JWPLC_MQTT.statusString());
    }
}
