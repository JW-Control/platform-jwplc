# A21 JWC17 — Servidor Modbus TCP en tarea propia (opcional) y pruebas de esfuerzo

Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/modbus-tcp-tarea`, creada desde `v2.1.0-alpha.21/JWPLC-Sim/feature/jw-bus`
(`f18f859e`). Pedido del propietario el 15/12 (noche), después de JWC16: «corroborar en el package si el W5500 en su
propia tarea no se cruza con los otros periféricos SPI y probarlo con pruebas de esfuerzo como en Alpha14».

```text
A21_JWC17_REVISION_SPI=PASS                 # [visto] en código, abajo
A21_JWC17_TAREA_TCP_IMPLEMENTADA=PASS       # compila para ESP32 en la nube (ejemplos 01-03, plantilla, banco)
A21_JWC17_PRUEBAS_ESFUERZO=PASS_PHYSICAL    # núcleo 1 prio 3: l 5 min 0 errores; con .a 969,8 req/s (sin tarea 1000)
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

- `beginTask(nucleo, prioridad)` (por defecto núcleo 1, prioridad 3 desde el lote 1; ver §6): solo después de `beginServer` (si no, `NOT_STARTED`); no se apaga sin reiniciar. Desde
  ahí `task()`/`poll()` y el gancho del core no hacen nada; el cuerpo de siempre (`serviceOnce()`) lo corre la tarea
  `jwplc_mbtcp`.
- Ritmo de la tarea: con tráfico en los últimos `JWPLC_MODBUS_TCP_TASK_HOT_WINDOW_MS` (20 ms) revisa el W5500 cada
  `JWPLC_MODBUS_TCP_TASK_HOT_POLL_US` con un `esp_timer` que la despierta (sin espera activa, el núcleo
  puede ir a la tarea ociosa); sin tráfico, cada `JWPLC_MODBUS_TCP_TASK_IDLE_POLL_US` (igual al anterior por
  defecto). El sondeo empezó en 200 µs (reposo 1 ms) y el 24/12/2026 pasó a 1500 µs en los dos casos tras el
  barrido 200–2000 µs con WiFi y JW-Bus: ~364 req/s, latencia media 2,7 ms y casi sin huecos de `loop()` > 20 ms
  (con 200 µs: ~600 req/s y ~226 huecos > 20 ms por minuto). No usa el pin INT del W5500: Alpha14 cerró INT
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
| b | tarea núcleo 0, prio 2 | igual | igual o mejor que a (resultado: falla, §6) |
| c | tarea núcleo 1, prio 3 | igual | comparar núcleo |
| d | sin tarea, loop() 30 ms ocupado cada 200 ms | FC03/125 cada 10 ms | máx ~30 ms (TCP espera a loop) |
| e | tarea núcleo 0, mismo loop pesado | igual | máx de pocos ms: TCP independiente de loop |
| j | tarea núcleo 1, prio 2 | FC03/125 a 1000 req/s | comparar espera SPI de FRAM/SD con c |
| f | tarea núcleo 1, coherencia **sin** candado | FC16+FC03 a 400 pares/s | desgarros > 0 (confirma el riesgo) |
| g | tarea núcleo 1, coherencia con `lockData()` | igual | 0 desgarros, 0 `data_lock_timeouts` |
| h | sin tarea, coherencia con `lockData()` | igual | 0 desgarros (control) |
| i | tarea núcleo 1, prio 3, mismo loop pesado que d | FC03/125 cada 10 ms | el «e» en el núcleo 1 |
| l | tarea (mejor núcleo), FC03/125 a 1000 req/s, 5 min (`JWB_LARGO_S=1800` = 30 min solo al cierre) | `JWB_PASOS=l` | 0 errores; criterio de cada iteración (propietario, 16/12) |

Lectura: `<etiqueta>.tcp.txt` (PC) y las líneas `JWC17 |` / `RUNTIME |` / `FINAL` del maestro. Pendiente para después
de estos pasos: desconexión del cable y reaceptación (A14_3_TCP_REACCEPT) y SD escribiendo con pantalla a pleno.

