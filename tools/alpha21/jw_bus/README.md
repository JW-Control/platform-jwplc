# Banco RTU vs JW-Bus v0 a 500 kbps

Compara el tiempo de un ciclo completo de E/S de 8 módulos (escribir todas las salidas y leer todas las entradas) con Modbus RTU y con JW-Bus v0. Usa el mismo cable, los mismos transceptores y los mismos equipos.

Estado (2026-12-14): compilan para ESP32 (JWPLC Basic, core 2.1.0-alpha.20 y librerías de 2.1.0-alpha.21) en RTU, POLL y CHAIN. **Todavía no se probaron en hardware.** Los originales del 2026-12-10 están en `_original_jefe_20261214/`.

## Carpetas

```text
Bus_JW/
  JWBusTest_Master/JWBusTest_Master.ino + jwbus_test_common.h
  JWBusTest_Slave/JWBusTest_Slave.ino   + jwbus_test_common.h   (copia idéntica)
  JWBusTest_TcpSolo/JWBusTest_TcpSolo.ino   maestro con solo el servidor Modbus TCP (JWC14-B)
```

Abrir cada `.ino` desde su carpeta. Si se cambia `jwbus_test_common.h`, copiarlo a la otra carpeta.

Desde la PC, sin Arduino IDE: `pc/jwb_run.sh` (una corrida) y `pc/jwb_lote.sh` (las 6). Suben esclavo y maestro con
la misma configuración por `-D` y capturan los dos monitores (requieren `pyserial`). Puertos por `JWB_MASTER_PORT` y
`JWB_SLAVE_PORT`.

## Montaje

- 1 JWPLC Basic de maestro con `JWBusTest_Master`.
- 1 o más JWPLC Basic de esclavos con `JWBusTest_Slave` (`MY_DEVICE` = 0, 1, …). Con 2 o más, el modo CHAIN mide cambios reales de equipo entre respuestas.
- Bus A/B/GND como en Alpha14, terminación en los extremos y bias solo en el maestro.
- Placa: JWPLC Basic del package 2.1.0. Monitor serie USB a 115200.

## Configuración (`jwbus_test_common.h`, igual en las dos carpetas)

| Define | Valores |
|---|---|
| `TEST_PROTOCOL` | `PROTO_RTU` / `PROTO_JWBUS` |
| `JWBUS_MODE` | `JWBUS_MODE_POLL` (broadcast + consulta) / `JWBUS_MODE_CHAIN` (broadcast + respuestas encadenadas) |
| `TEST_PROFILE` | `PROFILE_EXPMIX` (2DI+2DO+2AI+2AO, igual que Alpha14 R3: AI lee 4 registros, AO escribe 2) / `PROFILE_DIDO` (8 módulos 8DI-8DO) |
| `NUM_DEVICES` | esclavos físicos conectados |

Los 8 slots lógicos se reparten alternados entre los equipos: con 2 equipos, el equipo 0 atiende los slots 1, 3, 5 y 7. En RTU cada equipo usa su ID (`MY_DEVICE`+1) y cada slot su propio rango de direcciones, así que el tráfico es el mismo que con 8 IDs.

## Corridas (300 s cada una)

1. RTU · EXPMIX. Debe dar ~5,0-5,2 ms, igual que Alpha14 R3. Si no coincide, el banco no es comparable.
2. JW-Bus POLL · EXPMIX
3. JW-Bus CHAIN · EXPMIX
4. RTU · DIDO
5. JW-Bus POLL · DIDO
6. JW-Bus CHAIN · DIDO

Para cada corrida, copiar la línea `FINAL` del maestro. Criterio de corrida limpia: `ok = cycles`, `timeouts = 0`, `verify = 0`, `seq = 0` y `crc = 0`. En CHAIN, `recov` debe ser 0.

## Resultados esperados (cálculo, 20 µs por byte)

| Perfil | RTU | JW-Bus POLL | JW-Bus CHAIN |
|---|---|---|---|
| EXPMIX | 5,0-5,2 ms (Alpha14 R3: 5,160 ms) | ~3,8 ms | ~2,6 ms |
| DIDO | ~9-10 ms (16 transacciones) | ~3,7 ms | ~2,4 ms |

