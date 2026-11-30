# JWPLC_NTP

`JWPLC_NTP` da al **JWPLC Basic** la **hora exacta de Internet**, por cable o por WiFi, sin detener el
`loop()`.

Con una línea en `setup()` el PLC pide la hora a un servidor de tiempo (por defecto `pool.ntp.org`), la
corrige a tu zona horaria y la mantiene al segundo. Sirve para programas horarios, registros con fecha y
para ajustar el RTC del equipo.

## ¿Para qué sirve?

- encender la iluminación de 18:00 a 06:00;
- arrancar una bomba de riego a las 05:30 solo de lunes a viernes;
- poner fecha y hora a una alarma que se envía por MQTT o HTTP;
- mantener en hora el RTC del JWPLC sin ajustarlo a mano.

## Qué hace automáticamente el JWPLC

No necesitas:

- abrir un socket UDP ni armar el paquete NTP;
- esperar la respuesta: una **tarea aparte** pide la hora;
- volver a pedirla: lo hace al tener red y luego **cada hora**; si no hay respuesta, reintenta cada 10 s;
- contar el tiempo entre consultas: la hora sigue con el reloj interno del ESP32.

También ajusta la hora del sistema, así que `time()` y `localtime()` de C devuelven la misma hora.

## Inicio rápido

```cpp
#include <JWPLC_NTP.h>

void setup()
{
    JWPLC_NTP.begin(-5); // zona horaria en horas (Perú: -5)
}

void loop()
{
    const bool noche = JWPLC_NTP.isSynced() && JWPLC_NTP.hour() >= 18;
    digitalWrite(Q0_0, noche); // iluminación desde las 18:00
}
```

## Conceptos básicos

### NTP y UTC

**NTP** (*Network Time Protocol*) es el protocolo con el que los equipos piden la hora a un servidor de
tiempo. El servidor responde en **UTC**, la hora universal. La hora de tu país es UTC más o menos unas horas:

| País | Zona |
|---|---|
| Perú, Colombia, Ecuador | -5 |
| Chile (invierno) | -4 |
| Argentina | -3 |
| España (invierno) | +1 |

`begin(zona)` recibe esa diferencia en horas. Acepta decimales para zonas como India (+5.5). La librería no
cambia sola por horario de verano: si tu país lo usa, llama a `setTimeZone()` cuando corresponda.

### ¿Ya tengo hora?

Al encender, el PLC **no sabe la hora** hasta que llega la primera respuesta. Pregunta siempre por
`isSynced()` antes de tomar decisiones con la hora:

| `status()` | `statusString()` | Qué significa |
|---|---|---|
| `NTP_OFF` | `APAGADO` | no se llamó a `begin()` |
| `NTP_WAITING` | `ESPERANDO HORA` | todavía no hay hora (sin red o esperando respuesta) |
| `NTP_SYNCED` | `EN HORA` | hora válida; la última consulta respondió |
| `NTP_NO_ANSWER` | `SIN RESPUESTA` | hay hora de antes, pero la última consulta no respondió |

`isSynced()` es `true` en `EN HORA` y también en `SIN RESPUESTA`: la hora sigue siendo buena porque la
lleva el reloj interno.

### Epoch

`epoch()` da la hora como **segundos desde el 1 de enero de 1970 en UTC**. Es la forma más cómoda de restar
fechas o guardar una marca de tiempo. `localEpoch()` es lo mismo pero en tu zona horaria; es el valor que
espera el RTC.

### NTP y RTC

El RTC del JWPLC tiene batería y mantiene la hora con el equipo apagado, pero se adelanta o atrasa unos
segundos por semana. NTP necesita red, pero es exacto. Lo mejor es usar los dos: NTP ajusta al RTC una vez
al día (ver Ejemplo 3).

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_NTP*. Los dos corren en placa y en JWPLC Sim (la consulta sale
a Internet por la PC).

- `01.NTP_Hora`: muestra fecha y hora cada 5 s y enciende Q0.0 de 18:00 a 06:00.
- `02.NTP_Ajustar_RTC`: ajusta el RTC con la hora de Internet una vez al día.

## Ejemplo 1 — Básico: ver la hora

```cpp
#include <JWPLC_NTP.h>

uint32_t ultimoAviso = 0;

void setup()
{
    Serial.begin(115200);
    JWPLC_NTP.begin(-5);
}

void loop()
{
    if (millis() - ultimoAviso >= 5000)
    {
        ultimoAviso = millis();
        Serial.print(JWPLC_NTP.dateString());
        Serial.print(" ");
        Serial.print(JWPLC_NTP.timeString());
        Serial.print(" ");
        Serial.println(JWPLC_NTP.statusString());
    }
}
```

Monitor serie: `28/11/2026 18:30:05 EN HORA`.

## Ejemplo 2 — Intermedio: programa horario de iluminación

Basado en `01.NTP_Hora`. Enciende Q0.0 de 18:00 a 06:00. El horario cruza la medianoche, por eso la
condición usa `||`.

```cpp
#include <JWPLC_NTP.h>

const uint8_t HORA_ENCENDER = 18;
const uint8_t HORA_APAGAR = 6;

void setup()
{
    JWPLC_NTP.begin(-5);
}

void loop()
{
    const uint8_t h = JWPLC_NTP.hour();
    const bool noche = JWPLC_NTP.isSynced() && (h >= HORA_ENCENDER || h < HORA_APAGAR);
    digitalWrite(Q0_0, noche);
}
```

