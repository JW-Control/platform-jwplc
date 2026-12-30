# JWPLC_Runtime

`JWPLC_Runtime` permite programar el **JWPLC Basic desde su propio panel**, al estilo de un relé
programable: el programa se arma con **bloques FBD** usando la pantalla y la botonera, sin escribir lógica
en el sketch.

El sketch solo arranca el Runtime. Desde ahí, el técnico crea, prueba y ajusta el programa en el tablero, y
el programa queda guardado en la FRAM.

## ¿Para qué sirve?

- automatismos sencillos sin laptop: arranque de motores, temporizadores, contadores, horarios;
- cambiar un tiempo o un preset en campo desde el menú *Parámetros*;
- enseñar lógica cableada y FBD con un equipo real;
- tableros donde el cliente quiere ajustar la lógica sin volver a programar el PLC.

Si necesitas lógica compleja, comunicaciones o cálculos, escribe el programa en C++ (Arduino IDE) o en
OpenPLC. El Runtime y un programa propio en `loop()` no se mezclan: en modo Runtime el programa es el del
panel.

## Qué hace automáticamente el JWPLC

No necesitas:

- escribir la lógica: el editor FBD está en el equipo;
- guardar el programa: queda en la FRAM y se carga al encender;
- dibujar la pantalla: la pantalla RUN, el menú y el editor son del Runtime;
- manejar las salidas: en modo Runtime las salidas Q son del programa del panel;
- conservar contadores y tiempos al apagar: los bloques marcados como remanentes los guardan.

## Inicio rápido

```cpp
#include <JWPLC_Runtime.h>

void setup()
{
    JWPLC_Runtime.loadDemoIfEmpty(true); // programa de ejemplo si la FRAM está vacía
    JWPLC_Runtime.begin();
}

void loop()
{
}
```

Sube el sketch, presiona cualquier tecla para abrir el **MENU** y entra a *Programa › Monitor* para ver el
programa de ejemplo en vivo.

## Conceptos básicos

### FBD: bloques y cables

**FBD** (*Function Block Diagram*) es un lenguaje gráfico: cada bloque tiene entradas a la izquierda y una
salida a la derecha, y los cables llevan la señal de un bloque al siguiente.

```text
I1 ──┐
     │ SR  ├── Q1        I1 = marcha, I2 = parada, Q1 = motor
I2 ──┘
```

El Runtime recorre el programa una y otra vez (**scan**): lee las entradas, calcula cada bloque y escribe
las salidas.

### Operandos

| Operando | Qué es |
|---|---|
| `I1`…`I8` | entradas I0.0…I0.7 del equipo |
| `Q1`…`Q8` | salidas Q0.0…Q0.7 del equipo |
| `M1`…`M8` | marcas: memorias internas para unir partes del programa |
| `B01`…`B800` | salida de cada bloque (hasta `B64` en el v2) |
| `1.I1`…, `1.Q1`… | E/S de un módulo de expansión con ID 1 (ver `JWPLC_Expansion`) |

### Bloques disponibles

| Categoría | Bloques |
|---|---|
| Lógica | AND (`&`), OR (`>=1`), NAND, NOR, XOR (`=1`), NOT (`1`), flanco de subida, flanco de bajada |
| Memorias | SR (relé autoenclavador), IMPULSO (relé de impulsos) |
| Tiempo | TON (retardo a la conexión), TOF (retardo a la desconexión), TP (impulso de tiempo), TONR (retardo con memoria), GEN (generador de impulsos) |
| Contador | CONTADOR (CTUD: cuenta y descuenta) |
| Reloj | SEMANAL (horario por días con el RTC) |
| Sistema | AVISO (texto en la pantalla y en ERR) |

En el editor, cada bloque muestra una ayuda con su diagrama de tiempos.

### RUN y STOP

- **RUN**: el programa corre y maneja las salidas.
- **STOP**: el programa está detenido y las salidas apagadas. En STOP se puede editar el programa y probar
  salidas desde *Diagnóstico*.

El modo al encender se elige en *Configuración › Arranque*.

## Qué trae el panel

- **Pantalla RUN**: la de reposo de siempre (PWR/RUN/ERR, entradas, salidas). Cualquier tecla abre el **MENU**.
- **Programa**: editor FBD (◄ ► ▲ ▼ recorren el mapa, OK edita), Monitor en vivo con los cables en verde,
  lista de bloques, nombre, recursos, *Cargar ejemplo* y *Borrar programa*.
