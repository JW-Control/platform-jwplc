# JWPLC_ModbusRTU

`JWPLC_ModbusRTU` permite comunicar el **JWPLC Basic** con otros equipos
industriales usando **Modbus RTU** sobre el puerto RS-485 integrado.

Puedes usar el JWPLC como **Slave** o como **Master**. Para código nuevo, el
Master trabaja por defecto en modo `ASYNC`, de forma que una comunicación no
detenga el resto de tu `loop()`.

## Funciones agrupadas: `.master` y `.slave` (desde alpha.21)

Las funciones se agrupan según el papel del JWPLC en el bus:

```cpp
JWPLC_ModbusRTU.master.readHoldingRegisters(2, 0, 4, valores);  // el JWPLC pregunta
JWPLC_ModbusRTU.slave.setHoldingRegisters(mapa, 8);             // el JWPLC responde
```

| Grupo | Funciones |
|---|---|
| `JWPLC_ModbusRTU.` | `begin`, `task`, `isReady`, `slaveId`, `baudRate`, `config`, `motor`, `lastError`, `lastErrorString`, `stats`, `resetStats`, `printStatus` |
| `.master.` | `readCoils`, `readDiscreteInputs`, `readHoldingRegisters`, `readInputRegisters`, `writeSingleCoil`, `writeSingleRegister`, `writeMultipleCoils`, `writeMultipleRegisters`, `busy`, `done`, `succeeded`, `state`, `result`, `clearResult` |
| `.slave.` | `setCoils`, `setDiscreteInputs`, `setHoldingRegisters`, `setInputRegisters`, `getCoil`/`setCoil`, `getDiscreteInput`, `getHoldingRegister`/`setHoldingRegister`, `getInputRegister`, `coilCount`, `discreteInputCount`, `holdingRegisterCount`, `inputRegisterCount`, `hasValidRequest`, `lastValidRequestMs`, `hasCoilWrite`, `lastCoilWriteMs` |

Los nombres largos de antes (`masterDone()`, `requestReadHoldingRegisters()`,
`JWPLC_ModbusRTU.setHoldingRegisters()`…) siguen funcionando, para no romper
sketches ni proyectos OpenPLC, pero el autocompletado del JWPLC Sim ya no los
sugiere.

## ¿Para qué sirve?

Modbus RTU es un protocolo industrial muy común para comunicar:

- PLC;
- variadores;
- medidores;
- módulos de E/S;
- sensores;
- controladores de temperatura;
- otros JWPLC.

La librería soporta:

```text
FC01  Read Coils
FC02  Read Discrete Inputs
FC03  Read Holding Registers
FC04  Read Input Registers
FC05  Write Single Coil
FC06  Write Single Register
FC15  Write Multiple Coils
FC16  Write Multiple Registers
```

## Qué hace automáticamente el JWPLC

No necesitas:

- escribir `#include <JWPLC_ModbusRTU.h>`: el package ya la carga;
- manejar DE/RE del transceptor RS-485;
- calcular CRC manualmente;
- construir tramas Modbus byte por byte;
- controlar los pines internos del puerto;
- gestionar el sentido TX/RX.

La librería usa `JWPLC_RS485` como transporte.

## Inicio rápido

Este ejemplo crea un Slave ID 2 con ocho Holding Registers.

```cpp
uint16_t holding[8] = {};

void setup()
{
    Serial.begin(115200);

    JWPLC_ModbusRTU.slave.setHoldingRegisters(
        holding,
        8);

    if (!JWPLC_ModbusRTU.begin(
            2,
            115200,
            SERIAL_8N1))
    {
        Serial.println(
            JWPLC_ModbusRTU.lastErrorString());
    }
}

void loop()
{
    JWPLC_ModbusRTU.task();

    holding[0] =
        millis() / 1000;
}
```

Desde un Master externo puedes leer HR0..HR7 del Slave ID 2.

## Conceptos básicos

### Master y Slave

Un **Master** inicia una solicitud.

Un **Slave** responde cuando recibe una solicitud dirigida a su ID.

Ejemplo:

```text
JWPLC Master
    |
    |  leer HR0 del Slave 2
    v
Equipo Slave ID 2
```

### Slave ID

En Modbus RTU cada Slave tiene una dirección entre 1 y 247.

