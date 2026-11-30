# JWPLC_Red

`JWPLC_Red` permite que el **JWPLC Basic** use el cable Ethernet o la WiFi **con el mismo código**.

Eliges una vez por qué red sale el PLC (cable, WiFi o automático) y la librería te da un cliente TCP
(`JWPLC_RedClient`), un servidor TCP (`JWPLC_RedServer`) y un socket UDP (`JWPLC_RedUDP`) que funcionan
igual por cualquiera de las dos redes. Sobre ella se construyen HTTP, HTTPS, MQTT, NTP, mDNS, JW Cloud y el
panel web.

## ¿Para qué sirve?

Sin `JWPLC_Red` tendrías que escribir el programa dos veces: una con `EthernetClient` y otra con
`WiFiClient`. Con `JWPLC_Red`:

- el mismo sketch funciona en un tablero con cable y en otro solo con WiFi;
- en modo automático, si se desenchufa el cable, la siguiente conexión sale por WiFi sin tocar el sketch;
- un servidor (por ejemplo, el panel web) atiende **a la vez** por cable y por WiFi;
- las librerías de protocolos no necesitan saber qué red hay debajo.

```text
Capa física     JWPLC_Ethernet (W5500)        JWPLC_WiFi (radio del ESP32)
Capa común      JWPLC_Red: modo + JWPLC_RedClient + JWPLC_RedServer + JWPLC_RedUDP
Cifrado         JWPLC_TLS (HTTPS, MQTTS, JW Cloud)
Protocolos      JWPLC_HTTP · JWPLC_MQTT · JWPLC_NTP · JWPLC_MDNS · JWPLC_Cloud · JWPLC_Web
```

## Qué hace automáticamente el JWPLC

No necesitas:

- iniciar el W5500 con `Ethernet.begin()` (lo mantiene `JWPLC_Ethernet`);
- tomar el bus SPI compartido: cada operación del W5500 lo toma por dentro;
- volver a abrir el servidor si el cable se desenchufa o la WiFi se cae: escucha solo cuando la red regresa;
- decidir en cada conexión qué red usar: `connect()` lo resuelve según el modo.

**WiFi es opcional.** `JWPLC_Red` no incluye la pila WiFi: solo la engancha si el sketch incluye
`JWPLC_WiFi.h`. Medido con los ejemplos, `02.Red_Solo_Cable` ocupa 492 KB de flash (igual que un sketch solo
con Ethernet) y `01.Red_Cable_o_WiFi`, 1,11 MB.

## Inicio rápido

```cpp
#include <JWPLC_Red.h>

JWPLC_RedClient cliente;

void setup()
{
    Serial.begin(115200);
    JWPLC_Red.useEthernet(); // modo por defecto
}

void loop()
{
    static uint32_t ultimo = 0;
    if (millis() - ultimo < 10000)
        return;
    ultimo = millis();

    JWPLC_Red.printStatus(Serial);
    if (JWPLC_Red.isReady() && cliente.connect("example.com", 80))
    {
        cliente.print("GET / HTTP/1.1\r\nHost: example.com\r\nConnection: close\r\n\r\n");
        // leer la respuesta sin bloquear (ver Ejemplo 1) y luego:
        cliente.stop();
    }
}
```

Para pasar a WiFi solo se agregan dos líneas: `#include <JWPLC_WiFi.h>` y `JWPLC_WiFi.connect(...)`, y se
cambia `useEthernet()` por `useWiFi()` o `useAuto()`. El resto del programa no cambia.

## Conceptos básicos

### Modo de red

| Modo | Llamada | Por dónde sale |
|---|---|---|
| Solo cable | `useEthernet()` | W5500. Es el modo por defecto |
| Solo WiFi | `useWiFi()` | radio WiFi (router o punto de acceso propio) |
| Automático | `useAuto()` | cable si está listo; si no, WiFi |

`mode()` devuelve `RED_MODE_ETHERNET`, `RED_MODE_WIFI` o `RED_MODE_AUTO`. `active()` dice por dónde saldría
una conexión **nueva** ahora: `RED_ETHERNET`, `RED_WIFI` o `RED_NONE`. `activeName()` da lo mismo como
texto.

### TCP: cliente y servidor

**TCP** es una conexión punto a punto confiable: los datos llegan completos y en orden. Lo usan HTTP, MQTT y
Modbus TCP.

- Un **cliente** abre la conexión hacia otro equipo (`JWPLC_RedClient.connect()`).
- Un **servidor** espera conexiones en un puerto (`JWPLC_RedServer`), como el panel web en el puerto 80.

### UDP

**UDP** envía paquetes sueltos, sin conexión. Es más liviano y lo usan NTP y mDNS. Un paquete puede
perderse: quien usa UDP repite la pregunta si no llega la respuesta.

### Sockets del W5500

El chip de red del cable tiene **8 sockets**: cada conexión TCP abierta, cada servidor escuchando y cada UDP
abierto usa uno. Cierra con `stop()` lo que ya no usas. En el ejemplo `04.Red_Protocolos_Juntos` (panel web,
MQTT, mDNS, HTTP y NTP a la vez) se usaron como máximo 4.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_Red*.

