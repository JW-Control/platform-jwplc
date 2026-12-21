// JWPLC_MQTT: MQTT (y MQTTS con TLS) por cable o WiFi, sin detener el loop.
//
//   #include <JWPLC_MQTT.h>
//
//   void setup()
//   {
//       JWPLC_MQTT.setServer("192.168.1.10", 1883);     // broker (Mosquitto, Node-RED, EMQX...)
//       JWPLC_MQTT.subscribe("planta/bomba/orden");     // órdenes que llegan al PLC
//       JWPLC_MQTT.begin();
//   }
//
//   void loop()
//   {
//       JWPLC_MQTT.publish("planta/presion", presion);  // solo deja el mensaje en cola
//       if (JWPLC_MQTT.received())                      // llegó un mensaje
//       {
//           if (JWPLC_MQTT.topic() == "planta/bomba/orden")
//               marcha = JWPLC_MQTT.message() == "ON";
//       }
//   }
//
// - Una tarea aparte conecta, se suscribe, manda la cola y responde los pings. publish() y
//   received() nunca esperan a la red. Si se cae la conexión, reconecta sola (2 s, 4 s... hasta 30 s)
//   y vuelve a suscribirse.
// - Sale por la red activa de JWPLC_Red: cable por defecto; con JWPLC_WiFi y JWPLC_Red.useAuto(),
//   cable o WiFi sin cambiar el sketch.
// - MQTTS: setServer("broker.ejemplo.com", 8883, true). Verifica el certificado con las raíces de
//   Let's Encrypt (como JWPLC_TLS); para otra CA: setCACert(pem). Usa ~40 KB de RAM al conectar.
// - MQTT 3.1.1 con QoS 0: cada mensaje llega una vez o se pierde si se corta la red justo en ese
//   momento. Para valores que cambian (presión, estado) es lo normal; publish(..., true) lo deja
//   retenido en el broker para quien se conecte después.
// - Cola: 16 mensajes por enviar y 8 recibidos (tema hasta 95 bytes, mensaje hasta 255). Si se
//   llena, se descarta el más viejo (droppedCount()).
// - En JWPLC Sim el broker puede estar en la PC (192.168.250.1) o en Internet.
#pragma once

#include <Arduino.h>
#include <JWPLC_Red.h>

// Estado (status()).
const uint8_t MQTT_OFF = 0;           // sin begin()
const uint8_t MQTT_CONNECTING = 1;    // conectando o esperando red
const uint8_t MQTT_CONNECTED = 2;     // conectado al broker
const uint8_t MQTT_NO_NETWORK = 3;    // ninguna red lista o el broker no responde
const uint8_t MQTT_REFUSED = 4;       // el broker rechazó la conexión (usuario, clave o id)
const uint8_t MQTT_TLS_ERROR = 5;     // certificado no válido o saludo TLS fallido

const uint8_t MQTT_MAX_SUBSCRIPTIONS = 8;

struct JWPLC_MQTTState;

class JWPLC_MQTTClass
{
public:
    // Broker. Puerto 1883 sin TLS; 8883 con TLS (tls = true).

    /// Broker MQTT: puerto 1883 sin TLS; 8883 con TLS (tls = true).
    void setServer(const char host[], uint16_t port = 1883, bool tls = false);
    /// Usuario y clave del broker.
    void setCredentials(const char user[], const char password[]);
    /// Identificador del equipo en el broker (por defecto "jwplc-" + los 6 últimos dígitos de la MAC).
    void setClientId(const char id[]);
    // Mensaje que el broker publica si el JWPLC se desconecta sin avisar (último deseo, LWT).
    // Con setWill, al conectar se publica onlineMessage en el mismo tema (retenido).

    /// Mensaje que el broker publica si el JWPLC se desconecta sin avisar (LWT); al conectar publica onlineMessage (retenido).
    void setWill(const char topic[], const char offlineMessage[] = "offline", const char onlineMessage[] = "online");
    /// Segundos entre pings si no hay tráfico (5 a 300; 30 por defecto).
    void setKeepAlive(uint16_t seconds);
    // Solo MQTTS: CA propia en PEM (debe seguir existiendo) o sin verificar (solo pruebas).

