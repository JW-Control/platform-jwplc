# JWPLC_ModbusTCP

`JWPLC_ModbusTCP` permite comunicar el **JWPLC Basic** con equipos Modbus TCP
a través del puerto Ethernet integrado.

Puedes usar el JWPLC como **Server** para publicar datos a un SCADA, HMI o PLC,
o como **Client** para consultar/escribir datos de otro equipo. La librería usa
el Ethernet que la plataforma ya mantiene automáticamente.

## ¿Para qué sirve?

Modbus TCP utiliza los mismos conceptos de Coils y Registers que Modbus RTU,
pero transporta las solicitudes por Ethernet.

Es útil para conectar el JWPLC con:

- SCADA y HMI;
- PLC con puerto Ethernet;
- gateways;
- software de supervisión;
- otro JWPLC;
- equipos que actúan como Modbus TCP Server.

En Alpha13:

- el **Server** implementa FC01, FC02, FC03, FC04, FC05, FC06, FC15 y FC16;
- el **Client** también declara e implementa esos ocho códigos de función;
- **implementado no significa validado en hardware**: FC03 cuenta con
  evidencia física explícita de Alpha13. FC06 se documentó como API de usuario;
  las demás operaciones del Client tienen implementación visible en header/CPP,
  pero no se acredita para ellas una campaña física independiente.

## Qué hace automáticamente el JWPLC

No necesitas:

- inicializar manualmente el W5500 con `Ethernet.begin()`;
- configurar pines Ethernet;
- gestionar el bus SPI;
- abrir manualmente el socket del Server;
- reconfigurar Ethernet después de una pérdida temporal de enlace.

El Server corre en su propia tarea (motor `ASYNC`, por defecto): responde
aunque `loop()` tarde, y atiende con copias propias de las tablas que se ponen
al día al terminar cada `loop()`. Por eso un `float` o un `uint32_t` nunca
llega a medias al SCADA y no hace falta `lockData()`.

El Client sí necesita que tu `loop()` llame frecuentemente:

```cpp
JWPLC_ModbusTCPClient.task();
```

## Inicio rápido

Cada variable se vincula una vez a su dirección y después el programa solo
la usa. Lo ordenado es dejar el mapa en una pestaña aparte (`MapaModbus.h`),
como en los ejemplos 01 y 04.

```cpp
#include <JWPLC_ModbusTCP.h>

float temperatura = 0.0f;  // la lee el SCADA
uint16_t setpoint = 50;    // la escribe el SCADA
uint16_t libres[6] = {};   // un arreglo ocupa una dirección por elemento

void setup()
{
    Serial.begin(115200);

    JWPLC_ModbusTCP.input(0, temperatura);   // 30001-30002 (float)
    JWPLC_ModbusTCP.holding(0, setpoint);    // 40001
    JWPLC_ModbusTCP.holding(2, libres);      // 40003-40008

    if (!JWPLC_ModbusTCP.beginServer(1, 502))
    {
        Serial.println("No se pudo configurar el Server");
    }
}

void loop()
{
    temperatura = analogRead(A0) * 0.1f;
}
```

Cuando Ethernet esté listo, un Client Modbus TCP podrá leer y escribir esas direcciones.

## Conceptos básicos

### Server y Client

Un **Server** publica datos y espera solicitudes.

Un **Client** inicia esas solicitudes.

```text
Client
  |
  |  FC03: leer Holding Registers
  v
Server
```

### IP y puerto

Un Server se identifica por:

```text
IP      192.168.1.50
Puerto  502
```

El puerto estándar Modbus TCP es `502`.

### Unit ID

Modbus TCP conserva un campo Unit ID.

En una conexión directa a un JWPLC puede usarse, por ejemplo:

```text
Unit ID = 1
```

El Client y Server deben usar el valor esperado por la instalación.

El Server responde a su Unit ID y también a `0` y `255`, los valores que usan
muchos SCADA para un equipo conectado directamente por TCP. Para que responda
solo a su Unit ID:

```cpp
JWPLC_ModbusTCP.setStrictUnitId(true);
```