Pasos de cierre (16/12, mejor caso: tarea núcleo 1 prio 3, librería como `.a` con `JWB_LIBS_TCP`, 5 min por punto):
`s` servidor a 100/250/400/500/750/1000 req/s (`JWB_RITMOS`); `y` solo cliente cada 100/50/20/10/5 ms
(`JWB_CLI_PERIODOS`, como JWC16 pero con la librería de la rama); `x` servidor + cliente a la vez
(`-DJWB_FULL_CLIENTE=2`: la PC pide a 100 y 500 req/s y el JWPLC la sondea cada 10 ms). `y` y `x` necesitan `JWB_PC_IP`.

### Cómo correrlo en la PC de escritorio (PC-MASTER-RACE)

1. Si en `jw-bus` hay cambios sin commit (JWC16), primero se termina ese commit y su push; no hacer stash ni
   descartar nada.
2. `git fetch origin v2.1.0-alpha.21/JWPLC-Sim/feature/modbus-tcp-tarea` y `git checkout` de esa rama (sin fusionar
   `jw-bus`: eso se hace aparte).
3. Lote 1, desde la raíz del repo (maestro COM4, esclavo COM14):
   `JWB_MASTER_PORT=COM4 JWB_SLAVE_PORT=COM14 JWB_PASOS="a b d e" bash tools/alpha21/jw_bus/pc/jwb_jwc17.sh k`
   (hecho, más c). Lote 2: `JWB_PASOS="i j f g h"`.
   El script arma solo la copia en modo fuente de `JWPLC_ModbusTCP` del repo y la usa en todos los pasos; si la
   compilación falla contra el package alpha.20 instalado, parar y reportar el error.
4. Reportar por paso la línea de `<etiqueta>.tcp.txt` y las líneas `JWC17 |`, `RUNTIME |` y `FINAL` del maestro.
   Lotes siguientes, con OK del propietario: `JWB_PASOS="f g h"`, luego `"c"`, y `"l"` (30 min) solo si se pide.
5. Reglas del banco: lotes cortos (USB), los logs no van al repo, sin push sin pedido, no matar procesos ajenos, no
   tocar `main` ni `…/main`; si existe `Bus_JW/`, mantenerla igual a `tools/alpha21/jw_bus/` (sin `pc/`).

## 6. Resultados

PC de escritorio por cable, maestro COM4, esclavo COM14, package alpha.20 + `JWPLC_ModbusTCP` del repo desde fuente,
120 s por paso. Logs en la PC: `Bus_JW/resultados_20261215_jwc17_lote1` (no van al repo). Tabla comparativa con
todos los hitos y Alpha14: Claude Doc «JW-Bus y Modbus TCP: comparativa con Alpha14».

