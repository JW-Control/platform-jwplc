# JWPLC_MQTT

MQTT 3.1.1 (y MQTTS con TLS) del **JWPLC Basic**, por cable o WiFi, sin detener el `loop()`. Versión
**0.1.0** (línea `v2.1.0-alpha.19/JWPLC-Sim`).

```cpp
#include <JWPLC_MQTT.h>

void setup()
{
    JWPLC_MQTT.setServer("192.168.1.10", 1883);   // Mosquitto, Node-RED, EMQX...
    JWPLC_MQTT.setWill("planta/bomba/estado");    // «offline» si el PLC se cae, «online» al conectar
    JWPLC_MQTT.subscribe("planta/bomba/orden");
    JWPLC_MQTT.begin();
}

void loop()
{
    JWPLC_MQTT.publish("planta/presion", presion, 1);   // solo deja el mensaje en cola
    if (JWPLC_MQTT.received() && JWPLC_MQTT.topic() == "planta/bomba/orden")
        marcha = JWPLC_MQTT.message() == "ON";
}
```

- Una tarea aparte conecta, se suscribe, manda la cola y responde los pings. Si se corta, reconecta sola
  (2 s, 4 s... hasta 30 s) y vuelve a suscribirse.
- MQTTS: `setServer("broker.ejemplo.com", 8883, true)`; verifica el certificado como `JWPLC_TLS`.
- QoS 0. `publish(..., true)` deja el valor retenido en el broker. Cola: 16 por enviar y 8 recibidos
  (tema hasta 95 bytes, mensaje hasta 255); si se llena se descarta el más viejo (`droppedCount()`).

| Llamada | Para qué |
|---|---|
| `setServer(host, puerto, tls)` | broker (1883 sin TLS, 8883 con TLS) |
| `setCredentials(usuario, clave)` / `setClientId(id)` | acceso; id por defecto `jwplc-xxxxxx` (MAC) |
| `setWill(tema, offline, online)` | último deseo y aviso de conexión, retenidos |
| `setKeepAlive(s)` / `setCACert(pem)` / `setInsecure()` | ping (5 a 300 s, 30 por defecto); CA propia; sin verificar (pruebas) |
| `subscribe(tema)` | hasta 8 temas, con `+` y `#` |
| `begin()` / `end()` | conectar en segundo plano / desconectar |
| `publish(tema, valor, [decimales], [retener])` | texto, `String`, número o `bool` (`"1"`/`"0"`) |
| `received()` `topic()` `message()` `messageFloat()` `messageInt()` | mensaje recibido |
| `status()` / `statusString()` / `isConnected()` | «CONECTADO», «CONECTANDO», «SIN RED», «RECHAZADO», «ERROR TLS», «APAGADO» |
| `sentCount()` `receivedCount()` `droppedCount()` | contadores |

**JWPLC Sim:** el broker puede estar en la PC (`192.168.250.1`) o en Internet; MQTTS lo cifra la PC.
Ejemplos: `01.MQTT_Publicar_Recibir` y `02.MQTTS_Usuario_Clave`. Código fuente (sin `.a`). Depende de
`JWPLC_Red` y `JWPLC_TLS`.