Con otro Unit ID la petición se ignora y el Client ve un timeout.

### Tipos de datos

- **Coil**: bit de lectura/escritura.
- **Discrete Input**: bit de sólo lectura desde el Client.
- **Holding Register**: registro de 16 bits de lectura/escritura.
- **Input Register**: registro de 16 bits de sólo lectura desde el Client.

### Direcciones

La API usa offsets empezando en `0`.

Por ejemplo:

```cpp
requestReadHoldingRegisters(
    0,
    2,
    values,
    1000);
```

lee dos Holding Registers empezando en la dirección interna 0.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_ModbusTCP*. Los cuatro corren también en JWPLC Sim.

| Ejemplo | Qué hace | Funciones |
|---|---|---|
| `01.ModbusTCP_Server` | Publica I0_0..I0_7 y deja que la PC maneje Q0_0..Q0_7; si nadie consulta en 5 s, apaga las salidas | FC01–FC06, FC15, FC16 |
| `02.ModbusTCP_Client` | Lee dos Holding Registers de otro equipo cada segundo | FC03 |
| `03.ModbusTCP_Client_Espejo_IO` | Une dos JWPLC: las entradas de cada uno mueven las salidas del otro (el otro corre `01`) | FC02, FC15, FC04 |
| `04.ModbusTCP_Server_Mapa` | Tanque simulado: setpoint `float`, contador `uint32_t`, arreglo de temperaturas y bomba, todo vinculado en `MapaModbus.h` | FC01–FC06, FC15, FC16 |

Mapa de `01.ModbusTCP_Server` (offset de la API y numeración clásica de SCADA y JW Modbus Tool):

| Tabla | Offset | Clásica | Contenido |
|---|---|---|---|
| Coils | 0..7 | 00001..00008 | órdenes para Q0_0..Q0_7 |
| Discrete Inputs | 0..7 | 10001..10008 | I0_0..I0_7 |
| Input Registers | 0..3 | 30001..30004 | segundos encendido, entradas, salidas, peticiones atendidas |
| Holding Registers | 0..7 | 40001..40008 | libres para la aplicación |

### Probar con JW Modbus Tool

1. Cargar `01.ModbusTCP_Server` y anotar la IP que imprime el Monitor serie.
2. En JW Modbus Tool: conexión **TCP**, esa IP, puerto **502**, Unit ID **1**
   (en JWPLC Sim: `127.0.0.1`, puerto **1502**).
3. *Lecturas*: FC02 0..7 muestra las entradas; FC05 o FC15 sobre las Coils
   enciende las salidas; FC06 en el 40001 aparece en el Monitor serie.

Para `03.ModbusTCP_Client_Espejo_IO` sin un segundo PLC, el *Simulador* de JW
Modbus Tool hace de Server: dispositivo Unit ID 1 por TCP en la PC y, en el
sketch, `SERVER_IP` = IP de la PC.

Los fragmentos de abajo explican la API paso a paso.

## Ejemplo 1 — Básico: Server de Holding Registers

```cpp
#include <JWPLC_ModbusTCP.h>

uint16_t holding[4] =
{
    100,
    200,
    300,
    400
};

void setup()
{
    Serial.begin(115200);

    JWPLC_ModbusTCP.setHoldingRegisters(
        holding,
        4);

    JWPLC_ModbusTCP.beginServer(
        1,
        502);
}

void loop()
{
    static uint32_t ultimoReporte = 0;

    if (millis() - ultimoReporte >= 1000)
    {
        ultimoReporte = millis();

        Serial.print("Server listo=");
        Serial.print(
            JWPLC_ModbusTCP.serverReady());

        Serial.print(" HR0=");
        Serial.println(holding[0]);
    }
}
```

Un Client externo puede leer o escribir el arreglo `holding[]`.

## Ejemplo 2 — Intermedio: Client FC03

Este ejemplo lee dos Holding Registers de un Server cada segundo.

