# JWPLC_HTTP

`JWPLC_HTTP` permite que el **JWPLC Basic** haga peticiones **GET** y **POST** por HTTP o HTTPS, por cable
o por WiFi, sin detener el `loop()`.

Con una línea envías un aviso a un webhook o consultas una API, y luego lees la respuesta o un valor JSON.

## ¿Para qué sirve?

HTTP es el idioma de la web. Úsalo para:

- **avisar**: mandar una alarma a Node-RED, n8n, Make, Telegram (a través de un webhook) o un servidor propio;
- **consultar**: leer datos de una API (clima, tarifas, órdenes de producción);
- **registrar**: enviar mediciones a una hoja de cálculo o a una base de datos con API web.

## Qué hace automáticamente el JWPLC

No necesitas:

- abrir la conexión TCP ni armar las cabeceras HTTP;
- esperar la respuesta: `get()` y `post()` **solo inician** la petición; una tarea aparte la envía y
  espera;
- cifrar: si la dirección empieza con `https://`, usa `JWPLC_TLS` y verifica el certificado;
- leer respuestas por partes (*chunked*), con `Content-Length` o terminadas por cierre del servidor;
- recortar la respuesta: la guarda completa hasta 4 KB (ajustable hasta 16 KB).

## Inicio rápido

```cpp
#include <JWPLC_HTTP.h>

void setup()
{
    Serial.begin(115200);
}

void loop()
{
    static bool enviado = false;
    if (!enviado && JWPLC_Red.isReady())
    {
        enviado = JWPLC_HTTP.post("http://192.168.1.10:1880/alarma", "{\"equipo\":\"bomba1\",\"falla\":true}");
    }

    if (JWPLC_HTTP.done())                  // terminó (bien o mal), una vez por petición
        Serial.println(JWPLC_HTTP.code());  // 200, 404... o negativo si no hubo respuesta
}
```

## Conceptos básicos

### URL

Una dirección web tiene partes:

```text
https://api.open-meteo.com:443/v1/forecast?latitude=-12.05
└─┬─┘   └──────┬──────────┘ └┬┘└────┬─────┘└──────┬───────┘
esquema    servidor       puerto  ruta        parámetros
```

- `http://` sin cifrar (redes locales); `https://` cifrado (Internet).
- El puerto es opcional: 80 para `http`, 443 para `https`.

### GET y POST

- **GET** pide información: `JWPLC_HTTP.get(url)`.
- **POST** envía información en el **cuerpo**: `JWPLC_HTTP.post(url, cuerpo)`. Por defecto el cuerpo es
  JSON (`application/json`).

### Código de respuesta

El servidor responde con un número:

| Código | Significado |
|---|---|
| 200–299 | correcto (`ok()` es `true`) |
| 400–499 | error en la petición (401 sin permiso, 404 no existe) |
| 500–599 | error del servidor |
| negativo | no hubo respuesta: ver `errorString()` |

| `code()` negativo | `errorString()` | Causa |
|---|---|---|
| `HTTP_ERROR_NO_NETWORK` (-1) | `SIN RED` | no hay red o no se pudo conectar |
| `HTTP_ERROR_TIMEOUT` (-2) | `SIN RESPUESTA` | el servidor no respondió a tiempo |
| `HTTP_ERROR_TLS` (-3) | `ERROR TLS` | certificado no válido o saludo TLS fallido |
| `HTTP_ERROR_URL` (-4) | `URL NO VALIDA` | la dirección no empieza con `http://` o `https://` |

### JSON

Las API suelen responder en JSON:

```json
{"current_units":{"temperature_2m":"°C"},"current":{"temperature_2m":21.4,"rain":0.0}}
```

`jsonValue("current.temperature_2m")` devuelve el texto `"21.4"`; `jsonNumber()` lo da como número. Con el
punto se entra a un objeto: así se toma el valor de `current` y no la unidad de `current_units`.

### Una petición a la vez

`JWPLC_HTTP` atiende **una** petición por vez. Mientras `busy()` es `true`, `get()` y `post()` devuelven
`false`. Cuando termina, `done()` es `true` **una sola vez**.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_HTTP*. Los dos corren en placa y en JWPLC Sim (sale por la PC;
HTTPS lo cifra la PC).

- `01.HTTP_Aviso_Webhook`: avisa por POST cuando se dispara el térmico y reintenta si el servidor no responde.
- `02.HTTPS_Consultar_API`: consulta el clima de Lima en Open-Meteo y no riega si llueve.

## Ejemplo 1 — Básico: consultar una página

```cpp
#include <JWPLC_HTTP.h>

uint32_t ultima = 0;

void loop()
{
    if (JWPLC_Red.isReady() && !JWPLC_HTTP.busy() && millis() - ultima >= 60000)
    {
        ultima = millis();
        JWPLC_HTTP.get("http://example.com/");
    }

    if (JWPLC_HTTP.done())
    {
        Serial.print("Código: ");
        Serial.println(JWPLC_HTTP.code());
        Serial.println(JWPLC_HTTP.response().substring(0, 80));
    }
}
```

## Ejemplo 2 — Intermedio: aviso por webhook con reintento

Basado en `01.HTTP_Aviso_Webhook`. El aviso se manda al cambiar la falla y se repite cada 10 s hasta que el
servidor responda.

