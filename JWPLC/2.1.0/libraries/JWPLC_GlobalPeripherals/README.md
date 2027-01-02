# JWPLC_GlobalPeripherals

`JWPLC_GlobalPeripherals` reúne varios objetos que el JWPLC Basic deja listos
para usar desde tu sketch: botonera, RTC, FRAM, microSD y vistas rápidas de las
entradas, salidas y hora del sistema.

Si estás empezando, piensa en esta librería como el punto de acceso a los
periféricos que el JWPLC ya inicializa por ti.

## ¿Para qué sirve?

Te permite, entre otras cosas:

- leer la botonera frontal;
- consultar rápidamente entradas y salidas;
- consultar la fecha y hora que el runtime ya mantiene actualizada;
- acceder a los objetos globales `JWPLC_RTC`, `JWPLC_FRAM` y `JWPLC_SD`;
- usar esos periféricos sin crear nuevas instancias ni reasignar pines.

Los objetos globales más importantes son:

```cpp
JWPLC_Buttons
JWPLC_IO
JWPLC_Time
JWPLC_RTC
JWPLC_FRAM
JWPLC_SD
```

## Qué hace automáticamente el JWPLC

En un JWPLC Basic normal no tienes que:

- escribir `#include <JWPLC_GlobalPeripherals.h>`: el package ya la carga;
- crear otra instancia de la botonera;
- escanear manualmente la matriz de botones;
- volver a inicializar RTC, FRAM o microSD;
- conocer los pines internos de esos periféricos;
- leer nuevamente el hardware cada vez que consultas `JWPLC_IO` o `JWPLC_Time`.

El runtime mantiene esos recursos y expone una vista lista para el sketch.

## Inicio rápido

Este ejemplo enciende o apaga `Q0_0` cada vez que pulsas el botón `OK`.

```cpp
bool salida = false;

void setup()
{
    pinMode(Q0_0, OUTPUT);

    JWPLC_Buttons.clearPendingInput();

    digitalWrite(Q0_0, LOW);
}

void loop()
{
    if (JWPLC_Buttons.pressed(BTN_OK))
    {
        salida = !salida;

        digitalWrite(
            Q0_0,
            salida ? HIGH : LOW);
    }
}
```

No necesitas llamar `JWPLC_Buttons.update()`: el JWPLC escanea la botonera
automáticamente.

## Conceptos básicos

### Botones físicos

Los IDs disponibles son:

```text
BTN_LEFT
BTN_UP
BTN_RIGHT
BTN_ESC
BTN_OK
BTN_DOWN
```

Las tres consultas más útiles son:

```cpp
JWPLC_Buttons.pressed(BTN_OK);
JWPLC_Buttons.released(BTN_OK);
JWPLC_Buttons.isDown(BTN_OK);
```

- `pressed()`: devuelve `true` una vez por pulsación.
- `released()`: devuelve `true` una vez al soltar.
- `isDown()`: indica el estado físico actual mientras el botón siga presionado.

`pressed()` y `released()` son eventos consumibles: si ya los leíste, no
vuelven a ser `true` hasta que ocurra un nuevo evento.

### Vista de entradas y salidas

`JWPLC_IO` permite consultar el último estado que ya conoce el runtime.

```cpp
bool i0 = JWPLC_IO.input(0);
bool q0 = JWPLC_IO.output(0);

uint8_t entradas = JWPLC_IO.inputs();
uint8_t salidas = JWPLC_IO.outputs();

JWPLC_IO.setOutputs(entradas);   // escribe Q0_0..Q0_7 de una vez (alpha.17)
```

Los índices válidos de `input()` y `output()` para JWPLC Basic son `0..7`.

### Vista de fecha y hora

`JWPLC_Time` consulta el último snapshot del RTC.

```cpp
if (JWPLC_Time.valid())
{
    uint8_t hora = JWPLC_Time.hour();
    uint8_t minuto = JWPLC_Time.minute();
    uint8_t segundo = JWPLC_Time.second();
}
```