```cpp
#include <JWPLC_ModbusTCP.h>

const IPAddress SERVER_IP(
    192, 168, 1, 50);

uint16_t values[2] = {};

uint32_t proximaLectura = 0;

void setup()
{
    Serial.begin(115200);

    if (!JWPLC_ModbusTCPClient.begin(
            SERVER_IP,
            1,
            502))
    {
        Serial.println(
            JWPLC_ModbusTCPClient.resultString());
    }
}

void loop()
{
    JWPLC_ModbusTCPClient.task();

    const uint32_t ahora =
        millis();

    if (JWPLC_ModbusTCPClient.done())
    {
        if (JWPLC_ModbusTCPClient.succeeded())
        {
            Serial.print("HR0=");
            Serial.print(values[0]);

            Serial.print(" HR1=");
            Serial.println(values[1]);
        }
        else
        {
            Serial.println(
                JWPLC_ModbusTCPClient.resultString());
        }

        JWPLC_ModbusTCPClient.clearResult();

        proximaLectura =
            ahora + 1000;
    }

    if (!JWPLC_ModbusTCPClient.busy() &&
        !JWPLC_ModbusTCPClient.done() &&
        (int32_t)(ahora - proximaLectura) >= 0)
    {
        const bool aceptada =
            JWPLC_ModbusTCPClient.requestReadHoldingRegisters(
                0,
                2,
                values,
                1000);

        if (!aceptada)
        {
            proximaLectura =
                ahora + 1000;
        }
    }
}
```

La función `requestReadHoldingRegisters()` devuelve `true` cuando la
solicitud pudo empezar. El resultado final se obtiene después mediante
`done()` y `succeeded()`.

## Ejemplo 3 — Aplicación real: Server ligado a las E/S del JWPLC

Este ejemplo publica:

- HR0: bitmap de entradas I0_0..I0_7;
- HR1: bitmap de salidas Q0_0..Q0_7;
- HR2: segundos desde arranque.

Además, el Client remoto puede escribir HR1 para controlar las ocho salidas.

```cpp
#include <JWPLC_ModbusTCP.h>

uint16_t holding[3] = {};

void setup()
{
    JWPLC_ModbusTCP.setHoldingRegisters(
        holding,
        3);

    JWPLC_ModbusTCP.beginServer(
        1,
        502);
}

void loop()
{
    holding[0] =
        JWPLC_readInputs();

    const uint8_t salidasRemotas =
        (uint8_t)(holding[1] & 0x00FF);

    JWPLC_writeOutputs(
        salidasRemotas);

    holding[1] =
        JWPLC_readOutputs();

    holding[2] =
        (uint16_t)(millis() / 1000);
}
```

En una máquina real conviene añadir reglas de seguridad antes de aplicar una
orden remota directamente a las salidas.

## Ejemplo 4 — Avanzado de usuario: Client FC06

Este Client cambia el Holding Register 1 de un Server.

```cpp
#include <JWPLC_ModbusTCP.h>

const IPAddress SERVER_IP(
    192, 168, 1, 50);

uint16_t valor = 0;
uint32_t proximaEscritura = 0;

void setup()
{
    Serial.begin(115200);

    JWPLC_ModbusTCPClient.begin(
        SERVER_IP,
        1,
        502);
}

void loop()
{
    JWPLC_ModbusTCPClient.task();

    const uint32_t ahora =
        millis();

    if (JWPLC_ModbusTCPClient.done())
    {
        if (!JWPLC_ModbusTCPClient.succeeded())
        {
            Serial.println(
                JWPLC_ModbusTCPClient.resultString());
        }

        JWPLC_ModbusTCPClient.clearResult();

        proximaEscritura =
            ahora + 2000;
    }

    if (!JWPLC_ModbusTCPClient.busy() &&
        !JWPLC_ModbusTCPClient.done() &&
        (int32_t)(ahora - proximaEscritura) >= 0)
    {
        valor++;

        JWPLC_ModbusTCPClient.requestWriteSingleRegister(
            1,
            valor,
            1000);
    }
}
```

## API de usuario

### Server: iniciar — Básico

```cpp
bool aceptado =
    JWPLC_ModbusTCP.beginServer(
        unitId,
        port);
```