```cpp
JWPLC_ModbusRTU.begin(
    2,
    115200,
    SERIAL_8N1);
```

Aquí el ID local es `2`.

### Tipos de datos Modbus

- **Coil**: un bit que el Master puede leer y escribir.
- **Discrete Input**: un bit de sólo lectura desde el Master.
- **Holding Register**: registro de 16 bits que el Master puede leer y escribir.
- **Input Register**: registro de 16 bits de sólo lectura desde el Master.

### Dirección Modbus

La API usa direcciones internas empezando en `0`.

Por ejemplo:

```cpp
readHoldingRegisters(
    2,
    0,
    4,
    values,
    1000);
```

significa:

```text
Slave       = 2
Inicio      = 0
Cantidad    = 4 registros
Timeout     = 1000 ms
```

### ASYNC

El modo recomendado del Master es:

```cpp
JWPLC_ModbusRTU.motor(ASYNC);
```

Es también el modo por defecto.

Una llamada como:

```cpp
JWPLC_ModbusRTU.master.readHoldingRegisters(...);
```

**inicia** la operación y regresa enseguida.

El resultado llega después mientras `task()` sigue ejecutándose.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_ModbusRTU*.

- `01.ModbusRTU_Slave_Holding`: Slave con Holding Registers.
- `02.ModbusRTU_Master_Read`: Master cooperativo que lee Holding Registers (FC03).
- `03.ModbusRTU_Master_Write`: Master cooperativo que escribe un Holding Register (FC06).

Usa `02` y `03` junto con `01` en otro JWPLC (o en JWPLC Sim con el par RS-485).

Los fragmentos de abajo explican la API paso a paso.

## Ejemplo 1 — Básico: Slave con Holding Registers

```cpp
uint16_t holding[8] =
{
    0, 100, 200, 300,
    400, 500, 600, 700
};

void setup()
{
    Serial.begin(115200);

    JWPLC_ModbusRTU.slave.setHoldingRegisters(
        holding,
        8);

    JWPLC_ModbusRTU.begin(
        2,
        115200,
        SERIAL_8N1);
}

void loop()
{
    JWPLC_ModbusRTU.task();

    holding[0] =
        millis() / 1000;

    static uint32_t ultimoReporte = 0;

    if (millis() - ultimoReporte >= 1000)
    {
        ultimoReporte = millis();

        Serial.print("HR0=");
        Serial.print(holding[0]);

        Serial.print(" HR1=");
        Serial.println(holding[1]);
    }
}
```

Un Master puede modificar `holding[1]` mediante FC06 o FC16.

## Ejemplo 2 — Intermedio: Master que lee registros

Este ejemplo lee cuatro Holding Registers del Slave 2 cada segundo.

```cpp
uint16_t values[4] = {};
uint32_t proximaLectura = 0;

void setup()
{
    Serial.begin(115200);

    JWPLC_ModbusRTU.begin(
        247,
        115200,
        SERIAL_8N1);

    JWPLC_ModbusRTU.motor(ASYNC);
}

void loop()
{
    JWPLC_ModbusRTU.task();

    const uint32_t ahora =
        millis();

    if (JWPLC_ModbusRTU.master.done())
    {
        if (JWPLC_ModbusRTU.master.succeeded())
        {
            Serial.print("HR0=");
            Serial.println(values[0]);
        }
        else
        {
            Serial.println(
                JWPLC_ModbusRTU.lastErrorString());
        }

        JWPLC_ModbusRTU.master.clearResult();

        proximaLectura =
            ahora + 1000;
    }

    if (!JWPLC_ModbusRTU.master.busy() &&
        !JWPLC_ModbusRTU.master.done() &&
        (int32_t)(ahora - proximaLectura) >= 0)
    {
        const bool aceptada =
            JWPLC_ModbusRTU.master.readHoldingRegisters(
                2,
                0,
                4,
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

En modo ASYNC, el `bool` que devuelve `readHoldingRegisters()` indica si la
solicitud fue aceptada para empezar, no si ya terminó correctamente.

## Ejemplo 3 — Aplicación real: leer una entrada remota y escribir una salida

Supongamos un Slave que publica:

- HR0: valor de proceso;
- HR1: comando.

El Master lee HR0 y después escribe HR1.

```cpp
enum class Paso
{
    Leer,
    Escribir
};