Sin hora todavía, la iluminación queda apagada. Si prefieres que quede encendida mientras no hay hora,
cambia la condición.

## Ejemplo 3 — Aplicación real: ajustar el RTC una vez al día

Basado en `02.NTP_Ajustar_RTC`. Si se corta Internet o se apaga el equipo, el RTC sigue con la hora
correcta.

```cpp
#include <JWPLC_NTP.h>
#include <JW_RTC.h>

JW_RTC rtc;
uint32_t sincronizacionesUsadas = 0;
uint32_t ultimoAjuste = 0;
bool rtcListo = false;

void setup()
{
    rtcListo = rtc.begin();
    JWPLC_NTP.begin(-5);
}

void loop()
{
    const bool horaNueva = JWPLC_NTP.syncCount() != sincronizacionesUsadas;
    const bool toca = ultimoAjuste == 0 || millis() - ultimoAjuste >= 86400000UL;

    if (rtcListo && horaNueva && toca)
    {
        sincronizacionesUsadas = JWPLC_NTP.syncCount();
        if (rtc.writeUnix(JWPLC_NTP.localEpoch()))
            ultimoAjuste = millis();
    }
}
```

`syncCount()` sube con cada respuesta del servidor: así se ajusta el RTC solo con una hora recién llegada.

## Ejemplo 4 — Avanzado de usuario: riego de lunes a viernes con servidor propio

```cpp
#include <JWPLC_NTP.h>

void setup()
{
    JWPLC_NTP.begin(-5, "192.168.1.1"); // el router de la planta como servidor de hora
    JWPLC_NTP.setInterval(6UL * 3600000UL); // pedir la hora cada 6 h
}

void loop()
{
    const uint8_t dia = JWPLC_NTP.weekday();      // 1 = domingo ... 7 = sábado
    const bool laborable = dia >= 2 && dia <= 6;  // lunes a viernes
    const uint16_t minutos = JWPLC_NTP.hour() * 60 + JWPLC_NTP.minute();
    const bool turno = minutos >= 5 * 60 + 30 && minutos < 6 * 60; // 05:30 a 06:00

    digitalWrite(Q0_1, JWPLC_NTP.isSynced() && laborable && turno);
}
```

Trabajar en minutos del día evita errores al comparar horas y minutos por separado.

## API de usuario

### Iniciar — Básico

| Función | Qué hace |
|---|---|
| `begin(zona)` | empieza con `pool.ntp.org` |
| `begin(zona, servidor)` | empieza con otro servidor (nombre o IP en texto) |
| `end()` | detiene las consultas |

### Ajustes — Intermedio

| Función | Qué hace |
|---|---|
| `setTimeZone(horas)` | cambia la zona horaria |
| `setInterval(ms)` | cada cuánto volver a pedir la hora (1 min a 24 h; 1 h por defecto) |
| `update()` | pide la hora ahora |

### Estado — Básico

| Función | Qué devuelve |
|---|---|
| `isSynced()` | hay una hora válida |
| `status()` | `NTP_OFF`, `NTP_WAITING`, `NTP_SYNCED` o `NTP_NO_ANSWER` |
| `statusString()` | lo mismo como texto |

### Hora local — Básico

| Función | Qué devuelve |
|---|---|
| `hour()` `minute()` `second()` | 0–23, 0–59, 0–59 |
| `day()` `month()` `year()` | 1–31, 1–12, año completo |
| `weekday()` | 1 = domingo … 7 = sábado (igual que `JW_RTC`) |
| `timeString()` | `"14:05:09"` |
| `dateString()` | `"28/11/2026"` |

### Marca de tiempo y diagnóstico — Intermedio

| Función | Qué devuelve |
|---|---|
| `epoch()` | segundos desde 1970, en UTC |
| `localEpoch()` | lo mismo en la zona horaria configurada |
| `syncCount()` | respuestas recibidas desde `begin()` |
| `msSinceSync()` | milisegundos desde la última respuesta |

## Errores comunes

### Usar la hora antes de tenerla

Al encender, `hour()` vale 0 hasta la primera respuesta. Pregunta por `isSynced()` en toda decisión
horaria.

### Olvidar la zona horaria

`begin()` sin zona usa UTC: en Perú verías la hora 5 h adelantada.

### Pedir la hora muy seguido

Los servidores públicos pueden bloquear equipos que consultan cada pocos segundos. Una vez por hora (el valor
por defecto) es suficiente.

### Bloquear el puerto 123

Algunas redes industriales bloquean NTP (UDP 123). Si `status()` se queda en `ESPERANDO HORA` con la red
lista, usa como servidor el router o un servidor de hora de la planta.

## Compatibilidad

- Depende de `JWPLC_Red` (usa `JWPLC_RedUDP`): funciona por cable o por WiFi.
- Mientras consulta usa un socket del W5500 y lo cierra al terminar.
- JWPLC Sim: la consulta sale a Internet por la PC.
- Se distribuye en código fuente (sin `.a`).

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_NTP 0.1.0
```