Parámetros:

- `unitId`: identificador Modbus.
- `port`: normalmente 502.

`true` significa que la configuración fue aceptada. Ethernet puede seguir
inicializándose; consulta `serverReady()` para saber cuándo está operativo.

### Server: estado — Básico / Intermedio

| Función | Qué indica |
|---|---|
| `serverEnabled()` | El Server fue configurado |
| `serverReady()` | Está listo para recibir solicitudes |
| `clientConnected()` | Hay un Client conectado |
| `unitId()` | Unit ID configurado |
| `port()` | Puerto configurado |
| `serverState()` | Estado detallado |

### Server: variables vinculadas — Básico

`dirección, variable`, una línea por dato. El tipo lo toma de la variable:

| Función | Tabla | Tipos |
|---|---|---|
| `coil(dir, v)` | Coils (lee y escribe el SCADA) | `bool` o arreglo de `bool` |
| `discrete(dir, v)` | Discrete Inputs (solo lectura) | `bool` o arreglo de `bool` |
| `holding(dir, v)` | Holding Registers (lee y escribe el SCADA) | `bool`, enteros de 8/16/32 bits, `float`, o arreglos de ellos |
| `input(dir, v)` | Input Registers (solo lectura) | igual que `holding` |

- `float`, `uint32_t` e `int32_t` ocupan dos registros seguidos.
- `JWPLC_ModbusTCP.wordOrder(ABCD)` (por defecto) o `wordOrder(CDAB)`: orden de
  las dos palabras de 32 bits, según lo que espere el SCADA.
- Si el SCADA y `loop()` escriben el mismo registro en la misma vuelta, gana el
  SCADA (solo en los registros que el SCADA escribió).
- Hasta 64 vinculaciones; las direcciones no deben pisarse.
- Todas devuelven `false` si la dirección no cabe o se pasó del límite.

### Server: motor — Intermedio

```cpp
JWPLC_ModbusTCP.motor(ASYNC);  // por defecto: tarea propia, núcleo 1, prioridad 3
JWPLC_ModbusTCP.motor(SYNC);   // antes de beginServer(): se atiende antes y después de loop()
```

Igual que en `JWPLC_ModbusRTU`. `ASYNC` responde aunque `loop()` se demore
(cálculos largos, SD, pantalla). `SYNC` gasta menos y las respuestas esperan al
borde de `loop()`. Una vez arrancada, la tarea no se puede apagar sin reiniciar.
Para otro núcleo o prioridad: `motor(SYNC)`, `beginServer()` y luego
`beginTask(nucleo, prioridad)`.

### Server: mapas con arreglos — Intermedio

Sigue funcionando la forma anterior: un arreglo por tabla. Se puede mezclar
con variables vinculadas (si se pisan, manda la variable).

Coils:

```cpp
JWPLC_ModbusTCP.setCoils(
    coils,
    count);
```

Discrete Inputs:

```cpp
JWPLC_ModbusTCP.setDiscreteInputs(
    discreteInputs,
    count);
```

Holding Registers:

```cpp
JWPLC_ModbusTCP.setHoldingRegisters(
    holding,
    count);
```

Input Registers:

```cpp
JWPLC_ModbusTCP.setInputRegisters(
    inputRegisters,
    count);
```

Helpers disponibles:

```text
coilCount()
getCoil()
setCoil()

discreteInputCount()
getDiscreteInput()

holdingRegisterCount()
getHoldingRegister()
setHoldingRegister()

inputRegisterCount()
getInputRegister()
```

### Server: servicio manual — Avanzado de usuario

```cpp
JWPLC_ModbusTCP.task();
```

El Server recibe servicio solo (su tarea en `ASYNC`, o el runtime antes y
después de `loop()` en `SYNC`), por lo que normalmente no necesitas llamar
`task()`.

`lockData()` / `unlockData()` solo hacen falta si otra tarea tuya (no `loop()`)
toca las variables o tablas del Server.

`poll()` es un alias compatible.

### Server: timeout — Avanzado de usuario