A 500 kbps, JW-Bus gana entre 1,35 y 4 veces. La ganancia sale de una sola trama broadcast para todas las salidas, de tramas más cortas y, en CHAIN, de no tener tramas de consulta. El salto grande llega al subir a 4 Mbps con el THVD1426 de la v3: ahí manda la latencia de respuesta del esclavo (~50-100 µs), no los bytes.

## JW-Bus v0 (trama)

`A5 | tipo | addr | len | payload | CRC16 (Modbus, lo hi)`

- `0x10` OUT, addr 0: `seq` + salidas de los slots en orden. Es el instante común en que se aplican salidas y se congelan entradas.
- `0x20` POLL, addr = slot: sin payload. El POLL de rescate de CHAIN lleva `seq` (1 byte, desde el 15/12).
- `0x21` IN, addr = slot: `seq`, `estado` (bit0 = salidas recibidas en este ciclo) y entradas.
- CHAIN: el slot k responde cuando ve la respuesta del slot k−1. Si un slot falta tras 3 ms de bus en silencio, el maestro lo consulta a mano y la cadena sigue.

## Notas

- El maestro mide solo el tiempo de bus del ciclo; las impresiones por USB quedan fuera.
- `setRxFIFOFull(1)` + `setRxTimeout(1)` en JW-Bus buscan la menor latencia de recepción. RTU usa el perfil validado de Alpha14 (ASYNC, gap 100 µs, QUEUED, BULK, STRUCTURAL, FIFO 9/8).
- La v2 tiene MAX13487E (~500 kbps): sirve para estas corridas, no para probar 4 Mbps.

## Cambios del 2026-12-14 sobre el original

1. **AO escribe 2 registros, no 4.** Alpha14 R3 usó FC10 de 2 registros; con 4, la corrida RTU daba ~5,3 ms y fallaba la comprobación de comparabilidad. La trama OUT de JW-Bus en EXPMIX baja de 25 a 17 bytes, por eso bajan los esperados.
2. **El maestro ya no pierde bytes entre respuestas.** `waitIn()` leía un lote, devolvía la primera trama válida y descartaba el resto. En CHAIN, el inicio de la respuesta siguiente podía venir en ese lote y la cadena se recuperaba a mano (`recov` > 0). Ahora lo que sobra queda guardado para la llamada siguiente y se descarta solo al empezar un ciclo.
3. **Corte por silencio del parser: 5 ms** (`JWB_GAP_RESET_US`, antes 200 µs). El ESP32 entrega a veces los bytes
   con más de 200 µs de retraso y el parser tiraba tramas buenas: POLL tenía ~70 % de ciclos malos.
4. **CHAIN espera 3 ms antes de consultar a mano** (`CHAIN_SLOT_TIMEOUT_US`, antes 1,5 ms). Con 1,5 ms, los picos
   de latencia disparaban la consulta mientras la respuesta ya salía y chocaban en el bus.
5. Configurables para diagnóstico: `JWB_RX_FIFO` (1), `JWB_TURNAROUND_US` (0), `TEST_DURATION_S` (300).

## Resultados del 2026-12-14 (1 maestro + 1 esclavo, A/B/GND, 300 s)

| Perfil | RTU | JW-Bus POLL | JW-Bus CHAIN |
|---|---|---|---|
| EXPMIX | 5,693 ms | 5,098 ms (×1,12) | 2,675 ms (×2,13) |
| DIDO | 11,211 ms | 4,640 ms (×2,42) | 2,461 ms (×4,56) |

Con un solo esclavo, CHAIN es el mejor caso. El límite real es la latencia del ESP32 en cada pregunta-respuesta
(~250 µs), no los bytes. Detalle en `jwplc-dev-mcp (privado) knowledge/projects/platform-jwplc/banco/alpha.21/jw-bus/A21_JW_BUS_BANCO_Y_PLAN_20261214.md` §4.4 y reporte en
`A21_JW_BUS_REPORTE_JEFE_20261214.md`.

## Cambios del 2026-12-15

1. **Segundo esclavo** en los scripts: `JWB_SLAVE2_PORT` (se sube con `MY_DEVICE=1`). Con 2 esclavos los slots van
   intercalados y CHAIN cambia de placa en cada slot (7 saltos, como 8 placas).
