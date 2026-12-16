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
A21_JWB1_BANCO_500K_EN_PLACA=PASS_PHYSICAL # juego B con GND: CHAIN x2,13 / x4,56; EXPMIX limpio, DIDO con eventos sueltos [ejecutado]
A21_JWB2_ROBUSTEZ=IN_PROGRESS         # 15/12: 2 esclavos PASS_PHYSICAL (CHAIN x1,82 / x3,68); falta desconectar uno en marcha
A21_JWB3_DECISION_DEL_JEFE=PASS       # 15/12: JB-D1..D5 aprobadas; JB-D4 (CHAIN) confirmada por JWB2
A21_JWC_CARACTERIZACION=IN_PROGRESS   # el jefe pide caracterizar y mejorar JW-Bus antes de integrar (§6)
A21_JWC1_DESGLOSE=PASS_PHYSICAL       # 15/12: reaccion al OUT ~260 us, salto entre placas ~165 us, misma placa ~65 us (§6.1)
A21_JWC2_PICOS=PASS_PHYSICAL          # 15/12: no son las lineas PARCIAL; los maximos de 25-38 ms eran rescates en cascada
A21_JWC6_RESCATE_SIN_CASCADA=PASS_PHYSICAL # 15/12: 1 rescate por falla (antes ~4); max 8,3 ms sin fallas (antes 37,9)
A21_JWC3_TRAMA_IN_CORTA=PASS_PHYSICAL # 15/12: trama v1 (JWB_TRAMA=1) + JWC4: EXPMIX 1,475 ms (x3,96), DIDO 1,226 ms (x8,97); formato a aprobar (JB-D6)
A21_JWC4_ISR_PROPIA=PASS_PHYSICAL     # 15/12: esclavo por interrupcion propia: CHAIN EXPMIX 2,186 ms (x2,67), DIDO 1,977 ms (x5,56)
A21_JWC9_MAESTRO_ISR=PASS_PHYSICAL    # 15/12: maestro por interrupcion + JWC3/JWC4: EXPMIX 1,359 ms (x4,30), DIDO 1,116 ms (x9,85) (§6.2c)
A21_JWC10_TAREA_SISTEMA=PASS_PHYSICAL # 15/12: los picos son de jwplcSystemTask; sin ella, peor ciclo 1,504 ms en 90 s (§6.2d)
A21_JWC11_COMPARATIVO_ALPHA14=PASS_PHYSICAL # 16/12: montaje Alpha14 (1 esclavo, RTU desde fuente): A x4,55, B x4,09, AI/AO 8 x2,96, 16 modulos x4,22 (§6.2f)
A21_JWC12_FULL_RUNTIME=PASS_PHYSICAL  # 16/12: maestro con TCP+FRAM+SD+pantalla+SPI: lazo 1,525/2,379/2,369 ms (TCP 0/500/1000) vs RTU 7,501/12,433/12,342 (x4,9-x5,2); 0 errores JW-Bus (§6.2g)
A21_JWC13_TCP250_TAREA=PASS_PHYSICAL  # 16/12: bus en tarea propia en el nucleo 0: 1,319 ms max 1,41 con TCP 250 (Alpha14 7,569, x5,74); ritmo 10 ms y 2 ms con 0 saltados; nucleo 1 con prioridad deja sin CPU a loop() (§6.2h)
A21_JWC14_TCP_CABLE=PASS_PHYSICAL     # 15/12: PC por cable: TCP 752/795/679 req/s (u1/u2/u3) vs ~350 por Wi-Fi, latencia ~1,3 ms; confirmada en parte: quedan ~0,3 ms por pedido vs Alpha14 (974) (§6.2j)
A21_JWC14B_TCP_LOS_0_3_MS=PASS_PHYSICAL # 15/12: era la PC: desde PC-MASTER-RACE sin afinar u1 950,6 req/s 1,046 ms (98 % de R6); laptop afinada 852; solo TCP 875 (laptop 627) (§6.2j)
A21_JWC15_CAPACIDAD_TCP=PASS_PHYSICAL  # 15/12: techo del servidor ~1280 req/s FC03/125 con pipelining (1 en vuelo 958); varias conexiones no suman; HMI a 10-100 ms conviven; un cliente sin pausa con 2 en vuelo deja sin turno a los demas (handover 10 ms) (§6.2k)
A21_JWC16_CLIENTE_TCP=PASS_PHYSICAL    # 15/12: JWPLC como cliente FC03/125 con runtime completo: 10 ms 0 errores 1 saltado en 55 s, lat 1,8 ms; 5 ms 0 errores 0,05 % saltados (informativo); bus 0 errores (§6.2l)
A21_JWC5_BAUD_TOPE=PASS_PHYSICAL      # informativo: 1 Mbps EXPMIX 0,724 ms sin errores; DECISION: se queda en 500 kbps (ficha del MAX13487E) (§6.2e)
A21_JWC8_COEXISTENCIA_MODBUS=DEFERRED # 15/12: el jefe descarta que convivan en el mismo par; el puerto es Modbus RTU o JW-Bus (JB-D8, §6.4)
```

En alpha.13 regía `DO_NOT_IMPLEMENT_JW_BUSIO_YET`. Este banco es el paso previo para levantarla o no.

## 2. JW-Bus v0 en una página

Trama: `A5 | tipo | addr | len | payload | CRC16` (CRC Modbus, byte bajo primero; 6 bytes de sobrecarga).

| Tipo | addr | Payload | Uso |
|---|---|---|---|
| `0x10` OUT | 0 (broadcast) | `seq` + salidas de todos los slots en orden | Instante común: los módulos aplican salidas y congelan entradas |
| `0x20` POLL | slot | — (rescate de CHAIN: `seq`, desde el 15/12) | El maestro pide la respuesta de un slot |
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
4. **Corte por silencio del parser: 5 ms, no 200 µs** (`JWB_GAP_RESET_US`). El ESP32 entrega a veces los bytes al
   programa con más de 200 µs de retraso y el parser tiraba tramas buenas. Con 200 µs, POLL tenía ~70 % de ciclos
   malos; con 5 ms, ninguno (4.4). La trama ya se delimita por largo y CRC: el corte es solo una red de seguridad.
5. **CHAIN espera 3 ms antes de consultar a mano, no 1,5 ms** (`CHAIN_SLOT_TIMEOUT_US`). Con 1,5 ms, los picos de
   latencia del ESP32 disparaban la consulta mientras la respuesta ya salía. Chocaban en el bus y aparecían errores
   de CRC (corridas 3 y 6 sin GND).
6. Diagnóstico configurable: `JWB_RX_FIFO` (1), `JWB_TURNAROUND_US` (0) y `TEST_DURATION_S`.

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

### 4.4 JWB1 · corridas en placa (14/12) [ejecutado]

Montaje: 1 JWPLC Basic maestro (COM3) y **1 esclavo** (COM7, `MY_DEVICE=0`, `NUM_DEVICES=1`), 500 kbps 8N1.
Core `jwplc` 2.1.0-alpha.20 publicado: el código de `JWPLC_RS485`, `JW_RS485`, `JWPLC_ModbusRTU` y `JW_ModbusRTU` es
idéntico al de alpha.21. Subida y captura con `arduino-cli` desde la PC; 300 s por corrida.

Con un solo esclavo, CHAIN es el **mejor caso**: el esclavo responde los 8 slots seguidos y falta el tiempo que, con
varios módulos, cada uno tarda en reaccionar al anterior. RTU con un esclavo es igual que Alpha14 R3.

**Juego A · solo A/B, sin GND común.** Corridas 2, 3 y 6 con el corte de 5 ms; 3 y 6 todavía con la espera de
1,5 ms de CHAIN.

| # | Corrida | Promedio | p99 | Máx | Ciclos/s | Errores | vs RTU |
|---|---|---|---|---|---|---|---|
| 1 | RTU · EXPMIX | 5,689 ms | 6,62 ms | 13,9 ms | 175,8 | 0 en 52 271 | — |
| 2 | POLL · EXPMIX | 5,123 ms | 6,11 ms | 10,6 ms | 195,2 | 1 timeout en 57 978 | ×1,11 |
| 3 | CHAIN · EXPMIX | 2,687 ms | 3,43 ms | 25,1 ms | 372,2 | 486 recov, 42 CRC, 97 verify, 184 seq | ×2,12 |
| 4 | RTU · DIDO | 11,268 ms | 12,55 ms | 16,3 ms | 88,8 | 2 timeouts en 26 473 | — |
| 5 | POLL · DIDO | 4,661 ms | 5,49 ms | 10,0 ms | 214,5 | 1 timeout en 63 207 | ×2,42 |
| 6 | CHAIN · DIDO | 2,455 ms | 3,01 ms | 21,7 ms | 407,4 | 265 recov, 20 CRC, 83 verify, 126 seq | ×4,59 |

Espera de CHAIN (EXPMIX, 120 s, sin GND): 3 ms → 2,671 ms, **44 021/44 021 ciclos buenos, 0 CRC**, 1 recov;
5 ms → 2,667 ms, 3 verify y un pico de 37 ms. Queda 3 ms.

Diagnóstico de POLL con el banco original (EXPMIX, 30 s, sin GND):

| Ajuste | Ciclos buenos | Promedio |
|---|---|---|
| Original: FIFO 1, corte 200 µs | 503 / 1389 (en 10 s) | 7,156 ms |
| + pausa de cambio de dirección 100 / 50 / 20 µs | 49 % / 52 % / 34 % | 7,4–8,1 ms |
| FIFO 8, corte 200 µs | 5131 / 5635 | 5,278 ms |
| FIFO 1, corte 5 ms | **5723 / 5723** | **5,190 ms** |
| FIFO 8, corte 5 ms | 5614 / 5614 | 5,299 ms |

El transceptor no necesita pausa de cambio de dirección; lo que fallaba era el corte de 200 µs.

**Juego B · con GND común (oficial).** El usuario unió GND entre las placas a las 15:11. Banco con los ajustes 4 y
5; mismas 6 corridas, lanzadas a las 15:15 con `tools/alpha21/jw_bus/pc/jwb_lote.sh g`. Los logs quedan en
`OpenPlc/Bus_JW/resultados_20261214/` y las líneas `FINAL` en `RESUMEN_JUEGO_B_GND.txt` de esa carpeta.

| # | Corrida | Promedio | p99 | Máx | Ciclos/s | Errores | vs RTU |
|---|---|---|---|---|---|---|---|
| 1 | RTU · EXPMIX | 5,693 ms | 6,67 ms | 10,2 ms | 175,7 | 8 timeouts en 52 235 | — |
| 2 | POLL · EXPMIX | 5,098 ms | 6,08 ms | 10,8 ms | 196,2 | **0** en 58 276 | ×1,12 |
| 3 | CHAIN · EXPMIX | 2,675 ms | 3,38 ms | 6,9 ms | 373,8 | **0** en 109 910 (0 recov) | ×2,13 |
| 4 | RTU · DIDO | 11,211 ms | 12,49 ms | 20,1 ms | 89,2 | 10 timeouts, 1 verify en 26 601 | — |
| 5 | POLL · DIDO | 4,640 ms | 5,49 ms | 10,0 ms | 215,5 | 2 timeouts en 63 439 | ×2,42 |
| 6 | CHAIN · DIDO | 2,461 ms | 2,97 ms | 24,6 ms | 406,4 | 2 ciclos malos en 119 926 (10 recov, 0 CRC) | ×4,56 |

g3–g6 se repitieron a las 16:00–16:27, porque el primer lote se cortó al cerrar la sesión tras g2. Líneas `FINAL` en
`OpenPlc/Bus_JW/resultados_20261214/RESUMEN_JUEGO_B_GND.txt`.

EXPMIX sale limpio en POLL y CHAIN. En DIDO quedan eventos sueltos, siempre menos que RTU en el mismo montaje. En
CHAIN, cada rescate viene de un pico de latencia del ESP32 de más de 3 ms. El rescate cuenta además un `verify`, porque
el módulo ya había respondido y la segunda respuesta lleva el bit de «OUT recibido» en 0.

Corrida limpia: `ok = cycles`, `timeouts = 0`, `verify = 0`, `seq = 0`, `crc = 0` y, en CHAIN, `recov = 0`.

RTU da 5,689 ms y Alpha14 R3 dio 5,160 ms con el mismo perfil. El mínimo coincide (4,95 ms): lo que cambia son los
picos de latencia (p99 6,6 ms, máx 13,9 ms). Puede ser el core actual o las placas [inferido]. No afecta la
comparación, porque RTU y JW-Bus corrieron en el mismo montaje.

Contraprueba (16:30, con GND): `tools/modbus-tcp-benchmark/firmware/a14_final_rtu_expmix_*` en estas placas y con
el core 2.1.0-alpha.20, patrón `B` (2-2-2-2), 120 s: **5,699 ms/scan**, 21 059 scans y 0 errores (CRC, timeout,
verify, rejected), transacción máxima de 2624 µs. Log: `Bus_JW/resultados_20261214/a14_check_master.log`. El banco
coincide con Alpha14; los 5,160 ms de entonces no se repiten hoy. Queda por ver si es el core o las placas.

### 4.4.1 Lectura de los números

- **CHAIN es el modo que vale:** ×2,1 en EXPMIX y ×4,6 en DIDO. La ganancia sale de no tener consultas y de una
  sola trama para todas las salidas.
- **POLL gana poco en EXPMIX (×1,1).** Lo que manda no son los bytes sino la latencia del ESP32 en cada
  pregunta-respuesta: ~250 µs entre interrupción, driver, FreeRTOS y `loop()`. El cálculo (~3,8 ms) suponía ~55 µs.
  En DIDO gana ×2,4 porque RTU necesita 16 transacciones contra 8 de POLL.
- La misma latencia limita a CHAIN con varios esclavos: cada salto suma la reacción de un módulo. Hay que medirlo con
  2 esclavos antes de prometer ×2.
- Los picos de latencia (máx 10–25 ms con ciclos de 2,5–5 ms) aparecen con los dos protocolos. Para un bus de
  expansión con tiempo de ciclo garantizado, hay que encontrar su origen.

### 4.5 JWB2 · dos esclavos reales (15/12) [ejecutado]

Tercera placa en COM4 (`MY_DEVICE=1`); COM7 es el equipo 0 y COM3 el maestro. GND común, librerías `.a` del package
(igual que el juego B), 300 s por corrida. Logs en `Bus_JW/resultados_20261215_2esclavos/` (`d1..d6_*`,
`RESUMEN_JWB2_2ESCLAVOS.txt`).

Los slots se reparten **intercalados** (`slotDef`: equipo 0 → slots 1,3,5,7; equipo 1 → 2,4,6,8). En CHAIN el turno
cambia de placa en cada slot: **7 saltos por ciclo, los mismos que con 8 placas**. Por eso esta prueba ya mide el
costo de los saltos de un bus de 8 módulos.

| Corrida | Prom. | p95 | p99 | Máx | Ciclos | Errores | Con 1 esclavo (juego B) | vs RTU |
|---|---|---|---|---|---|---|---|---|
| d1 RTU EXPMIX | 5,838 ms | 6,68 | 6,97 | 11,0 | 50 950 | 34 timeouts | 5,693 ms | — |
| d2 POLL EXPMIX | 5,139 ms | 5,86 | 6,35 | 10,9 | 57 882 | 2 timeouts | 5,098 ms | ×1,14 |
| d3 CHAIN EXPMIX | **3,199 ms** | 3,80 | 4,04 | 13,1 | 92 106 | 1 verify, 2 rescates | 2,675 ms | **×1,82** |
| d4 RTU DIDO | 10,994 ms | 11,91 | 12,38 | 20,1 | 27 084 | 25 timeouts, 4 verify | 11,211 ms | — |
| d5 POLL DIDO | 4,739 ms | 5,22 | 5,59 | 10,9 | 62 345 | 3 timeouts | 4,640 ms | ×2,32 |
| d6 CHAIN DIDO | **2,986 ms** | 3,41 | 3,69 | 33,8 | 99 303 | 8 seq, 9 rescates, 1 CRC | 2,461 ms | **×3,68** |

Esclavos (CHAIN): COM7 envió 357 174 / 384 325 tramas y COM4 366 209 / 390 939, sin `gapResets` y con 1 error de CRC
en total. En RTU los esclavos no imprimen contadores (solo el aviso de arranque, antes de abrir el puerto): sus logs
salen vacíos.

Lectura:

- **CHAIN confirmado (JB-D4).** Los 7 saltos cuestan **+0,52 ms por ciclo en los dos perfiles**, ~75 µs por salto
  (3,199 − 2,675 y 2,986 − 2,461 ms). Es el extremo bajo de lo estimado (75–180 µs). Con 8 placas el ciclo debería
  quedar igual [inferido]: EXPMIX ~3,2 ms (×1,8) y DIDO ~3,0 ms (×3,7).
- RTU y POLL casi no cambian con 2 placas, como se esperaba: cada pregunta-respuesta ya era independiente.
- Con más placas suben los rescates: cada placa aporta sus propios picos de latencia. En DIDO hubo 9 rescates y un
  pico de 33,8 ms en 300 s.

### 4.6 Robustez (pendiente)

- Desconectar un esclavo en marcha: en CHAIN, los slots siguientes deben seguir por la consulta a mano y el
  maestro debe contar el slot caído.
- Ruido o cable largo: `crc` y `gapResets` contados y sin cuelgues.
- La misma comparación a 115200, que es la velocidad real del Backplane hoy. Para eso hay que volver configurable
  `TEST_BAUD` y escalar `REPLY_TIMEOUT_US` y `CHAIN_SLOT_TIMEOUT_US` (a 115200, una respuesta AI de 16 bytes ya
  tarda ~1,4 ms).

## 5. Decisiones del jefe (15/12/2026)

Aprobó las cinco propuestas del reporte (`A21_JW_BUS_REPORTE_JEFE_20261214.md` §10) tal como estaban:

| # | Pregunta | Decisión |
|---|---|---|
| JB-D1 | ¿JW-Bus comparte el cable con los sensores Modbus? | **No: segmento propio para expansiones.** En CHAIN las tramas van sin las pausas que necesita un equipo Modbus, y compartir obliga a un solo baudrate |
| JB-D2 | Direccionamiento y configuración | **Modbus para descubrir y configurar** (ID 247, registros 224–236 del Remote I/O v2); **JW-Bus solo para el ciclo** |
| JB-D3 | Watchdog y valores seguros | **Los del Remote I/O v2**; el OUT broadcast hace de latido |
| JB-D4 | ¿POLL o CHAIN? | **CHAIN, si se confirma con 2 esclavos** (JWB2). POLL no justifica un protocolo nuevo |
| JB-D5 | 4 Mbps con la v3 | **Medir aparte**, después de bajar la reacción por trama |

Aclaraciones del jefe (15/12, vía el usuario):

- **JB-D1:** Modbus RTU se queda para sensores y equipos de terceros; JW-Bus es solo para los módulos de expansión
  rápidos de JW Control.
- **Puerto:** el segundo RS-485 todavía no existe en hardware. El concepto se valida en el **único RS-485 de la placa
  actual (Serial2)**: en un proyecto, el puerto es JW-Bus o Modbus, no los dos. El segundo puerto llega con hardware
  nuevo y entonces el motor se muda sin cambiar el protocolo.
- **Orden:** primero caracterizar y mejorar JW-Bus en el banco (§6); la integración con OpenPLC (§7) va después.

Consecuencias:
- JWB2 confirmó JB-D4 (CHAIN) el 15/12 (§4.5).
- Bajar la reacción del ESP32 por trama pasa a ser trabajo propio: mejora CHAIN con varios módulos y es requisito de
  JB-D5.

## 6. Caracterización y mejoras de JW-Bus (antes de integrar)

Dónde se va el tiempo de un ciclo CHAIN con 2 placas [cálculo, 20 µs por byte]:

| Parte | EXPMIX | DIDO |
|---|---|---|
| OUT (cabecera 4 + seq + salidas + CRC) | 17 B = 0,34 ms | 15 B = 0,30 ms |
| 8 IN: datos | 18 B = 0,36 ms | 8 B = 0,16 ms |
| 8 IN: sobrecarga (A5, tipo, addr, len, seq, estado, CRC = 8 B por trama) | 64 B = **1,28 ms** | 64 B = **1,28 ms** |
| Resto: reacción al OUT, 7 saltos, cola del maestro entre ciclos | 1,22 ms | 1,25 ms |
| **Medido** | 3,199 ms | 2,986 ms |

Lo que más pesa es la sobrecarga de cada trama IN (40 % del ciclo) y la reacción del ESP32. Pruebas propuestas, de la
más barata a la más cara:

| Fase | Qué | Para qué | Ganancia estimada [inferido] |
|---|---|---|---|
| JWC1 | Desglose del ciclo: el maestro marca el tiempo de cada trama (reacción al OUT, cada salto, cola entre ciclos) e histograma de saltos | Saber dónde está cada µs antes de cambiar nada | — (información) |
| JWC2 | Picos: correr sin las líneas `PARCIAL` (Serial a 115200 bloquea ~10–20 ms) y ver si bajan el máximo y los rescates | Separar picos del banco de picos del ESP32 | Máx. y rescates |
| JWC3 | Trama IN corta: `A5 \| addr+estado \| datos \| CRC` (4 B de sobrecarga en vez de 8; largo implícito por slot; `seq` solo en el OUT) | Quitar bytes que no aportan | −0,64 ms (EXPMIX ~2,6 ms, ×2,3; DIDO ~2,3 ms, ×4,7) |
| JWC4 | Reacción por interrupción propia en el esclavo (UART en IRAM, sin el driver de Arduino/IDF) | Bajar la reacción (~260 µs) y los huecos entre tramas (~165 µs) | −0,8 a −1,2 ms (revisado con JWC1) |
| JWC5 | Velocidad tope con el transceptor actual (1 y 2 Mbps en banco, informativo) | Ver cuánto margen hay antes de la v3 (JB-D5) | Según resultado |
| JWC6 | Robustez (§4.6): desconectar un esclavo en marcha, ruido, cable largo | Tiempo de recuperación y conteo de fallas | — |

JWC3 cambia el formato de trama: se prueba en el banco como v1 y se lleva al jefe antes de adoptarlo. El MAX13487E
de la placa es un transceptor de 500 kbps según su ficha [no verificado contra el esquemático]: por eso JWC5 es
informativo.

### 6.1 JWC1, JWC2 y rescate sin cascada (15/12) [ejecutado]

Logs en `Bus_JW/resultados_20261215_jwc12/` (`c1..c5`, `e1..e2`) y `Bus_JW/resultados_20261215_cascada/` (`g1..g2`,
`h1..h4`). Scripts `pc/jwb_jwc12.sh` y `pc/jwb_cascada.sh`. Opciones nuevas del banco en su README.

**JWC1 · desglose (EXPMIX).** "Extra" = tiempo medido menos el de los bytes en el cable. Promedio / p50 / p99:

| Hueco | c1: 2 placas (CHAIN) | c2: 1 placa (CHAIN) | c3: 2 placas (POLL) |
|---|---|---|---|
| Envío del OUT en el maestro | 115 / 80 / 670 µs | 125 / 90 / 740 µs | 92 / 70 / 580 µs |
| Reacción al OUT (slot 1) | 256 / 190 / 920 µs | 262 / 210 / 1020 µs | 348 / 270 / 970 µs (con POLL) |
| Slots 2–8 | **salto entre placas: 134–178 / 100–150 / 700–1000 µs** | misma placa: 59–80 / 30–50 / 600–840 µs | consulta: 315–335 / 220–250 / 960–1140 µs |
| Envío en el esclavo (`write`+`flush`) | 65 / 50 / 490 µs | 64 / 40 / 490 µs | 60 / 50 / 470 µs |
| Ciclo medio | 3,489 ms | 2,830 ms | 5,655 ms |

- Cambiar de placa cuesta **~95 µs más** que seguir en la misma (c1 − c2 = 0,66 ms en 7 saltos). Dentro de una
  placa ya hay ~60 µs por trama: lo que tarda `write()`+`flush()` en el esclavo.
- La reacción al OUT (~260 µs) es el costo fijo más grande después de los bytes.
- Hay mucha variación (p99 de 0,6–1 ms en cada hueco). Los esclavos no se congelan (nunca más de 5 ms fuera de
  `loop()`), pero pierden ~440 µs en el 1 % de las vueltas [causa no aislada; sospecha: el driver de la UART
  interrumpe por cada byte de todo el tráfico].
- **El desglose cambia lo que mide:** sin él, CHAIN da 3,272 ms (e1) y POLL 4,965 ms (e2); con él, 3,489 y 5,655 ms.
  Unas pocas instrucciones en el camino del esclavo (o el cambio de ubicación del código en la flash, como con las
  librerías precompiladas, §8 del 15/12) mueven la reacción decenas de µs [inferido]. Es otro argumento para JWC4:
  el camino crítico en IRAM y sin driver.

**JWC2 · picos.** CHAIN DIDO 300 s con líneas `PARCIAL` (c4: 3,177 ms, 6 rescates) y sin ellas (c5: 3,238 ms, 6
rescates): igual. En las dos, el único ciclo de más de 8 ms fue **el primero tras el arranque** (31,6 y 25,2 ms), con
todos los slots desde el 3 o 4 rescatados uno por uno. Las impresiones no causan picos (el maestro ya excluía su
tiempo del ciclo).

**Rescate en cascada (parte de JWC6).** Causa [visto en código]: el maestro, al esperar el slot k, descartaba las IN
de los slots siguientes que ya llegaban; y un esclavo que perdía el OUT no volvía a la cadena al ser consultado a
mano. Una trama perdida obligaba a rescatar los slots restantes, ~3 ms cada uno. Arreglo:

1. El maestro guarda toda IN válida del ciclo, llegue cuando llegue, y consulta a mano solo un slot que falta tras
   3 ms de bus en silencio (el plazo se reinicia con cada IN de otro slot, para no hablar encima de la cadena).
2. El POLL de rescate lleva `seq`. Si no coincide con el del esclavo, ese esclavo perdió el OUT: toma el `seq`,
   responde con el estado "salidas no recibidas" y vuelve a la cadena con sus slots siguientes.
3. El estado de la IN se calcula por ciclo (`seq` del último OUT aplicado), no se borra al enviar: una IN reenviada
   por rescate ya no dice que las salidas no llegaron. [compilado; sin corrida en placa todavía]

Fallas simuladas en el equipo 1 cada 500 ciclos (CHAIN EXPMIX, 2 placas, 60 s):

| Caso | Rescates | Ciclo medio | Máx | Lectura |
|---|---|---|---|---|
| g1 · no recibe el OUT, antes | 148 (~4 por falla) | 3,312 ms | 26,1 ms | cascada |
| h1 · no recibe el OUT, después | **40 (~1,1 por falla)** | **3,249 ms** | **14,8 ms** | un rescate por falla |
| g2 · IN con CRC malo, antes | 44 | 3,308 ms | 35,2 ms | ya era 1 por falla (la cadena se detiene y sigue) |
| h2 · IN con CRC malo, después | 40 | 3,275 ms | 17,9 ms | igual, sin la cascada del arranque |

Sin fallas, con el arreglo:

| Corrida | Antes | Después |
|---|---|---|
| CHAIN EXPMIX 2 placas, 120 s | e1: 3,272 ms, máx 37,9 ms, 8 rescates | **h3: 3,240 ms, máx 8,3 ms, 2 rescates** |
| CHAIN DIDO 2 placas | d6 (300 s): 2,986 ms, máx 33,8 ms, 9 rescates | **h4 (120 s): 2,967 ms, máx 13,8 ms, 6 rescates** |

El arreglo no frena el caso normal y quita los máximos de 25–38 ms. Una trama perdida cuesta ahora ~3–4 ms (la
espera de 3 ms más el rescate). Bajar esa espera requiere primero bajar la variación de los huecos (JWC4).

### 6.2 JWC4 · esclavo por interrupción propia (15/12) [ejecutado]

`JWBusTest_Slave/jwbus_slave_isr.h`, activado con `-DJWB_ISR=1` (solo el esclavo). Configura la UART2 (pines 16/17
del RS-485) con `uart_param_config` y `uart_set_pin` sin instalar el driver, y registra una interrupción de nivel 3
con `esp_intr_alloc`. La interrupción salta con cada byte (`rxfifo_full_thr = 1`), lee el FIFO con `uart_ll_*`, arma
la trama y, si le toca, escribe la IN en el FIFO de TX en la misma interrupción. La interrupción, la cadena y el CRC
quedan en IRAM y los datos en DRAM [visto con `nm`]. `loop()` solo imprime contadores y la duración de la
interrupción. Misma lógica que el esclavo normal: CHAIN, POLL, rescate con `seq`, estado por ciclo y fallas
simuladas.

Resultados (`pc/jwb_jwc4.sh`, 2 esclavos, logs en `Bus_JW/resultados_20261215_jwc4/`):

| Corrida | Esclavo con `loop()` | Esclavo por interrupción | Mejora | vs RTU (2 placas) |
|---|---|---|---|---|
| CHAIN EXPMIX, 120 s | h3: 3,240 ms | **i1: 2,186 ms** (p99 2,75; máx 7,2; 52 783/52 783 buenos) | −1,05 ms | **×2,67** |
| CHAIN DIDO, 120 s | h4: 2,967 ms | **i2: 1,977 ms** (p99 2,48; máx 7,2; 59 899/59 900) | −0,99 ms | **×5,56** |
| POLL EXPMIX, 60 s | e2: 4,965 ms | i3: 4,061 ms | −0,90 ms | ×1,44 |
| CHAIN EXPMIX, falla sin OUT cada 500 | h1: 3,249 ms | i4: 2,193 ms (53 rescates, ~1 por falla) | −1,06 ms | — |

- La interrupción del esclavo dura 1,9 µs en promedio y 10–11 µs como máximo; ~5 % de la CPU del esclavo a 500 kbps.
  Sin desbordes del FIFO, sin falta de lugar en TX y sin errores de CRC en las 4 corridas.
- Con 2 placas, CHAIN ya es más rápido que el CHAIN de 1 placa con el esclavo anterior (2,675 ms).
- Desglose (i5, con `JWB_DESGLOSE`, 2,259 ms): los huecos entre placas bajan de ~165 µs a **0–20 µs** (p50 10–40 µs).
  La reacción al OUT medida en el maestro baja de ~260 a ~123 µs y es casi toda del maestro (su driver tarda en
  entregar la primera IN). El envío del OUT sigue con ~123 µs de extra, también del maestro.
- **El ciclo ya es casi todo cable:** EXPMIX tiene 1,98 ms de bytes y ~0,2–0,25 ms de costo del maestro. Lo que queda
  por ganar: menos bytes (JWC3, −0,64 ms), maestro por interrupción (~−0,2 ms) y más velocidad (JWC5).
- Los pocos máximos de 7–11 ms son un solo rescate (3 ms de silencio + consulta) o el ciclo de arranque.

### 6.2b JWC3 · trama v1 corta (15/12) [ejecutado]

Formato en `jwbus_test_common.h` (`JWB_TRAMA=1`; maestro y esclavo por interrupción). El primer byte es una dirección
Modbus reservada, así la trama sirve también para compartir el par con sensores (§6.4, JB-D6):

| Trama | v0 | v1 | Bytes de sobrecarga |
|---|---|---|---|
| OUT | `A5 10 00 len seq salidas CRC` | `F8 seq salidas CRC` | 7 → 4 (con seq) |
| IN | `A5 21 slot len seq estado entradas CRC` | `F9 slot+estado(bit7) entradas CRC` | 8 → 4 |
| POLL | `A5 20 slot len [seq] CRC` | `FA slot seq CRC` | 6–7 → 5 |

CRC16 Modbus sobre toda la trama. El largo no viaja: cada equipo lo saca de la tabla de slots (en el sistema real,
la configura Modbus según JB-D2). La IN ya no lleva `seq`: el bit de estado dice si llegaron las salidas de este
ciclo; el POLL de rescate sí lo lleva para detectar el OUT perdido.

Resultados (`pc/jwb_jwc3.sh`, 2 esclavos por interrupción, logs en `Bus_JW/resultados_20261215_jwc3/`):

| Corrida | v0 + JWC4 | **v1 + JWC4** | vs RTU (2 placas) |
|---|---|---|---|
| CHAIN EXPMIX, 120 s | i1: 2,186 ms | **k1: 1,475 ms** (p99 2,01; máx 5,0; 77 530/77 530 buenos) | **×3,96** |
| CHAIN DIDO, 120 s | i2: 1,977 ms | **k2: 1,226 ms** (p99 1,72; máx 7,2; 95 643/95 643) | **×8,97** |
| Falla sin OUT cada 500, 60 s | i4: 2,193 ms | k3: 1,481 ms; 77 fallas, 80 rescates, verify = 4 × 77 | — |
| IN con CRC malo cada 500, 60 s | — | k4: 1,482 ms; 77 CRC, 80 rescates, **verify 0, todos los ciclos buenos** | — |

- Ahorro medido: −0,71 ms (EXPMIX) y −0,75 ms (DIDO), algo más que lo calculado (−0,64 ms) porque el OUT también se
  acortó.
- k4 confirma en placa el estado por ciclo (§6.1, punto 3): la IN reenviada por rescate ya no marca `verify`.
- Desglose (k5, 1,605 ms con `JWB_DESGLOSE`): cable 1,28 ms; envío del OUT ~75 µs, primera IN ~120 µs y saltos
  0–45 µs (p50 10–30 µs). **El peor ciclo (5,6 ms) fue el maestro trabado ~5 ms en `write()`+`flush()` del OUT**:
  sin rescates, los picos que quedan son del maestro (driver de Arduino). Siguiente paso natural: maestro por
  interrupción, como el esclavo.

### 6.2c JWC9 · maestro por interrupción (15/12) [ejecutado]

`-DJWB_MASTER_ISR=1` (`JWBusTest_Master/jwbus_master_isr.h`): el maestro deja el driver de la UART2. Una interrupción
propia copia cada byte recibido, con su marca de tiempo, a un buffer circular en DRAM; el envío escribe la trama
directo en el FIFO de TX y espera el último bit en espera activa, sin el semáforo de `flush()`. El parser y la lógica
del ciclo siguen en `loop()`. Los esclavos no cambian (JWC4 + trama v1).

Resultados (`pc/jwb_maestro_isr.sh`, 2 esclavos, logs en `Bus_JW/resultados_20261215_maestro_isr/`):

| Corrida | Maestro con driver (k) | **Maestro por interrupción (m)** | vs RTU (2 placas) |
|---|---|---|---|
| CHAIN EXPMIX | k1: 1,475 ms (p99 2,01) | **m1: 1,359 ms** (p99 1,68; 120 s; ~735 ciclos/s) | **×4,30** |
| CHAIN DIDO | k2: 1,226 ms (p99 1,72) | **m2: 1,116 ms** (p99 1,47; 90 s; ~896 ciclos/s) | **×9,85** |
| Falla sin OUT cada 500, 60 s | k3: 1,481 ms | m3: 1,357 ms; 83 fallas, 84 rescates, verify = 4 × 83, máx 6,8 ms | — |
| Desglose, 60 s | k5: 1,605 ms | m4: 1,359 ms (el desglose ya casi no infla) | — |

- Interrupción del maestro: 1,3 µs de promedio, 0 desbordes del FIFO, 0 bytes perdidos en el buffer.
- Desglose m4 contra k5: extra del envío del OUT 75 → 13 µs (p50 70 → 10); reacción al OUT vista por el maestro
  120 → 15 µs; saltos p50 10–20 µs.
- En m1, m2 y m4, los rescates, el timeout y el CRC malo de m2 y los máximos (8–12 ms) cayeron todos en los primeros
  10 s, mientras arrancaban las placas (el primer OUT sale antes de que un esclavo escuche: `rxOut` = ciclos − 1).
  Desde ahí, todos los ciclos salieron buenos.
- **Picos que quedan, del lado del maestro:** la espera del envío llegó a 1,4–3,4 ms (un OUT dura ~0,3 ms) y algún
  salto aislado a 3–5 ms. El core arranca `jwplcSystemTask` (E/S, RTC, Ethernet y pantalla) en el mismo núcleo que
  `loop()` y con prioridad 2 contra 1 (`cores/jwcontrol/main.cpp`): cuando despierta, le quita la CPU al maestro
  (confirmado en JWC10, §6.2d). En la integración, el motor del bus irá en su propia tarea y esto define su prioridad y
  su núcleo.
- Corrección del banco tras m4: `waitSlot()` miraba el plazo antes de leer lo recibido, así que si la tarea se quedaba
  sin CPU más de 3 ms rescataba un slot cuya IN ya estaba en el buffer. Ahora lee una última vez antes de rendirse
  (vale para los dos maestros) [compilado; no medido en placa].

### 6.2d JWC10 · tarea del sistema JWPLC contra el maestro (15/12) [ejecutado]

`-DJWB_SISTEMA=1` activa el perfilador H3E0B del core (hook débil `jwplcH3E0BProfilerEnabled`) e imprime la duración de
cada parte de `jwplcSystemTask`; `-DJWB_SISTEMA=2` la baja a prioridad 0 (hook débil `getJWPLCSystemTaskPriority`):
con `loop()` en espera activa no vuelve a correr. Solo banco: sin esa tarea no hay E/S, RTC ni pantalla. Mismo
montaje que m1 (CHAIN EXPMIX, JWC9 + JWC3 + JWC4), 90 s cada una (`pc/jwb_jwc10.sh`, logs en
`Bus_JW/resultados_20261215_jwc10/`):

| | n1: tarea del sistema normal (perfilada) | **n2: tarea del sistema detenida** |
|---|---|---|
| Promedio | 1,382 ms | **1,363 ms** |
| p99 | 1,73 ms | **1,51 ms** |
| **Peor ciclo** | 6,6 ms | **1,504 ms** |
| Espera máx. del envío del OUT | 974 µs | **285 µs** (= OUT en el cable) |
| Ciclos buenos / rescates | 62 816 / 62 816, 0 | 62 936 / 62 936, 0 |

Lo que hace la tarea del sistema en n1 (perfilador; ~200 activaciones por segundo, 260 µs de promedio):

| Parte | Cada cuánto | Prom. | Máx. |
|---|---|---|---|
| E/S (TCA6424 por I2C) | 20 ms | 659 µs | 1,0 ms |
| RTC | 1 s | **2,46 ms** | 2,8 ms |
| Pantalla | ~10 ms | 94 µs | **5,6 ms** |
| Ethernet | 1 s | 153 µs | 0,9 ms |
| DataLog | cada activación | 19 µs | 0,4 ms |

- Sin la tarea del sistema el bus es determinista: los 62 936 ciclos quedaron entre 1,339 y 1,504 ms. Todos los
  picos que quedaban venían de ella: la E/S cada 20 ms, el RTC cada segundo y algún redibujo largo de la pantalla.
- El promedio casi no cambia (−0,02 ms): la tarea ocupa ~5 % del núcleo, pero se nota en p95/p99 y en el máximo.
- n1 confirma también el arreglo de `waitSlot()` (§6.2c): con paradas de hasta 5,6 ms, 0 rescates.
- **Para la integración (JWB5):** el motor del bus no puede ir en `loop()` debajo de `jwplcSystemTask`. Opciones:
  (a) tarea propia en el núcleo 0 (el del `loop1Task`), (b) tarea con prioridad mayor que la del sistema y que ceda
  entre ciclos, o (c) que el ciclo del bus avance por eventos dentro de la interrupción. Se decide al diseñar JWB5 y
  se mide con el mismo banco. Aparte: leer el RTC cuesta 2,5 ms por segundo, mucho para I2C; se anota para revisar.

### 6.2e JWC5 · 1 y 2 Mbps (15/12) [ejecutado, informativo; no se adopta]

`-DJWB_BAUD=<baudios>` en `jwbus_test_common.h` (por defecto 500000). Montaje de JWC9, tarea del sistema normal
(`pc/jwb_jwc5.sh`, logs en `Bus_JW/resultados_20261215_jwc5/`):

| Corrida | 500 kbps (JWC9) | 1 Mbps |
|---|---|---|
| CHAIN EXPMIX, 60 s | m1: 1,359 ms | **p1: 0,724 ms**; 78 192/78 192 buenos; 0 CRC malos en el maestro y en los esclavos; ~1 382 ciclos/s; máx 6,0 ms (tarea del sistema) |
| CHAIN DIDO | m2: 1,116 ms | p2 (cortada a los ~20 s): 0,604 ms; 31 759/31 759 buenos; 0 CRC malos |

- A 1 Mbps el ciclo baja casi a la mitad y en este banco (cables cortos, 3 placas) no hubo errores.
- **Decisión del jefe (15/12): no se le exige más al transceptor; JW-Bus se queda en 500 kbps**, como especifica la
  ficha del MAX13487E. p2 se cortó al recibir la decisión; 2 Mbps (p3 y p4) no se corrió.
- Más velocidad queda para hardware con un transceptor más rápido (JB-D5).

### 6.2f JWC11 · comparativo con Alpha14 y carga mayor (16/12) [ejecutado]

Montaje de Alpha14 R3 (`A14_FINAL_RTU_EXPMIX_*`, 02/10): **1 esclavo** que hace de los 8 módulos, RTU FAST desde
fuente (`JWB_LIBRARIES`), 500 kbps. Módulos como Alpha14: DI de 8 entradas (FC02, 8 bits), DO de 8 salidas (FC0F,
8 bits), **AI de 4 canales** (FC04, 4 registros) y **AO de 2 canales** (FC10, 2 registros). JW-Bus en su mejor
configuración (CHAIN, trama v1, maestro y esclavo por interrupción). Opciones nuevas del banco: `TEST_PROFILE=3`
(patrón A), `JWB_AI_CH`/`JWB_AO_CH` (1–8 canales) y `JWB_NUM_SLOTS` (8 o 16). Script `pc/jwb_alpha14.sh`, logs en
`Bus_JW/resultados_20261216_alpha14/` (`RESUMEN_COMPARATIVO_ALPHA14.txt`):

| Carga | Modbus RTU | JW-Bus | Mejora |
|---|---|---|---|
| Patrón A de Alpha14: 3DI+3DO+1AI+1AO (Alpha14: 5,008 ms) | 5,117 ms | **1,124 ms** | **×4,55** |
| Patrón B de Alpha14: 2DI+2DO+2AI+2AO (Alpha14: 5,160 ms) | 5,374 ms | **1,315 ms** | **×4,09** |
| Patrón B con AI y AO de 8 canales | 6,321 ms | **2,138 ms** | **×2,96** |
| 16 módulos (patrón B dos veces) | 10,668 ms | **2,526 ms** | **×4,22** |

- El banco reproduce Alpha14: RTU sale 2 % (A) y 4 % (B) por encima de sus cifras.
- Fiabilidad: JW-Bus 0 errores en 241 817 ciclos; RTU 21 timeouts en 60 512 (0,03 %).
- Ciclos por segundo: RTU 195 / 186 / 158 / 94; JW-Bus 890 / 761 / 468 / 396.
- **Costo por módulo** (de 8 a 16 módulos, patrón B): RTU 0,662 ms, JW-Bus 0,151 ms (×4,4). En q4, 64 bytes en el
  cable son 1,28 ms de 1,315 ms: JW-Bus ya es 97 % tiempo de bytes a 500 kbps.
- **Por qué baja a ×2,96 con módulos de 8 canales:** JW-Bus quita el costo de cada transacción, no el de los datos.
  Los 40 bytes extra cuestan +0,8 ms en el cable a cualquiera de los dos; RTU sube 0,95 ms y JW-Bus 0,82 ms.
- **Cuánto se le puede exigir** [inferido, extrapolación lineal del costo por módulo]: en los 5,37 ms que RTU tarda con
  8 módulos, JW-Bus atendería ~34 del patrón B; en un ciclo de 10 ms, ~65 (RTU ~15). Límites del formato actual: 127
  slots (trama v1) y 96 bytes de salidas por OUT (`JWB_MAX_PAYLOAD`, ampliable).

### 6.2g JWC12 · maestro con el runtime completo (16/12) [ejecutado]

Réplica de Alpha14 R4–R6 (`A14_FINAL_R4_R6_MATRIX_RESULT_20261002.md`): el maestro mueve el bus **y** todos los
periféricos a la vez. Montaje de JWC11 (1 esclavo, patrón B 2DI+2DO+2AI+2AO, AI de 4 y AO de 2 canales, 500 kbps),
120 s por corrida, Ethernet y SD conectados. Runtime nuevo del banco `JWB_FULL=1` (`jwbus_full_runtime.h`): servidor
Modbus TCP de 1000 registros, FRAM (escribe/lee/compara/restaura 32 bytes) cada 250 ms, SD (`JWPLCDataLog`) append
cada 1 s y verificación cada 5 s, pantalla (6 campos, dirty refresh) cada 100 ms y sonda del mutex SPI cada 100 ms; un
trabajo como máximo por vuelta del lazo. Con RTU el maestro atiende TCP mientras espera la respuesta, como en Alpha14.
Carga TCP desde la PC con `pc/jwb_tcp_carga.py` (FC03 de 125 registros, un pedido en vuelo, ritmo fijo: mismo diseño
que el cliente de Alpha14). Script `pc/jwb_jwc12.sh r` (usa `pc/jwb_full.sh`), logs en
`Bus_JW/resultados_20261216_jwc12/` (`RESUMEN_JWC12_FULL_RUNTIME.txt`):

| TCP pedido | Alpha14 RTU | RTU (mismo día) | **JW-Bus** | Mejora vs RTU | Mejora vs Alpha14 |
|---|---|---|---|---|---|
| 0 req/s | 6,236 ms | 7,501 ms | **1,525 ms** | ×4,92 | ×4,09 |
| 500 req/s | 8,889 ms | 12,433 ms | **2,379 ms** | ×5,23 | ×3,74 |
| 1000 req/s | 11,322 ms | 12,342 ms | **2,369 ms** | ×5,21 | ×4,78 |

(periodo real del lazo completo = bus + periféricos + TCP)

- **Fiabilidad:** JW-Bus 0 errores en 179 789 ciclos (crc, gapResets, rescates, ovf y txTimeout del maestro, crcErr y
  ovf del esclavo: todo 0). RTU: 62 / 15 / 25 timeouts. Periféricos: 0 fallas en las 6 corridas (FRAM ~470 ciclos,
  SD 24/24 verificaciones, pantalla ~1140–1196 actualizaciones, SPI sin fallas). TCP: 0 excepciones ni timeouts.
- **El ciclo del bus no se entera de TCP con JW-Bus:** promedio 1,351 → 1,364 ms (740 → 733 ciclos/s). Con RTU,
  7,24 → 11,76 ms (138 → 85 ciclos/s).
- **Techo TCP de ~350–380 req/s en los dos protocolos** (r4 356, r6 351, r3 380, r5 370), con latencia 2,6–2,8 ms por
  pedido (Alpha14: ~0,95 ms). No lo pone el bus. **Corrección del 16/12 (t1, §6.2i): lo pone el Wi-Fi de la PC del
  banco** (ping a la placa ~2 ms); la placa gasta ~1,0 ms por FC03/125 [inferido: JW-Bus (2,379 − 1,525) ms por vuelta
  / 0,85 pedidos por vuelta; RTU 4,93 ms / 4,73 ≈ 1,04 ms], como en Alpha14. Antes se atribuyó al servidor TCP del core.
- **Huecos del lazo de 18–31 ms** (`loop_gap_max`) en todas las corridas, con espera SPI de hasta 20 ms en r2
  (pantalla/SD reteniendo el mutex). El bus no pierde nada (solo se retrasa un ciclo), pero confirma lo de JWC10: al
  integrar, el motor del bus va en tarea o núcleo propio (JWB4–JWB7).

### 6.2h JWC13 · TCP 250 (contrato de Alpha14) y el bus en su propia tarea (16/12) [ejecutado]

El contrato final de Alpha14 (`A14_FINAL_TRIPLE_COEXISTENCE_CLOSURE_20261003.md`) es TCP 250 + RTU 800 (100 scans/s de
8 operaciones) + UDP 1 Mbps con el runtime completo, 600 s: RTU saltó 229 periodos (0,38 %). Aquí, con el montaje de
JWC12 (sin UDP: el banco no lo tiene), se probó TCP 250 y dónde corre el bus. Opciones nuevas del maestro:
`JWB_TAREA` (0 = `loop()`; 1 = tarea propia en el núcleo de `loop()`, prioridad 3; 2 = tarea propia en el núcleo 0) y
`JWB_PERIODO_MS` (ritmo fijo; cuenta los periodos saltados). En tarea, el bus duerme mientras espera y la interrupción
de la UART lo despierta (`jwmisr::waitData`). Script `pc/jwb_jwc13.sh s a|b`, logs en
`Bus_JW/resultados_20261216_jwc13/` (`RESUMEN_JWC13_TCP250_Y_TAREA_PROPIA.txt`):

| Corrida | Configuración | Periodo del bus | p99 / máx. | TCP logrado | Runtime |
|---|---|---|---|---|---|
| s1 | RTU en `loop()`, TCP 250 | 10,891 ms | 15,9 / 26,0 ms (28 timeouts) | 250 | sin fallas |
| s2 | JW-Bus en `loop()`, TCP 250 | 2,096 ms | 4,29 / 8,69 ms | 250 | sin fallas |
| s3 | JW-Bus, tarea en el núcleo 1, TCP 250 | 1,313 ms | 1,32 / 1,36 ms | **se cayó** | **sin CPU** (hueco de 25,7 s) |
| **s4** | **JW-Bus, tarea en el núcleo 0, TCP 250** | **1,319 ms** | **1,33 / 1,41 ms** | **250** | **sin fallas** |
| s5 | s4 a ritmo fijo de 10 ms, TCP 250 | 10,000 ms | 0 saltados de 12 002 | 250 | sin fallas |
| s6 | s4 a ritmo fijo de 2 ms, TCP 250 | 2,000 ms | 0 saltados de 60 000 | 250 | sin fallas |
| s7 | s4, TCP 500 | 1,318 ms | 1,33 / 1,41 ms | 358,8 | sin fallas |
| s8 | s4, TCP 1000 | 1,318 ms | 1,33 / 1,42 ms | 346,3 | sin fallas |
| s9 | s4 a ritmo fijo de 2 ms, TCP 1000 | 2,000 ms | 0 saltados de 60 006 | 347,4 | sin fallas |

- **El bus va en su propia tarea en el núcleo 0.** El ciclo baja de 2,096 a 1,319 ms y el peor de 8,7 a 1,41 ms: la
  tarea del sistema, la pantalla, la SD y TCP ya no lo frenan, y `loop()` se queda con el núcleo 1. Contra Alpha14:
  ×5,74 con TCP 250 (7,569 ms), ×6,74 con 500 y ×8,59 con 1000; contra RTU hoy con TCP 250, ×8,26. El core ya trae
  `loop1()` en el núcleo 0: es el lugar natural del motor al integrar (JWB4–JWB7).
- **En el mismo núcleo con más prioridad no sirve (s3):** el bus se despierta con cada byte (cada 20 µs) y `loop()` no
  avanza: un pedido TCP atendido, 0 ciclos de FRAM y SD.
- **A ritmo fijo es determinista:** 0 periodos saltados y arranques dentro de ±15 µs del tick, a 10 ms (el contrato de
  Alpha14, donde RTU saltaba 0,38 %) y a 2 ms (500 ciclos/s) incluso con TCP 1000.
- **TCP ya no toca al bus** (1,318 ms con 0, 500 o 1000 pedidos/s). El techo de ~350 pedidos/s y los ~2,9 ms por
  pedido son iguales con RTU, con JW-Bus en `loop()` y en tarea: no los pone el bus sino el Wi-Fi de la PC (§6.2i).
- 0 errores de JW-Bus en todas las corridas; runtime sin fallas salvo s3.

### 6.2i t1 · de dónde sale el techo de TCP (16/12) [ejecutado; confirmado en parte por cable, §6.2j]

En JWC12 y JWC13 TCP no pasó de ~350 req/s (~2,9 ms por pedido, un pedido en vuelo) con RTU, con JW-Bus en `loop()` y
en tarea; Alpha14 R6 llegaba a 974 req/s (~1,0 ms) con la **misma** librería `JWPLC_ModbusTCP`, el mismo cliente y los
mismos ajustes del W5500 (26 MHz, reúso de FIFO, caché DLEN y copia de 64 bytes, todos presentes en el paquete alpha.20).

- **t1, librerías desde fuente** (la configuración de s8 con `JWPLC_Ethernet`, `SPI` y `JWPLC_ModbusTCP` compiladas
  desde el código, como Alpha14; hoy el paquete las trae `precompiled=full`): 318,9 req/s y 3,13 ms por pedido, sin
  mejora sobre s8 (346,3 y 2,88). **Las precompiladas no son la causa.**
- **La red de la PC:** la laptop del banco llega a la placa por **Wi-Fi** (Intel AX211). `ping -n 30` a la placa: media
  2 ms (1 a 5 ms); el ping lo contesta el W5500 por hardware, así que es solo red. De los ~2,9 ms por pedido, ~2 ms
  son el Wi-Fi y ~0,9 ms la placa: con un pedido en vuelo, ~345 req/s, lo medido. Alpha14 cuadra con PC por cable.
- **Conclusión:** el techo de ~350 req/s es del Wi-Fi de la PC, no del bus ni de la placa. **Resultado de JWC14
  (§6.2j, 15/12):** por cable TCP sube a 680–795 req/s y la latencia baja a ~1,3 ms; confirmado en parte, porque
  quedan ~0,3 ms por pedido frente a Alpha14. Logs en `Bus_JW/resultados_20261216_tcp_fuente/` (`RESUMEN_T1_TECHO_TCP.txt`).
- Herramienta nueva: `pc/jwb_libs_fuente.sh <destino> <librería>...` arma las copias en modo fuente desde el paquete
  instalado (antes se armaban a mano en una carpeta temporal).

### 6.2j JWC14 · TCP con la PC por cable (15/12) [ejecutado]

Montaje de JWC13 (1 esclavo, patrón B, runtime completo, 120 s, TCP pedido 1000 req/s, FC03 de 125 registros, un
pedido en vuelo) con otra laptop que llega a la placa por **cable** (Realtek PCIe GbE a 1 Gbps, por el router,
Wi-Fi apagado; `Find-NetRoute` sale por Ethernet). `ping -n 30`: 0/0/0 ms, 0 % perdidos (por Wi-Fi: 1/2/5 ms).
Maestro COM3, esclavo COM6, paquete jwplc 2.1.0-alpha.20, RTU desde fuente. Script `pc/jwb_jwc14.sh u`, logs en
`Bus_JW/resultados_20261215_jwc14_cable/` (`RESUMEN_JWC14_TCP_CABLE.txt`):

| Corrida | Configuración | Alpha14 R6 | Por Wi-Fi | **Por cable** | Lat. prom / p95 / p99 | Periodo / bus |
|---|---|---|---|---|---|---|
| u1 | JW-Bus, tarea en el núcleo 0 | 974 req/s, ~1,0 ms | s8: 346,3 req/s, 2,88 ms | **752,3 req/s** | 1,322 / 1,767 / 4,744 ms | 1,318 ms; bus máx. 1,405 ms |
| u2 | u1 a ritmo fijo de 2 ms | — (ritmo 10 ms, 0,38 % saltados) | s9: 347,4 req/s | **795,0 req/s** | 1,253 / 1,626 / 4,740 ms | 2,000 ms, 0 saltados de 60 000 |
| u3 | RTU en `loop()` | 974 req/s, 11,322 ms por scan | r5: 370 req/s, 12,342 ms | **679,3 req/s** | 1,466 / 2,079 / 4,744 ms | 15,208 ms (8 timeouts RTU) |

- **El Wi-Fi ponía el techo de ~350 req/s:** por cable, con la misma placa y el mismo firmware, TCP sube ×2,17 (u1),
  ×2,29 (u2) y ×1,84 (u3) y la latencia baja de ~2,9 a ~1,3 ms.
- **Confirmado en parte:** no llega a los 900–1000 req/s de Alpha14 R6 (77 %, 82 % y 70 %). Quedan ~0,3 ms por pedido
  (toda la distribución corrida: p95 1,77 ms contra 1,45 ms en R6), igual con JW-Bus y con RTU: no lo pone el bus
  [inferido]. El firmware de R6 atiende TCP igual (el core, antes y después de cada `loop()`) y el cliente es el mismo
  diseño (`a14_p5rtu_tcp_budget_frontier.run_paced_fc03`). Candidatos (ver JWC14-B abajo; resultado: era la PC, JWC14-B4): la PC (plan de energía «Equilibrado»,
  moderación de interrupciones y Energy Efficient Ethernet activos; Alpha14 ya vio caer TCP de ~998 a ~817 req/s con
  la PC cargada, `A14_FINAL_HOST_IDLE_RECHECK_PREP_20261002.md`), el router o el paquete alpha.20.
- **El bus no se entera de TCP:** 1,314 ms en u1 (1,318 por Wi-Fi), 0 errores en las tres corridas, runtime sin fallas
  (FRAM, SD 24/24, SPI, pantalla). JW-Bus 1,318 ms contra RTU hoy 15,208 ms (×11,5) y Alpha14 11,322 ms (×8,59).
- Con RTU el scan por cable sale más largo que por Wi-Fi (15,2 contra 12,3 ms): atiende ~1,8 veces más pedidos TCP
  mientras espera al bus.

**JWC14-B · dónde están los ~0,3 ms (15/12) [ejecutado].** u1 de 60 s con la misma laptop por cable. Script
`pc/jwb_jwc14b.sh b` (b3 usa el sketch nuevo `JWBusTest_TcpSolo`: solo el servidor Modbus TCP, sin bus ni runtime, y
`pc/jwb_ip_serial.py` para leer su IP), logs en `Bus_JW/resultados_20261215_jwc14_b/` (`RESUMEN_JWC14_B_LOS_0_3_MS.txt`):

| Corrida | Cambio | TCP logrado | Lat. prom / p95 / p99 |
|---|---|---|---|
| u1 | referencia: plan «Equilibrado», moderación de interrupciones y EEE activos | 752,3 req/s | 1,322 / 1,767 / 4,744 ms |
| **b1** | PC: plan «Máximo rendimiento», enchufada, Realtek sin moderación de interrupciones ni EEE | **852,4 req/s** | **1,168** / 1,552 / 5,178 ms |
| b2 | b1 + `JWPLC_Ethernet`, `SPI` y `JWPLC_ModbusTCP` desde fuente | 719,9 req/s | 1,383 / 1,834 / 7,504 ms |
| b3 | b1 con firmware solo TCP (`loop()` vacío) | 627,4 req/s | 1,586 / 2,071 / 6,541 ms |

- **La PC pesa ~0,15 ms por pedido** (b1): la mitad de lo que faltaba. Para medir TCP, la PC va con «Máximo
  rendimiento» y sin moderación de interrupciones ni EEE en el adaptador.
- **TCP desde fuente no ayuda** (b2, igual que t1): descartado.
- **Solo TCP responde más lento que con todo el runtime** (b3), con la misma PC: apunta al planificador del servidor
  TCP del paquete alpha.20 (`JWPLC_ModbusTCP.cpp`: modo INT/sondeo con estados de carga y huecos de 1,6–1,8 ms), que
  atiende peor con `loop()` vacío [inferido]. Desde la PC de Alpha14 la diferencia
  casi desaparece (JWC14-B4, abajo): los ~0,15 ms que quedaban eran de la laptop.
- Bus 1,315 ms con 0 errores y runtime sin fallas en b1 y b2; 0 timeouts TCP en las tres.

**JWC14-B4 · desde la PC de Alpha14 (15/12) [ejecutado].** La misma prueba (`pc/jwb_jwc14b.sh d`, sin d2) desde
PC-MASTER-RACE, **tal como está** (como se midió Alpha14): Realtek 2.5GbE a 1 Gbps, plan «Equilibrado», moderación de
interrupciones activa, EEE desactivado; `ping -n 30` 0/0/0 ms; `Find-NetRoute` por Ethernet. Maestro COM4, esclavo
COM14, misma placa (192.168.0.159) y paquete alpha.20. Logs en `Bus_JW/resultados_20261215_jwc14_b4_escritorio/`
(`RESUMEN_JWC14_B4_ESCRITORIO.txt`):

| Corrida | Alpha14 R6 | Laptop (cable) | **PC-MASTER-RACE (tal cual)** | Lat. prom / p95 / p99 |
|---|---|---|---|---|
| u1 / d1 (runtime completo, 60 s) | 974 req/s, 1,02 ms | u1 752; b1 afinada 852 req/s, 1,168 ms | **950,6 req/s** | 1,046 / 1,413 / 2,657 ms |
| solo TCP / d3 (65 s) | ~998–1142 req/s | b3 627 req/s, 1,586 ms | **875,1 req/s** | 1,136 / 1,556 / 1,760 ms |

- **Los ~0,15 ms eran de la PC (la laptop), no de la placa ni del paquete:** con la misma placa y firmware, desde
  esta PC sin afinar d1 llega al 98 % de R6 (faltan ~0,03 ms por pedido). No hizo falta repetir con «Máximo
  rendimiento». Para medir TCP del banco se usa esta PC (o una por cable equivalente).
- Bus 1,314 ms (máx. 1,383), 0 errores; runtime sin fallas (FRAM 240/0, SD 12/12, SPI 591/0); 0 timeouts TCP.
- Solo TCP sigue más lento que con el runtime (875 contra 951, +0,09 ms), el patrón de b3 pero mucho menor y por
  debajo de Alpha14 solo TCP: planificador del servidor con `loop()` vacío [inferido]. No afecta al caso real.
- Con 1 pedido en vuelo y 1000 req/s pedidos, el techo de la prueba es 1000: lo logrado ≈ 1/latencia. La capacidad
  real del servidor (varios pedidos en vuelo, varias conexiones) se mide aparte (JWC15).
- En esta PC el arduino-cli del editor tenía alpha.19: se instaló `jwplc:esp32@2.1.0-alpha.20` desde
  `JWPLC/package_jwplc_index_dev.json` (no está en el índice de `main`).

### 6.2k JWC15 · capacidad real del servidor Modbus TCP (15/12) [ejecutado]

Caso real: runtime completo + JW-Bus en tarea en el núcleo 0 (montaje de JWC14-B4, PC-MASTER-RACE tal cual, maestro
COM4, esclavo COM14, alpha.20, W5500 a 26 MHz sin tocar), 240 s de medición. Cliente nuevo `pc/jwb_tcp_capacidad.py`:
FC03 de 125 registros, **sin ritmo fijo** (techo), escalones `CxN` (C conexiones al puerto 502, N pedidos en vuelo
por conexión, pipelining) y `Cx1@MS` (cada conexión un pedido cada MS ms, como un HMI o SCADA); una conexión sin
respuesta en 2 s se marca «sin turno». Script `pc/jwb_jwc15.sh <prefijo>` (escalones por `JWB_ESCALONES`).

**Por qué no son equivalentes varios pedidos y varias conexiones [visto]:** `JWPLC_ModbusTCP` atiende un socket a la
vez y solo cede a otro tras `JWPLC_MODBUS_TCP_HANDOVER_IDLE_MS` (10 ms) sin tramas del activo. Cada conexión es un
socket del W5500 (8 en total); todas van al mismo puerto 502.

**a) Techo, escalones de 30 s** (`jwb_jwc15.sh c`, logs en `Bus_JW/resultados_20261215_jwc15_capacidad_tcp/`,
`RESUMEN_JWC15_CAPACIDAD_TCP.txt`):

| Escalón | Total | Por conexión | Lat. prom / p95 / p99 / máx | Errores |
|---|---|---|---|---|
| 1 conexión, 1 en vuelo | 957,5 req/s | — | 1,04 / 1,41 / 4,13 / 13,1 ms | 0 |
| 1 conexión, 2 en vuelo | 1229,5 | — | 1,62 / 2,08 / 5,80 / 14,4 ms | 0 |
| 1 conexión, 4 en vuelo | 1267,5 | — | 3,15 / 4,06 / 7,70 / 15,8 ms | 0 |
| 1 conexión, 8 en vuelo | **1279,8** | — | 6,24 / 10,3 / 11,7 / 23,4 ms | 0 |
| 2 conexiones sin pausa | 930,5 | 840 / 90 | 2,14 / 6,81 / 18,4 / 281 ms | 0 |
| 3 conexiones sin pausa | 902,3 | 792 / 0 / 110 | 2,21 / 8,70 / 17,2 / 232 ms | 1 sin turno |
| 4 conexiones sin pausa | 892,3 | 840 / 0 / 0 / 52 | 2,23 / 5,35 / 31,5 / 320 ms | 2 sin turno |

**b) Clientes a ritmo, escalones de 45 s** (`JWB_ESCALONES="4x1@100,4x1@10,1x1+3x1@100,1x2+3x1@100"
JWB_SEG_ESCALON=45 jwb_jwc15.sh e`, logs en `Bus_JW/resultados_20261215_jwc15b_clientes_ritmo/`,
`RESUMEN_JWC15B_CLIENTES_A_RITMO.txt`):

| Escalón | Cliente(s) | req/s | Lat. prom / p99 / máx | > 1 s / timeouts |
|---|---|---|---|---|
| 4 HMI cada 100 ms | cada uno | 10,0 | 1,6–4,7 / 4,8–9,4 / 8,5–22,6 ms | 0 / 0 |
| 4 clientes cada 10 ms | cada uno | 99,2–99,7 | 1,6–3,2 / 5,9–11,1 / 14,9–27,2 ms | 0 / 0 |
| 1 sin pausa + 3 HMI a 100 ms | sin pausa | 806,5 | 1,23 / 5,23 / 21,5 ms | 0 / 0 |
| | HMI | 8,5 / 9,6 / 9,9 | 22–58 / 100–450 / 182–820 ms | 0 / 0 |
| 1 sin pausa con 2 en vuelo + 3 HMI | sin pausa | 1196,8 | 1,67 / 6,31 / 19,7 ms | 0 / 0 |
| | HMI | 0,5 / 0,7 / 1,3 | primera respuesta a 1,5–1,9 s | 1–5 / 1 cada uno (sin turno) |

- **Capacidad del servidor: ~1270–1280 pedidos/s de FC03/125** (~0,78 ms de servicio por pedido en la placa), ya con
  2 en vuelo; más pedidos en vuelo solo suman espera. Con 1 en vuelo (Alpha14, SCADA típico) manda la ida y vuelta
  (~1 ms): 958/s.
- **Varias conexiones sin pausa no suman** (total 892–930) y se reparten mal: una acapara y otras quedan sin turno.
- **Clientes con pausas (HMI/SCADA a 10–100 ms) conviven bien:** cada uno recibe lo que pide, latencias de pocos ms.
- **Un cliente sin pausa degrada a los demás** de la misma placa: con 1 en vuelo los HMI esperan hasta 0,8 s; con 2 en
  vuelo (nunca deja al servidor 10 ms ocioso) se quedan sin turno. Solo aplica con varios clientes en la **misma**
  placa y uno pidiendo sin pausa (herramienta de prueba a máxima velocidad, otro PLC o SCADA mal configurado).
  Corrección posible: ceder el turno tras cada respuesta si otro socket tiene datos (cambia la librería: con permiso).
- El bus y el runtime no se enteran: 182 048 y 182 005 ciclos con 0 errores, 1,314–1,315 ms, máx. 1,41 ms; FRAM, SD
  48/48, SPI y pantalla sin fallas, con TCP hasta 1280 pedidos/s.

### 6.2l JWC16 · el JWPLC como cliente Modbus TCP (15/12) [ejecutado]

Lo comparable con un LOGO! 8 como cliente (~90–100 ms por intercambio según el foro de Siemens y guías de terceros; no
es especificación oficial ni se midió aquí). El maestro, con runtime completo y JW-Bus en tarea en el núcleo 0, es
**cliente**: `JWPLC_ModbusTCPClient` (API pública, sin cambios en la librería) lee FC03 de 125 registros a ritmo fijo
de un servidor en la PC (`pc/jwb_tcp_servidor.py`, 192.168.0.4:502; requiere regla de firewall de entrada para Python
en TCP 502, red Privada). Firmware: `JWBusTest_Master` con `-DJWB_FULL_CLIENTE=1` (`jwbus_full_runtime.h`, espacio
`cli`: `JWB_CLI_IP`, `JWB_CLI_PERIODOS`, `JWB_CLI_ESCALON_S`); script `JWB_PC_IP=<ip> pc/jwb_jwc16.sh <prefijo>`.
Escalones de 55 s, un pedido en vuelo; periodo de arranque a arranque; latencia desde que se pide hasta que `loop()`
ve la respuesta. Logs en `Bus_JW/resultados_20261215_jwc16_cliente_tcp/` (`RESUMEN_JWC16_CLIENTE_TCP.txt`):

| Periodo | Lecturas ok / errores | Saltados | Periodo real prom / máx / desvío p99 | Latencia prom / p95 / p99 / máx |
|---|---|---|---|---|
| 100 ms | 550 / 0 | 0 | 100,000 / 111,9 / 11,6 ms | 3,10 / 5,2 / 7,7 / 14,5 ms |
| 20 ms | 2750 / 0 | 0 | 20,000 / 23,8 / 3,8 ms | 1,72 / 2,3 / 4,6 / 6,5 ms |
| **10 ms** | **5498 / 0** | **1** | **10,002 / 25,4 / 2,7 ms** | **1,82 / 2,7 / 6,1 / 25,4 ms** |
| 5 ms (informativo) | 10 992 / 0 | 6 (0,05 %) | 5,003 / 14,0 / 3,3 ms | 1,99 / 3,0 / 6,6 / 14,0 ms |

- **Sondeo de 10 ms sostenido** (100 lecturas/s de 125 registros) con 0 errores, periodo medio exacto y 1 periodo
  saltado en 55 s, con todo el runtime y el bus funcionando. A 5 ms también (200/s, 0 errores), con más jitter.
- El servidor de la PC ve llegar los pedidos cada 10,01 ms (máx. 22 ms) y 5,00 ms (máx. 14 ms). Su propio servicio
  (Python en Windows) tarda hasta 0,5–3,2 ms y entra en la latencia medida.
- El jitter de cada pedido viene de `loop()`: el pedido sale cuando termina el trabajo del runtime de esa vuelta (FRAM
  hasta 8,7 ms). El ritmo medio no deriva. A 100 ms el desvío y la latencia son mayores (11,6 y 3,1 ms) [no
  explicado; posible efecto de la conexión ociosa, inferido].
- Bus 168 336 ciclos, 0 errores, 1,315 ms (máx. 1,402); FRAM 888/0, SD 45/45, SPI 2212/0, pantalla sin fallas.
- Límite: un servidor y una conexión; el cliente es cooperativo (`task()` en `loop()`): un programa de usuario con
  `loop()` más pesado sube el jitter.

### 6.3 Reporte de Alpha14 «RS485_CONFIG_OPTIMA_JWBUS» (15/12, revisado)

El jefe envió `Bus_JW/RS485_CONFIG_OPTIMA_JWBUS.md` (perfil FAST de Modbus RTU medido en Alpha14). Contra este banco:

- **El RTU del banco ya es el perfil FAST** (500 kbps 8N1, ASYNC, gap 100 µs, QUEUED, BULK, STRUCTURAL en el esclavo,
  FIFO 9/8): JW-Bus se compara contra el mejor RTU medido, no contra el default.
- **Sus 5,2 ms (mezcla B) hoy salen 5,7 ms** con el package actual, por las librerías RS-485/Modbus precompiladas
  (§8, 15/12). Desde fuente vuelve a 5,22 ms. El reporte no lo sabe; si se adopta el perfil FAST, hay que resolver
  `A21_RTU_PRECOMPILADAS_LENTAS` antes.
- **«JW Bus con `begin()` va a 19200 8E1» no aplica:** JW-Bus no usa `JWPLC_ModbusRTU`; va sobre `JWPLC_RS485` a 500
  kbps 8N1 (y con JWC4, sobre la UART directa).
- **230400 no sirve** (divisor de reloj de la UART): para JWC5 conviene probar 1 y 2 Mbps, divisores exactos del reloj
  APB de 80 MHz.
- **Con el runtime completo el RTU pierde ~24 %** (5,0 → 6,2 ms; más con Modbus TCP). Este banco corre sin runtime:
  falta medir JW-Bus con el runtime completo en el maestro (propuesta JWC7). Los esclavos son módulos dedicados.
- **Expansión caída:** en RTU su timeout de 25 ms frena el ciclo. En CHAIN cuesta ~6 ms por slot y ciclo (3 ms de
  silencio + POLL + 3 ms): hay que sacarla del ciclo y consultarla cada tanto (JWC6, con JB-D3).
- **Multidrop real pendiente** también aquí: terminación de 120 Ω, polarización y largo del cable a 500 kbps.

### 6.4 Indicación del jefe: sensores y expansiones en el mismo conector (15/12)

Aclarado por el jefe (vía el usuario):

- **Versión con ESP32-S3:** un solo conector RS-485 (el mismo par A/B) para **sensores Modbus RTU y módulos de
  expansión JW-Bus a la vez**.
- **Versión posterior:** un puerto solo Modbus RTU y otro solo JW-Bus (lo que hoy dice JB-D1).

Para la versión S3, JB-D1 («segmento propio») deja de valer. Lo que hace falta para que convivan en un mismo par
[inferido; a medir]:

1. **Que los sensores ignoren las tramas JW-Bus.** Hoy una trama JW-Bus empieza con `A5 10 …`: un equipo Modbus la lee
   como dirección 165 y función 16 (escribir registros). La descarta por CRC, pero si hubiera un equipo con ID 165 la
   miraría. Propuesta para JWC3: que cada trama JW-Bus sea una trama Modbus RTU válida dirigida a una **dirección
   reservada** (248–255, que ningún equipo Modbus atiende), con una función de usuario (65–72 o 100–110) y el CRC
   Modbus sobre toda la trama. Los sensores la ignoran limpio y un analizador Modbus la ve bien formada.
2. **Silencio antes de cada consulta Modbus.** Un sensor necesita 3,5 caracteres de silencio para reconocer el inicio
   de una trama (por encima de 19200 baudios, 1,75 ms fijos). En CHAIN las respuestas van pegadas: para el sensor son
   una sola trama larga con CRC malo y la descarta. El maestro debe intercalar: ciclo JW-Bus → silencio → consultas
   Modbus → silencio → ciclo JW-Bus. Los sensores suelen consultarse cada 50–500 ms; las expansiones, cada ciclo.
3. **Velocidad.** Los sensores suelen ir a 9600–115200 baudios y las expansiones a 500 kbps. Dos caminos:
   - **una sola velocidad** para todo el bus (la del sensor más lento que la soporte): simple, pero JW-Bus pierde casi
     toda su ventaja a 115200 (bytes 4,3 veces más lentos);
   - **cambiar la velocidad en cada turno**: el ciclo JW-Bus a 500 kbps y cada consulta Modbus a la velocidad de su
     sensor. Los sensores oirían los 500 kbps como ruido (errores de trama) y las expansiones oirían el tráfico lento
     como ruido. Es viable en teoría, pero hay que probarlo con sensores reales: algún firmware de sensor podría
     trabarse con ruido continuo.
4. **Eléctrico:** un solo par con más nodos: terminación de 120 Ω en los extremos, polarización y carga por nodo.

Propuesta de prueba (JWC8, coexistencia): en este banco, una placa hace de sensor Modbus RTU (o un sensor real si hay
uno a mano) en el mismo par que el maestro y un esclavo JW-Bus. Medir los errores del sensor y de JW-Bus con una
sola velocidad y con cambio de velocidad por turno.

**Decisión del jefe (15/12, vía el usuario) — JB-D8:** que convivan en el mismo par lo ve complicado. **Cada puerto
trabaja en Modbus RTU o en JW-Bus, nunca los dos a la vez**, y se elige en el código o en la configuración. Antes de
seguir hay que dejar claro en la librería y en la configuración cómo se elige el protocolo del puerto, para no
generar problemas (§7). Con eso:

- JWC8 queda descartada (además no hay un sensor Modbus real a mano) y JB-D7 (velocidad compartida) ya no aplica.
- JB-D6 sigue pendiente, pero solo como aprobación del formato v1 por velocidad (§6.2b). Las direcciones reservadas
  F8/F9/FA no estorban: si alguien conecta por error un sensor Modbus a un puerto JW-Bus, el sensor ignora las tramas.

## 7. Plan de integración (aprobado; va después de §6)

| Fase | Qué | Dónde |
|---|---|---|
| JWB4 | Esclavo JW-Bus en `JWPLC_Expansion`: Modbus para configurar, JW-Bus para el ciclo | platform, librería |
| JWB5 | Motor JW-Bus en el HAL: modo alterno del único RS-485 (Serial2), en el turno de `jwplcServiceRemoteRtu()`; al segundo puerto cuando exista; VPP firmado con permiso | platform, `vpp/hal/jwplcbasic.cpp` |
| JWB6 | Backplane del editor: protocolo del bus (Modbus RTU / JW-Bus) y 500 kbps (hoy el HAL limita a 9600–115200); bloquear sensores Modbus, Remote Devices y `JW_MB_*` si el puerto es JW-Bus | editor, misma rama en los dos repos |
| JWB7 | Banco con un programa de OpenPLC y guía/manual | platform + editor |

El Backplane ya da lo que JW-Bus necesita para armar el OUT: los bytes de entrada y salida de cada slot
(`channelsByFormat`, bytes de configuración por slot).

**Selección del protocolo del puerto (JB-D8, 15/12).** Un puerto es Modbus RTU o JW-Bus, elegido en un solo lugar.
Propuesta completa para el jefe (JB-D10), con lo revisado en el código y la pregunta de cómo se configuran los módulos
en un puerto JW-Bus (JB-D9): `A21_JW_BUS_ESTADO_Y_PROPUESTA_PUERTO_20261215.md`. En resumen:

- **Arduino:** cada modo con su librería (`JWPLC_ModbusRTU` / futura `JWPLC_JWBus`); si un sketch incluye las dos, no
  compila y el error sale en la consola al verificar o subir (`#error` en los headers y símbolo repetido al enlazar).
