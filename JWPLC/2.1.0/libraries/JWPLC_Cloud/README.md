# JWPLC_Cloud

`JWPLC_Cloud` envía variables y alarmas del **JWPLC Basic** a **JW Cloud**, por cable o por WiFi, sin
detener el `loop()`.

El cliente ve los valores, la tendencia y el historial de alarmas en la app de JW Cloud, y cada alarma nueva
le llega como **aviso al celular**.

## ¿Para qué sirve?

- ver desde el celular la presión, el nivel o el estado de las bombas de un edificio;
- recibir un aviso cuando se dispara un térmico o se vacía la cisterna;
- revisar las horas de trabajo y los arranques de un motor para programar el mantenimiento;
- tener el historial de alarmas con su hora real, aunque el equipo haya estado sin Internet.

## Qué hace automáticamente el JWPLC

No necesitas:

- armar peticiones HTTP ni JSON: `set()` y `alarm()` **solo guardan el valor**;
- esperar a la red: una **tarea aparte** toma una muestra cada 10 s (`setInterval()`) y la envía por
  HTTPS a `ota.jw-control.com`;
- cifrar ni verificar certificados: usa `JWPLC_TLS` con las raíces de Let's Encrypt;
- guardar datos cuando no hay red: guarda hasta **120 muestras** y **32 cambios de alarma** y los envía al
  volver, cada uno con su hora real;
- poner en hora el PLC: cada dato viaja con su antigüedad y JW Cloud calcula la hora; el JWPLC no necesita
  reloj;
- abrir una conexión nueva en cada envío: la conexión (y su saludo TLS) se **reusa**; cada hora se abre otra
  para volver a verificar el certificado.

## Inicio rápido

```cpp
#include <JWPLC_Cloud.h>

const char TOKEN[] = "pega-aqui-el-token-del-equipo";

void setup()
{
    JWPLC_Cloud.addNumber("p", "Presión", "bar", 2, 0, 6);
    JWPLC_Cloud.addBool("b1", "Bomba 1");
    JWPLC_Cloud.addAlarm("E01", "Cisterna vacía");
    JWPLC_Cloud.begin(TOKEN);
}

void loop()
{
    JWPLC_Cloud.set("p", 3.4);                       // valor de la presión
    JWPLC_Cloud.set("b1", digitalRead(Q0_0) == HIGH);
    JWPLC_Cloud.alarm("E01", !digitalRead(I0_0));    // flotador NC
}
```

## Conceptos básicos

### Token del equipo

Cada JWPLC tiene un **token**: una clave que identifica al equipo ante JW Cloud. JW Control da de alta el
equipo en el panel de JW Cloud con el correo de la cuenta del cliente y entrega el token, que **se muestra
una sola vez**. Va en `begin(token)`.

Trata el token como una contraseña: quien lo tenga puede enviar datos en nombre del equipo.

### Variables

Antes de `begin()` declaras qué variables envía el equipo. Cada una tiene un **id** corto (el que usa el
programa) y un **nombre** (el que ve el cliente):

| Tipo | Declarar | Actualizar |
|---|---|---|
| Número | `addNumber(id, nombre, unidad, decimales)` | `set(id, valor)` |
| Número con rango | `addNumber(id, nombre, unidad, decimales, mínimo, máximo)` | `set(id, valor)` |
| ON/OFF | `addBool(id, nombre)` | `set(id, true o false)` |

El rango (`mínimo`, `máximo`) lo usa la app para dibujar la barra o el medidor.

### Alarmas

Una alarma es un texto que se **activa** y se **normaliza**:

```cpp
JWPLC_Cloud.addAlarm("E01", "Cisterna vacía");
...
JWPLC_Cloud.alarm("E01", cisternaVacia);
```

Puedes llamar a `alarm()` en cada vuelta del `loop()`: solo cuenta el **cambio**. Al arrancar, el PLC envía
el estado de todas sus alarmas y JW Cloud cierra las que quedaron abiertas de antes.

### Muestras

La tarea no envía cada cambio, sino una **muestra** de todas las variables cada `setInterval()` (10 s por
defecto). Los cambios de alarma, en cambio, se guardan uno por uno para no perder ninguno.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_Cloud*.

