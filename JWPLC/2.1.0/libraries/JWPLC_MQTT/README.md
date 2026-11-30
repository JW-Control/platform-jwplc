# JWPLC_MQTT

`JWPLC_MQTT` conecta el **JWPLC Basic** a un **broker MQTT** para publicar datos y recibir órdenes, por
cable o por WiFi, sin detener el `loop()`. Soporta MQTT 3.1.1 y **MQTTS** (MQTT con TLS).

## ¿Para qué sirve?

MQTT es el protocolo más usado en IoT industrial: muchos equipos publican datos en un servidor central (el
**broker**) y cualquiera que se suscriba los recibe. Úsalo para:

- enviar presión, nivel, piezas o alarmas a Node-RED, Grafana, Home Assistant o un SCADA;
- recibir órdenes desde un tablero web o una app («ON», «OFF», una consigna);
- conectar varios JWPLC entre sí a través de un broker;
- trabajar con brokers en la nube (HiveMQ Cloud, EMQX Cloud, AWS IoT) o en la planta (Mosquitto).

## Qué hace automáticamente el JWPLC

No necesitas:

- armar paquetes MQTT ni responder los *pings* del broker;
- esperar la conexión: una **tarea aparte** conecta, se suscribe y envía la cola;
- reconectar: si se corta, reintenta sola (2 s, 4 s… hasta 30 s) y **vuelve a suscribirse**;
- manejar TLS: con `setServer(host, 8883, true)` cifra y verifica el certificado como `JWPLC_TLS`.

`publish()` **solo deja el mensaje en una cola** y regresa enseguida. La tarea lo envía cuando hay conexión.

## Inicio rápido

```cpp
#include <JWPLC_MQTT.h>

void setup()
{
    JWPLC_MQTT.setServer("192.168.1.10", 1883); // Mosquitto, Node-RED, EMQX...
    JWPLC_MQTT.subscribe("planta/bomba/orden");
    JWPLC_MQTT.begin();
}

void loop()
{
    while (JWPLC_MQTT.received())
    {
        if (JWPLC_MQTT.topic() == "planta/bomba/orden")
            digitalWrite(Q0_0, JWPLC_MQTT.message() == "ON");
    }

    static uint32_t ultimo = 0;
    if (millis() - ultimo >= 10000)
    {
        ultimo = millis();
        JWPLC_MQTT.publish("planta/bomba/marcha", digitalRead(Q0_0) == HIGH);
    }
}
```

## Conceptos básicos

### Broker, publicar y suscribirse

```text
JWPLC ── publish "planta/presion" = 4.2 ──>  BROKER  ──> Node-RED, Grafana, app...
JWPLC <── "planta/bomba/orden" = ON ──────  BROKER  <── tablero web
```

- El **broker** es el servidor que recibe y reparte los mensajes.
- **Publicar** es enviar un valor a un tema.
- **Suscribirse** es pedir al broker los mensajes de un tema.

Los equipos no se conocen entre sí: solo conocen al broker.

### Temas

Un **tema** (*topic*) es un texto con niveles separados por `/`, como una ruta de carpetas:

```text
planta/linea1/bomba/presion
```

Al suscribirse se pueden usar comodines:

- `+` reemplaza **un** nivel: `planta/+/bomba/presion`;
- `#` reemplaza **todo lo que sigue**: `planta/#`.

### Mensaje retenido

Con `publish(tema, valor, true)` el broker **guarda el último valor**. Quien se suscriba después lo recibe
al instante. Úsalo para estados (`marcha`, `modo`), no para eventos sueltos.

### Último deseo (*will*)

`setWill(tema)` le dice al broker qué publicar si el PLC se desconecta sin avisar (corte de luz, cable
suelto). Por defecto publica `offline` en ese tema y, al conectar, el PLC publica `online`. Los dos quedan
retenidos: el tablero siempre sabe si el PLC está vivo.

### QoS 0

`JWPLC_MQTT` usa **QoS 0**: cada mensaje se envía una vez, sin confirmación. Es lo normal para datos que se
repiten cada pocos segundos. Si un aviso es importante, publícalo retenido o repítelo hasta ver la
respuesta.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_MQTT*. Los dos corren en placa y en JWPLC Sim.