- **OpenPLC:** una opción del Backplane (protocolo del bus) que el HAL lee al arrancar; con JW-Bus se ocultan o
  bloquean los sensores Modbus, Remote Devices y `JW_MB_*` de ese puerto (JWB6).
- **Velocidad:** 500 kbps fijos para JW-Bus (JWC5).

## 8. Bitácora

### 15/12/2026 · JWC16: el JWPLC como cliente Modbus TCP

- Cliente FC03/125 a ritmo fijo contra un servidor en la PC, con runtime completo y bus: 10 ms con 0 errores y 1
  periodo saltado en 55 s (latencia 1,8 ms); 5 ms con 0 errores (informativo). Bus 0 errores. Modo
  `-DJWB_FULL_CLIENTE=1`, `pc/jwb_tcp_servidor.py`, `pc/jwb_jwc16.sh` (§6.2l).

### 15/12/2026 · JWC15: capacidad real del servidor Modbus TCP

- Con el runtime completo: techo ~1280 pedidos/s FC03/125 con pipelining (958 con 1 en vuelo). Varias conexiones no
  suman y se reparten mal; HMI a 10–100 ms conviven bien; un cliente sin pausa con 2 en vuelo deja sin turno a los
  demás (handover de 10 ms del servidor). Bus 0 errores. Cliente `pc/jwb_tcp_capacidad.py`, script `pc/jwb_jwc15.sh` (§6.2k).