2. **Desglose del ciclo** (`JWB_DESGLOSE=1`, JWC1): el maestro imprime antes de `FINAL` el extra de cada trama sobre su
   tiempo en el cable, el peor ciclo y los picos de más de 8 ms. El esclavo imprime, con el bus 2 s en silencio, el
   extra de sus envíos y el tiempo fuera de `loop()`. Ojo: el desglose sube el ciclo (~0,2 ms en CHAIN, ~0,7 ms en
   POLL); sus números se comparan entre sí, no con corridas sin desglose.
3. **Sin líneas periódicas** (`JWB_QUIET=1`, JWC2).
4. **Rescate sin cascada.** El maestro guarda las IN que llegan antes de su turno y solo consulta a mano tras 3 ms de
   bus en silencio. El POLL de rescate lleva `seq`: el esclavo que perdió el OUT lo detecta y vuelve a la cadena.
   Antes, un equipo que perdía el OUT obligaba a rescatar todos sus slots (~3 ms cada uno).
5. **Estado de la IN por ciclo:** bit0 = las salidas de este `seq` llegaron. Una IN reenviada por rescate ya no dice
   que no llegaron.
6. **Fallas simuladas** (JWC6): `JWB_FALLA_CADA=N` (cada N OUT), `JWB_FALLA_TIPO` (1 = el equipo no recibe el OUT;
   2 = su primera IN del ciclo con CRC malo) y `JWB_FALLA_EQUIPO` (1). Scripts: `pc/jwb_jwc12.sh` y
   `pc/jwb_cascada.sh`.
7. **Esclavo por interrupción propia** (`JWB_ISR=1`, JWC4, solo esclavo y solo JW-Bus): `JWBusTest_Slave/jwbus_slave_isr.h`
   configura la UART2 sin el driver de Arduino/IDF, lee el FIFO en una interrupción (nivel 3, código en IRAM) y
   responde escribiendo la IN directo en el FIFO de TX. Misma lógica de CHAIN, POLL, rescate y fallas. El maestro
   no cambia. Script: `pc/jwb_jwc4.sh`.
8. **Trama v1 corta** (`JWB_TRAMA=1`, JWC3, maestro + esclavo con `JWB_ISR=1`): `F8 seq salidas CRC` /
   `F9 slot+estado entradas CRC` / `FA slot seq CRC`, CRC Modbus sobre toda la trama y largo por tabla de slots.
   Script: `pc/jwb_jwc3.sh`.
9. **Maestro por interrupción propia** (`JWB_MASTER_ISR=1`, JWC9, solo JW-Bus): `JWBusTest_Master/jwbus_master_isr.h`.
   Una interrupción copia los bytes recibidos (con su marca de tiempo) a un buffer circular; el envío escribe directo
   en el FIFO de TX y espera el último bit sin `flush()`. Al final imprime `MASTER-ISR` (tiempo de la interrupción,
   desbordes, bytes perdidos, espera máxima del envío). Script: `pc/jwb_maestro_isr.sh`.
10. **`waitSlot()` lee lo recibido antes de rendirse por plazo**: si la tarea se quedaba sin CPU más de 3 ms, se
   rescataba un slot cuya respuesta ya estaba recibida.
11. **Tarea del sistema JWPLC** (`JWB_SISTEMA`, JWC10, solo maestro): `1` activa el perfilador H3E0B del core e imprime
   líneas `SISTEMA` (E/S, RTC, Ethernet, DataLog, pantalla); `2` detiene esa tarea (prioridad 0; solo para medir).
   Script: `pc/jwb_jwc10.sh`. Sin la tarea, el peor ciclo CHAIN EXPMIX fue 1,504 ms en 90 s (con ella, 6,6 ms).
12. **Velocidad del bus** (`JWB_BAUD`, JWC5; por defecto 500000). A 1 Mbps: EXPMIX 0,724 ms sin errores (informativo).
   Decisión del jefe: JW-Bus se queda en 500 kbps (ficha del MAX13487E). Script: `pc/jwb_jwc5.sh`.
13. **Carga configurable** (16/12, JWC11): `TEST_PROFILE=3` (patrón A de Alpha14, 3DI+3DO+1AI+1AO), `JWB_AI_CH` y
   `JWB_AO_CH` (canales de los módulos AI y AO, 1–8; por defecto 4 y 2 como Alpha14) y `JWB_NUM_SLOTS` (8 o 16
   módulos). Script del comparativo con Alpha14: `pc/jwb_alpha14.sh` (1 esclavo, RTU desde fuente con
   `JWB_LIBRARIES`). Resultado: patrón A ×4,55, patrón B ×4,09, AI/AO de 8 ×2,96, 16 módulos ×4,22.
