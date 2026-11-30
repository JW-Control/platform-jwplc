# JWPLC_TLS

`JWPLC_TLS` permite que el **JWPLC Basic** se conecte a servidores **cifrados** (HTTPS, MQTT con TLS y JW
Cloud), por cable o por WiFi con el mismo código.

La librería da `JWPLC_TLSClient`, un cliente que se usa igual que `JWPLC_RedClient`, pero que cifra todo
lo que envía y **verifica que el servidor sea quien dice ser** antes de mandar datos.

## ¿Para qué sirve?

Casi todos los servicios de Internet exigen una conexión cifrada (la «s» de `https://`). Sin cifrado,
cualquiera en el camino podría leer o cambiar los datos del PLC. Úsala para:

- consultar una API por HTTPS (clima, tarifas, órdenes de trabajo);
- enviar datos a JW Cloud;
- conectarte a un broker MQTT en la nube (MQTTS, puerto 8883);
- descargar archivos de un servidor seguro.

Normalmente **no la usarás directamente**: `JWPLC_HTTP`, `JWPLC_MQTT` y `JWPLC_Cloud` la usan por dentro
cuando la dirección empieza con `https://` o cuando activas TLS. Úsala directamente solo si necesitas un
protocolo propio sobre TLS.

## Qué hace automáticamente el JWPLC

No necesitas:

- descargar ni instalar certificados para los sitios más comunes: la librería trae las raíces de **Let's
  Encrypt** (ISRG Root X1, X2, YE y YR), que usa JW Cloud y la mayoría de los sitios HTTPS;
- elegir la red: sale por la red activa de `JWPLC_Red` (`useEthernet()`, `useWiFi()` o `useAuto()`);
- reservar memoria: usa unos **40 KB de RAM** durante la conexión y los libera al llamar a `stop()`.

En **JWPLC Sim** el mismo sketch funciona por cable: el cifrado lo hace la PC (puente de red del Sim, con
las autoridades de certificación del sistema).

## Inicio rápido

```cpp
#include <JWPLC_TLS.h>

JWPLC_TLSClient cliente;

void setup()
{
    Serial.begin(115200);
}

void loop()
{
    static uint32_t ultimo = 0;
    if (!JWPLC_Red.isReady() || millis() - ultimo < 30000)
        return;
    ultimo = millis();

    if (cliente.connect("ota.jw-control.com", 443))
    {
        cliente.print("GET /health HTTP/1.1\r\nHost: ota.jw-control.com\r\nConnection: close\r\n\r\n");
        // leer con available() / read() sin bloquear (ver Ejemplo 1) y terminar con stop()
    }
    else
    {
        Serial.println(cliente.errorString());
    }
}
```

## Conceptos básicos

### ¿Qué es TLS?

**TLS** es la capa que cifra una conexión TCP. HTTP + TLS = **HTTPS**; MQTT + TLS = **MQTTS**.

```text
Sketch        cliente.print("GET /...")
JWPLC_TLS     cifra / descifra
JWPLC_Red     conexión TCP por cable o WiFi
Red           Internet
```

### Saludo TLS

Al conectar, el PLC y el servidor hacen un **saludo** (*handshake*): acuerdan las claves y el servidor
muestra su certificado. En la placa tarda **1 a 2 s**; como máximo espera `setHandshakeTimeout()` (10 s por
defecto). Durante ese tiempo `connect()` no regresa.

Por eso, en un programa con control de máquinas en `loop()`, **conecta desde una tarea aparte** o usa las
librerías de protocolos (`JWPLC_HTTP`, `JWPLC_MQTT`, `JWPLC_Cloud`), que ya lo hacen en su propia tarea.

### Certificado y CA

El servidor presenta un **certificado** firmado por una **autoridad de certificación** (CA). El PLC acepta
la conexión solo si:

1. la firma viene de una CA de confianza (por defecto, las de Let's Encrypt), y
2. el nombre del certificado coincide con el nombre al que te conectaste.

Si alguien intenta hacerse pasar por el servidor, la conexión falla con `CERTIFICADO NO VALIDO`. Por eso
`connect()` necesita el **nombre** del servidor, no su IP.

### Otra CA

Si el servidor usa otra CA (por ejemplo, un broker de la empresa), pásale su certificado raíz en formato
PEM:

```cpp
const char MI_CA[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIB...\n"
    "-----END CERTIFICATE-----\n";

cliente.setCACert(MI_CA);   // el texto debe seguir existiendo: usar una constante global
```

Para volver a las raíces incluidas: `cliente.useDefaultCA()`.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_TLS*.

- `01.TLS_HTTPS_Cable`: cada 30 s pide `https://ota.jw-control.com/health` (JW Cloud) e imprime la primera
  línea de la respuesta. Corre en placa y en JWPLC Sim.

## Ejemplo 1 — Básico: HTTPS por cable

Basado en `01.TLS_HTTPS_Cable`. La lectura se reparte entre varias vueltas del `loop()` con un límite de
5 s.

```cpp
#include <JWPLC_TLS.h>

const char SERVIDOR[] = "ota.jw-control.com";

JWPLC_TLSClient cliente;
uint32_t ultimaPeticion = 0;
uint32_t inicioEspera = 0;
bool esperando = false;
String linea = "";

void setup()
{
    Serial.begin(115200);
    JWPLC_Red.useEthernet();
}

void loop()
{
    if (esperando)
    {
        while (cliente.available() > 0)
        {
            const int c = cliente.read();
            if (c == '\n')
            {
                Serial.println(linea);
                cliente.stop();
                esperando = false;
                return;
            }
            if (linea.length() < 80)
                linea += (char)c;
        }
        if (millis() - inicioEspera >= 5000 || !cliente.connected())
        {
            cliente.stop();
            esperando = false;
        }
        return;
    }

    if (JWPLC_Red.isReady() && millis() - ultimaPeticion >= 30000)
    {
        ultimaPeticion = millis();
        if (!cliente.connect(SERVIDOR, 443))
        {
            Serial.println(cliente.errorString());
            return;
        }
        cliente.print("GET /health HTTP/1.1\r\nHost: ota.jw-control.com\r\nConnection: close\r\n\r\n");
        linea = "";
        inicioEspera = millis();
        esperando = true;
    }
}
```

Monitor serie: `HTTP/1.1 200 OK`.

## Ejemplo 2 — Intermedio: el mismo programa por WiFi

Solo cambia `setup()`:

```cpp
#include <JWPLC_TLS.h>
#include <JWPLC_WiFi.h>

void setup()
{
    Serial.begin(115200);
    JWPLC_WiFi.connect("MiRed", "MiClave");
    JWPLC_Red.useAuto(); // cable si está conectado; si no, WiFi
}
```

`cliente.network()` dice por qué red salió la conexión: `RED_ETHERNET` o `RED_WIFI`.

## Ejemplo 3 — Aplicación real: saber por qué no conecta

En campo, una conexión puede fallar por la red, por un firewall o por el certificado. `lastError()` ayuda a separar la causa:

```cpp
if (!cliente.connect(SERVIDOR, 443))
{
    switch (cliente.lastError())
    {
    case TLS_ERROR_NO_NETWORK:
        Serial.println("Revisa el cable, la WiFi o el DNS");
        break;
    case TLS_ERROR_CERTIFICATE:
        Serial.println("El servidor no tiene un certificado de confianza para ese nombre");
        break;
    case TLS_ERROR_MEMORY:
        Serial.println("Falta RAM: cierra otras conexiones TLS");
        break;
    default:
        Serial.println(cliente.errorString());
        break;
    }
}
```

## Ejemplo 4 — Avanzado de usuario: servidor con su propia CA

Un broker o servidor interno de la planta suele tener un certificado de la empresa:

```cpp
#include <JWPLC_TLS.h>

const char CA_PLANTA[] =
    "-----BEGIN CERTIFICATE-----\n"
    "...\n"
    "-----END CERTIFICATE-----\n";

JWPLC_TLSClient cliente;

void setup()
{
    cliente.setCACert(CA_PLANTA);
    cliente.setHandshakeTimeout(15000); // servidor lento
}
```

Para una prueba rápida en el banco puedes desactivar la verificación con `cliente.setInsecure()`. **No lo
dejes así en un equipo instalado**: cualquiera podría hacerse pasar por el servidor.

## API de usuario

### Conectar — Básico

| Función | Qué hace |
|---|---|
| `connect(nombre, puerto)` | conecta, hace el saludo TLS y verifica el certificado; devuelve 1 si quedó lista |
| `connect(ip, puerto)` | solo funciona con `setInsecure()`: sin nombre no se puede verificar el certificado |
| `connected()` | la conexión sigue abierta |
| `stop()` | cierra y libera la RAM del cifrado |

### Enviar y recibir — Básico

Igual que cualquier `Client` de Arduino: `print(...)`, `write(...)`, `available()`, `read()`, `peek()`,
`flush()`.

### Confianza — Intermedio

| Función | Qué hace |
|---|---|
| `setCACert(pem)` | usa otra CA (texto PEM con una o varias CA; debe seguir existiendo) |
| `useDefaultCA()` | vuelve a las raíces de Let's Encrypt incluidas |
| `setInsecure()` | **no** verifica el certificado: solo para pruebas |
| `setHandshakeTimeout(ms)` | tiempo máximo del saludo TLS (10 000 ms por defecto) |

### Diagnóstico — Intermedio

| Función | Qué devuelve |
|---|---|
| `lastError()` | constante `TLS_*` del último fallo |
| `errorString()` | lo mismo como texto |
| `network()` | `RED_ETHERNET`, `RED_WIFI` o `RED_NONE` |

| `lastError()` | `errorString()` | Causa |
|---|---|---|
| `TLS_OK` | — | sin error |
| `TLS_ERROR_NO_NETWORK` | `SIN CONEXION` | no hay red o no se pudo abrir la conexión TCP |
| `TLS_ERROR_HANDSHAKE` | `SALUDO TLS FALLIDO` | el servidor cortó o no respondió a tiempo |
| `TLS_ERROR_CERTIFICATE` | `CERTIFICADO NO VALIDO` | el nombre no coincide o la CA no es de confianza |
| `TLS_ERROR_MEMORY` | `SIN MEMORIA` | no hay ~40 KB libres para el saludo |
| `TLS_ERROR_CA` | `CA NO VALIDA` | el PEM de `setCACert()` no se pudo leer |
| `TLS_ERROR_CLOSED` | `CONEXION CERRADA` | la conexión se cerró durante el envío o la lectura |

## Errores comunes

### Conectar por IP

`connect(IPAddress(...), 443)` falla con `CERTIFICADO NO VALIDO`: el certificado lleva un nombre, no una IP.
Usa el nombre del servidor.

### Llamar a `connect()` en cada vuelta del `loop()`

Cada saludo tarda 1 a 2 s y usa RAM. Conecta una vez, envía lo necesario y cierra; o deja la conexión
abierta si el protocolo lo permite (como hace `JWPLC_Cloud`).

### Abrir varias conexiones TLS a la vez

Cada una necesita unos 40 KB de RAM. En la placa v2 (sin PSRAM) no abras más de una o dos a la vez.

### Olvidar `stop()`

Sin `stop()` la RAM del cifrado y el socket del W5500 quedan ocupados.

### Dejar `setInsecure()` en producción

Solo para pruebas. Si el servidor usa otra CA, pásala con `setCACert()`.

### Esperar que `setCACert()` funcione en JWPLC Sim

En el Sim el cifrado lo hace la PC con sus propias CA (y las de `NODE_EXTRA_CA_CERTS`); `setCACert()` no
se aplica allí.

## Compatibilidad

- Depende de `JWPLC_Red`. En la placa usa el mbedTLS del ESP-IDF.
- Ocupa unos 145 KB de flash; solo se enlaza si el sketch (o una librería que lo usa) incluye `JWPLC_TLS.h`.
- `JWPLC_TLSClient` es un `Client` de Arduino: se puede pasar a librerías que reciben un `Client`.
- Se distribuye en código fuente (sin `.a`).

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_TLS 0.1.0
```