### 15/12/2026 · JWC14-B4: desde la PC de Alpha14

- PC-MASTER-RACE sin afinar: u1 950,6 req/s, 1,046 ms (R6: 974, 1,02); solo TCP 875 req/s. Los ~0,15 ms que faltaban
  eran de la laptop; la placa y el paquete alpha.20 dan lo de Alpha14. Gate `A21_JWC14B_TCP_LOS_0_3_MS` cerrado (§6.2j).

### 15/12/2026 · JWC14-B: la PC y el servidor TCP

- PC afinada (Máximo rendimiento, sin moderación de interrupciones ni EEE): 852 req/s, 1,168 ms (−0,15 ms). TCP desde
  fuente no ayuda (720). Solo TCP, sin bus ni runtime: 627 req/s, 1,586 ms: apunta al servidor TCP del alpha.20
  [inferido]. Sketch `JWBusTest_TcpSolo` y script `pc/jwb_jwc14b.sh` (§6.2j).

### 15/12/2026 · JWC14: TCP con la PC por cable

- Otra laptop, por cable (ping < 1 ms): TCP 752 / 795 / 679 req/s (JW-Bus en tarea / a 2 ms / RTU) contra ~350 por
  Wi-Fi; latencia ~1,3 ms. El Wi-Fi era el techo; quedan ~0,3 ms por pedido frente a Alpha14 (974 req/s), igual con los
  dos protocolos. Bus y runtime sin errores (§6.2j).