- `01.MQTT_Publicar_Recibir`: bomba que se maneja por MQTT; publica su estado y los segundos de marcha.
- `02.MQTTS_Usuario_Clave`: broker en Internet con TLS, usuario y clave; cuenta piezas contra una meta.

En el Sim el broker puede estar en la misma PC (`192.168.250.1`); MQTTS lo cifra la PC.

## Ejemplo 1 — Básico: publicar un valor

```cpp
#include <JWPLC_MQTT.h>

long piezas = 0;
bool sensorAntes = false;
uint32_t ultimoEnvio = 0;

void setup()
{
    JWPLC_MQTT.setServer("192.168.1.10");
    JWPLC_MQTT.begin();
}

void loop()
{
    const bool sensor = digitalRead(I0_0);
    if (sensor && !sensorAntes)
        piezas++;
    sensorAntes = sensor;

    if (millis() - ultimoEnvio >= 5000)
    {
        ultimoEnvio = millis();
        JWPLC_MQTT.publish("planta/linea/piezas", piezas);
    }
}
```

En la PC: `mosquitto_sub -h 192.168.1.10 -t "planta/#" -v`.

## Ejemplo 2 — Intermedio: bomba manejada por MQTT

Basado en `01.MQTT_Publicar_Recibir`. Recibe `ON`/`OFF`, publica el estado solo cuando cambia y avisa si el
PLC se desconecta.

```cpp
#include <JWPLC_MQTT.h>

bool ordenRemota = false;
bool marchaAntes = false;

void setup()
{
    JWPLC_MQTT.setServer("192.168.250.1", 1883);
    JWPLC_MQTT.setWill("jwplc/bomba/estado");
    JWPLC_MQTT.subscribe("jwplc/bomba/orden");
    JWPLC_MQTT.begin();
}

void loop()
{
    while (JWPLC_MQTT.received())
    {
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

    if (marcha != marchaAntes)
    {
        marchaAntes = marcha;
        JWPLC_MQTT.publish("jwplc/bomba/marcha", marcha, true); // retenido
    }
}
```

Prueba: `mosquitto_pub -h <broker> -t jwplc/bomba/orden -m ON`.

## Ejemplo 3 — Aplicación real: broker en la nube con usuario y clave

Basado en `02.MQTTS_Usuario_Clave`. Recibe la meta del turno como número.

```cpp
#include <JWPLC_MQTT.h>

const char BROKER[] = "tu-broker.ejemplo.com";
const char USUARIO[] = "usuario";
const char CLAVE[] = "clave-del-broker";

long meta = 100;
long piezas = 0;

void setup()
{
    JWPLC_MQTT.setServer(BROKER, 8883, true); // MQTTS
    JWPLC_MQTT.setCredentials(USUARIO, CLAVE);
    JWPLC_MQTT.setWill("planta/linea/estado");
    JWPLC_MQTT.subscribe("planta/linea/meta");
    JWPLC_MQTT.begin();
}

void loop()
{
    while (JWPLC_MQTT.received())
        meta = JWPLC_MQTT.messageInt();

    const bool cumplida = piezas >= meta;
    digitalWrite(Q0_0, !cumplida); // banda
    digitalWrite(Q0_1, cumplida);  // lámpara
}
```

El certificado se verifica con las raíces de Let's Encrypt. Si el broker usa otra CA, pásala con
`JWPLC_MQTT.setCACert(CA)` antes de `begin()`.

## Ejemplo 4 — Avanzado de usuario: estado en la TFT y contadores

```cpp
uint8_t estadoAntes = 255;

void loop()
{
    if (JWPLC_MQTT.status() != estadoAntes)
    {
        estadoAntes = JWPLC_MQTT.status();
        Serial.print("MQTT: ");
        Serial.println(JWPLC_MQTT.statusString());
    }

    static uint32_t ultimo = 0;
    if (millis() - ultimo >= 60000)
    {
        ultimo = millis();
        Serial.print("enviados ");
        Serial.print(JWPLC_MQTT.sentCount());
        Serial.print(" | recibidos ");
        Serial.print(JWPLC_MQTT.receivedCount());
        Serial.print(" | descartados ");
        Serial.println(JWPLC_MQTT.droppedCount());
    }
}
```

Si `droppedCount()` sube, estás publicando más rápido de lo que la red puede enviar: publica solo cuando el
valor cambia o con menos frecuencia.