14. **Runtime completo en el maestro** (16/12, JWC12, solo maestro): `JWB_FULL=1` incluye `jwbus_full_runtime.h` y
   atiende, una tarea por vuelta, servidor Modbus TCP (1000 registros, puerto 502), FRAM cada 250 ms, SD append cada
   1 s y verificación cada 5 s, pantalla cada 100 ms y sonda SPI cada 100 ms; imprime líneas `RUNTIME |`.
   `JWB_FULL_ESPERA_TCP=1` no empieza a medir hasta que se conecta el cliente TCP. Requiere Ethernet y SD.
   Carga TCP desde la PC: `pc/jwb_tcp_carga.py --host <ip> --rate <req/s> --duration <s>` (FC03 de 125 registros, un
   pedido en vuelo). `pc/jwb_full.sh <tag> <req/s> "<defines>"` sube, espera la IP y lanza la carga; lote completo
   `pc/jwb_jwc12.sh` (RTU desde fuente con `JWB_LIBRARIES`). Resultado: JW-Bus 1,525 / 2,379 / 2,369 ms por vuelta con
   TCP 0 / 500 / 1000 req/s contra RTU 7,501 / 12,433 / 12,342 (×4,9–×5,2), sin errores.
15. **El bus en su propia tarea** (16/12, JWC13, solo maestro, requiere `JWB_MASTER_ISR=1`): `JWB_TAREA=1` (tarea en el
   núcleo de `loop()`, prioridad `JWB_TAREA_PRIO`, por defecto 3) o `JWB_TAREA=2` (tarea en el otro núcleo, el 0). La
   tarea duerme mientras espera y la interrupción de la UART la despierta; `loop()` queda para el runtime e imprime.
   `JWB_PERIODO_MS=N` (con tarea) hace un ciclo cada N ms e imprime `PERIODO |` con los periodos saltados. Script
   `pc/jwb_jwc13.sh <prefijo> a|b`. Resultado con TCP 250: núcleo 0 = 1,319 ms, peor 1,41 ms; ritmo de 10 y 2 ms sin
   saltos; `JWB_TAREA=1` deja sin CPU a `loop()` (descartado).
16. **Librerías en modo fuente y techo de TCP** (16/12): `pc/jwb_libs_fuente.sh <destino> <librería>...` copia
   librerías del paquete instalado sin `precompiled=full`, para usarlas con `JWB_LIBRARIES=<destino>` (RTU como Alpha14:
   `JW_RS485 JWPLC_RS485 JW_ModbusRTU JWPLC_ModbusRTU`). El techo de ~350 req/s de TCP venía del Wi-Fi de la PC (ping
   ~2 ms), no de la placa: `pc/jwb_jwc14.sh` lo repite con la PC por cable (`ping` a la placa debe dar < 1 ms).
   Resultado (15/12, JWC14): por cable 752 req/s (JW-Bus en el núcleo 0), 795 (a ritmo de 2 ms) y 679 (RTU), latencia
   ~1,3 ms; Alpha14 llegaba a 974 (~1,0 ms): quedan ~0,3 ms por pedido que no pone el bus.
17. **Firmware solo TCP y los ~0,3 ms** (15/12, JWC14-B): `JWBusTest_TcpSolo/` es el maestro con solo el servidor
   Modbus TCP (mismos 1000 registros, sin bus ni runtime). `pc/jwb_jwc14b.sh <prefijo>` corre u1 de 60 s, u1 con la pila
   TCP desde fuente (si se da `JWB_LIBRARIES`) y el firmware solo TCP; `pc/jwb_ip_serial.py` lee su IP del monitor.
   Medir TCP con la PC en «Máximo rendimiento» y el adaptador sin moderación de interrupciones ni EEE. Resultado:
   PC afinada 852 req/s (1,168 ms), desde fuente 720, solo TCP 627 (1,586 ms). Desde la PC de Alpha14
   (PC-MASTER-RACE, sin afinar; `jwb_jwc14b.sh d`, JWC14-B4): u1 950,6 req/s (1,046 ms, 98 % de Alpha14) y solo TCP
   875 (1,136 ms): la diferencia era la laptop. Con un pedido en vuelo el techo de la prueba es ~1000 req/s.