### 16/12/2026 · t1: el techo de TCP es el Wi-Fi de la PC

- TCP desde fuente no mejora (319 req/s). La PC del banco va por Wi-Fi (ping ~2 ms): explica los ~350 req/s. Se corrige
  lo dicho en JWC12/JWC13 (no era el servidor TCP del core). Falta JWC14 con la PC por cable (§6.2i).

### 16/12/2026 · JWC13: TCP 250 y el bus en su propia tarea

- Con TCP 250 (contrato de Alpha14) y el runtime completo, el bus en una tarea propia en el núcleo 0 da 1,319 ms por
  ciclo con peor caso 1,41 ms (en `loop()`: 2,096 y 8,7). A ritmo fijo de 10 ms y de 2 ms, 0 periodos saltados, también
  con TCP 1000. En el núcleo de `loop()` con más prioridad deja sin CPU al programa: descartado (§6.2h).

### 16/12/2026 · JWC12: maestro con el runtime completo

- Réplica de Alpha14 R4–R6 con TCP + FRAM + SD + pantalla + SPI: JW-Bus 1,525 / 2,379 / 2,369 ms por vuelta con
  TCP 0 / 500 / 1000 req/s, contra RTU 7,501 / 12,433 / 12,342 (×4,9–×5,2) y Alpha14 6,236 / 8,889 / 11,322. JW-Bus sin
  errores; el techo TCP (~350–380 req/s) es igual con los dos protocolos (§6.2g; causa: Wi-Fi de la PC, §6.2i).