Esto es ideal para HMI, registro de datos y lógica que consulta la hora
frecuentemente.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_GlobalPeripherals*.

- `00.Plantilla_Proyecto_JWPLC`: plantilla estándar para empezar un proyecto nuevo (*Archivo → Guardar como*).
- `01.DigitalIO_Basic`: las 8 entradas se copian a las 8 salidas.
- `02.Buttons_Basic`: botonera frontal con `pressed()`, `released()` e `isDown()`.
- `03.RTC_Basic`: fecha y hora del RTC con `JWPLC_Time`.
- `04.FRAM_Basic`: guardar una estructura y un texto que sobreviven al apagado.
- `05.microSD_Basic`: escribir y leer un archivo en la microSD.
- `06.IO_Estado_Escaneo`: vistas ligeras de E/S y hora sin nuevas transacciones SPI/I2C.
- `07.Buzzer_Basic`: avisos sonoros con `JWPLC_Buzzer`.
- `11.Buzzer_Varias_Notas`: varias notas a la vez (hasta 4 voces), en arpegio o en mezcla real.

Todos corren en placa y en JWPLC Sim.

Los fragmentos de abajo explican la API paso a paso.

## Ejemplo 1 — Básico: botonera y salida

En este ejemplo:

- `OK` enciende `Q0_0`;
- `ESC` apaga `Q0_0`;
- `UP` informa por Serial mientras permanece presionado.

```cpp
void setup()
{
    Serial.begin(115200);

    pinMode(Q0_0, OUTPUT);
    digitalWrite(Q0_0, LOW);

    JWPLC_Buttons.clearPendingInput();
}

void loop()
{
    if (JWPLC_Buttons.pressed(BTN_OK))
    {
        digitalWrite(Q0_0, HIGH);
        Serial.println("Salida ON");
    }

    if (JWPLC_Buttons.pressed(BTN_ESC))
    {
        digitalWrite(Q0_0, LOW);
        Serial.println("Salida OFF");
    }

    static uint32_t ultimoMensaje = 0;

    if (JWPLC_Buttons.isDown(BTN_UP) &&
        millis() - ultimoMensaje >= 250)
    {
        ultimoMensaje = millis();
        Serial.println("UP sigue presionado");
    }
}
```

## Ejemplo 2 — Intermedio: entradas, salidas y hora

Este ejemplo refleja `I0_0` en `Q0_0` y, cada segundo, imprime un resumen.

```cpp
void setup()
{
    Serial.begin(115200);

    pinMode(I0_0, INPUT);
    pinMode(Q0_0, OUTPUT);
}

void loop()
{
    const bool entrada =
        digitalRead(I0_0);

    digitalWrite(
        Q0_0,
        entrada ? HIGH : LOW);

    static uint32_t ultimoReporte = 0;

    if (millis() - ultimoReporte >= 1000)
    {
        ultimoReporte = millis();

        Serial.print("I0_0=");
        Serial.print(JWPLC_IO.input(0));

        Serial.print(" Q0_0=");
        Serial.print(JWPLC_IO.output(0));

        if (JWPLC_Time.valid())
        {
            Serial.print(" Hora=");
            Serial.print(JWPLC_Time.hour());
            Serial.print(':');
            Serial.print(JWPLC_Time.minute());
            Serial.print(':');
            Serial.print(JWPLC_Time.second());
        }

        Serial.println();
    }
}
```

Observa que no usamos `delay(1000)`. El resto del programa puede seguir
ejecutándose mientras esperamos el siguiente reporte.

## Ejemplo 3 — Aplicación real: START / STOP con horario visible

Supongamos una máquina sencilla:

- `OK` funciona como START;
- `ESC` funciona como STOP;
- `Q0_0` representa el contactor o relé de marcha;
- el estado se muestra por Serial junto con la hora.