| Paso | Configuración | TCP req/s | prom / p95 / p99 / máx (ms) | Errores | JW-Bus | Notas |
|---|---|---|---|---|---|---|
| a | sin tarea | 876,1 | 1,14 / 1,69 / 5,2 / 76 | 0 | 1,314 ms, 0 err | FRAM máx 4,9 ms, SD 0,12, sonda SPI 0,17 |
| b | tarea núcleo 0, prio 2 | 9,8 | ~85 / — / — / 108 | 1 timeout | — | **FALLA**: watchdog IDLE0 reinicia a ~20 s |
| d | sin tarea, loop 30 ms/200 ms, 100 req/s | 100 | 3,0 / 14,7 / 29,9 / 65 | 0 | 0 err | TCP espera a loop() (600 bloqueos) |
| e | tarea núcleo 0, loop pesado | ~10 | ~90–113 | reinicio | — | **FALLA** igual que b |
| c | tarea núcleo 1, prio 3 | 922,4 | 1,08 / 1,30 / 4,3 / 23,6 | 0 | 1,316 ms, 0 err | FRAM máx 13,0 ms, SD 8,4, sonda SPI 8,4 (2 > 1 ms); 0 fallas |
| c (2.ª) | igual que c, repetición | 876,9 | 1,14 / 1,39 / 4,58 / 30,0 | 0 | 1,317 ms, 0 err | el +5 % de la 1.ª no se repite |
| i | tarea núcleo 1, loop pesado como d, 100 req/s | 100 | 1,39 / 1,74 / 4,29 / 25,2 | 0 | 1,320 ms, 0 err | **TCP independiente de loop()** (d: p99 29,9) |
| f | tarea núcleo 1, coherencia sin candado, 400 pares/s | 400 | 0,75 / — / 3,64 / 33,1 | 0 | 0 err | 16962 desgarros vistos por la PC, 17980 por el PLC |
| g | tarea núcleo 1, coherencia con lockData() | 400 | 0,79 / — / 3,61 / 24,0 | 0 | 0 err | 0 desgarros, 0 data_lock_timeouts |
| h | sin tarea, coherencia con lockData() | 400 | 0,81 / — / 5,03 / 86,1 | 0 | 0 err | 0 desgarros (control) |
| l | tarea núcleo 1 prio 3, 1000 req/s, **5 min** | 864,8 | 1,15 / 1,38 / 4,76 / 30,6 | 0 (263771 ok) | 227165 ciclos, 1,317 ms, 0 err | FRAM 1190 ciclos 0 fallas (máx 16,2 ms), SD 300/0 (máx 9,2), 60/60 verif. |
| j | tarea núcleo 1 **prio 2**, 1000 req/s (lote 2, fddcba6) | 887,0 | 1,12 / 1,52 / 4,48 / 10,9 | 0 | 1,317 ms, 0 err | FRAM máx 9,8 ms; sonda SPI 7,5 ms (4 > 1 ms) |
| i (2.ª) | igual que i, librería fddcba6 | 100 | 1,33 / 1,77 / 4,09 / 16,8 | 0 | 1,320 ms, 0 err | confirma i |
| f (2.ª) | igual que f | 400 | 0,80 / — / 4,24 / 35,3 | 0 | 0 err | 17204 desgarros (PC), 17780 (PLC) |
| g (2.ª) | igual que g | 400 | 1,13 / — / 10,2 / 29,9 | 0 | 0 err | 0 desgarros, 0 data_lock_timeouts |
| h (2.ª) | igual que h | 400 | 1,01 / — / 10,0 / 202,8 | 0 | 0 err | 0 desgarros; pico de 203 ms sin explicar (FRAM 4,6 ms, SPI 0,13) |

Lote 3 (16/12 noche, mismos equipos; logs `Bus_JW/resultados_20261216_jwc17_lote2`, no van al repo). Filas «.a»: copia
local de `JWPLC_ModbusTCP` de esta rama precompilada (`libs_tcp_tarea_a_local`, `JWB_LIBS_TCP`), solo para la prueba;
el `.a` no se sube (se regenera al cierre).

| Paso | Configuración | TCP req/s | prom / p95 / p99 / máx (ms) | Errores | JW-Bus | Notas |
|---|---|---|---|---|---|---|
| c (3.ª) | tarea núcleo 1 prio 3, fuente | 849,9 | dentro de 1,08–1,17 / 1,30–2,04 / 4,3–4,8 / 24–30 | 0 | 0 err | las tres c: 922, 877, 850 |
| j (2.ª) | tarea núcleo 1 prio 2, fuente | 739,3 | 1,35 / 2,51 / 6,74 / 28,4 | 0 | 0 err | j: 887 y 739 → irregular |
| h (3.ª) | sin tarea, coherencia con lockData() | 400 | 0,81 / — / 4,74 / 74 | 0 | 0 err | 0 desgarros; el pico de 203 ms no se repite |
| q | tarea núcleo 1 **prio 2**, loop pesado como d | 100 | 1,59 / 3,15 / 6,63 / 61,6 | 0 | 0 err | frente a i (prio 3): p99 4,1–4,3, máx 17–25 |
| l (2.ª) | tarea núcleo 1 prio 3, 5 min, fuente | 863,1 | 1,15 / 1,47 / 4,64 / 50,0 | 0 (263260 ok) | 0 err | FRAM máx 15,9 ms, SD 11,8; 0 fallas |
| l (3.ª) | igual, fuente | 811 | 1,23 / 2,12 / 4,9 / 115 | 0 | 0 err | la corrida se cortó al final (script editado mientras corría); datos completos |
| **l .a** | tarea núcleo 1 prio 3, 5 min, **.a local** | **969,8** | **1,03 / 1,17 / 4,47 / 22,0** | 0 (295801 ok) | 227103 ciclos, 1,317 ms, 0 err | 99,5 % de A14 R6; mejor p95 medido |
| **a .a** | sin tarea, 150 s, **.a local** | **1000,0** | **0,93 / 1,30 / 2,96 / 79,1** | 0 | 1,314 ms, 0 err | igual o mejor que A14 LR600 y R6 |