### 16/12/2026 · comparativo con Alpha14 (JWC11)

- Montaje de Alpha14 (1 esclavo, RTU desde fuente): patrón A ×4,55, patrón B ×4,09; con AI/AO de 8 canales ×2,96 y
  con 16 módulos ×4,22. JW-Bus sin errores en las 4 corridas (§6.2f).

### 15/12/2026 · estado para el jefe y propuesta de selección de protocolo

- `A21_JW_BUS_ESTADO_Y_PROPUESTA_PUERTO_20261215.md`: qué se logró, qué falta, decisiones tomadas y pendientes (JB-D6, JB-D9, JB-D10) y la propuesta
  Arduino (error al compilar si se mezclan librerías) + OpenPLC (campo «Protocolo del bus» en el Backplane).

### 15/12/2026 · JWC5 y decisiones del jefe (500 kbps, un protocolo por puerto)

- JWC5 a 1 Mbps: EXPMIX 0,724 ms y DIDO 0,604 ms (parcial), sin errores. El jefe decide quedarse en 500 kbps (ficha
  del transceptor); el lote se cortó en p2 y no se probó 2 Mbps (§6.2e).
- JB-D8: Modbus RTU y JW-Bus no conviven en el mismo par; el puerto se elige por código o configuración. JWC8
  descartada, JB-D7 ya no aplica; primero se define cómo se elige el protocolo del puerto (§7).