- `01.Red_Cable_o_WiFi`: modo automático; cada 10 s pide una página e imprime por qué red salió (placa).
- `02.Red_Solo_Cable`: lo mismo solo por cable; corre en placa y en JWPLC Sim.
- `03.Red_Servidor`: página web en el puerto 80 que dice por qué red llegó la visita (placa y Sim).
- `04.Red_Protocolos_Juntos`: una bomba con panel web, mDNS, MQTT, aviso HTTP y hora NTP a la vez.

En JWPLC Sim la placa sale a Internet por la red de la PC y el puerto 80 del PLC se publica en
`http://127.0.0.1:1080/`.

## Ejemplo 1 — Básico: pedir una página sin detener el loop

Basado en `02.Red_Solo_Cable`. La lectura de la respuesta se reparte en varias vueltas del `loop()` con un
límite de 3 s, en lugar de esperar con `delay()`.

```cpp
#include <JWPLC_Red.h>

const char SERVIDOR[] = "example.com";

JWPLC_RedClient cliente;
uint32_t ultimaPeticion = 0;
uint32_t inicioEspera = 0;
bool esperando = false;
String linea = "";

void terminar()
{
    cliente.stop();
    esperando = false;
    Serial.print("Respuesta por ");
    Serial.print(JWPLC_Red.activeName());
    Serial.print(": ");
    Serial.println(linea);
}

void setup()
{
    Serial.begin(115200);
}

void loop()
{
    if (esperando)
    {
        while (cliente.available())
        {
            const char c = cliente.read();
            if (c == '\n')
            {
                terminar();
                return;
            }
            if (c != '\r')
                linea += c;
        }
        if (millis() - inicioEspera >= 3000 || !cliente.connected())
            terminar();
        return;
    }

    if (millis() - ultimaPeticion >= 10000)
    {
        ultimaPeticion = millis();
        if (JWPLC_Red.isReady() && cliente.connect(SERVIDOR, 80))
        {
            cliente.print("GET / HTTP/1.1\r\nHost: example.com\r\nConnection: close\r\n\r\n");
            linea = "";
            inicioEspera = millis();
            esperando = true;
        }
    }
}
```

Monitor serie: `Respuesta por Ethernet: HTTP/1.1 200 OK`.

> Si solo necesitas hacer peticiones HTTP, usa `JWPLC_HTTP`, que ya hace todo esto en su propia tarea.
> Este ejemplo muestra lo que hay debajo.

## Ejemplo 2 — Intermedio: cable con respaldo por WiFi

Basado en `01.Red_Cable_o_WiFi`. El único cambio respecto al Ejemplo 1 está en `setup()`:

```cpp
#include <JWPLC_Red.h>
#include <JWPLC_WiFi.h>

void setup()
{
    Serial.begin(115200);
    JWPLC_WiFi.connect("MiRed", "MiClave");
    JWPLC_Red.useAuto(); // cable si está conectado; si no, WiFi
}
```

Con el ejemplo corriendo, desenchufa el cable: la siguiente petición imprime `Respuesta por WiFi`. Vuelve a
enchufarlo y la siguiente sale otra vez por cable. La red se elige en cada `connect()`.

## Ejemplo 3 — Aplicación real: página de estado del tablero

Basado en `03.Red_Servidor`. `servidor.available()` **nunca espera**: si no hay visita devuelve un cliente
vacío y el `loop()` sigue con la lógica del tablero.

```cpp
#include <JWPLC_Red.h>

JWPLC_RedServer servidor(80);
JWPLC_RedClient visita;

void setup()
{
    servidor.begin();
}

void responder()
{
    String cuerpo = "<!doctype html><meta charset=utf-8><h1>Tablero 1</h1><p>Bomba: ";
    cuerpo += digitalRead(Q0_0) ? "EN MARCHA" : "PARADA";
    cuerpo += "</p>";

    visita.print("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n");
    visita.print("Content-Length: ");
    visita.print(cuerpo.length());
    visita.print("\r\n\r\n");
    visita.print(cuerpo);
    visita.stop();
}

void loop()
{
    digitalWrite(Q0_0, digitalRead(I0_0));

    JWPLC_RedClient nueva = servidor.available();
    if (nueva)
    {
        visita = nueva;
        responder(); // el ejemplo del package lee antes el pedido completo
    }
}
```

Abre `http://<IP del PLC>/` en el navegador. Para un panel con usuarios, botones y valores en vivo usa
`JWPLC_Web`, que está construido sobre `JWPLC_RedServer`.

## Ejemplo 4 — Avanzado de usuario: enviar un paquete UDP

```cpp
#include <JWPLC_Red.h>

JWPLC_RedUDP udp;
bool abierto = false;

void loop()
{
    static uint32_t ultimo = 0;
    if (!JWPLC_Red.isReady() || millis() - ultimo < 1000)
        return;
    ultimo = millis();

    if (!abierto)
        abierto = udp.begin(0); // 0 = puerto local libre

    String dato = "marcha=" + String(digitalRead(I0_0));
    udp.beginPacket(IPAddress(192, 168, 1, 10), 5005);
    udp.print(dato);
    udp.endPacket();
}
```