Lectura:
- **Núcleo 0 descartado** [inferido del log]: en el banco el JW-Bus corre ciclos seguidos en el núcleo 0 con
  prioridad 3 y solo descansa mientras espera respuestas; la tarea TCP ocupaba esos huecos y la tarea ociosa del núcleo
  0 se quedó sin CPU (`task_wdt: IDLE0 … CPU 0: jwbus`). Los valores por defecto pasan a núcleo 1, prioridad 3.
- **Núcleo 1 funciona**: +5 % frente a a (922 vs 876 req/s) y colas más cortas (p99 4,3 vs 5,2 ms; máx 23,6 vs 76).
  El costo: con TCP a 920 req/s y prioridad 3, FRAM, SD y la sonda esperan más el bus SPI (peor caso 13 ms), sin
  fallas. A ritmo de HMI debería bajar; el paso j (prioridad 2) lo compara.
- **Objetivo cumplido (i contra d)**: con un loop() que se queda 30 ms ocupado cada 200 ms, p95 14,7 → 1,7 ms, p99
  29,9 → 4,3 ms, máx 65 → 25 ms. A 1000 req/s el rendimiento es el mismo que sin tarea (922 y 877 en dos corridas, contra
  876); mejoran las colas.
- **Coherencia**: sin candado el riesgo es real (~17 mil valores a medias en 2 min, f); con `lockData()` desaparece (g:
  0). En modo tarea `lockData()` es obligatorio para valores de varios registros.
- **Costo**: con tarea la FRAM sube su peor caso de ~4–5 ms a 10–15 ms (24 ms con loop pesado) por la competencia en el
  SPI; 0 fallas (su espera máxima es 50 ms).
- **Prioridad 3 decidida** (lote 3): con prioridad 2 la tarea es irregular a 1000 req/s (j: 887 y 739) y con loop()
  pesado deja pasar sus picos (q: máx 61,6 ms contra 17–25 con prioridad 3). Queda el valor por defecto (núcleo 1, prio 3).
- **La brecha contra Alpha14 era el modo fuente** (lote 3): con un `.a` de esta rama, sin tarea da 1000 req/s (p95 1,30,
  p99 2,96) y con tarea 969,8 req/s en 5 min (p95 1,17, máx 22). Desde fuente, a la misma hora, l dio 811: la caída de
  las corridas desde fuente a lo largo de la noche (c 922 → 850, l 865 → 811) no aparece con el `.a`. Por qué el `.a`
  rinde más con el mismo -Os no está medido [inferido: ubicación en flash/caché al enlazar].
- **Con tarea frente a sin tarea (ambas .a)**: ~3 % menos throughput y p99 4,5 contra 3,0 ms; a cambio, máximo 22 contra
  79 ms e independencia de loop() (i/d). El costo en FRAM (hasta ~16 ms) y SD (hasta ~7–12 ms) no cambia con el `.a`;
  0 fallas.
- **Mejor versión** (16/12): `beginTask()` en núcleo 1, prioridad 3, librería precompilada, `lockData()` para valores de
  varios registros. Sin `beginTask()` el comportamiento es el de siempre (por defecto).
- **Abierto**: el pico de 203 ms del control h (no repetido, no viene del SPI); corrida de 30 min solo al cierre, con el
  `.a` regenerado.
- En la PC los pasos f y g se corrieron con los nombres locales `m` y `n` (núcleo 1) antes de bajar este cambio.

## 7. Benchmark de cierre del mejor caso (16/12 noche)

Mejor caso: `beginTask()` en núcleo 1, prioridad 3, `.a` local de esta rama (`JWB_LIBS_TCP`), runtime completo +
JW-Bus en tarea (núcleo 0). Pasos `s`, `y`, `x`, `m`, `g` y cierre `x` de 30 min de `pc/jwb_jwc17.sh`. Resumen y logs
en la PC: `Bus_JW/resultados_20261216_jwc17_barrido/RESUMEN_JWC17_CIERRE_NOCTURNO.txt`. Tabla viva: Claude Doc
«Benchmark JWPLC Basic v2.0: JW-Bus y Modbus TCP». En ninguna corrida hubo watchdog, reinicios, fallas de FRAM/SD/SPI
ni errores del JW-Bus (1,32 ms por ciclo en todas).

