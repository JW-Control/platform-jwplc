# JWPLC_Expansion

`JWPLC_Expansion` convierte un **JWPLC Basic** en **módulo de expansión DI8/DO8** de otro JWPLC que corre
[`JWPLC_Runtime`](../JWPLC_Runtime/README.md). Los dos equipos se unen por **RS-485** (Modbus RTU) y las 8
entradas y 8 salidas del esclavo aparecen en el programa del maestro como si fueran propias.

## ¿Para qué sirve?

- cuando el maestro se queda sin entradas o salidas: cada esclavo suma 8 + 8;
- para llevar E/S a otro punto de la planta (una caseta de bombas, el techo, otra línea) con un solo par de
  cables RS-485 en lugar de un mazo de cables;
- para tener un tablero principal y tableros remotos con el mismo equipo.

```text
JWPLC maestro (Runtime)  ── RS-485 ──>  JWPLC esclavo ID 1  ── RS-485 ──>  JWPLC esclavo ID 2
   I0.0…I0.7 / Q0.0…Q0.7                  1.I1…1.I8 / 1.Q1…1.Q8               2.I1…2.I8 / 2.Q1…2.Q8
```

## Qué hace automáticamente el JWPLC

No necesitas:

- escribir el mapa Modbus del esclavo: entradas, salidas, configuración e identificación ya están definidas
  (protocolo JWPLC Remote I/O v2);
- configurar el esclavo por código: el **maestro** le asigna ID, estado seguro y vigilancia desde su menú, y
  el esclavo lo guarda en su FRAM;
- vigilar el bus: si el maestro deja de escribir, el esclavo aplica el **estado seguro** de cada salida;
- dibujar la pantalla: el esclavo muestra su ID y el estado del enlace.

## Inicio rápido

Sube este sketch al equipo que será esclavo:

```cpp
#include <JWPLC_Expansion.h>

void setup()
{
    JWPLC_ExpansionSlave.begin(); // configuración de su FRAM, o de fábrica: ID 247, 115200 8N1
}

void loop()
{
}
```

Luego, en el maestro: *Configuración › Expansión › Agregar módulo*.

## Conceptos básicos

### Maestro y esclavo

- El **maestro** es el JWPLC que tiene el programa (Runtime). Pregunta y ordena.
- El **esclavo** solo responde: informa sus entradas y aplica las salidas que le manda el maestro.

### ID de fábrica y alta del módulo

Un esclavo nuevo responde en el **ID 247** a 115200 8N1. Para darlo de alta:

1. Conecta **solo ese esclavo** al bus RS-485 del maestro (si hay dos en 247, chocan).
2. En el maestro: *Configuración › Expansión › Agregar módulo*.
3. El maestro le asigna un ID (1 a 246), el estado seguro de cada salida y la vigilancia; el esclavo lo
   guarda en su FRAM.
4. Repite con el siguiente esclavo.

En el programa del maestro las E/S del módulo con ID 1 son `1.I1`…`1.I8` y `1.Q1`…`1.Q8`.

### Estado seguro

Si el cable se corta o el maestro se apaga, ¿qué hacen las salidas del esclavo? Cada salida tiene su
**estado seguro**:

| Constante | Qué hace la salida sin maestro |
|---|---|
| `SAFE_OFF` | se apaga (lo normal: motores, válvulas) |
| `SAFE_ON` | se enciende (por ejemplo, una baliza de falla) |
| `SAFE_HOLD` | mantiene el último valor |

La **vigilancia** (*watchdog*) es el tiempo sin noticias del maestro tras el cual se aplica: de 1 a 5 s
(1 s de fábrica).

### Pantalla del esclavo

- El título dice «Esclavo ID n» (o «Esclavo fabrica» si aún no tiene ID).
- **RUN** encendido: el maestro está presente.
- **ERR «FS»**: se aplicó el estado seguro porque el maestro dejó de escribir.

### Volver a fábrica

Mantén **ESC + OK durante 3 s al encender**. El esclavo vuelve al ID 247 y borra su configuración.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_Expansion*.

- `Expansion_Esclavo_Basic`: esclavo configurado desde el maestro.

En el maestro, el alta se hace desde el Runtime (ver `JWPLC_Runtime`, ejemplo `Runtime_Panel`).

## Ejemplo 1 — Básico: esclavo configurado por el maestro

Es el Inicio rápido. El sketch no tiene lógica propia: toda la configuración llega del maestro.

```cpp
#include <JWPLC_Expansion.h>

void setup()
{
    Serial.begin(115200);
    JWPLC_ExpansionSlave.begin();
}

void loop()
{
}
```

## Ejemplo 2 — Intermedio: ver el estado del enlace