`JWPLC_RedUDP` sale por la red activa **al llamar a `begin()`**. Si la red cambia (por ejemplo, de cable a
WiFi en modo automático), llama a `stop()` y otra vez a `begin()`.

## API de usuario

### Elegir la red — Básico

| Función | Qué hace |
|---|---|
| `JWPLC_Red.useEthernet()` | solo cable (por defecto) |
| `JWPLC_Red.useWiFi()` | solo WiFi |
| `JWPLC_Red.useAuto()` | cable si está listo; si no, WiFi |

### Estado — Básico / Intermedio

| Función | Qué devuelve |
|---|---|
| `mode()` | `RED_MODE_ETHERNET`, `RED_MODE_WIFI` o `RED_MODE_AUTO` |
| `active()` | `RED_ETHERNET`, `RED_WIFI` o `RED_NONE` |
| `activeName()` | lo mismo como texto |
| `isReady()` | hay una red lista según el modo |
| `localIP()` | IP de la red activa |
| `ethernetReady()` / `wifiReady()` | estado de cada red |
| `wifiAvailable()` | el sketch incluye `JWPLC_WiFi.h` |
| `printStatus(Serial)` | resumen en una línea |

### `JWPLC_RedClient` — Básico / Intermedio

Es un `Client` de Arduino: se usa igual que `EthernetClient` o `WiFiClient`.

| Función | Qué hace |
|---|---|
| `connect(host, puerto)` / `connect(ip, puerto)` | abre la conexión por la red activa |
| `print(...)` / `write(...)` | envía datos |
| `available()` / `read()` / `peek()` | recibe datos |
| `connected()` | la conexión sigue abierta |
| `stop()` | cierra la conexión |
| `network()` | por qué red salió esta conexión: `RED_ETHERNET` o `RED_WIFI` |

Como `EthernetClient`, se puede copiar y **no** cierra la conexión al salir de su ámbito: llama siempre a
`stop()`.

### `JWPLC_RedServer` — Intermedio

```cpp
JWPLC_RedServer servidor(80);
```

| Función | Qué hace |
|---|---|
| `begin()` / `begin(puerto)` | empieza a escuchar |
| `end()` | deja de escuchar |
| `available()` | la próxima conexión nueva (cada una se entrega una sola vez) o un cliente vacío |
| `listeningEthernet()` / `listeningWiFi()` | en qué redes está escuchando ahora |
| `port()` | puerto |

En modo `useAuto()` escucha **en las dos redes a la vez** (un socket en cada una) y `available()` alterna
entre ellas para atender a las dos por igual. En `useWiFi()` atiende la red del router y también el punto de
acceso propio de `JWPLC_WiFi`.

### `JWPLC_RedUDP` — Intermedio / Avanzado de usuario

Es un `UDP` de Arduino.

| Función | Qué hace |
|---|---|
| `begin(puerto)` / `stop()` | abre (0 = puerto libre) o cierra el socket |
| `beginPacket(host o ip, puerto)` / `write(...)` / `endPacket()` | envía un paquete |
| `parsePacket()` | tamaño del paquete recibido, o 0 |
| `read(...)` / `available()` | lee el paquete |
| `remoteIP()` / `remotePort()` | quién lo envió |
| `network()` | por qué red está abierto |

## Errores comunes

### Usar `EthernetClient` o `WiFiClient` directamente

Funcionan, pero atan el programa a una sola red. Con `JWPLC_RedClient` el mismo sketch sirve para las dos.

### Olvidar `stop()`

Cada conexión abierta ocupa uno de los 8 sockets del W5500. Si no cierras, en poco tiempo no quedan sockets y
las librerías de protocolos dejan de conectar.

### Esperar la respuesta con `delay()` o un `while`

Lee lo que haya llegado en cada vuelta del `loop()` y pon un tiempo límite, como en el Ejemplo 1.

### Llamar a `useWiFi()` sin incluir `JWPLC_WiFi.h`

Sin la librería WiFi no hay radio: `wifiAvailable()` es `false` e `isReady()` nunca será `true` en modo WiFi.

### Esperar WiFi en JWPLC Sim

El Sim simula el W5500 pero todavía no la radio WiFi. Prueba en el Sim con `useEthernet()` y sin
`JWPLC_WiFi.h`.

## API avanzada

`adoptEthernetInternal()` y `adoptWiFiInternal()` los usan `JWPLC_RedServer` y otras librerías para
entregar conexiones aceptadas. No forman parte de la API del sketch.

## Compatibilidad

- Depende de `JWPLC_Ethernet`; `JWPLC_WiFi` es opcional.
- `JWPLC_RedClient` y `JWPLC_RedUDP` implementan las interfaces `Client` y `UDP` de Arduino: cualquier
  librería que acepte un `Client` puede usarlos.
- Se distribuye en código fuente (sin `.a`).

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_Red 0.1.0
```