| Paso | Condición | TCP (prom / p95 / p99 / máx ms) | Errores |
|---|---|---|---|
| s100 | servidor 100 req/s | 100,0 · 1,43 / 2,80 / 8,46 / 30,0 | 0 |
| s250 | servidor 250 | 250,0 · 1,53 / 4,05 / 6,52 / 17,2 | 0 |
| s400 | servidor 400 | 400,0 · 1,29 / 2,93 / 5,47 / 18,2 | 0 |
| s500 | servidor 500 | 500,0 · 1,18 / 1,80 / 4,86 / 24,9 | 0 |
| s750 | servidor 750 | 750,0 · 1,01 / 1,18 / 4,21 / 11,1 | 0 |
| s1000 | servidor 1000 | 1000,0 · 0,98 / 1,14 / 1,77 / 8,7 | 0 (305000 ok) |
| y | cliente 100 / 50 / 20 / 10 / 5 ms | saltados 0 / 0 / 0 / 2 (0,007 %) / 65 (0,11 %); p99 6,7–7,7 | 0 |
| x100 | servidor 100 + cliente 10 ms | srv 1,66 / 4,44 / 10,1 / 28,0 · cli 0,42 % saltados, p99 14,3 | 0 |
| x500 | servidor 500 + cliente 10 ms | srv 1,40 / 3,76 / 6,58 / 18,0 · cli 2,4 % saltados, p99 20,2 | 0 |
| m | 4 HMI a 100 ms + SCADA a 10 ms | 139,9 req/s; HMI p99 5,8–8,7, SCADA p99 4,2; nadie > 1 s | 0 timeouts |
| g | coherencia con lockData(), 400 pares/s | 122001 pares, 0 desgarros, 0 data_lock_timeouts · 0,72 / — / 3,40 / 15,7 | 0 |
| **cierre** | **x500 + cliente 10 ms, 30 min** | **srv 902501 ok · 1,09 / 1,28 / 4,63 / 17,0 · cli 177076 ok, 1,6 % saltados, p99 19,2** | **0**; bus 1361967 ciclos 0 err |

Lectura:
- Servidor: 100 % del ritmo y 0 errores de 100 a 1000 req/s. A 1000 supera a Alpha14 (R6 97,4 %; LR600 p99 2,49 contra
  1,77) con el bus de campo ×8,6 más rápido. A 100–400 req/s el p95 (2,8–4,1 ms) queda peor que A14 (1,43): con poco
  tráfico la tarea deja el sondeo de 200 µs [inferido]; mejora opcional (ventana rápida).
- Cliente solo: limpio hasta 10 ms, usable a 5 ms. Con el servidor cargado el cliente (en loop(), prioridad 1) pierde
  0,4–2,4 % de turnos a 10 ms, sin errores.
- Cierre de 30 min: p95 igual que A14 LR600 con más carga integrada; FRAM peor 13,0 ms, SD 360/360 verificados.
- Ficha propuesta: servidor hasta 1000 req/s (FC03/125) con runtime completo; cliente cada 10 ms (20 ms si además atiende
  un SCADA a 500 req/s); varios HMI simultáneos.
- Pendiente: robustez manual (cable, esclavo, corte de energía); `.a` oficial al cierre del alpha y repetir el cierre;
  `pc/jwb_capture.py` cortaba a 360 s fijos (arreglado en la PC, sin commit).

```text
A21_JWC17_BENCHMARK_CIERRE=PASS_PHYSICAL     # .a local; repetir con el .a oficial al cierre
A21_JWC17_ROBUSTEZ=PENDING                   # con Jeykco en el banco
```

## 8. API final: motor, variables vinculadas y copia de trabajo (16/12 tarde)

```text
A21_JWC17_API_VINCULADAS=PASS_PHYSICAL (coherencia sin lockData)
A21_JWC17_CLIENTE_MOTOR=IMPLEMENTADO (compila; sin prueba física propia)
A21_JWC17_A_OFICIAL=757a402 (desde 55ced5e, ABI_COMPAT=PASS, sha 440e0a83…)
A21_JWC17_CIERRE_757A402=PASS_PHYSICAL
```

Decisión del propietario (tarjeta 16/12): vincular variables, como el `motor()` de RTU.