18. **Capacidad del servidor Modbus TCP** (15/12, JWC15): `pc/jwb_tcp_capacidad.py --host <ip> --escalones <lista>
   --segundos <s>` mide sin ritmo fijo. Escalón `CxN` = C conexiones con N pedidos en vuelo cada una; `Cx1@MS` = cada
   conexión un pedido cada MS ms (HMI/SCADA); grupos unidos por `+` (`1x1+3x1@100`). `pc/jwb_jwc15.sh <prefijo>` sube
   el runtime completo (240 s) y corre los escalones (`JWB_ESCALONES`, `JWB_SEG_ESCALON`). Resultado: techo ~1280
   req/s (958 con 1 en vuelo); HMI a 10–100 ms conviven; un cliente sin pausa deja sin turno a los demás (el servidor
   cede tras 10 ms sin tramas). Plan §6.2k.
19. **El JWPLC como cliente Modbus TCP** (15/12, JWC16): `-DJWB_FULL_CLIENTE=1` (con `JWB_FULL=1`) hace del maestro un
   cliente que lee FC03/125 a ritmo fijo de `JWB_CLI_IP`, en escalones de `JWB_CLI_ESCALON_S` s con los periodos de
   `JWB_CLI_PERIODOS` (ms); imprime una línea `CLIENTE` por escalón. `pc/jwb_tcp_servidor.py` es el servidor en la PC
   (holding 0..999 = 0x1000 + i) y `JWB_PC_IP=<ip> pc/jwb_jwc16.sh <prefijo>` corre todo. Requiere una regla de
   firewall de entrada para Python en TCP 502. Resultado: 10 ms sin errores (1 saltado en 55 s), 5 ms informativo.

## Resultados del 2026-12-15 (1 maestro + 2 esclavos, 500 kbps, GND común)

| Perfil | Modbus RTU | CHAIN v0 (mañana) | + esclavo por interrupción | + trama corta v1 | + maestro por interrupción |
|---|---|---|---|---|---|
| EXPMIX | 5,838 ms | 3,199 ms (×1,82) | 2,186 ms (×2,67) | 1,475 ms (×3,96) | **1,359 ms (×4,30)** |
| DIDO | 10,994 ms | 2,986 ms (×3,68) | 1,977 ms (×5,56) | 1,226 ms (×8,97) | **1,116 ms (×9,85)** |

Opciones: `-DJWB_ISR=1` (esclavo), `-DJWB_TRAMA=1` (trama v1, requiere `JWB_ISR=1` en el esclavo),
`-DJWB_MASTER_ISR=1` (maestro). Script del último lote: `pc/jwb_maestro_isr.sh`.

Qué es cada lote, qué cuenta cada contador y dónde están los logs: `jwplc-dev-mcp (privado) knowledge/projects/platform-jwplc/banco/alpha.21/jw-bus/A21_JW_BUS_REPORTE_JEFE_20261214.md`
§9.1. Detalle técnico: plan §6.

## JWC17: servidor Modbus TCP en tarea propia (rama `v2.1.0-alpha.21/JWPLC-Sim/feature/modbus-tcp-tarea`)

`JWPLC_ModbusTCP.beginTask(nucleo, prioridad)` (opcional, después de `beginServer`) saca el servidor de antes/después
de `loop()` y lo pone en su tarea; las tablas se protegen con `lockData()`/`unlockData()`. La librería queda en modo
fuente en esa rama. Opciones del maestro (con `JWB_FULL=1`): `JWB_TCP_TAREA=1`, `JWB_TCP_TAREA_NUCLEO` (0),
`JWB_TCP_TAREA_PRIO` (2), `JWB_COHERENCIA=1|2` (FC16/FC03 sobre HR1000..1015, con o sin candado) y
`JWB_LOOP_BLOQUEO_MS` / `JWB_LOOP_BLOQUEO_CADA_MS` (loop() pesado a propósito). PC: `pc/jwb_tcp_coherencia.py` y
`pc/jwb_jwc17.sh <prefijo>` (pasos a–h de 120 s, `JWB_PASOS=l` para los 30 min), que compila `JWPLC_ModbusTCP` desde
el repo en todos los pasos. Plan y resultados: `jwplc-dev-mcp (privado) knowledge/projects/platform-jwplc/banco/alpha.21/jw-bus/A21_JWC17_MODBUS_TCP_TAREA_20261216.md`.