- **Parámetros**: tiempos y presets marcados como parámetro, editables en RUN.
- **Tarjeta SD**: guarda y carga programas y exporta los eventos a CSV.
- **Configuración**: fecha y hora, arranque, PIN de Admin, expansión.
- **Red**: IP y conexión del celular al panel web.
- **Diagnóstico**: resumen, eventos, avisos activos, prueba de salidas Q en STOP y **Simular entradas I** en
  RUN.

### Simular entradas sin cables

*Diagnóstico › Simular entradas I*: OK fuerza la entrada a 1 y cada OK siguiente la alterna 1 ↔ 0 (un pulso
es OK, OK); ◄ o ► la liberan y *Liberar todas* vuelve a las entradas reales. El programa usa el valor
forzado y la pantalla RUN marca esas entradas con «F». Vive solo en RAM: al apagar desaparece.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_Runtime*. Todos corren en placa y en JWPLC Sim.

| Ejemplo | Qué muestra |
|---|---|
| `Runtime_Panel` | el Runtime solo, con la «Demo feria» si la FRAM está vacía |
| `Runtime_Intermitente` | dos TON que alternan Q1 y Q2 cada segundo, sin entradas |
| `Runtime_Escalonado` | una entrada que enciende Q1 y Q2 en cascada |
| `Runtime_HMI` | el Runtime con dos páginas propias hechas en el HMI Designer |

Con la pantalla en el navegador: `JWPLC_Web › 04.Runtime_En_Vivo`.

## Ejemplo 1 — Básico: intermitente sin cables

Basado en `Runtime_Intermitente`. Ideal para ver el Runtime funcionando sin conectar nada.

```cpp
#include <JWPLC_Runtime.h>

void setup()
{
    JWPLC_Runtime.loadDemo(RUNTIME_DEMO_INTERMITENTE);
    JWPLC_Runtime.begin();
    JWPLC_Runtime.run(); // arranca en RUN sin pasar por MENU › INICIAR
}

void loop()
{
}
```

Programa cargado:

```text
B01 TON 1 s   entrada = M1 negada  → Q1
B02 TON 1 s   entrada = B01        → M1
Q2 = B01 negada
```

Q0.0 y Q0.1 se encienden por turnos cada segundo. En *Programa › Monitor* se ve el ciclo completo.

`loadDemo()` reemplaza el programa de la FRAM si es otro; si ya es el mismo, lo deja como está.

## Ejemplo 2 — Intermedio: temporizadores en cascada

Basado en `Runtime_Escalonado`.

```cpp
#include <JWPLC_Runtime.h>

void setup()
{
    JWPLC_Runtime.loadDemo(RUNTIME_DEMO_ESCALONADO);
    JWPLC_Runtime.begin();
    JWPLC_Runtime.run();
}

void loop()
{
}
```

```text
B01 TON 1 s   entrada = I1  → Q1
B02 TON 2 s   entrada = I1  → Q2
```

Con I1 en 1, Q1 y Q2 se encienden a 1 y 2 s. Al soltar I1 se apagan las dos. Cambia los tiempos en
*Parámetros* sin detener el programa.

## Ejemplo 3 — Aplicación real: «Demo feria» (motor, bomba y contador)

Basado en `Runtime_Panel`. Es el programa que se carga con `loadDemoIfEmpty(true)`:

| Bloque | Qué hace | Salida |
|---|---|---|
| B01 SR | I1 marcha, I2 parada del motor | Q1 |
| B02 TON 3 s | la bomba arranca 3 s después del motor (tiempo en Parámetros) | Q2 |
| B03 contador | cuenta piezas en I3 hasta 5 (reset I4), conserva la cuenta al apagar | Q3 |
| B04 aviso | «Lote completo» cuando el contador llega | ERR A04 |

El sketch puede **leer** el programa en marcha, por ejemplo para registrarlo o enviarlo a la nube:

```cpp
#include <JWPLC_Runtime.h>

void setup()
{
    Serial.begin(115200);
    JWPLC_Runtime.loadDemoIfEmpty(true);
    JWPLC_Runtime.begin();
}

void loop()
{
    static bool q1 = false;
    if (JWPLC_Runtime.output(1) != q1)
    {
        q1 = JWPLC_Runtime.output(1);
        Serial.println(q1 ? "Motor en marcha" : "Motor parado");
    }
}
```