## API de usuario

### Configurar — Básico

Llamar antes de `begin()`:

| Función | Qué hace |
|---|---|
| `setServer(host, puerto, tls)` | broker; puerto 1883 sin TLS, 8883 con TLS |
| `setCredentials(usuario, clave)` | acceso con usuario y clave |
| `setClientId(id)` | identificador ante el broker; por defecto `jwplc-xxxxxx` (de la MAC). Debe ser único |
| `setWill(tema, offline, online)` | último deseo y aviso de conexión, retenidos (`"offline"`/`"online"` por defecto) |
| `subscribe(tema)` | hasta 8 temas (`MQTT_MAX_SUBSCRIPTIONS`), con `+` y `#` |

### Conectar — Básico

| Función | Qué hace |
|---|---|
| `begin()` | conecta en segundo plano |
| `end()` | desconecta |
| `isConnected()` | conectado al broker |
| `status()` / `statusString()` | estado (ver tabla) |

| `status()` | `statusString()` | Qué significa |
|---|---|---|
| `MQTT_OFF` | `APAGADO` | sin `begin()` |
| `MQTT_CONNECTING` | `CONECTANDO` | conectando o esperando red |
| `MQTT_CONNECTED` | `CONECTADO` | conectado al broker |
| `MQTT_NO_NETWORK` | `SIN RED` | no hay red o el broker no responde |
| `MQTT_REFUSED` | `RECHAZADO` | usuario, clave o id rechazados |
| `MQTT_TLS_ERROR` | `ERROR TLS` | certificado no válido o saludo TLS fallido |

### Publicar — Básico

```cpp
JWPLC_MQTT.publish("planta/estado", "LISTO");      // texto
JWPLC_MQTT.publish("planta/presion", 4.25, 1);     // número con 1 decimal
JWPLC_MQTT.publish("planta/piezas", piezas);       // entero
JWPLC_MQTT.publish("planta/marcha", marcha, true); // bool ("1"/"0"), retenido
```

`publish()` devuelve `false` si el tema o el mensaje son demasiado largos. Cola: 16 mensajes por enviar
(tema hasta 95 bytes, mensaje hasta 255); si se llena se descarta el más viejo.

### Recibir — Básico

| Función | Qué devuelve |
|---|---|
| `received()` | `true` si hay un mensaje nuevo; lo deja listo para leer |
| `topic()` | su tema |
| `message()` | su texto |
| `messageFloat()` / `messageInt()` | su texto convertido a número |

Cola de recibidos: 8 mensajes. Léelos con `while (JWPLC_MQTT.received())`.

### TLS y ajustes — Intermedio / Avanzado de usuario

| Función | Qué hace |
|---|---|
| `setKeepAlive(s)` | cada cuánto se hace ping al broker (5 a 300 s, 30 por defecto) |
| `setCACert(pem)` | CA propia del broker |
| `setInsecure()` | no verificar el certificado: **solo pruebas** |

### Diagnóstico — Intermedio

`sentCount()`, `receivedCount()` y `droppedCount()`.

## Errores comunes

### Publicar en cada vuelta del `loop()`

El `loop()` corre miles de veces por segundo: la cola se llena y se descartan mensajes. Publica cuando el
valor cambia o cada pocos segundos.

### Dos equipos con el mismo id

Si dos PLC usan el mismo `setClientId()`, el broker desconecta a uno cada vez que entra el otro. Deja el id
por defecto (sale de la MAC) o usa uno distinto en cada equipo.

### Leer un solo mensaje por vuelta con `if`

Usa `while (JWPLC_MQTT.received())` para vaciar la cola; con `if` los mensajes se acumulan.

### Usar el puerto 8883 sin `tls = true`

El puerto no activa TLS: hay que pasar `true` en `setServer()`.

### Retener eventos

Un evento retenido («pulsador presionado») vuelve a llegar a cada nuevo suscriptor. Retén solo estados.

## Compatibilidad

- Depende de `JWPLC_Red` y `JWPLC_TLS`; funciona por cable o por WiFi.
- Usa un socket del W5500 mientras está conectado.
- JWPLC Sim: el broker puede estar en la PC (`192.168.250.1`) o en Internet; MQTTS lo cifra la PC.
- Se distribuye en código fuente (sin `.a`).

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_MQTT 0.1.0
```