```cpp
#include <JWPLC_Expansion.h>

uint32_t ultimo = 0;

void setup()
{
    Serial.begin(115200);
    JWPLC_ExpansionSlave.begin();
}

void loop()
{
    if (millis() - ultimo < 2000)
        return;
    ultimo = millis();

    Serial.print("ID ");
    Serial.print(JWPLC_ExpansionSlave.id());
    Serial.print(JWPLC_ExpansionSlave.linked() ? " | maestro presente" : " | sin maestro");
    if (JWPLC_ExpansionSlave.safeActive())
        Serial.print(" | ESTADO SEGURO");
    Serial.print(" | salidas 0b");
    Serial.println(JWPLC_ExpansionSlave.outputs(), BIN);
}
```

`outputs()` devuelve las 8 salidas en un byte: el bit 0 es Q1.

## Ejemplo 3 — Aplicación real: configuración fija desde el sketch

En una instalación donde nadie debe cambiar la configuración del módulo desde el menú, fíjala en el
sketch. El maestro la **lee pero no la puede cambiar**:

```cpp
#include <JWPLC_Expansion.h>

void setup()
{
    JWPLC_ExpansionSlave.setSafeState(1, SAFE_OFF);  // Q1 bomba: se apaga sin maestro
    JWPLC_ExpansionSlave.setSafeState(8, SAFE_ON);   // Q8 baliza de falla: se enciende
    JWPLC_ExpansionSlave.setWatchdog(2000);          // 2 s sin maestro
    JWPLC_ExpansionSlave.begin(3, 115200, SERIAL_8N1);
}

void loop()
{
}
```

`setSafeState()` y `setWatchdog()` van **antes** de `begin(id, ...)`. `locked()` devuelve `true` en este
modo.

## Ejemplo 4 — Avanzado de usuario: bus largo a menor velocidad

Con más de 100 m de cable o mucho ruido eléctrico, baja la velocidad y usa paridad:

```cpp
JWPLC_ExpansionSlave.begin(5, 19200, SERIAL_8E1);
```

El maestro debe usar la misma velocidad y trama. Velocidades admitidas: 9600, 19200, 38400, 57600 y 115200;
tramas: 8N1, 8E1 y 8O1.

## API de usuario

### Iniciar — Básico

| Función | Qué hace |
|---|---|
| `begin()` | usa la configuración guardada en la FRAM, o la de fábrica (ID 247, 115200 8N1) |
| `begin(id, baud, trama)` | configuración fija desde el sketch (el maestro solo la lee) |

### Configuración fija — Intermedio

Llamar antes de `begin(id, baud, trama)`:

| Función | Qué hace |
|---|---|
| `setSafeState(q, modo)` | estado seguro de la salida `q` (1 a 8): `SAFE_OFF`, `SAFE_ON` o `SAFE_HOLD` |
| `setWatchdog(ms)` | tiempo sin maestro tras el que se aplica (1000 a 5000 ms) |

### Estado — Básico / Intermedio

| Función | Qué devuelve |
|---|---|
| `id()` | ID actual |
| `locked()` | la configuración es fija desde el sketch |
| `linked()` | el maestro está presente |
| `safeActive()` | se aplicó el estado seguro |
| `outputs()` | salidas actuales (bit 0 = Q1) |

## Errores comunes

### Conectar dos esclavos nuevos a la vez

Los dos responden en el ID 247 y el alta falla. Da de alta los módulos **de a uno**.

### Mezclar velocidades

Todos los equipos del bus deben usar la misma velocidad y trama.

### Usar el puerto RS-485 del esclavo para otra cosa

El esclavo usa el RS-485 para el maestro. No inicies `JWPLC_RS485` ni `JWPLC_ModbusRTU` en el mismo sketch.

### Olvidar las resistencias de terminación

En buses largos, coloca la terminación de 120 Ω en los dos extremos del bus.

### Dejar el estado seguro por defecto en una salida crítica

Revisa qué debe hacer cada salida si se corta el bus. Una bomba que queda encendida sin control puede
desbordar un tanque.

## API avanzada

`JWPLC_ExpansionProtocol.h` define las constantes del protocolo JWPLC Remote I/O v2 que usan el esclavo y
el maestro (registros de configuración 224–236, identificación 240–255, comandos y banderas). No hace falta
usarlas desde un sketch. Diseño y pruebas: `docs/v2.1.0-alpha.16/A16_RT2_EXPANSION_DISENO_20261101.md`.

## Compatibilidad

- Depende de `JWPLC_ModbusRTU`, `JWPLC_GlobalPeripherals` y `JWPLC_Display`.
- El maestro es un JWPLC con `JWPLC_Runtime`.
- El protocolo queda dentro de las direcciones 0–255 por compatibilidad con OpenPLC.
- Se distribuye en código fuente (sin `.a`).

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_Expansion 0.1.0 (desde 2.1.0-alpha.16)
```