### 15/12/2026 · JWC10: la tarea del sistema explica los picos

- n1 (perfilada): peor ciclo 6,6 ms; E/S 0,66 ms cada 20 ms, RTC 2,5 ms cada segundo, pantalla hasta 5,6 ms.
- n2 (detenida): todos los ciclos entre 1,339 y 1,504 ms. El motor del bus necesitará su propia tarea o núcleo (§6.2d).

### 15/12/2026 · maestro por interrupción (JWC9) y guía de lectura

- JWC9 en placa: EXPMIX 1,359 ms (×4,30 sobre RTU) y DIDO 1,116 ms (×9,85), sin ciclos malos fuera del arranque
  (§6.2c). Los picos que quedan son del maestro; causa probable la tarea del sistema JWPLC (JWC10).
- `waitSlot()` lee lo recibido antes de rendirse por plazo.
- Reporte al jefe: §9.1 «Cómo leer los resultados» (ciclo, falla, rescate, cascada, contadores y lotes d–m).

### 15/12/2026 · JWC4 y JWC3 en placa

- JWC4 (esclavo por interrupción): CHAIN EXPMIX 2,186 ms y DIDO 1,977 ms con 2 placas (§6.2).
- JWC3 (trama v1 corta) sobre JWC4: EXPMIX 1,475 ms (×3,96 sobre RTU) y DIDO 1,226 ms (×8,97), sin ciclos malos
  sin fallas y con un rescate por falla simulada (§6.2b). El formato v1 queda para aprobación del jefe (JB-D6).