## Ejemplo 4 — Avanzado de usuario: páginas HMI propias

Basado en `Runtime_HMI`. En el HMI Designer, crea un proyecto de tipo **Runtime**: los objetos se enlazan a
I, Q, M y bloques Bnn. El Designer genera `JWPLC_HMI_Generated.h`; basta con incluirlo:

```cpp
#include <JWPLC_Runtime.h>

#include "JWPLC_HMI_Generated.h"

void setup()
{
    JWPLC_Runtime.loadDemoIfEmpty(true);
    JWPLC_Runtime.begin();
}

void loop()
{
}
```

- En la pantalla RUN: ► abre la primera página HMI y ◄ la última.
- En las páginas: ◄ ► pasan de página y ESC abre el MENU.
- El header generado no se edita a mano.

## API de usuario

### Arrancar — Básico

| Función | Qué hace |
|---|---|
| `begin()` | arranca el Runtime: la pantalla USER y las salidas Q pasan a ser suyas |
| `setCycle(ms)` | ciclo fijo de 1 a 100 ms; `0` (de fábrica) = libre, cada vuelta empieza al terminar la anterior |
| `cycle()` | ciclo guardado; `0` = libre |
| `loadDemoIfEmpty(true)` | carga la «Demo feria» si la FRAM no tiene programa |
| `loadDemoIfEmpty(true, demo)` | lo mismo con otro programa de ejemplo |
| `loadDemo(demo)` | reemplaza el programa por un ejemplo (si ya es ese, no hace nada) |

Programas de ejemplo: `RUNTIME_DEMO_FERIA`, `RUNTIME_DEMO_INTERMITENTE`, `RUNTIME_DEMO_ESCALONADO`.

### RUN y STOP — Básico

| Función | Qué hace |
|---|---|
| `run()` | pasa a RUN |
| `stop()` | pasa a STOP |
| `isRunning()` | está en RUN |

### Leer el programa en marcha — Intermedio

| Función | Qué devuelve |
|---|---|
| `input(n)` | entrada I1…I8 que ve el programa (incluye las forzadas) |
| `output(n)` | salida Q1…Q8 |
| `marker(n)` | marca M1…M8 |
| `block(n)` | salida del bloque Bnn |
| `blockSeconds(n)` | tiempo transcurrido de un temporizador, en segundos |
| `counter(n)` | cuenta de un contador |
| `blockCount()` | cantidad de bloques del programa |

### HMI — Avanzado de usuario

`setHMI()` y `hasHMI()` los usa el header que genera el HMI Designer. No hace falta llamarlos a mano.

## Errores comunes

### Definir `jwplcUIEnter()` o `jwplcUIUpdate()` en el sketch

En modo Runtime la pantalla USER es del Runtime. No definas esas funciones: usa páginas HMI del Designer.

### Escribir las salidas desde el sketch

`digitalWrite(Q0_0, ...)` compite con el programa del panel. En modo Runtime solo **lee** el programa con
`output()`, `block()` y compañía.

### Dejar `loadDemo()` en un equipo instalado

`loadDemo()` reemplaza el programa del cliente en cada arranque si es distinto. En un equipo instalado usa
`loadDemoIfEmpty(true)` o ninguno de los dos.

### Olvidar que el forzado de entradas es temporal

*Simular entradas I* vive en RAM: al apagar el equipo vuelven las entradas reales.

## Compatibilidad

- Depende de `JWPLC_Display`; usa la FRAM y la SD de `JWPLC_GlobalPeripherals`.
- Módulos de expansión: `JWPLC_Expansion` por RS-485.
- Panel web con la pantalla en vivo: `JWPLC_Web`.
- Se distribuye en código fuente (sin `.a`). Reemplaza a `JWPLC_LogicRuntime` (borrado en alpha.17).
- Diseño y pruebas: `docs/v2.1.0-alpha.16/A16_RUNTIME_MVP_20261101.md`, `A16_RT2_EXPANSION_DISENO_20261101.md`
  y `A16_RUNTIME_HMI_20261101.md`.

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_Runtime 0.2.0
```