Paso paso = Paso::Leer;

uint16_t proceso = 0;
uint16_t comando = 0;

uint32_t proximaOperacion = 0;

void setup()
{
    Serial.begin(115200);

    JWPLC_ModbusRTU.begin(
        247,
        115200,
        SERIAL_8N1);

    JWPLC_ModbusRTU.motor(ASYNC);
}

void loop()
{
    JWPLC_ModbusRTU.task();

    const uint32_t ahora =
        millis();

    if (JWPLC_ModbusRTU.master.done())
    {
        const bool ok =
            JWPLC_ModbusRTU.master.succeeded();

        JWPLC_ModbusRTU.master.clearResult();

        if (!ok)
        {
            Serial.println(
                JWPLC_ModbusRTU.lastErrorString());

            proximaOperacion =
                ahora + 1000;

            return;
        }

        if (paso == Paso::Leer)
        {
            comando =
                proceso > 500 ? 1 : 0;

            paso = Paso::Escribir;
        }
        else
        {
            paso = Paso::Leer;

            proximaOperacion =
                ahora + 500;
        }
    }

    if (JWPLC_ModbusRTU.master.busy() ||
        JWPLC_ModbusRTU.master.done() ||
        (int32_t)(ahora - proximaOperacion) < 0)
    {
        return;
    }

    if (paso == Paso::Leer)
    {
        JWPLC_ModbusRTU.master.readHoldingRegisters(
            2,
            0,
            1,
            &proceso,
            1000);
    }
    else
    {
        JWPLC_ModbusRTU.master.writeSingleRegister(
            2,
            1,
            comando,
            1000);
    }
}
```

La idea importante es no iniciar una segunda operación mientras la anterior
sigue ocupada.

## Ejemplo 4 — Avanzado de usuario: modo SYNC

Si estás haciendo commissioning o una herramienta muy simple puedes elegir:

```cpp
JWPLC_ModbusRTU.motor(SYNC);
```

y luego:

```cpp
uint16_t values[4] = {};

bool ok =
    JWPLC_ModbusRTU.master.readHoldingRegisters(
        2,
        0,
        4,
        values,
        1000);
```

En modo `SYNC`, la función espera hasta terminar o alcanzar el timeout.

Para la lógica principal de una máquina se recomienda `ASYNC`.

## API de usuario

### Inicialización — Básico

| Función | Uso | Nivel |
|---|---|---|
| `begin()` | Defaults: ID 1, 19200, 8E1 | Básico |
| `begin(slaveId)` | ID explícito, resto por defecto | Básico |
| `begin(slaveId,baud,config)` | Configuración completa | Básico |
| `end()` | Detener Modbus/RS-485 | Intermedio |
| `isReady()` | Saber si quedó listo | Básico |

Para proyectos reales se recomienda indicar los parámetros:

```cpp
JWPLC_ModbusRTU.begin(
    2,
    115200,
    SERIAL_8N1);
```

Consultar la configuración activa:

```cpp
uint8_t id =
    JWPLC_ModbusRTU.slaveId();

uint32_t baud =
    JWPLC_ModbusRTU.baudRate();

uint32_t baudReal =
    JWPLC_ModbusRTU.effectiveBaudRate();

uint32_t formato =
    JWPLC_ModbusRTU.config();
```

- `slaveId()`: ID local configurado.
- `baudRate()`: velocidad solicitada.
- `effectiveBaudRate()`: velocidad efectiva reportada por el transporte.
- `config()`: formato serial activo.

Nivel: **Intermedio**.

### Selección de motor Master — Básico / Avanzado

```cpp
JWPLC_ModbusRTU.motor(ASYNC);
JWPLC_ModbusRTU.motor(SYNC);
```

Consultar:

```cpp
JWPLC_ModbusRTU.motor();
JWPLC_ModbusRTU.asyncMotor();
```

- `ASYNC`: recomendado.
- `SYNC`: avanzado, bloqueante.

### Servicio — Básico

```cpp
JWPLC_ModbusRTU.task();
```

Debe ejecutarse frecuentemente cuando usas RTU.

`poll()` es un alias compatible.

### Crear mapas Slave — Básico / Intermedio

Coils:

```cpp
uint8_t coils[2] = {};

JWPLC_ModbusRTU.slave.setCoils(
    coils,
    16);