    /// Solo MQTTS: CA propia en PEM (debe seguir existiendo).
    void setCACert(const char pem[]);
    /// Solo MQTTS: sin verificar el certificado (solo pruebas).
    void setInsecure();

    // Temas a escuchar (admite comodines + y #). Se puede llamar antes o después de begin().

    /// Tema a escuchar (admite comodines + y #). Se puede llamar antes o después de begin().
    bool subscribe(const char topic[]);
    /// Tema a escuchar (admite comodines + y #). Se puede llamar antes o después de begin().
    bool subscribe(const String &topic);

    /// Conecta al broker y mantiene la conexión sola (no bloquea).
    void begin();
    /// Se desconecta del broker.
    void end();

    // Publicar: solo deja el mensaje en cola (no espera a la red). retain = el broker lo guarda.
    // Números con decimales: 2 por defecto (publish(tema, valor, decimales)).

    /// Deja el mensaje en cola para el tema (no espera a la red). retain = el broker lo guarda. Números con decimales: 2 por defecto.
    bool publish(const char topic[], const char message[], bool retain = false);
    /// Deja el mensaje en cola para el tema (no espera a la red). retain = el broker lo guarda. Números con decimales: 2 por defecto.
    bool publish(const char topic[], const String &message, bool retain = false);
    /// Deja el mensaje en cola para el tema (no espera a la red). retain = el broker lo guarda. Números con decimales: 2 por defecto.
    bool publish(const char topic[], float value, uint8_t decimals = 2, bool retain = false);
    /// Deja el mensaje en cola para el tema (no espera a la red). retain = el broker lo guarda. Números con decimales: 2 por defecto.
    bool publish(const char topic[], double value, uint8_t decimals = 2, bool retain = false);
    /// Deja el mensaje en cola para el tema (no espera a la red). retain = el broker lo guarda. Números con decimales: 2 por defecto.
    bool publish(const char topic[], int value, bool retain = false);
    /// Deja el mensaje en cola para el tema (no espera a la red). retain = el broker lo guarda. Números con decimales: 2 por defecto.
    bool publish(const char topic[], long value, bool retain = false);
    /// Deja el mensaje en cola para el tema (no espera a la red). retain = el broker lo guarda. Números con decimales: 2 por defecto.
    bool publish(const char topic[], unsigned int value, bool retain = false);
    /// Deja el mensaje en cola para el tema (no espera a la red). retain = el broker lo guarda. Números con decimales: 2 por defecto.
    bool publish(const char topic[], unsigned long value, bool retain = false);
    /// Deja el mensaje en cola para el tema (no espera a la red). retain = el broker lo guarda. Números con decimales: 2 por defecto.
    bool publish(const char topic[], bool value, bool retain = false); // "1" o "0"

    // Mensajes recibidos: received() pasa al siguiente (true si hay uno) y topic()/message() lo dan.

    /// Pasa al siguiente mensaje recibido: true si hay uno; luego topic() y message() lo dan.
    bool received();
    /// Tema del mensaje recibido (después de received()).
    String topic();
    /// Texto del mensaje recibido.
    String message();
    /// Mensaje recibido como número con decimales.
    float messageFloat();
    /// Mensaje recibido como número entero.
    long messageInt();

    /// Estado de la conexión como número (ver statusString()).
    uint8_t status();
    /// Estado de la conexión en texto.
    const char *statusString();
    /// true si está conectado al broker.
    bool isConnected();
    /// Mensajes publicados desde begin().
    uint32_t sentCount();
    /// Mensajes recibidos desde begin().
    uint32_t receivedCount();
    /// Mensajes descartados (cola llena).
    uint32_t droppedCount();

private:
    JWPLC_MQTTState *st();
    JWPLC_MQTTState *state_ = nullptr;
};

extern JWPLC_MQTTClass JWPLC_MQTT;