- `01.Cloud_Variables_Alarmas`: motor con marcha, contactor, horas de trabajo, arranques y alarma de parada de
  emergencia.

## Ejemplo 1 — Básico: una bomba en la app

```cpp
#include <JWPLC_Cloud.h>

const char TOKEN[] = "pega-aqui-el-token-del-equipo";

void setup()
{
    JWPLC_Cloud.addBool("bomba", "Bomba");
    JWPLC_Cloud.begin(TOKEN);
}

void loop()
{
    const bool marcha = digitalRead(I0_0);
    digitalWrite(Q0_0, marcha);
    JWPLC_Cloud.set("bomba", marcha);
}
```

## Ejemplo 2 — Intermedio: ver el estado de la conexión

```cpp
uint32_t ultimoAviso = 0;

void loop()
{
    if (millis() - ultimoAviso >= 10000)
    {
        ultimoAviso = millis();
        Serial.print("JW Cloud: ");
        Serial.print(JWPLC_Cloud.statusString());
        Serial.print(", ");
        Serial.print(JWPLC_Cloud.sentCount());
        Serial.print(" envíos");
        if (JWPLC_Cloud.pending() > 0)
        {
            Serial.print(", ");
            Serial.print(JWPLC_Cloud.pending());
            Serial.print(" muestras esperando red");
        }
        Serial.println();
    }
}
```

Desconecta el cable un minuto: verás `SIN RED` y las muestras pendientes subir. Al reconectar, `EN LINEA` y
las pendientes salen en un solo envío.

## Ejemplo 3 — Aplicación real: motor con horas de trabajo y emergencia

Basado en `01.Cloud_Variables_Alarmas`.

```cpp
#include <JWPLC_Cloud.h>

const char TOKEN[] = "pega-aqui-el-token-del-equipo";

uint32_t segundosMarcha = 0;
uint32_t arranques = 0;
bool marchaAntes = false;
uint32_t ultimoSegundo = 0;

void setup()
{
    JWPLC_Cloud.setProgram("Motor v1.0");
    JWPLC_Cloud.addBool("marcha", "Marcha");
    JWPLC_Cloud.addNumber("horas", "Horas de trabajo", "h", 2);
    JWPLC_Cloud.addNumber("arranques", "Arranques", "", 0);
    JWPLC_Cloud.addAlarm("PE", "Parada de emergencia");
    JWPLC_Cloud.begin(TOKEN);
}

void loop()
{
    const bool emergencia = !digitalRead(I0_1); // NC
    const bool marcha = digitalRead(I0_0) && !emergencia;
    digitalWrite(Q0_0, marcha);

    if (marcha && !marchaAntes)
        arranques++;
    marchaAntes = marcha;
    if (millis() - ultimoSegundo >= 1000)
    {
        ultimoSegundo += 1000;
        if (marcha)
            segundosMarcha++;
    }

    JWPLC_Cloud.set("marcha", marcha);
    JWPLC_Cloud.set("horas", segundosMarcha / 3600.0);
    JWPLC_Cloud.set("arranques", arranques);
    JWPLC_Cloud.alarm("PE", emergencia);
}
```

`setProgram()` muestra en la app qué programa y versión tiene el equipo: útil cuando hay varios tableros.

## Ejemplo 4 — Avanzado de usuario: probar con un JW Cloud local

Sin Internet, o para probar en JWPLC Sim, levanta un JW Cloud en la PC. En el repo de JW Cloud:

```text
node scripts/cloud-dev.mjs 8788 --plc --push
```

En el sketch:

```cpp
JWPLC_Cloud.setServer("192.168.250.1", 8788, false); // PC en JWPLC Sim; sin TLS
JWPLC_Cloud.begin("token-que-muestra-cloud-dev");
```

HTTP sin TLS **solo dentro de la red local**. Para el equipo instalado deja los valores por defecto
(`ota.jw-control.com`, 443, TLS).

## API de usuario

### Declarar — Básico

Llamar antes de `begin()`:

| Función | Qué hace |
|---|---|
| `addNumber(id, nombre, unidad, decimales)` | variable numérica |
| `addNumber(id, nombre, unidad, decimales, mín, máx)` | variable numérica con rango para la app |
| `addBool(id, nombre)` | variable ON/OFF |
| `addAlarm(id, texto)` | alarma |
| `setProgram(nombre)` | nombre y versión del programa que ve el cliente |

Devuelven `false` si el id no es válido o se pasó el límite. Un id repetido no crea otra variable: actualiza
su nombre y unidad.

### Iniciar — Básico

| Función | Qué hace |
|---|---|
| `begin(token)` | empieza a enviar en segundo plano |
| `end()` | deja de enviar |

### Actualizar — Básico

| Función | Qué hace |
|---|---|
| `set(id, valor)` | guarda el valor (número o `bool`) para la próxima muestra |
| `alarm(id, activa)` | activa o normaliza la alarma; solo cuenta el cambio |

### Estado — Básico / Intermedio

| Función | Qué devuelve |
|---|---|
| `isOnline()` | el último envío llegó |
| `status()` / `statusString()` | estado (ver tabla) |
| `pending()` | muestras esperando red |
| `sentCount()` | envíos correctos |
| `connectCount()` | conexiones abiertas desde `begin()` (diagnóstico) |

| `status()` | `statusString()` | Qué significa |
|---|---|---|
| `CLOUD_OFF` | `APAGADO` | sin `begin()` |
| `CLOUD_STARTING` | `CONECTANDO` | todavía no intentó enviar |
| `CLOUD_ONLINE` | `EN LINEA` | el último envío llegó |
| `CLOUD_NO_NETWORK` | `SIN RED` | no hay red o el servidor no responde |
| `CLOUD_BAD_TOKEN` | `TOKEN NO VALIDO` | JW Cloud no reconoce el token |
| `CLOUD_SERVER_ERROR` | `ERROR DEL SERVIDOR` | JW Cloud rechazó los datos o respondió con error |
| `CLOUD_TLS_ERROR` | error TLS (`CERTIFICADO NO VALIDO`…) | certificado o saludo TLS |

### Ajustes — Avanzado de usuario

| Función | Qué hace |
|---|---|
| `setInterval(ms)` | cada cuánto se toma una muestra (2 s a 10 min; 10 s por defecto) |
| `setServer(host, puerto, tls)` | otro servidor (solo pruebas con JW Cloud local) |

## Límites

| Elemento | Límite |
|---|---|
| Variables | 16 (`CLOUD_MAX_VARIABLES`) |
| Alarmas | 16 (`CLOUD_MAX_ALARMS`) |
| id | letras, números o `_`, hasta 15 |
| Nombre | hasta 40 bytes |
| Unidad | hasta 12 bytes |
| Texto de alarma | hasta 60 bytes |
| Muestras sin red | 120 |
| Cambios de alarma sin red | 32 |

Memoria: unos 17 KB de RAM, más unos 40 KB de la sesión TLS mientras está abierta.

## Errores comunes

### Declarar variables dentro del `loop()`

`addNumber()`, `addBool()` y `addAlarm()` se llaman una vez, en `setup()` y antes de `begin()`. Cada
cambio de la lista obliga a reenviar la descripción del equipo a JW Cloud.

### Usar un id distinto en `set()` y en `add...()`

`set("presion", ...)` no actualiza la variable declarada como `"p"`. Usa el mismo id.

### Publicar el token

No subas el sketch con el token a un repositorio público ni lo compartas en capturas.

### Esperar ver cada cambio al instante

La app recibe una muestra cada 10 s. Para cambios rápidos (un pulso de 1 s) usa una alarma o cuenta los
eventos en una variable.

### `TOKEN NO VALIDO`

El token está mal copiado o el equipo fue dado de baja. Pide a JW Control un token nuevo.

## Compatibilidad

- Depende de `JWPLC_Red` y `JWPLC_TLS`; funciona por cable o por WiFi (`JWPLC_WiFi` + `JWPLC_Red.useAuto()`).
- Usa un socket del W5500 mientras la conexión está abierta.
- Se distribuye en código fuente (sin `.a`).

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_Cloud 0.1.0
```