```

Discrete Inputs:

```cpp
uint8_t inputs[2] = {};

JWPLC_ModbusRTU.slave.setDiscreteInputs(
    inputs,
    16);
```

Holding Registers:

```cpp
uint16_t holding[16] = {};

JWPLC_ModbusRTU.slave.setHoldingRegisters(
    holding,
    16);
```

Input Registers:

```cpp
uint16_t inputRegs[16] = {};

JWPLC_ModbusRTU.slave.setInputRegisters(
    inputRegs,
    16);
```

Consultas y escritura local:

```cpp
JWPLC_ModbusRTU.slave.coilCount();
JWPLC_ModbusRTU.slave.getCoil(...);
JWPLC_ModbusRTU.slave.setCoil(...);

JWPLC_ModbusRTU.slave.discreteInputCount();
JWPLC_ModbusRTU.slave.getDiscreteInput(...);

JWPLC_ModbusRTU.slave.holdingRegisterCount();
JWPLC_ModbusRTU.slave.getHoldingRegister(...);
JWPLC_ModbusRTU.slave.setHoldingRegister(...);

JWPLC_ModbusRTU.slave.inputRegisterCount();
JWPLC_ModbusRTU.slave.getInputRegister(...);
```

### Master — API recomendada

Lecturas:

```cpp
readCoils()
readDiscreteInputs()
readHoldingRegisters()
readInputRegisters()
```

Escrituras:

```cpp
writeSingleCoil()
writeSingleRegister()
writeMultipleCoils()
writeMultipleRegisters()
```

Todos reciben:

- Slave destino;
- dirección inicial;
- cantidad o valor;
- buffer cuando corresponde;
- timeout.

Ejemplo:

```cpp
JWPLC_ModbusRTU.master.readInputRegisters(
    3,
    10,
    2,
    values,
    1000);
```

### Estado del Master — Básico / Intermedio

| Función | Uso |
|---|---|
| `master.busy()` | Hay una operación en curso |
| `master.done()` | Hay un resultado pendiente |
| `master.succeeded()` | El último resultado fue correcto |
| `master.result()` | Código detallado |
| `master.state()` | Estado de la máquina interna |
| `master.clearResult()` | Libera el resultado para la siguiente operación |

### Diagnóstico — Intermedio

```cpp
JWPLC_ModbusRTU.lastError();
JWPLC_ModbusRTU.lastErrorString();
JWPLC_ModbusRTU.configString();
JWPLC_ModbusRTU.printStatus(Serial);
```

Estadísticas:

```cpp
const JWPLCModbusRTUStats &stats =
    JWPLC_ModbusRTU.stats();

JWPLC_ModbusRTU.resetStats();
```

### Actividad válida del Slave — Intermedio

```cpp
JWPLC_ModbusRTU.slave.hasValidRequest();
JWPLC_ModbusRTU.slave.lastValidRequestMs();

JWPLC_ModbusRTU.slave.hasCoilWrite();
JWPLC_ModbusRTU.slave.lastCoilWriteMs();
```

Son útiles para implementar watchdogs o fail-safe.

## Errores comunes

### Olvidar `task()`

En RTU, `task()` debe ejecutarse frecuentemente. El package ya la llama por ti en cada vuelta de `loop()` y cada 1 ms
mientras `setup()` o `loop()` esperan en un `delay()`. Llámala tú si una parte larga del programa no usa `delay()`.

### Lanzar otra operación cuando el Master está ocupado

Comprueba:

```cpp
JWPLC_ModbusRTU.master.busy();
```

### No limpiar el resultado

Después de procesar `master.done()` llama:

```cpp
JWPLC_ModbusRTU.master.clearResult();
```

### Confundir dirección Modbus con número mostrado en un manual

Muchos manuales muestran `40001`, `40002`, etc.

La API normalmente trabaja con offset:

```text
40001 -> dirección 0
40002 -> dirección 1
```

Confirma siempre la convención del fabricante.

### Configurar distinto baud/paridad en Master y Slave

Los parámetros deben coincidir.

### Usar `delay()` para “esperar la respuesta”

El bus avanza durante el `delay()`, pero no sabes si la respuesta ya llegó. Consulta `master.done()`.

## API avanzada

### Frame gap

Sólo cámbialo si un equipo requiere un timing específico:

```cpp
JWPLC_ModbusRTU.setFrameGapMs(5);
JWPLC_ModbusRTU.frameGapMs();

