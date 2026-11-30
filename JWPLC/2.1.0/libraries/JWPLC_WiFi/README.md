# JWPLC_WiFi

`JWPLC_WiFi` conecta el **JWPLC Basic** a una red WiFi usando la radio del ESP32, con la misma forma de uso
que `JWPLC_Ethernet`: llamas a `connect()` una vez y el PLC se encarga de conseguir la IP y de volver a
conectarse si la red se cae.

También puede abrir **una red propia del PLC** (punto de acceso) para que un celular se conecte directo,
por ejemplo para ver el panel web en una máquina sin router.

## ¿Para qué sirve?

Úsala cuando no hay un cable de red cerca del tablero o cuando quieres que el PLC sea accesible desde el
celular. Es útil para:

- enviar datos a JW Cloud, a un broker MQTT o a un servidor HTTP sin tender cable;
- abrir el panel web de `JWPLC_Web` desde el celular;
- tener un respaldo: si el cable se desconecta, la conexión sale por WiFi (con `JWPLC_Red`);
- mostrar en la TFT un QR para que el operador se una a la red del PLC sin escribir la clave.

`JWPLC_WiFi` solo se encarga de la **conexión**. Para abrir conexiones TCP, servidores o UDP que funcionen
igual por cable o por WiFi, usa `JWPLC_Red` (ver «Trabajar junto a JWPLC_Red»).

## Qué hace automáticamente el JWPLC

No necesitas:

- llamar a `WiFi.begin()`, `WiFi.mode()` ni manejar eventos del ESP32;
- esperar la conexión con un `while (WiFi.status() != WL_CONNECTED)`;
- reintentar a mano si el router se reinicia;
- elegir un nombre de equipo en la red (por defecto `jwplc-` + 4 cifras hexadecimales de la MAC).

La conexión, la IP y las reconexiones corren en **una tarea propia** del núcleo 0. El `loop()` del sketch
nunca se detiene esperando a la red:

- si la red se cae o el router se reinicia, vuelve a intentar cada **15 s**;
- si la clave es incorrecta o la red no aparece, vuelve a intentar cada **30 s**.

## Inicio rápido

```cpp
#include <JWPLC_WiFi.h>

const char RED[] = "MiRed";
const char CLAVE[] = "MiClave";

void setup()
{
    Serial.begin(115200);
    JWPLC_WiFi.connect(RED, CLAVE);
}

void loop()
{
    if (JWPLC_WiFi.isReady())
    {
        // ya hay IP: se puede usar la red
    }
}
```

Escribe el nombre y la clave de tu red, sube el programa y mira el monitor serie: en unos segundos
`JWPLC_WiFi.isReady()` pasa a `true`.

## Conceptos básicos

### Red, clave e IP

Una red WiFi se identifica por su **nombre** (SSID) y se protege con una **clave**. Al conectarse, el
router entrega al PLC una **dirección IP** (DHCP), igual que con el cable.

```text
Router "MiRed"  ── WiFi ──>  JWPLC Basic
                             IP 192.168.1.37 (la da el router)
```

Límites que revisa `connect()`:

- nombre: de 1 a 32 caracteres;
- clave: hasta 63 caracteres (vacía para una red abierta).

### DHCP o IP fija

Por defecto la IP la da el router (**DHCP**). Si necesitas una IP que no cambie (por ejemplo, para que un
SCADA siempre encuentre al PLC), configúrala **antes** de `connect()`:

```cpp
JWPLC_WiFi.setStaticIP(
    IPAddress(192, 168, 1, 60),   // IP del PLC
    IPAddress(192, 168, 1, 1),    // puerta de enlace (router)
    IPAddress(255, 255, 255, 0),  // máscara
    IPAddress(192, 168, 1, 1));   // DNS
JWPLC_WiFi.connect(RED, CLAVE);
```

### Estado de la conexión

`state()` devuelve una constante y `statusString()` el mismo estado como texto, listo para mostrar en la
TFT o en el monitor serie:

| `state()` | `statusString()` | Qué significa |
|---|---|---|
| `WIFI_STATE_OFF` | `APAGADO` | no se llamó a `connect()` o se llamó a `disconnect()` |
| `WIFI_STATE_CONNECTING` | `CONECTANDO` | buscando la red o esperando la IP |
| `WIFI_STATE_READY` | `LISTO` | conectado y con IP |
| `WIFI_STATE_WRONG_PASSWORD` | `CLAVE INCORRECTA` | la red rechazó la clave |
| `WIFI_STATE_NO_NETWORK` | `RED NO ENCONTRADA` | el nombre está mal o la red está fuera de alcance |
| `WIFI_STATE_LOST` | `RECONECTANDO` | estaba conectado y se perdió; reintentando |

### Señal

