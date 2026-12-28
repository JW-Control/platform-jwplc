# JW-Bus v0 frente a Modbus RTU — reporte de resultados (14/12/2026)

Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/jw-bus` (platform-jwplc). Detalle técnico completo, diagnóstico y bitácora
en `A21_JW_BUS_BANCO_Y_PLAN_20261214.md`, en esta misma carpeta.

## 1. Resumen

El banco del 10/12 (`JWBusTest_Master` / `JWBusTest_Slave`) se corrió en dos JWPLC Basic a 500 kbps: 12 corridas de
5 minutos, más diagnósticos y una contraprueba con el banco de Alpha14.

| Perfil | Modbus RTU | JW-Bus POLL | JW-Bus CHAIN |
|---|---|---|---|
| Módulos mixtos (2DI+2DO+2AI+2AO, como Alpha14 R3) | 5,693 ms | 5,098 ms · ×1,12 | **2,675 ms · ×2,13** |
| 8 módulos DI/DO (8DI-8DO) | 11,211 ms | 4,640 ms · ×2,42 | **2,461 ms · ×4,56** |

- **CHAIN cumple:** duplica la velocidad de RTU con módulos mixtos y la multiplica por 4,6 con módulos DI/DO, con
  menos errores que RTU.

- **POLL no justifica un protocolo nuevo:** con módulos mixtos gana solo 12 %. El límite no son los bytes, sino los
  ~250 µs que el ESP32 tarda en reaccionar a cada trama, y POLL sigue teniendo una pregunta y una respuesta por
  módulo.

- **Cómo se midió:** un solo esclavo físico que responde por 8 módulos lógicos, igual que Alpha14 R3 (§3).

- **CHAIN confirmado con 2 placas esclavas (15/12).** Los 8 módulos se reparten intercalados entre las dos placas,
  así que el turno cambia de placa 7 veces por ciclo, igual que con 8 placas:

  | Perfil | Modbus RTU | JW-Bus CHAIN, 2 placas | Ganancia |
  |---|---|---|---|
  | Módulos mixtos | 5,838 ms | **3,199 ms** | **×1,82** |
  | 8 módulos DI/DO | 10,994 ms | **2,986 ms** | **×3,68** |

  Cada cambio de placa cuesta ~75 µs (+0,52 ms por ciclo). Es el extremo bueno de lo estimado (§3.3).

- **Caracterización (15/12, §11).** Ya se sabe dónde se va el tiempo: el ESP32 tarda ~260 µs en reaccionar al OUT y
  ~165 µs entre respuestas de placas distintas. Los picos de 25–38 ms que aparecían en todas las corridas no eran del
  ESP32: eran un defecto del rescate (una trama perdida obligaba a rescatar varios módulos seguidos). Corregido: ahora
  una trama perdida cuesta un solo rescate (~3–4 ms) y el peor ciclo en 2 minutos bajó de 37,9 a 8,3 ms.

- **Esclavo por interrupción propia (JWC4, 15/12): la mejora más grande.** El módulo responde desde la interrupción
  de la UART, sin el driver de Arduino. Con 2 placas:

  | Perfil | Modbus RTU | JW-Bus CHAIN antes | JW-Bus CHAIN con JWC4 | Ganancia |
  |---|---|---|---|---|
  | Módulos mixtos | 5,838 ms | 3,240 ms | **2,186 ms** | **×2,67** |
  | 8 módulos DI/DO | 10,994 ms | 2,967 ms | **1,977 ms** | **×5,56** |

  El hueco entre respuestas de placas distintas bajó de ~165 µs a 0–20 µs y todos los ciclos salieron buenos. El
  ciclo ya es casi todo tiempo de bytes en el cable.

- **Trama corta (JWC3, 15/12), sobre JWC4: el resultado actual.** Respuesta con 4 bytes de sobrecarga en vez de 8,
  y el primer byte es una dirección Modbus reservada (F8/F9/FA), que un sensor Modbus conectado por error ignora:

  | Perfil | Modbus RTU | **JW-Bus CHAIN hoy** | Ganancia | Ciclos por segundo |
  |---|---|---|---|---|
  | Módulos mixtos | 5,838 ms | **1,475 ms** | **×3,96** | ~680 |
  | 8 módulos DI/DO | 10,994 ms | **1,226 ms** | **×8,97** | ~815 |

  Con fallas provocadas (un módulo que pierde el OUT o manda una respuesta dañada cada 500 ciclos) se recupera con un
  solo rescate por falla y el promedio no cambia. **El formato nuevo necesita su aprobación (JB-D6).**

- **Maestro por interrupción (JWC9, 15/12), sobre lo anterior: el resultado actual.** El maestro también deja el
  driver de Arduino: recibe con una interrupción propia y envía escribiendo directo en la UART.

  | Perfil | Modbus RTU | JW-Bus CHAIN con maestro por interrupción | Ganancia | Ciclos por segundo |
  |---|---|---|---|---|
  | Módulos mixtos | 5,838 ms | **1,359 ms** | **×4,30** | ~735 |
  | 8 módulos DI/DO | 10,994 ms | **1,116 ms** | **×9,85** | ~896 |

  Fuera del arranque, todos los ciclos salieron buenos.

- **De dónde salen los picos (JWC10, 15/12): de la tarea del sistema del JWPLC.** Esa tarea (E/S, RTC, pantalla,
  Ethernet) corre en el mismo núcleo que el maestro y con más prioridad. Con ella detenida, los 62 936 ciclos de 90 s
  quedaron entre 1,339 y 1,504 ms; con ella, el peor ciclo fue 6,6 ms. Lo que más pesa: la E/S (0,66 ms cada 20 ms),
  el RTC (2,5 ms cada segundo) y algún redibujo largo de la pantalla (hasta 5,6 ms). **Al integrar, el bus irá en su
  propia tarea o en el otro núcleo** para no depender de ella.

- **Comparativo con Alpha14 (JWC11, 16/12).** Con el mismo montaje de Alpha14 (1 placa que hace de los 8 módulos,
  DI y DO de 8, AI de 4 canales, AO de 2) y después con más carga:

  | Carga | Modbus RTU | JW-Bus | Mejora |
  |---|---|---|---|
  | Patrón A de Alpha14: 3DI+3DO+1AI+1AO (Alpha14: 5,008 ms) | 5,117 ms | **1,124 ms** | **×4,55** |
  | Patrón B de Alpha14: 2DI+2DO+2AI+2AO (Alpha14: 5,160 ms) | 5,374 ms | **1,315 ms** | **×4,09** |
  | Patrón B con AI y AO de 8 canales | 6,321 ms | **2,138 ms** | **×2,96** |
  | 16 módulos (patrón B dos veces) | 10,668 ms | **2,526 ms** | **×4,22** |

  JW-Bus no tuvo un solo error en ~242 000 ciclos. Cada módulo le cuesta ~0,15 ms a JW-Bus y ~0,66 ms a RTU: en el
  tiempo que RTU atiende 8 módulos, JW-Bus atendería unos 34 (estimado). Con módulos de 8 canales la ventaja baja a
  ×3 porque los datos pesan igual en los dos protocolos; JW-Bus ahorra el costo de cada consulta.

- **Rendimiento real con el maestro haciendo todo (JWC12, 16/12).** Igual que Alpha14 R4–R6: el maestro mueve el bus
  y a la vez atiende Modbus TCP, FRAM, SD, pantalla y SPI (patrón B, 1 esclavo, 120 s por corrida). Tiempo de cada
  vuelta completa del programa:

  | Carga Modbus TCP | Alpha14 (RTU) | RTU hoy | **JW-Bus** | Mejora vs RTU hoy |
  |---|---|---|---|---|
  | Sin TCP | 6,236 ms | 7,501 ms | **1,525 ms** | **×4,92** |
  | 500 pedidos/s | 8,889 ms | 12,433 ms | **2,379 ms** | **×5,23** |
  | 1000 pedidos/s | 11,322 ms | 12,342 ms | **2,369 ms** | **×5,21** |

  JW-Bus no tuvo un solo error (~180 000 ciclos) y los periféricos tampoco. Con JW-Bus, TCP casi no mueve el ciclo del
  bus (1,351 → 1,364 ms); con RTU lo infla de 7,2 a 11,8 ms. Los dos protocolos atienden como máximo ~350–380 pedidos
  TCP por segundo (Alpha14 llegaba a ~974). No es el bus: la laptop del banco iba por **Wi-Fi** (ping a la placa ~2 ms);
  la placa responde en ~0,9 ms como en Alpha14. Con la PC por cable (JWC14, abajo) sube a 680–795 pedidos/s.

- **El bus en su propia tarea, con TCP 250 como en el contrato de Alpha14 (JWC13, 16/12).** Con el runtime completo:

  | Dónde corre el bus | Ciclo del bus | Peor ciclo | TCP 250 | Programa del usuario |
  |---|---|---|---|---|
  | Dentro de `loop()` | 2,096 ms | 8,7 ms | sí | sin fallas |
  | Tarea propia en el mismo núcleo, más prioridad | 1,313 ms | 1,36 ms | **no** | **se queda sin CPU** |
  | **Tarea propia en el otro núcleo (0)** | **1,319 ms** | **1,41 ms** | **sí** | **sin fallas** |

  En el núcleo 0 es ×5,7 sobre Alpha14 con TCP 250 y ×8,3 sobre RTU hoy. A ritmo fijo no saltó ni un periodo:
  ni a 10 ms (lo que Alpha14 garantizaba al RTU, que saltaba el 0,38 %) ni a 2 ms (500 ciclos/s), aun con 1000
  pedidos TCP/s. **Recomendación para integrar: motor JW-Bus en el núcleo 0** (el core ya trae `loop1()` ahí).

- **Modbus TCP con la PC por cable (JWC14, 15/12).** Se repitieron las corridas de JWC13 con TCP 1000 desde otra laptop
  conectada por cable (ping a la placa < 1 ms; por Wi-Fi era ~2 ms):

  | Corrida | Alpha14 R6 | Por Wi-Fi | **Por cable** |
  |---|---|---|---|
  | JW-Bus en el núcleo 0 | 974 pedidos/s (~1,0 ms) | 346 (2,88 ms) | **752 (1,32 ms)** |
  | JW-Bus a ritmo fijo de 2 ms | — | 347, 0 saltados | **795 (1,25 ms), 0 saltados** |
  | Modbus RTU | 974; scan 11,3 ms | 370; scan 12,3 ms | **679 (1,47 ms); scan 15,2 ms** |

  El techo de ~350 era el Wi-Fi: por cable TCP sube ×1,8 a ×2,3. Todavía falta ~0,3 ms por pedido para llegar a
  Alpha14, igual con los dos protocolos, así que no es el bus. El bus siguió en 1,31 ms sin un error y los
  periféricos sin fallas. Con la PC en «Máximo rendimiento» y el adaptador de red sin ahorro de energía ni moderación
  de interrupciones, TCP sube a **852 pedidos/s (1,17 ms)**: la PC explica la mitad. Con la placa solo atendiendo TCP
  (sin bus ni nada más) responde más lento (627/s, 1,59 ms).
  **Desde la PC de Alpha14 (JWC14-B4, 15/12), sin afinar nada, TCP llega a 951 pedidos/s (1,05 ms)**, el 98 % de
  Alpha14 (974): la diferencia era de la laptop, no de la placa ni del paquete. Solo TCP da 875/s (1,14 ms), algo más
  lento que con todo el runtime, sin efecto en el caso real. Con un pedido a la vez el techo de la prueba es ~1000/s;
  la capacidad del servidor con varios pedidos y varias conexiones se mide aparte (JWC15).

- **Capacidad real del servidor Modbus TCP (JWC15, 15/12),** con todo el runtime y el bus funcionando: la placa
  atiende hasta **~1280 pedidos/s** de 125 registros si el cliente manda varios pedidos seguidos (958/s con uno a la
  vez). Varios clientes a ritmo de HMI/SCADA (4 a 100 ms o a 10 ms) conviven sin problema, con respuestas de pocos ms.
  Pero si un cliente de la **misma** placa pide sin pausa, los demás esperan hasta 0,8 s, y si además manda 2 pedidos
  seguidos se quedan sin turno: el servidor atiende una conexión a la vez y solo cambia tras 10 ms sin pedidos.
  Arreglarlo es un cambio de librería, pendiente de su permiso. El bus no se enteró: 0 errores.

- **El JWPLC como cliente Modbus TCP (JWC16, 15/12):** con todo el runtime y el bus funcionando, la placa lee 125
  registros de otro equipo **cada 10 ms** (100 lecturas/s) sin un error y con 1 periodo saltado en 55 s; respuesta
  promedio 1,8 ms. A 5 ms también funciona (informativo). Como referencia, el LOGO! 8 como cliente ronda ~100 ms por
  intercambio (foro de Siemens y guías de terceros; no es dato oficial). El bus siguió sin errores.

- **1 Mbps, informativo (JWC5, 15/12).** A 1 Mbps el ciclo de módulos mixtos bajó a 0,724 ms (DI/DO 0,604 ms) sin
  errores en este banco. **Por su decisión, JW-Bus se queda en 500 kbps**, como especifica la ficha del transceptor;
  2 Mbps no se probó.

- **Hallazgo aparte:** Modbus RTU es hoy ~9 % más lento que en Alpha14. La causa son las librerías RS-485 y
  Modbus RTU precompiladas desde el 27/11: desde fuente vuelve a 5,22 ms (§7).
- **El banco original no daba corridas limpias en este hardware.** Se corrigieron dos valores de tiempo, sin tocar el
  protocolo (§4).

## 2. Qué se hizo

| Paso | Qué | Resultado |
|---|---|---|
| 1. Revisión | Se revisó el banco contra las librerías reales (`JWPLC_RS485`, `JW_RS485`, `JWPLC_ModbusRTU`) | Todas las funciones que usa existen; `write()` espera hasta el último bit, como asume el banco |
| 2. Armado | Carpetas de sketch de Arduino (el `.h` llegó como `.txt`); banco versionado en `tools/alpha21/jw_bus/` | Originales intactos en `OpenPlc/Bus_JW/_original_jefe_20261214/` |
| 3. Compilación | Maestro y esclavo en RTU, POLL y CHAIN, con el core 2.1.0-alpha.20 publicado y con las librerías de alpha.21 | 12 compilaciones sin errores ni avisos |
| 4. Ajustes previos | AO escribe 2 registros como Alpha14 R3; el maestro guarda los bytes que sobran de cada lectura | RTU comparable con Alpha14; CHAIN no pierde el inicio de la respuesta siguiente |
| 5. Juego A | 6 corridas de 300 s solo con A/B (sin GND común) | POLL falló al principio → diagnóstico (§5) |
| 6. Diagnóstico | Pruebas cortas variando pausa de cambio de dirección, FIFO de recepción y corte por silencio | Dos valores de tiempo del banco eran la causa (§5) |
| 7. Juego B (oficial) | Las 6 corridas de 300 s con GND común y el banco corregido | Resultados de §4 |
| 8. Contraprueba | Banco RTU original de Alpha14 en estas mismas placas | 5,699 ms: el banco mide bien (§7) |
| 9. Herramientas | Scripts para subir y medir desde la PC sin Arduino IDE (`tools/alpha21/jw_bus/pc/`) | Las corridas se pueden repetir igual (§9) |

## 3. Qué simula cada perfil y qué había conectado

**Conexión física:** una sola placa esclava, que responde por **8 módulos lógicos** (slots). Cada slot tiene su
propio rango de direcciones: en RTU, el slot *k* usa coils/DI *k*·8…*k*·8+7 y registros *k*·4…*k*·4+3, todos con el
mismo Slave ID.

**Alpha14 R3 midió igual.** Sus 5,160 ms también son 8 slots lógicos sobre un solo esclavo físico. El documento lo
dice explícitamente (`A14_FINAL_RTU_EXPMIX_RESULT_20261002.md`): «R3 usa un Slave físico con ocho slots lógicos…
no se presenta como validación multidrop física de ocho dispositivos independientes». La única prueba física con
varias placas documentada es la de Alpha7: 1 maestro y 2 esclavos (`M2 — S1 — S2`), para validar el parser
multidrop.

### 3.1 EXPMIX: 8 módulos mixtos, el mismo patrón 2-2-2-2 de Alpha14 R3

| Slot | Módulo simulado | Modbus RTU por ciclo | JW-Bus por ciclo |
|---|---|---|---|
| 1 y 5 | DI: 8 entradas digitales | FC02, lee 8 bits | Su respuesta IN trae 1 byte |
| 2 y 6 | DO: 8 salidas digitales | FC0F, escribe 8 coils | 1 byte dentro del OUT broadcast; responde solo estado |
| 3 y 7 | AI: 4 entradas analógicas | FC04, lee 4 registros | Su respuesta IN trae 8 bytes |
| 4 y 8 | AO: 2 salidas analógicas | FC10, escribe 2 registros | 4 bytes dentro del OUT broadcast; responde solo estado |

Por ciclo:

- **RTU:** 8 transacciones (pregunta y respuesta).
- **JW-Bus POLL:** 1 OUT con todas las salidas (17 bytes), 8 POLL y 8 respuestas.
- **JW-Bus CHAIN:** 1 OUT y 8 respuestas encadenadas.

### 3.2 DIDO: 8 módulos de 8 entradas y 8 salidas digitales (como un JWPLC Basic usado de expansión)

| Por módulo | Modbus RTU | JW-Bus |
|---|---|---|
| Salidas | FC0F, escribe 8 coils | 1 byte dentro del OUT broadcast |
| Entradas | FC02, lee 8 bits | 1 byte en su respuesta IN |

Por ciclo:

- **RTU:** 16 transacciones, porque cada módulo necesita una escritura y una lectura.
- **JW-Bus POLL:** 1 OUT (15 bytes), 8 POLL y 8 respuestas.
- **JW-Bus CHAIN:** 1 OUT y 8 respuestas.

En DIDO las entradas devuelven el eco de las salidas del mismo ciclo. Así el maestro verifica que los datos dieron la
vuelta completa. Por eso JW-Bus gana más en DIDO: RTU necesita dos transacciones por módulo y JW-Bus una.

### 3.3 Qué cambia con 8 placas reales

- **RTU y POLL:** casi nada. Cada pregunta-respuesta es independiente, y la reacción del esclavo ya está incluida en
  la medición.

- **CHAIN:** sí cambia. Con una placa, el esclavo manda las 8 respuestas seguidas. Con 8 placas, cada módulo tiene que
  detectar el fin de la respuesta anterior antes de responder, y eso suma un salto por módulo (7 saltos).
  Estimación [inferido de POLL contra CHAIN: 150–180 µs por ida y vuelta]: 75–180 µs por salto, es decir +0,5 a
  +1,3 ms por ciclo:

  | Perfil | CHAIN con 1 placa (medido) | CHAIN con 8 placas (estimado) | Ganancia estimada vs RTU |
  |---|---|---|---|
  | EXPMIX | 2,675 ms | 3,2–4,0 ms | ×1,4–1,8 |
  | DIDO | 2,461 ms | 3,0–3,8 ms | ×3,0–3,7 |

  **Medido el 15/12 (JWB2) con 2 placas esclavas y los módulos intercalados (7 saltos, como con 8 placas):** EXPMIX
  3,199 ms (×1,82) y DIDO 2,986 ms (×3,68). Cada salto cuesta ~75 µs, el extremo bajo de la estimación. Detalle en el
  plan §4.5.

## 4. Resultados oficiales (juego B)

Montaje:

- **Placas:** 1 JWPLC Basic de maestro y 1 de esclavo (`NUM_DEVICES=1`).
- **Bus:** RS-485 A/B/GND con GND común, terminación en los extremos y bias en el maestro.
- **Serie:** 500 kbps 8N1.
- **Core:** `jwplc` 2.1.0-alpha.20 publicado. Las librerías RS-485 y Modbus RTU de ese core tienen el mismo código
  que las de alpha.21.

- **Corrida:** 300 s cada una. El maestro mide solo el tiempo de bus de cada ciclo, sin las impresiones por USB.

| # | Corrida | Promedio | p99 | Peor ciclo | Ciclos/s | Ciclos | Errores | vs RTU |
|---|---|---|---|---|---|---|---|---|
| 1 | RTU · mixtos | 5,693 ms | 6,67 ms | 10,2 ms | 175,7 | 52 235 | 8 timeouts | — |
| 2 | POLL · mixtos | 5,098 ms | 6,08 ms | 10,8 ms | 196,2 | 58 276 | **0** | ×1,12 |
| 3 | CHAIN · mixtos | 2,675 ms | 3,38 ms | 6,9 ms | 373,8 | 109 910 | **0**, ni un rescate | ×2,13 |
| 4 | RTU · DI/DO | 11,211 ms | 12,49 ms | 20,1 ms | 89,2 | 26 601 | 10 timeouts, 1 de verificación | — |
| 5 | POLL · DI/DO | 4,640 ms | 5,49 ms | 10,0 ms | 215,5 | 63 439 | 2 timeouts | ×2,42 |
| 6 | CHAIN · DI/DO | 2,461 ms | 2,97 ms | 24,6 ms | 406,4 | 119 926 | 2 ciclos malos (10 rescates, 0 CRC) | ×4,56 |

En CHAIN, un «rescate» ocurre cuando un módulo tarda más de 3 ms en responder y el maestro le pide la respuesta a
mano. En la corrida 6, los 10 rescates coinciden con picos de latencia del ESP32 (peor ciclo 24,6 ms).

### 4.1 Calculado contra medido

| Perfil | RTU calc. / med. | POLL calc. / med. | CHAIN calc. / med. |
|---|---|---|---|
| Mixtos | 5,0–5,2 / 5,69 ms | ~3,8 / 5,10 ms | ~2,6 / 2,68 ms |
| DI/DO | ~9–10 / 11,21 ms | ~3,7 / 4,64 ms | ~2,4 / 2,46 ms |

CHAIN coincide con el cálculo: con un esclavo, casi todo el ciclo son bytes en el cable. POLL queda lejos porque
cada pregunta-respuesta suma unos 250 µs de reacción del ESP32 (8 por ciclo), cuando el cálculo suponía unos 55 µs.

### 4.2 Juego A: sin GND común

| Perfil | RTU | POLL | CHAIN (espera de 1,5 ms) |
|---|---|---|---|
| Mixtos | 5,689 ms, 0 errores | 5,123 ms, 1 timeout | 2,687 ms, 486 rescates y 42 errores de CRC |
| DI/DO | 11,268 ms, 2 timeouts | 4,661 ms, 1 timeout | 2,455 ms, 265 rescates y 20 errores de CRC |

Los tiempos son los mismos con GND o sin él: la tierra no cambia la velocidad. Los errores de CHAIN de este juego
vienen de la espera de 1,5 ms (§5, punto 2). Con 3 ms, una corrida de 120 s sin GND dio 44 021 de 44 021 ciclos
buenos.

## 5. Qué hubo que corregir en el banco

Con el banco tal como llegó, POLL tenía alrededor de 70 % de ciclos malos (503 buenos de 1389 en 10 s) y CHAIN
chocaba en el bus. El protocolo no cambió: se ajustaron dos valores de tiempo.

1. **Corte por silencio del parser: de 200 µs a 5 ms** (`JWB_GAP_RESET_US`). El parser descartaba una trama a medias
   si pasaban más de 200 µs sin bytes, y el ESP32 a veces entrega los bytes al programa con más retraso. Diagnóstico
   (POLL · mixtos, 30 s):

   | Ajuste | Ciclos buenos | Promedio |
   |---|---|---|
   | Original: FIFO de 1 byte, corte de 200 µs | 503 de 1389 (en 10 s) | 7,16 ms |
   | + pausa de cambio de dirección de 100 / 50 / 20 µs | 49 % / 52 % / 34 % | 7,4–8,1 ms |
   | FIFO de 8 bytes, corte de 200 µs | 5131 de 5635 | 5,28 ms |
   | **FIFO de 1 byte, corte de 5 ms** | **5723 de 5723** | **5,19 ms** |
   | FIFO de 8 bytes, corte de 5 ms | 5614 de 5614 | 5,30 ms |

   El transceptor MAX13487E no necesita pausa de cambio de dirección. El corte es solo una red de seguridad: la trama
   ya se delimita por largo y CRC.
2. **Espera de CHAIN antes del rescate: de 1,5 ms a 3 ms** (`CHAIN_SLOT_TIMEOUT_US`). Con 1,5 ms, un pico de
   latencia hacía que el maestro preguntara mientras la respuesta ya estaba saliendo; chocaban en el bus y aparecían
   errores de CRC. Con 3 ms, la misma velocidad y sin choques (5 ms no mejoró).

Ajustes previos a correr, también en el banco:

- la salida analógica escribe 2 registros, como en Alpha14 R3; con 4, RTU no era comparable;
- el maestro ya no tira los bytes que sobran de cada lectura; en CHAIN se perdía el inicio de la respuesta siguiente.

Para diagnosticar quedaron configurables `JWB_RX_FIFO`, `JWB_TURNAROUND_US` y `TEST_DURATION_S`.

## 6. Qué limita a JW-Bus hoy

| Factor | Efecto |
|---|---|
| Reacción del ESP32 a cada trama (~250 µs, de la interrupción de la UART hasta `loop()`) | POLL rinde 5,1 ms en vez de ~3,8 ms |
| Picos de latencia del ESP32 (10–25 ms en algunos ciclos, con RTU y con JW-Bus) | Obligan a esperas largas y causan los errores sueltos. Un bus de expansión con tiempo de ciclo garantizado tiene que resolverlos |
| CHAIN con varios módulos | Cada salto suma la reacción del módulo siguiente (~250 µs hoy). Con 8 módulos reales puede perder parte de la ventaja: hay que medirlo |
| MAX13487E de la placa v2 | ~500 kbps como máximo. Pasar a 4 Mbps (THVD1426, v3) solo sirve si antes baja la reacción por trama |

## 7. Hallazgo aparte: las librerías precompiladas hacen más lento a Modbus RTU (15/12)

En Alpha14 R3, el patrón 2-2-2-2 dio 5,160 ms por scan. Desde el 27/11 (commit `c7b23441`, para compilar más rápido),
`JW_RS485`, `JWPLC_RS485`, `JW_ModbusRTU` y `JWPLC_ModbusRTU` se publican precompiladas (`.a`), y Alpha14 había
medido con ellas compiladas desde fuente. El mismo sketch de Alpha14, en las mismas placas y con el mismo core:

| Librerías RS-485 y Modbus RTU | Período de scan | Scans/s | Errores |
|---|---|---|---|
| `.a` precompiladas del package 2.1.0-alpha.20 | 5,699 ms | 175,5 | 0 |
| **Desde fuente** | **5,219 ms** | **191,6** | 0 |
| Alpha14 R3 (desde fuente, 02/10/2026) | 5,160 ms | 193,8 | 0 |

**Causa:** el código no cambia (mismo `-Os`, misma placa), pero se ubica en otro lugar de la flash. Desde fuente, el
código de RTU queda al principio (`0x400d3…`), junto al sketch; desde `.a`, el enlazador lo pone ~140 KB más adelante
(`0x400f5…`). El ESP32 ejecuta la flash a través de una caché chica, y la ubicación cambia los fallos de caché del
bucle de comunicación [inferido de las direcciones y los tiempos].

En el banco JW-Bus (EXPMIX, 120 s), con las librerías desde fuente:
- **RTU:** 5,693 → 5,360 ms (−6 %);
- **POLL:** 5,098 → 5,035 ms (−1 %);
- **CHAIN:** 2,675 → 2,724 ms (+2 %).

La ventaja de CHAIN se mantiene en ~×2 (×1,97 desde fuente). La ubicación del código mueve los tiempos unos puntos,
distinto para cada protocolo.

**Esto afecta a todo el que use Modbus RTU con el package publicado, OpenPLC incluido.** Opciones:
1. Volver a compilar desde fuente esas cuatro librerías: recupera el ~9 % y cuesta ~1,4 s de compilación por
   librería en cada proyecto nuevo.
2. **Poner las funciones críticas** de RS-485 y Modbus RTU (`task`, lectura y escritura del puerto, CRC) **en IRAM**
   (`IRAM_ATTR`). El tiempo deja de depender del orden de enlace, se mantiene la compilación rápida y puede bajar
   también la reacción por trama que limita a JW-Bus (JB-D5). Hay que medirlo.

## 8. Cómo encaja con lo que ya está en OpenPLC

- Los sensores de terceros (módulos `modbus-rtu-*` del Backplane, Remote Devices y bloques `JW_MB_READ/WRITE`,
  validados en placa en A21) **siguen en Modbus**. JW-Bus sería solo para nuestras expansiones.

- Hoy el Backplane de OpenPLC solo admite de 9600 a 115200 baudios. Serial2 lo comparten las expansiones y los
  sensores, con un solo baudrate. Los 500 kbps de este reporte se midieron con la librería sola, no desde OpenPLC.

- El Backplane ya tiene lo que necesita JW-Bus para armar la trama de salidas: los bytes de entrada y salida de cada
  slot.

## 9. Archivos y cómo repetir las pruebas

| Qué | Dónde |
|---|---|
| Banco corregido | `tools/alpha21/jw_bus/JWBusTest_Master/` y `JWBusTest_Slave/` (copia idéntica en `OpenPlc/Bus_JW/`) |
| Scripts de PC | `tools/alpha21/jw_bus/pc/`: `jwb_run.sh` (una corrida), `jwb_lote.sh` (las 6) y `jwb_capture.py` (captura) |
| Plan, diagnóstico y bitácora | `docs/v2.1.0-alpha.21/A21_JW_BUS_BANCO_Y_PLAN_20261214.md` |
| Logs crudos de todas las corridas | `OpenPlc/Bus_JW/resultados_20261214/` (las líneas FINAL del juego B, en `RESUMEN_JUEGO_B_GND.txt`) |
| Logs del 15/12 | `OpenPlc/Bus_JW/resultados_20261215_*/`, una carpeta por lote (tabla de §9.1) |
| Commits | `4eb23364` (revisión y compilación), `b360c37e` (correcciones y scripts), `b3d4a44b` (resultados), `330340b4` (segundo esclavo), `ad0c27ec` (desglose, fallas y rescate), `dd696340` (esclavo por interrupción), `42939005` (trama corta), maestro por interrupción (commit de esta entrega, ver la bitácora del plan) |

Para repetir: conectar maestro y esclavo por USB y correr `bash tools/alpha21/jw_bus/pc/jwb_lote.sh g`. Los puertos
se fijan con `JWB_MASTER_PORT` y `JWB_SLAVE_PORT` (por defecto COM3 y COM7). Tarda ~40 min y hace falta `pyserial`.
No hay que tocar las placas mientras corre: un corte de USB invalida la corrida en curso. Con un segundo esclavo se
agrega `JWB_SLAVE2_PORT` (ej. COM4); ese esclavo se sube con `MY_DEVICE=1`.

### 9.1 Cómo leer los resultados

**Ciclo.** El maestro manda el OUT con las salidas de todos los módulos y los 8 módulos responden, cada uno con sus
entradas (trama IN). En CHAIN cada módulo responde apenas oye la respuesta del anterior. El tiempo de ciclo es desde
que empieza el OUT hasta que llega la última IN.

**Falla.** Algo sale mal en el bus: en una planta, ruido eléctrico, un cable flojo o interferencia. En las pruebas
se provocan a propósito (fallas simuladas, `JWB_FALLA_*`) para medir cómo se recupera el bus:

- tipo 1: un módulo hace como si no hubiera oído el OUT y no responde en su turno;
- tipo 2: un módulo manda su respuesta con un byte dañado (CRC malo) y nadie la acepta.

**Rescate (o recuperación, `recov` en los logs).** Si falta la respuesta de un módulo y el bus queda 3 ms en
silencio, el maestro le pregunta a ese módulo directamente («módulo 2, ¿tu respuesta del ciclo N?»). El módulo
responde, avisa si perdió el OUT, y la cadena sigue con los siguientes. Un rescate le cuesta ~3–4 ms a ese ciclo;
los demás ciclos no se enteran.

**Cascada.** El defecto corregido el 15/12: si un módulo perdía el OUT, había que rescatar uno por uno todos sus
slots (~3 ms cada uno) y ese ciclo llegaba a 25–38 ms. Ahora es un rescate por falla.

**Contadores de la línea FINAL:**

| Contador | Qué cuenta |
|---|---|
| `cycles` / `ok` | Ciclos totales / ciclos en los que todo llegó bien y a tiempo |
| `avg`, `p95`, `p99`, `max` | Tiempo de ciclo promedio, el que no supera el 95 % y el 99 % de los ciclos, y el peor |
| `recov` | Rescates |
| `timeouts` | El módulo no respondió ni al rescate (módulo caído) |
| `verify` | La respuesta llegó, pero el módulo avisa que no aplicó las salidas de este ciclo o los datos no coinciden |
| `seq` | La respuesta trae el número de otro ciclo (solo trama v0) |
| `crc` | Tramas dañadas descartadas |

**Lotes del 15/12.** Cada corrida se nombra con la letra de su lote y un número (k1 = primera corrida del lote k):

| Lote | Qué probó | Script | Carpeta de logs (`OpenPlc/Bus_JW/`) |
|---|---|---|---|
| d1–d6 | JWB2: las 6 corridas oficiales con 2 esclavos | `jwb_lote.sh d` | `resultados_20261215_2esclavos/` |
| c1–c5 | JWC1 (desglose del ciclo) y JWC2 (picos sin mensajes por USB) | `jwb_jwc12.sh c` | `resultados_20261215_jwc12/` |
| e1–e2 | Control: las mismas corridas sin desglose (el desglose infla el tiempo) | `jwb_run.sh` | `resultados_20261215_jwc12/` |
| g1–g2 | Fallas simuladas antes del arreglo de la cascada | `jwb_cascada.sh g` | `resultados_20261215_cascada/` |
| h1–h4 | Las mismas fallas y corridas normales después del arreglo | `jwb_cascada.sh h` + `jwb_run.sh` | `resultados_20261215_cascada/` |
| i1–i5 | JWC4: esclavo por interrupción propia | `jwb_jwc4.sh i` | `resultados_20261215_jwc4/` |
| k1–k5 | JWC3: trama corta v1 sobre JWC4 | `jwb_jwc3.sh k` | `resultados_20261215_jwc3/` |
| m1–m4 | JWC9: maestro por interrupción, con trama v1 y esclavos por interrupción | `jwb_maestro_isr.sh m` | `resultados_20261215_maestro_isr/` |
| n1–n2 | JWC10: el mismo m1 con la tarea del sistema perfilada (n1) y detenida (n2) | `jwb_jwc10.sh n` | `resultados_20261215_jwc10/` |
| q1–q8 | JWC11: comparativo con Alpha14 (1 esclavo, RTU desde fuente) y carga mayor (AI/AO de 8 canales, 16 módulos) | `jwb_alpha14.sh q` | `resultados_20261216_alpha14/` |
| r1–r6 | JWC12: maestro con el runtime completo (TCP + FRAM + SD + pantalla + SPI), RTU y JW-Bus con TCP 0, 500 y 1000 pedidos/s | `jwb_jwc12.sh r` | `resultados_20261216_jwc12/` |
| s1–s9 | JWC13: TCP 250 (contrato de Alpha14) con el bus en `loop()`, en tarea en cada núcleo, a ritmo fijo de 10 y 2 ms y con TCP 500/1000 | `jwb_jwc13.sh s a` y `s b` | `resultados_20261216_jwc13/` |
| t1 | Techo TCP: s8 con Ethernet, SPI y Modbus TCP desde fuente (no mejora: la causa es el Wi-Fi de la PC) | `jwb_full.sh` + `jwb_libs_fuente.sh` | `resultados_20261216_tcp_fuente/` |
| u1–u3 | JWC14: TCP 1000 con la PC por cable (JW-Bus en el núcleo 0, a ritmo de 2 ms y RTU); maestro COM3, esclavo COM6 | `jwb_jwc14.sh u` | `resultados_20261215_jwc14_cable/` |
| b1–b3 | JWC14-B: u1 de 60 s con la PC afinada (b1), con la pila TCP desde fuente (b2) y firmware solo TCP `JWBusTest_TcpSolo` (b3) | `jwb_jwc14b.sh b` | `resultados_20261215_jwc14_b/` |
| d1, d3 | JWC14-B4: u1 de 60 s y firmware solo TCP desde la PC de Alpha14 (PC-MASTER-RACE, sin afinar); maestro COM4, esclavo COM14 | `jwb_jwc14b.sh d` | `resultados_20261215_jwc14_b4_escritorio/` |
| c1 | JWC15: techo del servidor TCP con runtime completo, escalones de 30 s (1 conexión con 1/2/4/8 en vuelo; 2/3/4 conexiones) | `jwb_jwc15.sh c` | `resultados_20261215_jwc15_capacidad_tcp/` |
| e1 | JWC15-b: clientes a ritmo (4 a 100 ms, 4 a 10 ms, 1 sin pausa + 3 HMI, 1 con 2 en vuelo + 3 HMI), 45 s | `jwb_jwc15.sh e` | `resultados_20261215_jwc15b_clientes_ritmo/` |
| f1 | JWC16: el JWPLC como cliente Modbus TCP (FC03/125 a 100, 20, 10 y 5 ms contra un servidor en la PC), 55 s por escalón | `JWB_PC_IP=… jwb_jwc16.sh f` | `resultados_20261215_jwc16_cliente_tcp/` |
| p1–p2 | JWC5: 1 Mbps (p2 cortada a los 20 s por la decisión de quedarse en 500 kbps) | `jwb_jwc5.sh p` | `resultados_20261215_jwc5/` |

Todos con maestro en COM3 y esclavos en COM7 (equipo 0) y COM4 (equipo 1), a 500 kbps y con GND común (u1–u3: otra laptop, esclavo en COM6; d1/d3: PC-MASTER-RACE, maestro COM4 y esclavo COM14).

## 10. Decisiones (aprobadas el 15/12)

| # | Pregunta | Decisión |
|---|---|---|
| JB-D1 | ¿JW-Bus comparte el cable con los sensores Modbus? | No: segmento propio para expansiones. En CHAIN las tramas van sin las pausas que necesita un equipo Modbus, y compartir obliga a un solo baudrate |
| JB-D2 | Direccionamiento y configuración | Modbus para descubrir y configurar (ID 247, registros 224–236 del Remote I/O v2); JW-Bus solo para el ciclo |
| JB-D3 | Watchdog y valores seguros | Los del Remote I/O v2; el OUT broadcast hace de latido |
| JB-D4 | ¿POLL o CHAIN? | **CHAIN**, confirmado con 2 esclavos el 15/12. POLL no justifica un protocolo nuevo |
| JB-D5 | 4 Mbps con la v3 | Medir aparte, después de bajar la reacción por trama |

Aclaraciones del 15/12:

- Modbus RTU se queda para sensores y equipos de terceros; JW-Bus es solo para nuestros módulos de expansión.
- Mientras no exista el segundo RS-485, el concepto se valida en el RS-485 actual: en un proyecto, el puerto es JW-Bus
  o Modbus.
- Primero se caracteriza y mejora JW-Bus en el banco; la integración con OpenPLC va después.

Decisiones del 15/12 (tarde):

| # | Pregunta | Decisión |
|---|---|---|
| JWC5 | ¿Subir la velocidad del bus por encima de 500 kbps? | No: se queda en 500 kbps, como la ficha del transceptor. 1 Mbps funcionó en banco (informativo) |
| JB-D8 | ¿Sensores Modbus y módulos JW-Bus en el mismo par? | No: cada puerto trabaja en Modbus RTU o en JW-Bus, elegido por código o configuración. Primero se aclara cómo se elige en la librería y en la configuración |

## 11. Próximos pasos

1. **Caracterizar y mejorar JW-Bus** (plan §6). Hoy el 40 % del ciclo es sobrecarga de las tramas de respuesta
   (8 bytes por módulo) y otra buena parte es la reacción del ESP32. En orden:

   | Prueba | Qué | Estado / ganancia |
   |---|---|---|
   | JWC1 | Desglose del ciclo: tiempo de cada trama, cada salto y la cola entre ciclos | **Hecho (15/12):** reacción al OUT ~260 µs, salto entre placas ~165 µs, misma placa ~65 µs |
   | JWC2 | Picos: correr sin los mensajes por USB y ver si bajan el máximo y los rescates | **Hecho:** los mensajes no influyen; los picos eran rescates en cascada |
   | JWC3 | Trama de respuesta corta (4 bytes de sobrecarga en vez de 8). Cambia el formato: se trae al jefe | **Hecho en banco:** −0,7 ms; mixtos ×3,96, DI/DO ×8,97. Falta aprobar el formato (JB-D6) |
   | JWC4 | Reacción por interrupción propia en el esclavo, sin el driver de Arduino | **Hecho:** −1,0 ms; mixtos ×2,67, DI/DO ×5,56 |
   | JWC9 | Maestro por interrupción propia, sin el driver de Arduino | **Hecho:** −0,11 ms; mixtos ×4,30, DI/DO ×9,85 |
   | JWC10 | Medir cuánto le quita al bus la tarea del sistema JWPLC | **Hecho:** explica todos los picos; sin ella, peor ciclo 1,504 ms. Al integrar, el bus va en su propia tarea o núcleo |
   | JWC5 | Velocidad tope del transceptor actual (informativo) | **Hecho a 1 Mbps:** 0,724 ms sin errores. **Decisión: se queda en 500 kbps** (ficha) |
   | JWC12 | Rendimiento real con el maestro atendiendo TCP, FRAM, SD, pantalla y SPI | **Hecho:** ×4,9 a ×5,2 contra RTU, 0 errores. El techo TCP (~350–380/s) era del Wi-Fi de la PC (JWC14) |
   | JWC13 | Bus en su propia tarea y TCP 250 (contrato de Alpha14) | **Hecho:** núcleo 0 = 1,319 ms, peor 1,41 ms; ritmo fijo 10 y 2 ms sin saltos. Mismo núcleo con prioridad: descartado |
   | JWC14 | TCP con la PC por cable | **Hecho:** 752–795 pedidos/s con JW-Bus (Wi-Fi ~350), 679 con RTU. Con la PC afinada 852 (1,17 ms); desde la PC de Alpha14 **951 (1,05 ms), 98 % de Alpha14 (974)**: la diferencia era la laptop (JWC14-B4) |
   | JWC15 | Capacidad real del servidor TCP (varios pedidos y varias conexiones) | **Hecho:** ~1280 pedidos/s con pedidos seguidos; HMI a 10–100 ms conviven; un cliente sin pausa deja sin turno a los demás (cambio de librería pendiente) |
   | JWC16 | El JWPLC como cliente Modbus TCP (sondeo mínimo) | **Hecho:** 10 ms sostenido, 0 errores, 1 saltado en 55 s; 5 ms informativo |
   | JWC6 | Robustez: esclavo desconectado en marcha, ruido, cable largo | **Rescate sin cascada hecho:** 1 rescate por trama perdida (antes ~4); falta desconectar un esclavo |

   La caracterización de velocidad queda cerrada a 500 kbps. Detalle en el plan §6.1 (JWC1, JWC2 y rescate), §6.2
   (JWC4), §6.2b (JWC3), §6.2c (JWC9), §6.2d (JWC10), §6.2e (JWC5), §6.2f (JWC11), §6.2g (JWC12), §6.2h (JWC13), §6.2j (JWC14), §6.2k (JWC15) y §6.2l (JWC16).

   **Un protocolo por puerto (JB-D8):** Modbus RTU y JW-Bus no conviven en el mismo par; la coexistencia (JWC8) queda
   descartada. Siguiente paso: definir cómo se elige el protocolo del puerto en la librería (Arduino) y en la
   configuración (Backplane de OpenPLC). La propuesta, el resumen de lo logrado y las decisiones pendientes (JB-D6,
   JB-D9 y JB-D10) están en `A21_JW_BUS_ESTADO_Y_PROPUESTA_PUERTO_20261215.md`.

2. **Precompiladas más lentas (§7):** probar las funciones críticas en IRAM y medir RTU y JW-Bus otra vez; si no
   alcanza, volver esas cuatro librerías a fuente.
3. **Integración** (fases JWB4–JWB7 del plan), después de §6: esclavo JW-Bus en `JWPLC_Expansion`, motor en el HAL
   como modo alterno del RS-485 actual y opción del protocolo en el Backplane del editor.