```cpp
bool enMarcha = false;

void setup()
{
    Serial.begin(115200);

    pinMode(Q0_0, OUTPUT);
    digitalWrite(Q0_0, LOW);

    JWPLC_Buttons.clearPendingInput();
}

void loop()
{
    if (JWPLC_Buttons.pressed(BTN_OK))
    {
        enMarcha = true;
    }

    if (JWPLC_Buttons.pressed(BTN_ESC))
    {
        enMarcha = false;
    }

    digitalWrite(
        Q0_0,
        enMarcha ? HIGH : LOW);

    static uint32_t ultimoReporte = 0;

    if (millis() - ultimoReporte >= 1000)
    {
        ultimoReporte = millis();

        Serial.print(enMarcha ? "MARCHA" : "PARADO");

        if (JWPLC_Time.valid())
        {
            Serial.print(" | ");
            Serial.print(JWPLC_Time.hour());
            Serial.print(':');
            Serial.print(JWPLC_Time.minute());
            Serial.print(':');
            Serial.print(JWPLC_Time.second());
        }

        Serial.println();
    }
}
```

## Ejemplo 4 — Avanzado de usuario: leer y escribir las 8 E/S como un byte

Cuando necesitas procesar las ocho entradas o salidas juntas puedes usar la API
de bloque del core JWPLC:

```cpp
void setup()
{
}

void loop()
{
    uint8_t entradas =
        JWPLC_readInputs();

    JWPLC_writeOutputs(entradas);
}
```

Correspondencia:

```text
bit 0 -> I0_0 / Q0_0
bit 1 -> I0_1 / Q0_1
...
bit 7 -> I0_7 / Q0_7
```

Úsalo cuando trabajar con un bitmap sea más cómodo que ocho llamadas
individuales.

## API de usuario

### Botonera — Básico

| Función | Qué hace | Cuándo usarla |
|---|---|---|
| `pressed(id)` | Detecta una nueva pulsación y consume ese evento. | Botones tipo START, OK, navegación |
| `released(id)` | Detecta una nueva liberación y consume ese evento. | Acciones al soltar |
| `isDown(id)` | Consulta si el botón sigue físicamente presionado. | Mantener una acción mientras se sostiene |
| `clearPendingInput()` | Descarta eventos anteriores. | Al iniciar una pantalla o modo |

Ejemplo:

```cpp
if (JWPLC_Buttons.pressed(BTN_OK))
{
    // Nueva pulsación
}
```

### Botonera — Intermedio

| Función | Qué hace |
|---|---|
| `eventCount()` | Cantidad de eventos disponibles en la cola actual |
| `getEvent(index, event)` | Obtiene un evento `PRESS`, `RELEASE` o `REPEAT` |
| `clearPendingPresses()` | Limpia pulsaciones pendientes |
| `clearPendingReleases()` | Limpia liberaciones pendientes |
| `clearPendingRepeats()` | Limpia repeats pendientes |
| `clearEventQueue()` | Limpia la cola de eventos |

Estas funciones son útiles cuando quieres construir una navegación más
elaborada.

### Botonera — Avanzado de usuario

`applyAxis()` ayuda a modificar un valor con dos botones:

```cpp
uint32_t setpoint = 50;

JWPLC_Buttons.applyAxis(
    setpoint,
    0,
    100,
    BTN_DOWN,
    BTN_UP);
```

La configuración física de la matriz, `begin()`, `update()`,
`startTask()`, `setScanDelays()` y el perfil interno de repeat ya son
administrados por el JWPLC Basic y no deben reconfigurarse en un sketch normal.

### JWPLC_IO — Básico

| Función | Retorno | Uso |
|---|---|---|
| `inputs()` | `uint8_t` | Estado de I0_0..I0_7 como bitmap |
| `outputs()` | `uint8_t` | Estado lógico de Q0_0..Q0_7 como bitmap |
| `input(index)` | `bool` | Estado de una entrada 0..7 |
| `output(index)` | `bool` | Estado de una salida 0..7 |
| `ready()` | `bool` | Indica si el snapshot de I/O está disponible |
| `lastScanMs()` | `uint32_t` | Momento del último scan registrado |
| `setOutputs(bits)` | — | Escribe Q0_0..Q0_7 de una vez, bit 0 = Q0_0 (alpha.17; equivale a `JWPLC_writeOutputs()`) |
| `setInputFilter(ms)` | — | Solo v3: tiempo que un cambio de entrada debe mantenerse para aceptarse. De fábrica 5 ms; 0 = sin filtro, para pulsos rápidos |
| `inputFilter()` | `uint8_t` | Filtro de entradas activo, en ms (0 en la v2) |