```cpp
JWPLC_ModbusTCP.setFrameTimeoutMs(
    1000);

uint32_t timeout =
    JWPLC_ModbusTCP.frameTimeoutMs();
```

No lo cambies salvo que tengas una necesidad concreta.

### Server: varios Clients — Intermedio

El Server atiende a varios Clients a la vez (un SCADA y Node-RED, por ejemplo):
responde una petición completa de cada uno por turno, por rondas. Una conexión queda abierta
entre peticiones y se cierra sola si pasa 60 s sin enviar nada (Client colgado,
cable cortado del lado del SCADA); así su socket del W5500 queda libre.

```cpp
JWPLC_ModbusTCP.setClientIdleTimeoutMs(
    60000); // 0 = no cerrar nunca por inactividad

uint32_t idle =
    JWPLC_ModbusTCP.clientIdleTimeoutMs();
```

Si el SCADA consulta con menos frecuencia que este plazo, súbelo o desactívalo.
El W5500 tiene 8 sockets, compartidos con DHCP, DNS y otros servicios.

### Server: rendimiento medido — Intermedio

Medido en el JWPLC Basic v2 con el programa completo (JW-Bus, WiFi, FRAM, microSD y
pantalla), por Ethernet, leyendo 125 Holding Registers por petición (FC03):

| Dato | 1 Client | 6 Clients (4 a 100 ms + 2 a 10 ms) |
|---|---|---|
| Peticiones atendidas | ~300/s en el peor caso medido | ~200/s en total |
| Carga recomendada | hasta 250/s | hasta ~170/s sumando todos (mismo margen que con 1) |
| Latencia | típica ≤3 ms; 99 % por debajo de 10 ms | promedio 8,5 ms; 99 % por debajo de 30 ms |
| Todos atendidos | — | sí, ninguno se queda sin respuesta |

30 minutos seguidos con 1 Client: 606 052 peticiones sin error.

No hay un límite configurado: si llegan más peticiones de las que caben, se
encolan y sube la latencia. Con varios Clients el turno pasa por rondas, así
que ninguno se queda sin respuesta. Detalle de las pruebas en
`docs/v2.1.0-alpha.21/A21_JW_BUS_CAPACIDAD_MODULOS_20261228.md` §5.

### Server: diagnóstico — Intermedio

```cpp
JWPLC_ModbusTCP.lastError();
JWPLC_ModbusTCP.lastErrorString();
JWPLC_ModbusTCP.printStatus(Serial);

const JWPLCModbusTCPStats &stats =
    JWPLC_ModbusTCP.stats();

JWPLC_ModbusTCP.resetStats();
```

### Client: configurar — Básico

```cpp
JWPLC_ModbusTCPClient.begin(
    serverIP,
    unitId,
    port);
```

Consulta:

```cpp
JWPLC_ModbusTCPClient.configured();
JWPLC_ModbusTCPClient.serverIP();
JWPLC_ModbusTCPClient.serverPort();
JWPLC_ModbusTCPClient.unitId();
```

Cerrar:

```cpp
JWPLC_ModbusTCPClient.end();
```

### Client: motor y funciones unificadas — Básico

Igual que `JWPLC_ModbusRTU`:

```cpp
JWPLC_ModbusTCPClient.motor(SYNC);   // la función espera la respuesta
JWPLC_ModbusTCPClient.motor(ASYNC);  // por defecto: la función inicia y retorna
```

| Función | FC |
|---|---|
| `readCoils(dir, cantidad, destino)` | 01 |
| `readDiscreteInputs(dir, cantidad, destino)` | 02 |
| `readHoldingRegisters(dir, cantidad, destino)` | 03 |
| `readInputRegisters(dir, cantidad, destino)` | 04 |
| `writeSingleCoil(dir, valor)` | 05 |
| `writeSingleRegister(dir, valor)` | 06 |
| `writeMultipleCoils(dir, cantidad, origen)` | 15 |
| `writeMultipleRegisters(dir, cantidad, origen)` | 16 |