### 15/12/2026 · JWC4 en código, reporte de Alpha14 y ESP32-S3

- JWC4: esclavo por interrupción propia compilado en todas sus variantes; falta la corrida en placa (§6.2).
- Revisado el reporte de Alpha14 que envió el jefe (§6.3).
- El jefe aclara que la versión con ESP32-S3 lleva sensores Modbus y expansiones JW-Bus en el mismo conector; la
  posterior, puertos separados. Requisitos y propuesta de prueba de coexistencia (JWC8) en §6.4.

### 15/12/2026 · JWC1, JWC2 y rescate sin cascada

- Banco: opciones `JWB_DESGLOSE`, `JWB_QUIET` y fallas simuladas (`JWB_FALLA_*`), apagadas por defecto. El banco
  normal no cambia, salvo el arreglo del rescate y el estado de la IN por ciclo (§6.1).
- JWC1 y JWC2 en placa (§6.1). Los máximos de 25–38 ms de todas las corridas anteriores eran la cascada del
  rescate en el primer ciclo, no picos del ESP32 ni de las impresiones.
- Rescate sin cascada: medido antes y después con fallas simuladas; 1 rescate por falla y máximo de 8,3 ms en
  CHAIN EXPMIX sin fallas.
- La tercera placa (COM4) muestra el RTC en guiones: su reloj no tiene hora válida (marca de oscilador detenido o
  sin respuesta por I²C). No afecta al banco; revisar pila y poner la hora.