### JWPLC_Cycle — Intermedio

| Función | Retorno | Uso |
|---|---|---|
| `setMinimum(ms)` | — | Ciclo mínimo de `loop()`. De fábrica 0 = sin espera |
| `minimum()` | `uint16_t` | Ciclo mínimo activo, en ms |

Con `JWPLC_Cycle.setMinimum(10)`, una vuelta de 5 ms espera hasta completar 10 ms, y una de 12 ms no espera: la siguiente
empieza de inmediato. Durante la espera siguen entradas, pantalla, botonera y comunicaciones. En la v2 la precisión es de 1 ms.

En la v3 un temporizador empieza cada vuelta a su hora, sin esperar a que la pantalla o el sistema terminen lo suyo. Para que
funcione, el trabajo de `loop()` debe durar menos de la mitad del ciclo; si dura más, la vuelta sigue bien pero se puede atrasar.

### JWPLC_Time — Básico / Intermedio

| Función | Retorno |
|---|---|
| `present()` | RTC detectado |
| `valid()` | Fecha/hora válida |
| `lostPower()` | El RTC reportó pérdida de alimentación |
| `second()` | Segundo |
| `minute()` | Minuto |
| `hour()` | Hora |
| `day()` | Día |
| `month()` | Mes |
| `year()` | Año |
| `dayOfWeek()` | Día de semana |
| `lastUpdateMs()` | Momento de la última actualización del snapshot |

Ejemplo:

```cpp
if (JWPLC_Time.present() &&
    JWPLC_Time.valid())
{
    Serial.println(
        JWPLC_Time.hour());
}
```

### Objetos globales de periféricos

También están disponibles:

```cpp
JWPLC_RTC
JWPLC_FRAM
JWPLC_SD
JWPLC_Buzzer
```

Úsalos cuando necesitas funciones específicas del periférico, por ejemplo leer
la temperatura interna del RTC o guardar datos en FRAM/SD.

No crees una segunda instancia del mismo hardware.

### Entradas analógicas (JWPLC Basic v3) — `JWPLC_AI`

Los equipos con 2 o 4 entradas analógicas las leen solos, en segundo plano. `AI0_0` es la primera del borne, `AI0_1` la
segunda, y así.

```cpp
JWPLC_AI.mode(AI0_1, AI_4_20MA);        // AI_0_10V (de fábrica), AI_0_20MA o AI_4_20MA
JWPLC_AI.shunt(AI0_1, AI_SHUNT_500);    // AI_SHUNT_250, AI_SHUNT_500 o el valor medido
JWPLC_AI.scale(AI0_1, 0.0, 10.0);       // unidades propias, por ejemplo bar

float voltios = JWPLC_AI.volts(AI0_0);
float presion = JWPLC_AI.value(AI0_1);
uint8_t falla = JWPLC_AI.fault(AI0_1);  // AI_OK, AI_NO_MODULE, AI_OPEN_LOOP o AI_OVERRANGE
```

- `mode()`, `shunt()`, `filter()` y `mains()` son opcionales: lo que el programa no fija se elige en CONFIG › AJUSTES DEL PLC ›
  ENTRADAS ANALOGICAS y queda guardado en el equipo (de fábrica, 0-10 V). Lo que el programa fija manda, y CONFIG lo muestra
  como `(PROGRAMA)`. Para dejar fija una entrada en voltaje hay que llamar a `mode(AI0_x, AI_0_10V)`.