`rssi()` da la potencia de la señal en dBm (siempre negativa: más cerca de 0 es mejor). `signalPercent()`
la convierte a un porcentaje aproximado: -90 dBm = 0 % y -30 dBm = 100 %. Por debajo de unos 30 % la
conexión empieza a cortarse; acerca el router o usa una antena externa.

### Punto de acceso (red propia del PLC)

Además de unirse a un router, el PLC puede **abrir su propia red**. Los celulares se conectan a ella y
encuentran al PLC siempre en `192.168.4.1`. Las dos cosas pueden estar activas a la vez.

```text
Celular  ── WiFi "JWPLC_AP" ──>  JWPLC Basic (192.168.4.1)
```

La clave del punto de acceso debe tener de 8 a 63 caracteres, o estar vacía para una red abierta.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_WiFi*.

- `01.WiFi_Conectar`: conecta por DHCP e imprime cada 5 s la IP, la señal y las reconexiones.
- `02.WiFi_Punto_Acceso_QR`: abre la red propia del PLC y muestra en la TFT el QR para unirse.

Los dos son para la placa: **JWPLC Sim todavía no simula la radio WiFi**.

## Ejemplo 1 — Básico: conectarse y ver el estado

```cpp
#include <JWPLC_WiFi.h>

const char RED[] = "MiRed";
const char CLAVE[] = "MiClave";

uint32_t ultimoReporte = 0;

void setup()
{
    Serial.begin(115200);

    if (!JWPLC_WiFi.connect(RED, CLAVE))
        Serial.println("Nombre o clave de red inválidos");
}

void loop()
{
    if (millis() - ultimoReporte >= 5000)
    {
        ultimoReporte = millis();
        JWPLC_WiFi.printStatus(Serial);
    }
}
```

Prueba: apaga y prende el router. El estado pasa a `RECONECTANDO` y luego a `LISTO`, con una reconexión
más, sin reiniciar el PLC.

## Ejemplo 2 — Intermedio: mostrar por qué no conecta

```cpp
#include <JWPLC_WiFi.h>

const char RED[] = "MiRed";
const char CLAVE[] = "MiClave";

uint8_t estadoAnterior = 255;

void setup()
{
    Serial.begin(115200);
    JWPLC_WiFi.setHostname("bomba-azotea");
    JWPLC_WiFi.connect(RED, CLAVE);
}

void loop()
{
    const uint8_t estado = JWPLC_WiFi.state();
    if (estado == estadoAnterior)
        return;
    estadoAnterior = estado;

    Serial.print("WiFi: ");
    Serial.println(JWPLC_WiFi.statusString());

    if (estado == WIFI_STATE_READY)
    {
        Serial.print("IP: ");
        Serial.println(JWPLC_WiFi.localIP());
        Serial.print("Señal: ");
        Serial.print(JWPLC_WiFi.signalPercent());
        Serial.println(" %");
    }
}
```

Solo imprime cuando el estado cambia. Escribe mal la clave a propósito: verás `CLAVE INCORRECTA`.

## Ejemplo 3 — Aplicación real: salida de alarma si se pierde la WiFi

Un tablero que envía datos a la nube debe avisar en campo cuando se queda sin red. Aquí Q0.3 enciende una
baliza si la WiFi lleva más de 60 s sin conexión.

```cpp
#include <JWPLC_WiFi.h>

const char RED[] = "MiRed";
const char CLAVE[] = "MiClave";
const uint32_t TIEMPO_SIN_RED = 60000;

uint32_t ultimaVezConectado = 0;

void setup()
{
    JWPLC_WiFi.connect(RED, CLAVE);
    ultimaVezConectado = millis();
}

void loop()
{
    if (JWPLC_WiFi.isReady())
        ultimaVezConectado = millis();

    const bool sinRed = millis() - ultimaVezConectado >= TIEMPO_SIN_RED;
    digitalWrite(Q0_3, sinRed);
}
```

No hay `delay()` ni esperas: el resto de la lógica del PLC sigue funcionando mientras la WiFi reconecta.

## Ejemplo 4 — Avanzado de usuario: red propia con QR en la TFT

`02.WiFi_Punto_Acceso_QR` abre la red `JWPLC_AP` y dibuja el QR con `JWPLC_UIQR` de `JWPLC_UI_Widgets`. La
parte de red es corta:

```cpp
#include <JWPLC_UI_Widgets.h>
#include <JWPLC_WiFi.h>

const char RED_PLC[] = "JWPLC_AP";
const char CLAVE_PLC[] = "12345678"; // 8 a 63 caracteres; "" = red abierta

JWPLC_UIQR qr;

void setup()
{
    JWPLC_WiFi.startAccessPoint(RED_PLC, CLAVE_PLC);
    qr.setText(JWPLC_WiFi.qrText().c_str());
}
```

El texto de `qrText()` tiene el formato `WIFI:T:WPA;S:...;P:...;;`, igual que el preset **WIFI** del
widget QR del HMI Designer. Para un QR `VARIABLE` generado por el Designer:

```cpp
JWPLC_WiFi.qrText().toCharArray(qrTexto, sizeof(qrTexto));
```

## API de usuario

### Conectar y desconectar — Básico

| Función | Qué hace |
|---|---|
| `connect(red, clave)` | conecta (DHCP por defecto) y deja la reconexión automática activa; `false` si el nombre está vacío o pasa de 32 caracteres, o la clave pasa de 63 |
| `disconnect()` | apaga la conexión y deja de reintentar |
| `isReady()` | conectado y con IP |

`red` y `clave` pueden ser `const char[]` o `String`.

### Dirección y nombre — Básico / Intermedio

Llamar **antes** de `connect()`:

| Función | Qué hace |
|---|---|
| `useDHCP()` | IP automática (por defecto) |
| `setStaticIP(ip, puerta, máscara, dns)` | IP fija |
| `setHostname(nombre)` | nombre del equipo en la red |

### Estado — Básico

| Función | Qué devuelve |
|---|---|
| `state()` | constante `WIFI_STATE_*` (ver tabla de Conceptos básicos) |
| `statusString()` | estado como texto |
| `network()` | nombre de la red configurada |
| `reconnects()` | veces que volvió a conectar desde el primer `connect()` |
| `printStatus(Serial)` | resumen en una línea |

### Datos de la red — Básico / Intermedio

| Función | Qué devuelve |
|---|---|
| `localIP()` | IP del PLC |
| `gatewayIP()` | puerta de enlace |
| `subnetMask()` | máscara |
| `dnsServerIP()` | servidor DNS |
| `macAddress()` | MAC como `String` |
| `rssi()` | señal en dBm |
| `signalPercent()` | señal en % aproximado |

### Punto de acceso — Intermedio

| Función | Qué hace |
|---|---|
| `startAccessPoint(red, clave)` | abre la red propia (IP del PLC 192.168.4.1); `false` si el nombre o la clave no son válidos |
| `stopAccessPoint()` | la cierra |
| `accessPointReady()` | la red propia está abierta |
| `accessPointNetwork()` | su nombre |
| `accessPointIP()` | IP del PLC en esa red |
| `accessPointClients()` | celulares conectados |
| `qrText()` | texto del QR «unirse a la red» |

## Trabajar junto a JWPLC_Red

`JWPLC_WiFi` conecta la radio; `JWPLC_Red` decide por qué red sale cada conexión. Con las dos librerías el
mismo programa funciona por cable, por WiFi o en automático:

```cpp
#include <JWPLC_Red.h>
#include <JWPLC_WiFi.h>

void setup()
{
    JWPLC_WiFi.connect("MiRed", "MiClave");
    JWPLC_Red.useAuto(); // cable si está conectado; si no, WiFi
}
```

Todas las librerías de protocolos (`JWPLC_HTTP`, `JWPLC_MQTT`, `JWPLC_NTP`, `JWPLC_MDNS`, `JWPLC_Cloud`,
`JWPLC_Web`) salen por la red que elige `JWPLC_Red`, así que también funcionan por WiFi.

## Errores comunes

### Llamar a `WiFi.begin()` o `WiFi.mode()`

No mezcles la librería `WiFi` del ESP32 con `JWPLC_WiFi`: la tarea de reconexión dejaría de saber en qué
estado está la radio. Usa solo `JWPLC_WiFi`.

### Esperar la conexión con un `while`

```cpp
// Incorrecto: congela el PLC si la red no aparece.
while (!JWPLC_WiFi.isReady()) { }
```

Pregunta por `isReady()` dentro del `loop()` y sigue con la lógica mientras tanto.

### Llamar a `setStaticIP()` después de `connect()`

La IP fija se aplica al conectar. Configúrala antes, o llama a `disconnect()` y otra vez a `connect()`.

### Clave del punto de acceso demasiado corta

WPA2 exige de 8 a 63 caracteres. Con menos, `startAccessPoint()` devuelve `false`. Usa `""` solo si quieres
una red abierta.

### Esperar que funcione en JWPLC Sim

El Sim todavía no simula la radio WiFi. Para probar la lógica de red en el Sim usa `JWPLC_Red` sin incluir
`JWPLC_WiFi.h` (por ejemplo `02.Red_Solo_Cable`): sale por el W5500 simulado.

## API avanzada

`serviceInternal()` y `onEventInternal()` aparecen en el header porque la tarea de la librería los usa. No
los llames desde el sketch.

## Compatibilidad

- Placa: JWPLC Basic (ESP32-WROOM-32UE, antena externa).
- WiFi de 2,4 GHz solamente (la radio del ESP32 no ve redes de 5 GHz).
- Ocupa unos 650 KB de flash; solo se enlaza si el sketch incluye `JWPLC_WiFi.h`.
- Se distribuye en código fuente (sin `.a`).

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_WiFi 0.1.0
```