```cpp
#include <JWPLC_HTTP.h>

const char WEBHOOK[] = "http://192.168.250.1:1880/alarma";

bool fallaAntes = false;
bool avisoPendiente = false;
uint32_t ultimoIntento = 0;

void loop()
{
    const bool falla = !digitalRead(I0_1); // contacto NC del térmico
    digitalWrite(Q0_0, digitalRead(I0_0) && !falla);

    if (falla != fallaAntes)
    {
        fallaAntes = falla;
        avisoPendiente = true;
        ultimoIntento = 0;
    }

    if (avisoPendiente && !JWPLC_HTTP.busy() && (ultimoIntento == 0 || millis() - ultimoIntento >= 10000))
    {
        ultimoIntento = millis();
        String json = "{\"equipo\":\"motor1\",\"falla\":";
        json += falla ? "true" : "false";
        json += "}";
        JWPLC_HTTP.post(WEBHOOK, json);
    }

    if (JWPLC_HTTP.done() && JWPLC_HTTP.ok())
        avisoPendiente = false;
}
```

En Node-RED: un flujo `http in` (POST `/alarma`) → `debug` → `http response`.

## Ejemplo 3 — Aplicación real: no regar si llueve

Basado en `02.HTTPS_Consultar_API`. Consulta el clima cada 10 minutos por HTTPS.

```cpp
#include <JWPLC_HTTP.h>

const char API[] = "https://api.open-meteo.com/v1/forecast?latitude=-12.05&longitude=-77.04&current=temperature_2m,rain";
const uint32_t CADA_MS = 600000UL;

float lluvia = 0;
bool hayDatos = false;
bool primera = true;
uint32_t ultimaConsulta = 0;

void loop()
{
    if (JWPLC_Red.isReady() && !JWPLC_HTTP.busy() && (primera || millis() - ultimaConsulta >= CADA_MS))
    {
        primera = false;
        ultimaConsulta = millis();
        JWPLC_HTTP.get(API);
    }

    if (JWPLC_HTTP.done() && JWPLC_HTTP.ok())
    {
        lluvia = JWPLC_HTTP.jsonNumber("current.rain");
        hayDatos = true;
    }

    const bool llueve = hayDatos && lluvia > 0.0;
    digitalWrite(Q0_0, digitalRead(I0_0) && !llueve); // electroválvula del riego
}
```

## Ejemplo 4 — Avanzado de usuario: API con clave y respuesta grande

```cpp
void setup()
{
    JWPLC_HTTP.setHeader("Authorization", "Bearer MI_CLAVE_DE_API");
    JWPLC_HTTP.setHeader("Accept", "application/json");
    JWPLC_HTTP.setTimeout(20000);      // servidor lento: 20 s
    JWPLC_HTTP.setMaxResponse(8192);   // guardar hasta 8 KB
}
```

Las cabeceras quedan para todas las peticiones siguientes; `clearHeaders()` las borra. Para un formulario en
vez de JSON:

```cpp
JWPLC_HTTP.post(URL, "equipo=bomba1&falla=1", "application/x-www-form-urlencoded");
```

## API de usuario

### Peticiones — Básico

| Función | Qué hace |
|---|---|
| `get(url)` | inicia un GET; `false` si hay otra petición en curso |
| `post(url, cuerpo)` | inicia un POST con cuerpo JSON |
| `post(url, cuerpo, tipo)` | POST con otro `Content-Type` |

`url` y `cuerpo` pueden ser `const char[]` o `String`.

### Resultado — Básico

| Función | Qué devuelve |
|---|---|
| `busy()` | hay una petición en curso |
| `done()` | terminó (bien o mal); `true` una vez por petición |
| `ok()` | el código es 200 a 299 |
| `code()` | código HTTP, o negativo si no hubo respuesta |
| `errorString()` | causa del fallo como texto |
| `response()` | cuerpo de la respuesta |
| `jsonValue(clave)` | valor JSON como texto (con puntos para entrar a objetos) |
| `jsonNumber(clave)` | lo mismo como número |

### Ajustes — Intermedio

| Función | Qué hace |
|---|---|
| `setHeader(nombre, valor)` | agrega una cabecera propia (hasta 4) |
| `clearHeaders()` | borra las cabeceras propias |
| `setTimeout(ms)` | espera máxima de la respuesta (2 a 60 s; 10 s por defecto) |
| `setMaxResponse(bytes)` | tamaño máximo guardado (256 B a 16 KB; 4 KB por defecto) |
| `setCACert(pem)` | CA propia para HTTPS |
| `setInsecure()` | no verificar el certificado: **solo pruebas** |

### Diagnóstico — Intermedio

`requestCount()`: peticiones hechas desde el arranque.

## Errores comunes

### Llamar a `get()` o `post()` en cada vuelta

Solo la primera se acepta; las demás devuelven `false` porque hay una en curso. Pregunta por `busy()` y
dispara la petición con un temporizador o un cambio de estado.

### No esperar a `done()`

`get()` solo inicia la petición. La respuesta está lista cuando `done()` es `true`.

### Leer `done()` en dos lugares

`done()` es `true` una sola vez. Léelo en un solo sitio del `loop()` y guarda el resultado si lo necesitas
en otra parte.

### Respuestas demasiado grandes

Si la API devuelve más de 4 KB, la respuesta se corta y `jsonValue()` puede no encontrar la clave. Pide
solo los campos necesarios (en la URL) o sube `setMaxResponse()`.

### `CERTIFICADO NO VALIDO` en una API

La API usa una CA distinta de Let's Encrypt. Pega su certificado raíz con `setCACert()`.

## Compatibilidad

- Depende de `JWPLC_Red` y `JWPLC_TLS`; funciona por cable o por WiFi.
- Usa un socket del W5500 solo mientras dura la petición.
- Se distribuye en código fuente (sin `.a`).

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_HTTP 0.1.0
```