- El shunt se escribe en CONFIG con 3 decimales. No se acepta uno que con 20 mA pase de 10,5 V (máximo 527 Ω). Cambiar el tipo
  o el shunt desde CONFIG requiere el PLC en STOP. `JWPLC_AI.shunt(AI0_1)` devuelve el valor en uso.
- Las entradas necesitan los 24 V del equipo. Solo con el cable USB dan `AI_NO_MODULE` y la pantalla muestra `---`; al
  conectar los 24 V aparecen solas, sin reiniciar.
- Colores en la pantalla de inicio y en CONFIG. En corriente siguen la NAMUR NE43 y cuenta también la tensión del borne: manda lo
  que se pase primero.

  | Señal | Normal | Amarillo | Rojo |
  |---|---|---|---|
  | 0-10 V | hasta 10,5 V | desde 10,5 V | desde 12 V (`AI_OVERRANGE`) |
  | 4-20 mA | 3,8 a 20,5 mA | desde 20,5 mA o 10,5 V; entre 3,6 y 3,8 mA | desde 21 mA o 12 V (`AI_OVERRANGE`); 3,6 mA o menos (`AI_OPEN_LOOP`) |

Ejemplo completo: `08.Entradas_Analogicas_v3`.

### Buzzer integrado — `JWPLC_Buzzer`

El JWPLC Basic tiene un buzzer en el GPIO26 (v2) o en el IO7 (v3). El objeto global `JWPLC_Buzzer` ya está
disponible: no hay que declarar el pin. **Todo es no bloqueante**: el sonido avanza solo, sin
`delay()` ni llamadas en `loop()`. El pin se configura en el primer uso.

```cpp
static const JWPLC_BuzzerNote AVISO[] = {{1568, 120}, {0, 60}, {2093, 240}}; // {Hz, ms}; 0 = silencio

void setup()
{
    JWPLC_Buzzer.setVolume(32);   // 0 mudo · 16 muy bajo · 32 bajo · 64 medio · 128 fuerte · 255 máximo
}

void loop()
{
    if (JWPLC_Buttons.pressed(BTN_OK))
        JWPLC_Buzzer.beep();                      // pitido corto (60 ms, 2 kHz)
    if (alarmaNueva)
        JWPLC_Buzzer.play(AVISO, 3);              // melodía una vez (play(..., true) = en bucle)
    if (JWPLC_Buttons.pressed(BTN_ESC))
        JWPLC_Buzzer.stop();
}
```

| Función | Qué hace |
|---|---|
| `setVolume(0..255)` / `volume()` | Volumen (duty PWM). |
| `setEnabled(bool)` / `enabled()` | Silencio global sin perder el volumen. |
| `tone(freq, ms)` | Nota única; `ms = 0` suena hasta `stop()`. |
| `beep(ms = 60, freq = 2000)` | Pitido corto. |
| `play(notas, n, loop = false, velocidad = 100)` | Melodía; cada nota suena el 90 % de su duración. |
| `play(notas)` / `play(notas, true)` | Igual, sin contar las notas. |
| `play(voz1, voz2[, voz3[, voz4]], loop = false, velocidad = 100)` | De 2 a 4 voces que arrancan juntas; en bucle vuelven a empezar cuando acaba la más larga. |
| `chord(ms, f1, f2[, f3[, f4]])` | Acorde de 2 a 4 notas a la vez. |
| `setMode(JWPLC_BUZZER_ARPEGGIO / JWPLC_BUZZER_MIX)` / `mode()` | Cómo suenan varias notas a la vez (abajo). |
| `setArpeggioMs(10..60)` / `arpeggioMs()` | Arpegio: ms por nota (20 por defecto). |
| `stop()` / `isPlaying()` / `isBusy()` | Detener y consultar. |

