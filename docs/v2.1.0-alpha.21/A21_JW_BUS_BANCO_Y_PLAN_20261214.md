# A21 — JW-Bus: banco RTU vs JW-Bus v0 y plan de integración (14/12/2026)

Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/jw-bus` (platform), salida de
`v2.1.0-alpha.21/JWPLC-Sim/feature/upstream-4.4.1` (`53e8b7cd`). El editor todavía no cambia.

## 1. Resumen

JW-Bus es un bus propio de JW Control para los módulos de expansión, inspirado en Modbus RTU. El jefe entregó el
10/12 un **banco de medición** (carpeta `OpenPlc/Bus_JW`, ahora versionado en `tools/alpha21/jw_bus/`). El banco
mide, a 500 kbps y con el mismo cable y transceptores, cuánto tarda un ciclo de E/S de 8 módulos con Modbus RTU y
con JW-Bus v0. Sirve para decidir si conviene reemplazar el Remote I/O v2 (Modbus) de las expansiones.

```text
A21_JWB0_BANCO_COMPILA=PASS            # 6 variantes x 2 cores, sin errores ni avisos [ejecutado]
A21_JWB1_BANCO_500K_EN_PLACA=PENDING   # 6 corridas de 300 s del README
A21_JWB2_ROBUSTEZ=PENDING
A21_JWB3_DECISION_DEL_JEFE=PENDING
```

En alpha.13 regía `DO_NOT_IMPLEMENT_JW_BUSIO_YET`. Este banco es el paso previo para levantarla o no.

## 2. JW-Bus v0 en una página

Trama: `A5 | tipo | addr | len | payload | CRC16` (CRC Modbus, byte bajo primero; 6 bytes de sobrecarga).

| Tipo | addr | Payload | Uso |
|---|---|---|---|
| `0x10` OUT | 0 (broadcast) | `seq` + salidas de todos los slots en orden | Instante común: los módulos aplican salidas y congelan entradas |
| `0x20` POLL | slot | — | El maestro pide la respuesta de un slot |
| `0x21` IN | slot | `seq`, estado (bit0 = recibió OUT de este ciclo), entradas | Respuesta del módulo |

Modos:
- **POLL:** OUT y luego POLL/IN slot por slot.
- **CHAIN:** OUT y luego cada slot responde al oír la respuesta del anterior, sin POLL. Si un slot no responde en
  1,5 ms, el maestro lo consulta a mano y la cadena sigue.

De dónde sale la ganancia: una sola trama para todas las salidas, tramas más cortas que las de Modbus y, en CHAIN,
ninguna trama de consulta.

## 3. Dónde estamos con Modbus RTU (punto de comparación)

| Frente | Velocidad | Estado |
|---|---|---|
| Librería `JWPLC_ModbusRTU`, perfil FAST de Alpha14 (ASYNC, gap 100 µs, QUEUED, BULK, FIFO 9/8) | 500 kbps | R3 EXP-MIX 2-2-2-2: **5,160 ms** por ciclo, 300 s limpio (`docs/v2.1.0-alpha.14/A14_FINAL_RTU_EXPMIX_RESULT_20261002.md`) |
| Backplane de OpenPLC (Remote I/O v2, `JWPLC_Expansion`) | **9600–115200** | En uso. El HAL corta la compilación con otro baudrate (`static_assert` en `vpp/hal/jwplcbasic.cpp`) [visto] |
| Sensores de terceros: módulos `modbus-rtu-*`, Remote Devices de upstream, bloques `JW_MB_READ/WRITE` | La del Backplane | S1–S2 y U1–U3 PASS_PHYSICAL; VPP 2.1.0-alpha.21 firmado |

Tres hechos que condicionan la integración [visto en el HAL]:

1. Serial2 es **un solo UART** con un solo baudrate y formato. Lo atiende `jwplcServiceRemoteRtu()`, que reparte
   turnos entre el Remote I/O, los genéricos de S1, los Remote Devices de U2 y los bloques de U3 (decisión E5).
2. Los sensores de terceros van a la velocidad que ellos soportan, casi siempre 9600–19200. Hoy todo el bus baja a
   esa velocidad.
3. En OpenPLC el bus de expansiones nunca pasó de 115200. Los 500 kbps de Alpha14 se midieron con la librería sola,
   no desde un programa de OpenPLC.

Consecuencia: JW-Bus **no reemplaza** lo hecho para sensores, que seguirá en Modbus. Solo tiene sentido para
nuestros propios módulos de expansión, y en la práctica pide un segmento a alta velocidad separado de los sensores
(ver D1).

## 4. El banco

Carpetas (`tools/alpha21/jw_bus/`, copia idéntica en `OpenPlc/Bus_JW`):

```text
JWBusTest_Master/JWBusTest_Master.ino + jwbus_test_common.h
JWBusTest_Slave/JWBusTest_Slave.ino   + jwbus_test_common.h   (copia idéntica)
README.md                                montaje, corridas y criterio de corrida limpia
```

Los originales del jefe quedaron en `OpenPlc/Bus_JW/_original_jefe_20261214/` (fuera del repo).

### 4.1 Cambios sobre el original (14/12)

1. **AO escribe 2 registros, no 4.** Alpha14 R3 usó FC10 de 2 registros. Con 4, la corrida RTU daba ~5,3 ms y el
   propio README la declaraba no comparable. La trama OUT de EXPMIX baja de 25 a 17 bytes.
2. **El maestro ya no pierde bytes entre respuestas.** `waitIn()` leía un lote, devolvía la primera trama válida y
   tiraba el resto. En CHAIN el inicio de la respuesta siguiente puede venir en ese lote, así que la cadena se
   recuperaba a mano (`recov` > 0) sin que el protocolo tuviera la culpa. Ahora lo que sobra queda para la llamada
   siguiente y se descarta solo al empezar un ciclo.
3. Archivos en carpetas de sketch: el `.h` llegó como `jwbus_test_common.h.txt`.

### 4.2 JWB0 · compilación [ejecutado]

`arduino-cli` del editor instalado, placa `jwplcbasic`, sin errores ni avisos en:

| Sketch | Variantes | Core `jwplc` 2.1.0-alpha.20 | Core `jwplc_local` (repo, alpha.21) |
|---|---|---|---|
| Maestro | RTU, POLL, CHAIN, CHAIN+DIDO | PASS (494–501 KB) | PASS (495–502 KB) |
| Esclavo | RTU, CHAIN con `MY_DEVICE=1` | PASS (494–498 KB) | PASS (494–499 KB) |

Las APIs que usa (`JWPLC_RS485.readAvailable/write/serial()`, `requestRead…/requestWrite…`, `masterDone`,
`setEarlyServerDispatchEnabled`, `setCoils/…`) existen en las dos versiones. `JWPLC_RS485.write()` espera hasta el
último bit (`flush()` en `JW_RS485::write`), como asume el banco [visto].

### 4.3 Esperado (cálculo, 20 µs por byte a 500 kbps 8N1)

| Perfil | RTU | JW-Bus POLL | JW-Bus CHAIN |
|---|---|---|---|
| EXPMIX 2DI+2DO+2AI+2AO | 5,0–5,2 ms (Alpha14: 5,160) | ~3,8 ms | ~2,6 ms |
| DIDO 8 × 8DI-8DO | ~9–10 ms | ~3,7 ms | ~2,4 ms |

### 4.4 JWB1 · corridas en placa (pendiente)

Montaje: 1 JWPLC Basic maestro + 2 o más esclavos (`MY_DEVICE` 0, 1…), bus A/B/GND como Alpha14, terminación en
los extremos y bias solo en el maestro. Las 6 corridas del README, 300 s cada una. Anotar aquí la línea `FINAL` del
maestro de cada una.

| # | Corrida | FINAL | Limpia |
|---|---|---|---|
| 1 | RTU · EXPMIX | | |
| 2 | JW-Bus POLL · EXPMIX | | |
| 3 | JW-Bus CHAIN · EXPMIX | | |
| 4 | RTU · DIDO | | |
| 5 | JW-Bus POLL · DIDO | | |
| 6 | JW-Bus CHAIN · DIDO | | |

Corrida limpia: `ok = cycles`, `timeouts = 0`, `verify = 0`, `seq = 0`, `crc = 0` y, en CHAIN, `recov = 0`. Si la 1
no da 5,0–5,2 ms, el banco no es comparable con Alpha14 y no se sigue.

### 4.5 JWB2 · robustez (propuesta)

- Desconectar un esclavo en marcha: en CHAIN, los slots siguientes deben seguir por la consulta a mano y el
  maestro debe contar el slot caído.
- Ruido o cable largo: `crc` y `gapResets` contados y sin cuelgues.
- La misma comparación a 115200, que es la velocidad real del Backplane hoy. Para eso hay que volver configurable
  `TEST_BAUD` y escalar `REPLY_TIMEOUT_US` y `CHAIN_SLOT_TIMEOUT_US` (a 115200, una respuesta AI de 16 bytes ya
  tarda ~1,4 ms).

## 5. Decisiones para el jefe

| # | Pregunta | Propuesta |
|---|---|---|
| JB-D1 | ¿JW-Bus comparte el cable con sensores Modbus? | No. Segmento propio para expansiones: un segundo RS-485 en la v3, o el actual dedicado a expansiones con los sensores en otro puerto. Compartir obliga a un solo baudrate y, en CHAIN, las tramas van sin pausas que un equipo Modbus entienda |
| JB-D2 | Direccionamiento y configuración | Mantener Modbus para descubrir y configurar (ID de fábrica 247, registros 224–236 del Remote I/O v2) y usar JW-Bus solo para el intercambio cíclico |
| JB-D3 | Watchdog y valores seguros | Reusar los del Remote I/O v2 (`JWX_HR_WATCHDOG`, `JWX_HR_SAFE_*`) y tomar el OUT broadcast como latido |
| JB-D4 | ¿POLL o CHAIN? | Decidir con JWB1–JWB2. CHAIN es más rápido, POLL más simple de diagnosticar |
| JB-D5 | 4 Mbps con THVD1426 (v3) | Banco aparte cuando haya placa v3; la v2 (MAX13487E) llega a ~500 kbps |

## 6. Plan si se aprueba (después de JWB3)

| Fase | Qué | Dónde |
|---|---|---|
| JWB4 | Esclavo JW-Bus en `JWPLC_Expansion`: Modbus para configurar, JW-Bus para el ciclo | platform, librería |
| JWB5 | Motor JW-Bus en el HAL: nuevo turno en `jwplcServiceRemoteRtu()` o puerto propio según JB-D1; VPP firmado con permiso | platform, `vpp/hal/jwplcbasic.cpp` |
| JWB6 | Backplane del editor: protocolo del bus (Modbus RTU / JW-Bus) y baudrates de 500 kbps; avisos si se mezclan sensores | editor, misma rama en los dos repos |
| JWB7 | Banco con un programa de OpenPLC y guía/manual | platform + editor |

El Backplane ya da lo que JW-Bus necesita para armar el OUT: los bytes de entrada y salida de cada slot
(`channelsByFormat`, bytes de configuración por slot).

## 7. Bitácora

### 14/12/2026 · revisión, correcciones y JWB0

- Revisión del banco contra las librerías del repo [visto]: todas las APIs existen.
- Correcciones 4.1 (1) y (2); README actualizado.
- JWB0 PASS: 12 compilaciones (6 variantes × 2 cores) sin errores ni avisos [ejecutado].
- Hallazgo: el Backplane de OpenPLC solo admite 9600–115200 y Serial2 se comparte con los sensores (§3). Lleva a
  JB-D1.
- Sin probar en placa [no verificado].