### 15/12/2026 · JWB2 con dos esclavos y orden de trabajo

- Tercera placa (COM4) como equipo 1. Prueba corta CHAIN EXPMIX 30 s: 3,291 ms, 8955/8956 ciclos buenos.
- Lote `d1..d6` de 300 s (§4.5): CHAIN ×1,82 (EXPMIX) y ×3,68 (DIDO) sobre RTU. Los 7 saltos entre placas suman
  +0,52 ms por ciclo (~75 µs por salto). JB-D4 confirmada.
- Scripts: `jwb_run.sh` y `jwb_capture.py` aceptan un segundo esclavo (`JWB_SLAVE2_PORT`), commit `330340b4`.
- El jefe aclara JB-D1 (RTU para sensores, JW-Bus para expansiones), valida el concepto en el RS-485 actual y pide
  caracterizar y mejorar JW-Bus antes de integrar (§6).

### 15/12/2026 · decisiones del jefe y causa de la regresión de RTU

- El jefe aprobó JB-D1..D5 tal como se propusieron (§5). JB-D4 (CHAIN) queda sujeta a JWB2.
- Regresión de RTU aislada [ejecutado]: el sketch de Alpha14 da 5,699 ms con las librerías RS-485 y Modbus RTU
  precompiladas (`c7b23441`, 27/11) y **5,219 ms desde fuente** (Alpha14: 5,160). Mismo código, otra ubicación en
  flash: desde fuente queda en `0x400d3…`, desde `.a` en `0x400f5…`; efecto de caché de flash [inferido].
- Banco JW-Bus desde fuente (EXPMIX, 120 s, logs `s1..s3_*` en `Bus_JW/resultados_20261214/`): RTU 5,360 ms (8
  timeouts), POLL 5,035 ms (2 timeouts), CHAIN 2,724 ms (9 rescates, 1 CRC, pico de 32 ms). CHAIN sigue en ~×2.
- `pc/jwb_run.sh` acepta `JWB_LIBRARIES` para compilar con librerías desde fuente.
- Propuesta: funciones críticas en IRAM, para que el tiempo no dependa del orden de enlace (reporte §7).

### 14/12/2026 · JWB1 en placa: corridas, dos bugs del banco y juego con GND

- Montaje: maestro COM3, esclavo COM7, 1 esclavo (`NUM_DEVICES=1`), core 2.1.0-alpha.20 publicado. Subida y captura
  desde la PC (`tools/alpha21/jw_bus/pc/`).
- Juego A (solo A/B): RTU limpio. POLL con el banco original fallaba (~70 % de ciclos malos): no era el
  transceptor (una pausa de 20–100 µs no ayudó), era el corte de 200 µs del parser → 5 ms (4.1, punto 4). CHAIN rápido
  pero con choques por la espera de 1,5 ms → 3 ms, que dejó 44 021/44 021 ciclos buenos (4.1, punto 5).
- Resultado: CHAIN ×2,1 (EXPMIX) y ×4,6 (DIDO); POLL ×1,1 y ×2,4. El límite es la latencia del ESP32 por
  pregunta-respuesta (~250 µs), no los bytes.
- 15:11: GND común. Juego B (oficial) lanzado a las 15:15; a las 15:25 iba por la corrida 2. Unir GND no cambió los
  tiempos.
- Un corte de USB del maestro a mitad de corrida invalida la captura: no tocar las placas mientras corre un lote.

### 14/12/2026 · revisión, correcciones y JWB0

- Revisión del banco contra las librerías del repo [visto]: todas las APIs existen.
- Correcciones 4.1 (1) y (2); README actualizado.
- JWB0 PASS: 12 compilaciones (6 variantes × 2 cores) sin errores ni avisos [ejecutado].
- Hallazgo: el Backplane de OpenPLC solo admite 9600–115200 y Serial2 se comparte con los sensores (§3). Lleva a
  JB-D1.
- Sin probar en placa [no verificado].