Todas aceptan un plazo opcional en ms al final (1000 por defecto). En `SYNC`
retornan `true` si llegó la respuesta correcta (ejemplo 02); en `ASYNC`,
`true` si la petición arrancó, y el resultado se mira con `done()` y
`succeeded()` (ejemplo 03). También existen las variantes `…Sync()` (siempre
esperan) y `request…()` (siempre inician y retornan).

### Client: servicio — Básico

```cpp
JWPLC_ModbusTCPClient.task();
```

Debe ejecutarse frecuentemente en `loop()`.

`poll()` es un alias compatible.


### Client: operaciones disponibles — Básico a avanzado

Una función **FC** es el número de una acción Modbus: leer o escribir un
tipo de dato. Por ejemplo, **FC03** significa leer Holding Registers.

**Es importante distinguir tres conceptos:**

- **Disponible en el código:** existe en el archivo `.h` y su implementación
  `.cpp`, y se puede utilizar desde un sketch.
- **Compila/enlaza:** la función forma parte del package y su biblioteca.
  No demuestra que un equipo remoto responda correctamente.
- **Validada físicamente:** hay una prueba real específica con un resultado
  registrado. En Alpha13, la campaña física documentada de Client/Server
  destaca **FC03**; no se debe extender ese resultado a los otros siete FC.

| FC | Qué permite | Método del Client | Nivel sugerido |
|---|---|---|---|
| 01 | Leer Coils (bits) | `requestReadCoils()` | Intermedio; sin H específica |
| 02 | Leer Discrete Inputs (bits) | `requestReadDiscreteInputs()` | Intermedio; sin H específica |
| 03 | Leer Holding Registers (16 bits) | `requestReadHoldingRegisters()` | **Básico; H física acotada** |
| 04 | Leer Input Registers (16 bits) | `requestReadInputRegisters()` | Intermedio; sin H específica |
| 05 | Escribir un Coil | `requestWriteSingleCoil()` | Avanzado; sin H específica |
| 06 | Escribir un Holding Register | `requestWriteSingleRegister()` | Intermedio; sin H específica equivalente a FC03 |
| 15 | Escribir varios Coils | `requestWriteMultipleCoils()` | Avanzado; sin H específica |
| 16 | Escribir varios Holding Registers | `requestWriteMultipleRegisters()` | Avanzado; sin H específica |

Las funciones respetan las direcciones **offset desde 0** y retornan
`bool` al **aceptar o rechazar el inicio**. Un `true` no confirma que
el dispositivo remoto haya completado la operación. La respuesta final se
consulta con `done()` y `succeeded()`, seguida de `clearResult()`.

### Lección 1 — Registros de 16 bits (FC03 y FC04)

Un registro almacena un valor entre 0 y 65535 (`uint16_t`).
Para leer tres Holding Registers a partir de HR0:

```cpp
uint16_t datos[3] = {};

bool iniciada =
    JWPLC_ModbusTCPClient.requestReadHoldingRegisters(
        0,       // Dirección inicial.
        3,       // Cantidad de registros.
        datos,   // Arreglo de destino.
        1000);   // Timeout en milisegundos.
```

Para leer tres Input Registers con **FC04**, cambia solo el método:

```cpp
bool iniciada =
    JWPLC_ModbusTCPClient.requestReadInputRegisters(
        0,
        3,
        datos,
        1000);
```

**No examines `datos` inmediatamente después de iniciar.** Primero
espera a `done()`; comprueba `succeeded()`; luego procesa el resultado
y llama a `clearResult()`. El ejemplo completo de FC03, más arriba,
enseña este ciclo con un `loop()` cooperativo.

### Lección 2 — ¿Cómo se guarda un Coil? (FC01 y FC02)

Un Coil es un **bit**: solo puede valer 0 o 1. Para ahorrar memoria, esta
API almacena hasta **ocho bits por byte**. El bit 0 corresponde al
primer Coil solicitado (orden **LSB-first**).

Si quieres leer 10 Coils necesitas 2 bytes, no 10:

```cpp
uint8_t bits[2] = {0, 0};

JWPLC_ModbusTCPClient.requestReadCoils(
    0,       // Coil inicial.
    10,      // Leer 10 bits.
    bits,    // 2 bytes para 10 bits.
    1000);
```

**Después de `done()` y `succeeded()`**, puedes obtener sus valores:

```cpp
bool coil0 = (bits[0] & 0x01) != 0;
bool coil7 = (bits[0] & 0x80) != 0;
bool coil8 = (bits[1] & 0x01) != 0;
bool coil9 = (bits[1] & 0x02) != 0;
```

Para **FC02**, el método equivalente es:

```cpp
JWPLC_ModbusTCPClient.requestReadDiscreteInputs(
    0, 10, bits, 1000);
```

**Fórmula:** para `cantidad` de bits, reserva al menos
`(cantidad + 7) / 8` bytes. No pases un arreglo demasiado pequeño.
Los bits sobrantes del último byte de respuesta se limpian según el
contrato del código.

### Lección 3 — Escribir un solo valor (FC05 y FC06)

Con FC06 escribes un registro de 16 bits:

```cpp
JWPLC_ModbusTCPClient.requestWriteSingleRegister(
    1,     // Dirección.
    250,   // Nuevo valor.
    1000);
```

Con FC05 escribes un Coil (`true` = ON, `false` = OFF):

```cpp
JWPLC_ModbusTCPClient.requestWriteSingleCoil(
    0, true, 1000);
```

La ejecución también termina mediante `done()` y `succeeded()`.
El servidor puede rechazar una dirección o una escritura aunque el inicio
de la solicitud haya sido aceptado.

**Seguridad industrial:** practicar FC05/FC06 únicamente con mapas de
prueba que no accionen motores, contactores ni otras cargas reales.
Una orden remota de salida necesita permisos, enclavamientos y estado seguro.

### Lección 4 — Escribir varios valores (FC15 y FC16)

Para **FC16**, pasa un arreglo de registros de 16 bits:

```cpp
const uint16_t consignas[2] = {100, 200};

JWPLC_ModbusTCPClient.requestWriteMultipleRegisters(
    0,          // Registro inicial.
    2,          // Cantidad de registros.
    consignas,  // Valores que se enviarán.
    1000);
```

Para **FC15**, los Coils se empacan de ocho en ocho, como en la lectura
de bits. Este ejemplo escribiría cuatro Coils: ON, OFF, ON, ON.

```cpp
const uint8_t bobinas[1] = {0b00001101};

JWPLC_ModbusTCPClient.requestWriteMultipleCoils(
    0, 4, bobinas, 1000);
```

En FC15 los bits del último byte que excedan la cantidad declarada no
forman parte de la solicitud. La implementación limpia ese relleno antes
de transmitirlo. No excedas los límites del buffer documentados por el
header; **FC15** acepta hasta 1968 bits y **FC16** hasta 123 registros
por petición. En la práctica también rigen los límites del equipo remoto.

### Reglas que debes conservar para todos los FC

1. Ejecuta `JWPLC_ModbusTCPClient.task()` periódicamente en `loop()`.
2. Inicia una nueva operación solo cuando no haya una anterior ocupada ni
   un resultado pendiente: comprueba `!busy() && !done()`.
3. No cambies ni destruyas el arreglo de destino de lectura mientras la
   operación siga pendiente.
4. Revisa `done()`, luego `succeeded()` y `resultString()` en caso de
   error; llama a `clearResult()` antes de pedir otro FC.
5. Empieza probando **FC03** con un servidor de laboratorio. Las operaciones
   adicionales están implementadas, pero requieren ensayos de integración
   específicos antes de afirmar que están validadas para producción.

### Client: estado — Básico / Intermedio

| Función | Uso |
|---|---|
| `busy()` | Hay una operación en curso |
| `done()` | Hay un resultado pendiente |
| `succeeded()` | La última operación terminó correctamente |
| `state()` | Estado detallado |
| `result()` | Código del resultado |
| `resultString()` | Resultado en texto |
| `clearResult()` | Libera el resultado |
| `sessionConnected()` | La sesión TCP sigue conectada |
| `transactionId()` | Identificador de la operación |
| `exceptionCode()` | Código de excepción Modbus si el Server respondió con una |