- `JWPLC_ModbusTCP.motor(ASYNC)` (por defecto): `beginServer()` arranca la tarea (núcleo 1, prio 3).
  `motor(SYNC)` antes de `beginServer()`: se atiende antes/después de `loop()`. Núcleo/prioridad a mano:
  `motor(SYNC)` + `beginServer()` + `beginTask(n, p)` (así lo usa el banco).
- `holding/input/coil/discrete(dirección, variable)` por tipo (`bool`, 8/16/32 bits, `float`) y para
  arreglos; `wordOrder(ABCD|CDAB)`; hasta 64 vinculaciones. Los arreglos `setHoldingRegisters()` siguen.
- Copia de trabajo: el servidor responde con tablas propias; se sincronizan con las del sketch al borde de
  `loop()` (gancho del core), como mucho cada `JWPLC_MODBUS_TCP_SYNC_PERIOD_US` (1 ms) salvo escritura del
  SCADA. Si SCADA y `loop()` escriben el mismo registro en la misma vuelta, gana el SCADA (solo en los que
  escribió). `lockData()` solo hace falta desde otra tarea del usuario.
- Cliente: `JWPLC_ModbusTCPClient.motor(ASYNC|SYNC)` y `readHoldingRegisters()`… unificadas, `…Sync()` y
  `request…()`, igual que `JWPLC_ModbusRTU`.
- Ejemplos: 01 y 04 con pestaña `MapaModbus.h` + `configurarModbus()`; 02 cliente en SYNC; 03 en ASYNC.

### Rendimiento: el 3 % perdido y la regla de layout

Coherencia sin `lockData()` (paso f, 400 pares/s, 5 min): 0 desgarros en fuente y en `.a` (antes ~17 mil).

A 1000 req/s el nuevo rendía ~3 % menos. Se descartó con pruebas A/B alternadas (3 min por corrida; entre
corridas sueltas hay ±2–4 % de ruido, así que solo cuentan los pares alternados):

| A/B a 1000 req/s | Oficial 350e501 | Nuevo |
|---|---|---|
| c7b853b casi sin sincronizar (4 pares) | 995,6 req/s, 0,99 ms | 967,6 req/s, 1,03 ms |
| 350e501 armado local vs c7b853b (3 pares) | 1000,0, 0,98 ms | 963,8, 1,03 ms |
| **55ced5e** (4 pares) | 1000,0, 0,98 ms, p99 2,35 | **1000,0, 0,96 ms, p99 1,62** |

Causa: el arreglo `_bindings` (768 B) estaba delante de `_rxBuffer`, `_txBuffer` y `_stats` y los sacaba del
offset corto de las cargas Xtensa (`l32i` ≤ 1020 B): cada pedido pagaba instrucciones de más
(`processFunction` 0xfb → 0xe7 bytes al moverlo). **Regla:** en clases del camino caliente (ModbusTCP, JW-Bus)
los arreglos grandes van al final y los miembros de cada petición al principio.

Pausas de `loop()` de ~31 ms (diagnóstico `JWB_GAP_DIAG` del banco, sin commit): ~20 ms son la línea PARCIAL
que el banco imprime por Serial cada 10 s; en uso real el peor caso (~20 ms) lo pone la pantalla (setValue de
6 campos), luego el tick del cliente esperando SPI y la FRAM (13,5 ms). No las causa la librería TCP.

### Cierre con el `.a` oficial 757a402 (PC-MASTER-RACE, 16/12 tarde)

| Paso | Resultado |
|---|---|
| Mixto 30 min (servidor 500 + cliente 10 ms) | servidor 902 501 ok, 0 err, 1,07 / 1,25 / 4,57 ms (prom/p95/p99), máx 516 ms en un único evento de red a t≈700 s; cliente 178 336 ok, 0,9 % saltados, p99 18,4 ms; JW-Bus 1 361 695 ciclos 0 err; FRAM/SD 0 fallas, SD 360/360; sin reinicios |
| s a 1000 req/s, 5 min | 1000,0 req/s, 0,97 / 1,17 / 1,64 / 8,9 ms, 0 err |
| f coherencia sin `lockData()`, 5 min | 0 desgarros (PC y 605 693 revisiones en firmware), máx 11,2 ms |

Frente al cierre con 350e501 («of»): mismo servidor, cliente mejor (0,9 % contra 1,6 % de turnos saltados).