**Varias notas a la vez.** Un buzzer mueve una sola onda. Con `JWPLC_BUZZER_ARPEGGIO`
la salida rota entre las notas cada 20 ms y suena "a consola de 8 bits". Con
`JWPLC_BUZZER_MIX` (de fábrica) las ondas se suman 16 000 veces por segundo y salen como PWM de 78 kHz que la
bobina del buzzer filtra: las notas suenan juntas de verdad. La mezcla usa un temporizador y una
interrupción corta en el núcleo 0 solo mientras suena una melodía (un `tone()` suelto sale como
siempre). En una melodía con acompañamiento, la voz 1 (la melodía) suena más fuerte que cada nota
del fondo para que no se pierda. Ejemplo: `11.Buzzer_Varias_Notas`.

```cpp
static const JWPLC_BuzzerNote MELODIA[] = {{784, 990}, {659, 990}, {523, 990}};
static const JWPLC_BuzzerNote BAJO[]    = {{131, 330}, {0, 660}, {131, 330}, {0, 660}, {131, 330}, {0, 660}};

JWPLC_Buzzer.setMode(JWPLC_BUZZER_MIX);   // o JWPLC_BUZZER_ARPEGGIO
JWPLC_Buzzer.play(MELODIA, BAJO);         // dos voces juntas
JWPLC_Buzzer.chord(500, 262, 330, 392);   // Do mayor, 500 ms
```

Un `beep()`, `tone()` o `chord()` durante una melodía la tapa mientras dura; la melodía sigue su
curso por debajo, sin perder el compás. Las notas deben
ser `static`/globales (se leen mientras suenan). Ejemplo: `07.Buzzer_Basic`. Los ejemplos
`16.Display_Tetris` y `15.Display_FlappyBird` manejan el buzzer por su cuenta: no mezclar ambos en un
mismo sketch.

## Errores comunes

### Llamar `JWPLC_Buttons.update()` dentro de `loop()`

No es necesario en JWPLC Basic. El runtime ya escanea la botonera.

### Crear otra instancia de RTC, FRAM o SD

Evítalo. Usa los objetos globales que ya pertenecen al package.

### Usar `delay()` para esperar botones

No necesitas frenar el programa para detectar una pulsación.

Esto:

```cpp
if (JWPLC_Buttons.pressed(BTN_OK))
{
    // acción
}
```

puede convivir con el resto de tu lógica sin pausas artificiales.

### Confundir `pressed()` con `isDown()`

- `pressed()`: una vez por pulsación.
- `isDown()`: verdadero durante todo el tiempo que el botón permanezca abajo.

## API avanzada

### Eventos con repeat

Si necesitas conocer un repeat y su multiplicador puedes leer la cola:

```cpp
for (uint8_t i = 0;
     i < JWPLC_Buttons.eventCount();
     ++i)
{
    JW_MatrixButtons::BtnEvent event;

    if (JWPLC_Buttons.getEvent(i, event))
    {
        if (event.type ==
            JW_MatrixButtons::EV_REPEAT)
        {
            Serial.println(event.mult);
        }
    }
}
```

### Acceso en bloque a I/O

```cpp
uint8_t entradas = JWPLC_readInputs();
uint8_t salidas = JWPLC_readOutputs();

JWPLC_writeOutputs(0b00000001);
```

Estas funciones son útiles para protocolos, Remote I/O o lógica basada en
bitmaps.

## Mejoras de mantenimiento en Alpha13

Se simplificaron estados privados redundantes de los periféricos y se
conserva el servicio automático del RTC, botonera e I/O. El código de
usuario no debe volver a inicializar dispositivos que el runtime
ya administra.

Se probó en hardware la lectura de hora RTC y un evento real de
presión/liberación de tecla, además de la convivencia con Ethernet
y Modbus RTU. No se presume que el mismo smoke pruebe todas las
entradas, teclas o condiciones de fallo.

## Compatibilidad

Los namespaces:

```cpp
JWPLCButtons::
JWPLCSD::
```

siguen existiendo para integración histórica del package.

Para código nuevo se recomienda:

```cpp
JWPLC_Buttons
JWPLC_SD
```

No uses `JWPLCButtons::begin()` ni `JWPLCSD::begin()` para reinicializar
periféricos que el runtime ya administra.

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_GlobalPeripherals 1.1.0
```
