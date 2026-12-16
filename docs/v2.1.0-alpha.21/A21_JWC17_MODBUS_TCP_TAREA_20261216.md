# A21 JWC17 — Servidor Modbus TCP en tarea propia (opcional) y pruebas de esfuerzo

Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/modbus-tcp-tarea`, creada desde `v2.1.0-alpha.21/JWPLC-Sim/feature/jw-bus`
(`f18f859e`). Pedido del propietario el 15/12 (noche), después de JWC16: «corroborar en el package si el W5500 en su
propia tarea no se cruza con los otros periféricos SPI y probarlo con pruebas de esfuerzo como en Alpha14».

```text
A21_JWC17_REVISION_SPI=PASS                 # [visto] en código, abajo
A21_JWC17_TAREA_TCP_IMPLEMENTADA=PASS       # compila para ESP32 en la nube (ejemplos 01-03, plantilla, banco)
A21_JWC17_PRUEBAS_ESFUERZO=PENDING          # [no verificado] requiere la placa: pc/jwb_jwc17.sh
PRODUCT_DEFAULT_CHANGED=NO                  # sin beginTask() todo sigue igual que hoy
```

## 1. Por qué

En JWC16 (JWPLC como cliente) hubo un periodo saltado a 10 ms y jitter p99 ~3 ms: el servicio Modbus TCP corre en
`loopTask` (el core lo llama antes y después de cada `loop()`, `cores/jwcontrol/main.cpp`), así que cualquier pausa del
programa o de la tarea del sistema (en JWC16 una de 23,8 ms) la paga TCP. En su propia tarea el servidor respondería
aunque `loop()` tarde.

## 2. Revisión del bus SPI [visto]

- `cores/jwcontrol/peripherals/src/jwplc_spi_bus.cpp`: un mutex FreeRTOS (`xSemaphoreCreateMutex`, con herencia de
  prioridad) para todo el bus. Lo toman la TFT (`JWPLC_TFT`: por operación o por lote `beginBatch/endBatch`), la SD y
  la FRAM (callbacks en `JWPLC_GlobalPeripherals.cpp`, espera 50 ms) y el W5500.
- `libraries/JWPLC_Ethernet/src/JWPLC_W5500_SafeAccess.cpp`: sobre ese mutex, un ámbito del W5500 con dueño por tarea y
  reentrante (`enter/leave`, `BusScope`) y fichas de socket con época (un reinicio del chip invalida los handles).
  `EthernetClient`, `EthernetServer`, `EthernetUdp`, `socket.cpp`, `JWPLC_Ethernet` y `JWPLC_ModbusTCP` entran siempre
  por ahí y retienen el bus durante toda la operación de socket, no por byte. (El comentario de cabecera del archivo
  aún dice «prototipo no incluido»: está desactualizado, sí se usa.)
- El W5500 **ya se usa desde varias tareas**: `loopTask` (servidor y cliente Modbus TCP), `jwplcSystemTask`
  (`JWPLC_Ethernet.service()`: DHCP, enlace) y `jwplc_web` (núcleo 0). Es lo que funcionó en JWC12–JWC16.

Conclusión: una tarea TCP es un usuario más del mismo mecanismo; el bus no se cruza. Lo que cambia es otra cosa (§3).

## 3. Lo que sí cambia

1. **Tablas compartidas con el programa.** Hoy el servidor nunca corre en medio de `loop()`. En su tarea, un FC16
   podría entrar a mitad del scan y un FC03 leer medio valor de 32 bits. Se agrega un candado de tablas (§4).
2. **El cliente** (`JWPLC_ModbusTCPClient`, `done()`/`busy()` y búferes del usuario) sigue en `loop()`: no se mueve.
3. **Pantalla y SPI.** La TFT retiene el mutex durante un dibujo y el W5500 se rinde a los 20 ms (`acquireBus(20)`);
   una tarea TCP también tiene que esperar al bus. Por eso las pruebas van con el runtime completo (pantalla, FRAM, SD).

## 4. Qué se implementó (`JWPLC_ModbusTCP`, modo fuente en la rama)

```cpp
JWPLC_ModbusTCP.beginServer(1, 502);
JWPLC_ModbusTCP.beginTask();          // opcional: núcleo 0, prioridad 2 (JWPLC_MODBUS_TCP_TASK_CORE / _PRIORITY)
...
JWPLC_ModbusTCP.lockData();           // valor de varios registros (float, 32 bits) o varios bits de un byte de coils
holding[10] = alto; holding[11] = bajo;
JWPLC_ModbusTCP.unlockData();
```

- `beginTask(nucleo, prioridad)`: solo después de `beginServer` (si no, `NOT_STARTED`); no se apaga sin reiniciar. Desde
  ahí `task()`/`poll()` y el gancho del core no hacen nada; el cuerpo de siempre (`serviceOnce()`) lo corre la tarea
  `jwplc_mbtcp`.
- Ritmo de la tarea: con tráfico en los últimos `JWPLC_MODBUS_TCP_TASK_HOT_WINDOW_MS` (20 ms) revisa el W5500 cada
  `JWPLC_MODBUS_TCP_TASK_HOT_POLL_US` (200 µs) con un `esp_timer` que la despierta (sin espera activa, el núcleo
  puede ir a la tarea ociosa); sin tráfico, una vez por tick (1 ms). No usa el pin INT del W5500: Alpha14 cerró INT
  para la v2 (`A14_G3B_E1_INT_RSR_DRAIN_RESULT_20261002.md`, colas peores que el sondeo).
- Candado de tablas: mutex recursivo. En modo tarea el servidor lo toma para leer o escribir tablas; si el programa no
  lo suelta en `JWPLC_MODBUS_TCP_DATA_LOCK_TIMEOUT_MS` (100 ms) responde la excepción 0x06 (Server Device Busy) y suma
  `stats().dataLockTimeouts`. `getCoil/setCoil/getHoldingRegister/setHoldingRegister` lo toman solos. Sin modo tarea
  `lockData()` también funciona y el servidor no lo toma (igual que hoy).
- `printStatus()` muestra `Task: ON/OFF`. Nueva excepción `JWPLC_MODBUS_TCP_EX_SERVER_DEVICE_BUSY`.
- `library.properties`: se quitó `precompiled=full` (regla del alpha: librería que cambia, en modo fuente). El `.a` se
  regenera al cierre; ningún otro `.a` del package usa `JWPLC_ModbusTCP` (`nm`).

Compilado en la nube (`jwplc_local:esp32:jwplcbasic`, arduino-esp32 3.3.8): ejemplos `01.ModbusTCP_Server`,
`02.ModbusTCP_Client`, `03.ModbusTCP_Client_Espejo_IO`, `00.Plantilla_Proyecto_JWPLC`, `JWBusTest_TcpSolo`,
`JWBusTest_Slave` y `JWBusTest_Master` con y sin tarea, coherencia y loop pesado: sin errores ni avisos nuevos.
**No probado en placa ni en el Sim.**

## 5. Pruebas de esfuerzo (`pc/jwb_jwc17.sh <prefijo>`)

Caso real de JWC12–JWC16: maestro con runtime completo (pantalla, FRAM, SD, sonda SPI) + JW-Bus en tarea (núcleo 0,
prioridad 3) + 1 esclavo. `JWPLC_ModbusTCP` se compila desde el repo en **todos** los pasos (con y sin tarea), para
comparar limpio (desde fuente no es igual al `.a`, JWC14-B b2).

| Paso | Configuración | Cliente PC | Qué se espera |
|---|---|---|---|
| a | sin tarea | FC03/125 a 1000 req/s, 120 s | referencia (B4 d1: 951 req/s, 1,046 ms) |
| b | tarea núcleo 0, prio 2 | igual | igual o mejor que a, 0 errores, bus sin cambios |
| c | tarea núcleo 1, prio 3 | igual | comparar núcleo |
| d | sin tarea, loop() 30 ms ocupado cada 200 ms | FC03/125 cada 10 ms | máx ~30 ms (TCP espera a loop) |
| e | tarea núcleo 0, mismo loop pesado | igual | máx de pocos ms: TCP independiente de loop |
| f | tarea, coherencia **sin** candado | FC16+FC03 a 400 pares/s | desgarros > 0 (confirma el riesgo) |
| g | tarea, coherencia con `lockData()` | igual | 0 desgarros, 0 `data_lock_timeouts` |
| h | sin tarea, coherencia con `lockData()` | igual | 0 desgarros (control) |
| i | tarea núcleo 1, prio 3, mismo loop pesado que d | FC03/125 cada 10 ms | el «e» en el núcleo 1 |
| l | tarea (mejor núcleo), FC03/125 a 1000 req/s, 5 min (`JWB_LARGO_S=1800` = 30 min solo al cierre) | `JWB_PASOS=l` | 0 errores; criterio de cada iteración (propietario, 16/12) |

Lectura: `<etiqueta>.tcp.txt` (PC) y las líneas `JWC17 |` / `RUNTIME |` / `FINAL` del maestro. Pendiente para después
de estos pasos: desconexión del cable y reaceptación (A14_3_TCP_REACCEPT) y SD escribiendo con pantalla a pleno.

### Cómo correrlo en la PC de escritorio (PC-MASTER-RACE)

1. Si en `jw-bus` hay cambios sin commit (JWC16), primero se termina ese commit y su push; no hacer stash ni
   descartar nada.
2. `git fetch origin v2.1.0-alpha.21/JWPLC-Sim/feature/modbus-tcp-tarea` y `git checkout` de esa rama (sin fusionar
   `jw-bus`: eso se hace aparte).
3. Lote 1, desde la raíz del repo (maestro COM4, esclavo COM14):
   `JWB_MASTER_PORT=COM4 JWB_SLAVE_PORT=COM14 JWB_PASOS="a b d e" bash tools/alpha21/jw_bus/pc/jwb_jwc17.sh k`
   El script arma solo la copia en modo fuente de `JWPLC_ModbusTCP` del repo y la usa en todos los pasos; si la
   compilación falla contra el package alpha.20 instalado, parar y reportar el error.
4. Reportar por paso la línea de `<etiqueta>.tcp.txt` y las líneas `JWC17 |`, `RUNTIME |` y `FINAL` del maestro.
   Lotes siguientes, con OK del propietario: `JWB_PASOS="f g h"`, luego `"c"`, y `"l"` (30 min) solo si se pide.
5. Reglas del banco: lotes cortos (USB), los logs no van al repo, sin push sin pedido, no matar procesos ajenos, no
   tocar `main` ni `…/main`; si existe `Bus_JW/`, mantenerla igual a `tools/alpha21/jw_bus/` (sin `pc/`).

## 6. Resultados

Pendiente (se completa al correr `pc/jwb_jwc17.sh` en la PC de escritorio, maestro COM4, esclavo COM14).