### Client: diagnóstico — Intermedio

```cpp
const JWPLCModbusTCPClientStats &stats =
    JWPLC_ModbusTCPClient.stats();

JWPLC_ModbusTCPClient.resetStats();

JWPLC_ModbusTCPClient.printStatus(
    Serial);
```

## Errores comunes

### Llamar `Ethernet.begin()`

No es necesario. Modbus TCP utiliza el Ethernet que mantiene el JWPLC.

### Olvidar `JWPLC_ModbusTCPClient.task()`

El Client no puede avanzar correctamente si no recibe servicio frecuente.

### Iniciar otra request cuando `busy()` es true

Espera a que termine la operación actual.

### No llamar `clearResult()`

Después de procesar `done()`, libera el resultado antes de la siguiente
operación.

### Confundir Server y Client

- Server: publica mapas.
- Client: inicia solicitudes.

### Usar direcciones 40001 directamente

La API usa offsets. Si un manual dice `40001`, normalmente corresponde al
offset `0`, pero confirma la convención del fabricante.

### Confundir «implementado» con «validado físicamente»

El Client declara ocho FC, pero la prueba física documentada de Alpha13
solo demuestra el alcance que se ensayó, principalmente FC03. FC01/02/04/05/15/16
necesitan validación específica antes de presentarlos como probados para
una instalación industrial. FC06 está documentado como método de usuario,
sin atribuirle una H física equivalente a FC03.

## API avanzada

### Estado detallado del Server

```cpp
JWPLCModbusTCPServerState state =
    JWPLC_ModbusTCP.serverState();
```

Los valores válidos se encuentran en `JWPLC_ModbusTCP.h`.

### Estado detallado del Client

```cpp
JWPLCModbusTCPClientState state =
    JWPLC_ModbusTCPClient.state();

JWPLCModbusTCPClientError result =
    JWPLC_ModbusTCPClient.result();
```

### Hooks internos/condicionales de profiling

El header puede exponer condicionalmente:

```text
jwplcSchedulerProfile()
jwplcSchedulerProfileReset()
```

Sólo existen cuando el package se compila con la opción de profiling
correspondiente.

Son herramientas de desarrollo/qualification y **no forman parte de la API de
aplicación que debe usar un sketch normal**.

## Mejoras de estabilidad en Alpha13

El Server y el Client mantienen las mismas APIs de usuario. Internamente,
las conexiones sobre el W5500 administran mejor el cierre y la reutilización
de sockets cuando Ethernet comparte el bus SPI con SD, TFT y FRAM.

- Se mejora la recuperación después de perder o recuperar el cable Ethernet.
- Una transacción TCP no debe apropiarse de un socket que ya se cerró
  o que pertenece a una operación nueva.
- Modbus TCP puede coexistir con **Modbus RTU por RS-485** sin que sea
  necesario detener el servicio RTU para esperar al servidor TCP.

Ejemplo de uso recomendado: configura el Server una vez y consulta su estado.

```cpp
JWPLC_ModbusTCP.beginServer(1, 502);

if (JWPLC_ModbusTCP.serverReady())
{
    // El Server está disponible para los Clients.
}
```

En el banco con dos JWPLC Basic conectados a un router aislado se comprobó
FC03 con cuatro registros en ambos servidores, además de tráfico TCP/UDP
en R1. Esto no significa que todas las funciones Modbus se hayan ensayado
bajo fallos físicos simultáneos. R3 interno (contención/leases/cierre diferido),
R4 prolongado y DHCP/DNS específicos siguen sin prueba integral.

## Compatibilidad

`poll()` permanece como alias de `task()` tanto en Server como en Client.

No se recomienda implementar Modbus TCP directamente sobre
`EthernetClient` si `JWPLC_ModbusTCP` cubre tu necesidad.

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.20
JWPLC_ModbusTCP 0.1.0
```