JWPLC_ModbusRTU.setFrameGapUs(5000);
JWPLC_ModbusRTU.frameGapUs();
```

### API ASYNC explícita

Existen las variantes:

```text
requestReadCoils()
requestReadDiscreteInputs()
requestReadHoldingRegisters()
requestReadInputRegisters()
requestWriteSingleCoil()
requestWriteSingleRegister()
requestWriteMultipleCoils()
requestWriteMultipleRegisters()
```

Son válidas, pero para código nuevo se recomienda la API unificada
`read...()/write...()` junto con `motor(ASYNC)`.

### API SYNC explícita

También existen:

```text
readCoilsSync()
readDiscreteInputsSync()
readHoldingRegistersSync()
readInputRegistersSync()
writeSingleCoilSync()
writeSingleRegisterSync()
writeMultipleCoilsSync()
writeMultipleRegistersSync()
```

Para código nuevo, normalmente es más claro seleccionar `motor(SYNC)` y usar
la API unificada.

### Ajustes de transporte

El header expone:

```text
setQueuedTxEnabled()
queuedTxEnabled()
queuedTxActive()
setBulkRxEnabled()
bulkRxEnabled()
setEarlyServerDispatchEnabled()
earlyServerDispatchEnabled()
```

Son controles de transporte/qualification. No son necesarios para una
aplicación Modbus RTU normal y no deben cambiarse sin una razón específica.

### Helpers CRC

```text
setCrcLookupEnabled()
crcLookupEnabled()
crc16()
checkCRC()
appendCRC()
```

Son útiles para herramientas o protocolos manuales. Las operaciones Modbus de
alto nivel ya gestionan el CRC.

## Mejoras de estabilidad en Alpha13

Se refuerza la recepción y el tratamiento de errores de la UART RS-485.
La aplicación sigue usando `begin()`, `task()` y la familia de
operaciones Master/Slave sin configurar manualmente los pines del transceptor.

Con dos JWPLC Basic se verificó el intercambio real FC03 Master/Slave,
incluido el progreso de Modbus RTU mientras Ethernet TCP/UDP estaba activo.

**Consejo:** cuando el Master está en modo `ASYNC`, no vuelvas a iniciar
la siguiente consulta antes de revisar `master.done()` y liberar el resultado
con `master.clearResult()`. El cable desconectado puede generar timeouts
normales; el código de aplicación debe decidir cómo reaccionar.

## Precompilada (desde 2.1.0-alpha.18)

La librería viaja compilada (`precompiled=full`, `src/esp32/libJWPLC_ModbusRTU.a`) para que el sketch compile más rápido.
Para tu programa no cambia nada: se usa igual. Lo único fijo es lo que se define en el `.h` con `#ifndef`
(`JWPLC_MODBUS_RTU_DEFAULT_BAUD`, `_DEFAULT_CONFIG`, `_DEFAULT_SLAVE_ID` y `_MAX_FRAME`): se compiló con los valores por defecto y no se debe cambiar con `#define` en el sketch ni con
banderas de compilación, porque el `.h` y el `.a` quedarían distintos. Los valores de uso (velocidad,
formato, número de esclavo) se pasan en `begin()` como siempre.

## Compatibilidad

`poll()` se mantiene como alias de `task()`.

Las familias `request...()` y `...Sync()` se conservan para código
existente y usos explícitos.

Para código nuevo, el camino recomendado es:

```text
begin(...)
motor(ASYNC)
task()
read...()/write...()
masterDone()
masterSucceeded()
clearMasterResult()
```

## Arquitectura

Desde 1.1.0, `JWPLC_ModbusRTU` es una instancia preconfigurada de
[`JW_ModbusRTU`](https://github.com/JW-Control/JW_ModbusRTU) sobre
`JWPLC_RS485`. La API pública no cambia.

`JW_ModbusRTU` contiene el mismo motor y permite crear otros buses Modbus
(una instancia por `JW_RS485`), también en placas ESP32 genéricas.
`JWPLC_ModbusRTU.engine()` devuelve la instancia `JW_ModbusRTU` interna.

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_ModbusRTU 1.1.0
JW_ModbusRTU 0.1.1
```
