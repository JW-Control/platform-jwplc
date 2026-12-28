# A21 · Maestro Modbus: lo probado en el JWPLC, upstream 4.4.1 y la propuesta de «dispositivos»

Fecha: 11/12/2026 · Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/upstream-4.4.1` (sale de `…/feature/modbus-rtu-sensores`,
en platform-jwplc y en openplc-editor) · Para: decisión del jefe (respondida el 11/12, §6).

```text
A21_RTU_SENSORES_BANCO=PASS_PHYSICAL      # S1, S2 y S3 (T1-T5) en la placa, ver A21_MODBUS_RTU_SENSORES_PLAN_20261210.md §9
UPSTREAM_441_ANALISIS=PASS                # [visto] en el código del tag v4.4.1 (31ab8920) y en el PR #1334
UPSTREAM_441_FUSION=IN_PROGRESS           # U0, decisiones E1-E5 aprobadas (§6)
DISPOSITIVOS_MODBUS=APROBADO              # capa declarativa primero (E3); bloques tipo TIA después (E4)
```

## 1. Resumen

| Tema | Estado | Recomendación |
|---|---|---|
| Sensores Modbus RTU desde OpenPLC (A21) | **Probado en la placa**: leer y escribir registros y bits, bus mixto con Remote I/O, cortes y fallas | Seguir con esto para el RS-485 (Serial2) |
| Upstream 4.4.1 (salió el 11/12/2026) | Trae **maestro Modbus RTU y TCP en baremetal** (RTOP-410). TCP probado en un ESP32 por Wi-Fi; **RTU sin probar en hardware** | Traer la 4.4.1 sobre todo por el **maestro TCP** y la pantalla «Remote Device» |
| Pedido: «los del Backplane como dispositivos» | Hoy un slot = una función sobre un rango | Pasar a **dispositivo = equipo con varios grupos de lectura/escritura**, usando la pantalla «Remote Device» de upstream y nuestro motor del HAL (§5) |
| Llamarlos desde el programa, como TIA Portal | No existe hoy | Segunda capa opcional: bloques de función tipo `Modbus_Master` para pedidos puntuales (§5.3) |

## 2. Lo probado en el JWPLC (A21, sensores Modbus RTU)

Banco: JWPLC Basic (COM3) como maestro en el RS-485 (Serial2, 9600 8N2), JW Modbus Tool 0.2.0 como esclavos (COM7):
ID 1 genérico e ID 2 haciendo de Remote I/O. Detalle y tramas en `A21_MODBUS_RTU_SENSORES_PLAN_20261210.md` §9.

| Fase | Qué se probó | Resultado |
|---|---|---|
| S1 | Leer registros FC03 (cada 500 ms) y FC04 (cada 1 s) | PASS_PHYSICAL |
| S2 | Escribir registros FC16, leer bits FC02, escribir bobinas FC15; «al cambiar + refresco» | PASS_PHYSICAL |
| S3 T1 | Bus mixto: Remote I/O + 5 bloques genéricos; el Remote I/O recibe sus salidas cada 64–100 ms | PASS_PHYSICAL |
| S3 T2 | Slave ID inexistente: solo ese bloque cae; los demás siguen | PASS_PHYSICAL |
| S3 T3 | Esclavo apagado: las entradas del Remote I/O pasan a 0 (fail-safe) y vuelve solo | PASS_PHYSICAL |
| S3 T4 | Cable cortado y reconectado: todo cae y vuelve solo, las escrituras se reanudan | PASS_PHYSICAL |
| S3 T5 | Excepción permanente: indicador BUS rojo fijo `EXC` | PASS_PHYSICAL |
| S3 T6/T7 | CRC con inyección de fallas; medir el período corregido | Pendiente |

Lo que ya tiene y upstream no: bit `COM_OK` por bloque, escritura «al cambiar», un solo maestro para Remote I/O y
sensores en el mismo bus, indicador BUS de la placa con el estado de todos los equipos y línea «Bus» en la pantalla de
sistema (ESC+OK) con equipos en línea, carga y ronda.

## 3. Upstream 4.4.1: qué trae y cómo lo hacen

`[visto]` Release `v4.4.1` (tag `31ab8920`, 11/12/2026). Entre otras cosas:

| PR | Qué | ¿Nos sirve? |
|---|---|---|
| #1334 RTOP-410 | Maestro Modbus RTU y TCP en baremetal, «Reconnect» para TCP, pin EN de RS-485 por UART | **Sí**, ver §4 |
| #1346 DOPE-925 | Importar VPP con `yauzl`, rechazando enlaces simbólicos en el zip | **Sí**: seguridad al instalar nuestro VPP |
| #1329 NODE-268 | Corrige hallazgos críticos y altos del SBOM (dependencias) | Sí (seguridad) |
| #1349 DOPE-916 | Rendimiento de tablas de variables grandes y del depurador | Sí |
| #1351 / #1353 | Dependencias de librerías, tipos de librería en el depurador, HMI en unidades acotadas | Sí (indirecto) |
| #1354 NODE-306 | Pantalla «Target Settings», conectar al subir, dispositivo del paquete del fabricante | **Revisar**: toca la subida y la pantalla de la placa, donde tenemos cambios propios (subida por TCP, configuración de la placa) |
| #1355 DOPE-940 | Electron 45 y electron-builder 26.18 | Obligatorio al fusionar |
| #1359 DOPE-942 | Fija STruC++ v1.0.0 y la versión 4.4.1 | Obligatorio al fusionar (compilador del programa) |
| #1344 DOPE-919 | Conserva el lenguaje de cuerpos Python/C++ al exportar e importar PLCopen | Sí (menor) |
| #1280 DOPE-881 | Descarga del paquete vPLC en enlaces lentos (Edge Devices) | No aplica al JWPLC |
| #1358 DOPE-941 | Borrar rung con Ctrl+Del; borrar POU en macOS | Sí (menor) |

### 3.1 Cómo funciona su maestro

- **Editor:** el proyecto suma «Remote Device» en placas baremetal. Un dispositivo tiene transporte (TCP: IP y puerto;
  RTU: UART, baudios, paridad, bits), Slave ID, timeout y una lista de **grupos de E/S**: función (FC 1, 2, 3, 4, 5,
  6, 15, 16), dirección, cantidad, ciclo en ms y qué hacer al perder comunicación (mantener / poner en 0). Cada punto
  lleva su `%IX/%IW/%QX/%QW` y alias. Comprobaciones antes de compilar: sin nombres de host en baremetal, los equipos de
  un mismo bus deben coincidir en velocidad, pin EN válido, presupuesto de sockets.
- **Firmware** (`resources/sources/Baremetal/modbus_master*.cpp`, generado `modbus_master_config.h`): un bus por UART,
  una conexión por equipo TCP, validación de cada respuesta (largo, transaction id, unit id, función, excepciones),
  esperas acotadas, reconexión TCP a 2 s ×1,5 hasta 30 s, y no conecta hasta que la red está arriba.
- **Qué placa lo ofrece:** RTU viene activo en todas las placas Arduino (preset `ARDUINO_CLI_CAPABILITIES`) y ofrece las
  UART que no son la del depurador; TCP solo si el paquete declara `modbusTcpMaster: true`.

### 3.2 ¿Está probado? (según el PR #1334)

- Sí: 18 131 tests unitarios (1 falla por tiempo en un archivo que el PR no toca), banco con un «esclavo hostil»
  (`test:bench` 212/212), host tests de la máquina de estados del maestro TCP y RTU, e2e de las pantallas, y un
  **ESP32 genérico por Wi-Fi (TCP)** con capturas de red.
- No: **RTU en hardware** («TC10 on RTU» sin ejecutar) y varios casos de hardware más; las pruebas en Arduino quedaron
  para después.
- Fallas abiertas: DOPE-914 (ESP32 por Wi-Fi a veces no conecta tras subir por USB sin pulsar EN), DOPE-913 (el Wi-Fi no
  se reengancha solo).

## 4. Qué se puede traer al JWPLC (y qué choca)

| Punto | Detalle | Trabajo |
|---|---|---|
| **Maestro TCP** (nuevo para el JWPLC) | Su capa de red ya tiene la rama `MBETH_JWPLC` con nuestro `EthernetClient` (W5500), que es compatible | Agregar `MBETH_JWPLC` a `bm_net::link_up()` (hoy caería en `ETH.linkUp()`, que es el Ethernet RMII del ESP32, no el W5500) con `JWPLC_Ethernet.isReady()`; declarar `modbusTcpMaster: true` y `networkSockets` (el W5500 tiene 8: servidor Modbus TCP, descubrimiento y recuperación ya usan algunos) |
| **Pantalla «Remote Device»** | Es el modelo «dispositivo con grupos» que se pide (§5) | Reusar tal cual |
| **Maestro RTU de upstream** | Con la 4.4.1 el JWPLC ofrecería «Remote Device RTU» en **Serial2** sin pedirlo, y Serial2 ya es del maestro del Backplane: **dos maestros en el mismo bus** | Bloquearlo en Serial2 o hacer que esos dispositivos los atienda nuestro motor (§5.2) |
| Nombre del campo del manifest | `modbusTcpRemote` pasó a `modbusTcpMaster`; el nombre viejo se ignora | Renombrar en `manifest.json` |
| Banco | Su «esclavo hostil» y los host tests | Copiar la idea para nuestro HAL |
| Tamaño | 4.4.0 → 4.4.1: 667 archivos, +50 828 líneas; 19 archivos del firmware | Rama `…/feature/upstream-4.4.1`, igual que 4.3.5 y 4.4.0 |

## 5. Pedido del jefe: «dispositivos» en vez de bloques sueltos

Hoy un slot del Backplane es **una** función sobre **un** rango (p. ej. «leer HR 0–3 del ID 1»). Un sensor que se lee y
se configura necesita varios slots. El pedido: declarar el **equipo** una vez (nombre, Slave ID) y dentro sus
lecturas y escrituras.

### 5.1 Cómo lo hacen otros

| Sistema | Modelo | Cómo se usa |
|---|---|---|
| **Siemens TIA Portal** (S7-1200/1500 con CM/CB RS-485) | **Desde el programa**, sin tabla de equipos | `Modbus_Comm_Load` configura el puerto una vez (primer ciclo). `Modbus_Master` hace cada pedido: `REQ`, `MB_ADDR` (Slave ID), `MODE` (0 leer, 1 escribir), `DATA_ADDR` (estilo Modicon: 00001 bobinas, 10001 entradas, 30001 input registers, 40001 holding; de ahí sale la función), `DATA_LEN`, `DATA_PTR` (un DB); devuelve `DONE`, `BUSY`, `ERROR`, `STATUS`. Varios pedidos en el mismo puerto los encadena el programador (uno a la vez, el siguiente al ver `DONE` o `ERROR`). `[no verificado]` en el manual en esta sesión: resumen de memoria, confirmar en el manual del S7-1200 antes de citarlo hacia afuera |
| **CODESYS** | **Declarativo**: árbol de dispositivos | Puerto COM → Modbus Master → «Modbus Slave» (el equipo) → lista de **canales** (función, dirección, largo, disparo cíclico o por flanco) y su mapeo de E/S |
| **OpenPLC upstream 4.4.1** | **Declarativo**, igual que CODESYS | «Remote Device» → grupos de E/S (§3.1) |

### 5.2 Propuesta: dos capas

1. **Capa declarativa (la principal), modelo CODESYS/upstream.** Usar la pantalla «Remote Device» de la 4.4.1: un
   dispositivo por equipo (nombre, Slave ID, puerto Serial2) con sus grupos de lectura y escritura. Para el RS-485 del
   JWPLC, el firmware **no** usa el maestro RTU de upstream: el generado `modbus_master_config.h` lo lee **nuestro
   motor del HAL** (el probado en A21), que ya comparte el bus con el Remote I/O. Se conservan `COM_OK` por equipo,
   «al cambiar», el indicador BUS y la línea «Bus». Los módulos `modbus-rtu-*` del Backplane quedan para proyectos de
   A21 o se retiran (decisión E3). Para TCP se usa el maestro de upstream tal cual (§4).
2. **Capa de programa (opcional), modelo TIA.** Librería de bloques de función, p. ej. `JW_MB_READ` / `JW_MB_WRITE`
   (`REQ`, dispositivo, función, dirección, cantidad, datos → `DONE`, `BUSY`, `ERROR`, `STATUS`), que encolan un
   pedido en el mismo motor. Sirve para lo que no es cíclico: escribir una consigna al cambiar de receta, cambiar la
   dirección o la velocidad de un sensor, leer un dato de placa una vez. La cola evita que el programador tenga que
   encadenar pedidos como en TIA. `[inferido]` Viable: el HAL ya tiene la cola y el motor asíncrono; falta confirmar
   cómo un bloque de librería de OpenPLC (STruC++ `{external}`) llama al HAL en baremetal.

### 5.3 Por qué no solo la capa de programa (como TIA)

Con bloques de función, cada pedido cíclico lo arma y encadena el programa: más código, más errores, y el estado de
comunicación queda repartido. La capa declarativa da lo mismo sin programar, y la de programa queda para lo puntual.
Es lo que hacen CODESYS y upstream, y lo que el usuario de OpenPLC ya ve en Runtime v4.

## 6. Decisiones para el jefe

| # | Pregunta | Propuesta | Decisión del jefe (11/12/2026) |
|---|---|---|---|
| E1 | ¿Fusionamos upstream 4.4.1 en la línea JWPLC? | Sí, en `…/feature/upstream-4.4.1`, con prueba en placa | **Sí**, partiendo de las ramas actuales, para probarla con nuestras librerías en el JWPLC. Traer solo lo que sirve |
| E2 | ¿Activamos el maestro TCP de upstream en el JWPLC? | Sí, con la rama `MBETH_JWPLC` en `link_up()` y presupuesto de sockets | **Sí**, con nuestra librería `JWPLC_Ethernet`, no con las de upstream |
| E3 | ¿Sensores RTU como «dispositivos» con la pantalla «Remote Device» y nuestro motor del HAL? | Sí (§5.2, capa 1); los módulos `modbus-rtu-*` del Backplane se mantienen hasta migrar los proyectos | **Sí, como dispositivos**: se traen los Remote Devices |
| E4 | ¿Bloques de función tipo TIA para pedidos puntuales? | Sí, después de E3, como librería opcional | **Sí, después**: primero la capa declarativa, como upstream |
| E5 | ¿Qué hacer con el maestro RTU de upstream en Serial2? | No usarlo en el JWPLC: Serial2 lo atiende nuestro motor (un solo maestro por bus) | **Según la propuesta**, sin afectar el depurador ni las conexiones |

«Traer solo lo que sirve»: entre `v4.4.0` y `v4.4.1` upstream tiene un único commit en `main` (el merge #1360 de
`development`), así que no se puede traer el maestro sin el resto. Se fusiona la 4.4.1 entera, como 4.3.5 y 4.4.0, y lo
que se elige es qué se activa en el JWPLC: maestro TCP con `JWPLC_Ethernet` y Remote Devices sí; el maestro RTU de
upstream en Serial2, no.

## 7. Plan si se aprueba

| Fase | Qué | Pasa si |
|---|---|---|
| U0 | Fusionar 4.4.1 en la rama nueva; resolver choques (NODE-306 con la subida por TCP y la configuración de la placa; `modbusTcpRemote` → `modbusTcpMaster`) | Compila, tests en verde, el JWPLC sube y corre Test435 igual que hoy |
| U1 | Maestro TCP en el JWPLC (`link_up()`, sockets) | Lee y escribe al «Servidor Modbus TCP» del JW Modbus Tool; reconecta al cortar el cable |
| U2 | Dispositivos RTU: «Remote Device» en Serial2 atendido por el motor del HAL; Remote I/O en el mismo bus | Las pruebas S1–S3 pasan configurando los equipos como dispositivos |
| U3 | (Opcional) bloques `JW_MB_READ` / `JW_MB_WRITE` | Un pedido puntual desde el programa sin frenar los cíclicos |
| U4 | Guía de usuario y VPP firmado | Un usuario configura un sensor siguiendo la guía |

Banco: el mismo de A21 más el «Servidor Modbus TCP» del JW Modbus Tool (puerto 502) para U1.

## 8. Bitácora

### U0 · fusión de la 4.4.1 en el editor (11/12/2026)

```text
U0_MERGE_RESUELTO=PASS        # [ejecutado] git merge --no-commit v4.4.1, 21 archivos en conflicto resueltos; sin commit todavía
U0_TSC=PASS                   # [ejecutado] npx tsc --noEmit sin errores (tras npm install: zod 4.6.7, Electron 45.5.0, STruC++ 1.0.0)
U0_LINT_FORMAT=PASS           # [ejecutado] eslint 0 errores y prettier --check en los archivos resueltos
U0_I18N=PASS                  # [ejecutado] npm run i18n:check: 1469/1469 traducidos
U0_ARCH=PASS_CON_PREEXISTENTES  # [ejecutado] 11 violaciones, ninguna nueva (ver abajo)
U0_JEST=PASS_CON_ENTORNO      # [ejecutado] 18 722 pasan; 77 fallan en 13 suites, todas por el entorno Windows (abajo); 2 tests ajustados al fork
U0_PLACA=PASS_PHYSICAL        # [ejecutado por el usuario] Test435 compila y sube desde el editor 4.4.1-jwplc.1; la placa se comporta igual
                              # que antes (BUS rojo TMO solo porque el JW Modbus Tool no estaba conectado)
```

Resolución de conflictos:

| Archivo | Cómo quedó |
|---|---|
| `package.json`, `release/app/package.json`, locks, `app-version.ts` | Nombre y descripción JWPLC, versión `4.4.1-jwplc.1` |
| `hardware-module.ts`, `modbus-server-profile/resolve.ts` | `boardHardwareFromManifestDevice` y `debuggerUart` de upstream + nuestras `serialPortLabels` |
| `compile/pipeline.ts` | Carga por TCP de JWPLC + `modbusMasterConfigH` de upstream; se mantiene el `skeleton` finalizado del HMI |
| `workspace-activity-bar/default.tsx` | «Subir con HMI» (JW) + conexión al subir de upstream (NODE-306); `handleUpload` recibe `includeHmi` |
| `element-card/index.tsx` | Remote Devices según capacidades de la placa (upstream), mensaje traducido; se quita la condición vieja `isJwplcTarget` |
| `board.tsx` | Imports de ambos; vista previa JW (arriba, con lanzador del HMI) con la imagen nueva de upstream; diálogo de cambio de placa de upstream (dispositivos que la placa no corre) con el primer párrafo traducido |
| `form-layout.tsx` | Campos JWPLC (`communication-port`, `jwplc-device-discovery`) + `uart-pin-map` de upstream |
| `ladder/index.tsx` | Zoom JW + `useDebugRungsOnScreen` de upstream (mide en pantalla, no le afecta el zoom) |
| `workspace-screen.tsx` | `consolePanelTabs` (consola acoplable JW) + `onVisibleKeysChange` de upstream |
| `selectable-cell.tsx` (×2), `remote-device/index.tsx`, `orchestrators-list.tsx`, `variables-panel`, `explorer/project.tsx`, `save-actions.ts` | Estructura de upstream con nuestras traducciones (`tr`) reaplicadas |

`validate:arch`: 7 violaciones en `__tests__/ld-relayout-corpus` (archivos iguales a upstream; el validador excluye `__tests__/` con `/` y en
Windows la ruta lleva `\`) y 4 imports del HMI JWPLC (`jwplc-hmi`) que ya estaban antes de la fusión.

Jest (`--maxWorkers=12`, prioridad baja, sin coverage; 703 s): 1037 archivos, 18 960 tests. Tests nuevos de upstream ajustados al fork:

- `modbus-defines-rs485-pins.test.ts`: espera también `#define MBSERIAL_IFACE_IS_SERIAL2` (JWPLC reserva el UART del Backplane, `f4cece27b`).
- `upload-connect-offer.test.tsx` (2 casos): el motivo de «Build and upload» deshabilitado se lee del atributo `title` de la fila; el fork
  quitó el tooltip de Radix del menú de compilación (arreglo de «Maximum update depth»).

Fallas restantes, todas del entorno Windows de la PC de trabajo:

| Causa | Suites (tests) |
|---|---|
| Rutas con `\` o `C:\` donde el test espera `/` | `board-info-resolver` (11), `arduino-cli-config` (4), `debug-map-path` (1), `cloud-build-workspace` (1), `cloud-project-data` (1), `widget-libraries` (1) |
| `symlink` sin permiso (EPERM, Windows sin modo desarrollador) | `vendor-document/serve` (23), `desktop-shipped-objects` (no arranca) |
| `python3` no instalado | `shm-type-map` (23), `injectPythonRuntime` (2) |
| `make` no instalado | `license-id-host` (1) |
| Sin build empaquetado (`dist/main/main.js` en el asar) | `release-scripts` (3) |
| Script de descarga lanzado como en Unix | `download-python-runtime` (4) |

Hallazgos para U1 (maestro TCP) `[visto]`:

- `bm_net::link_up()` no tiene rama `MBETH_JWPLC`: con `BOARD_ESP32` caería en `ETH.linkUp()` (Ethernet RMII del ESP32, no el W5500).
  Debe usar `JWPLC_Ethernet.isReady()`.
- `baremetal_net.h` ya elige `EthernetClient` de `JWPLC_Ethernet` con `MBETH_JWPLC`, pero eso deja `BM_NET_CONNECT_CLIENT`:
  `Connection::start()` llama a `connect()` y espera hasta el timeout del dispositivo **dentro del ciclo**. `JWPLC_Ethernet` ya ofrece
  `beginConnectAsync`/`pollConnectAsync` y `beginStopAsync`: el JWPLC necesita su propio modo de `Connection` con ellos.
- Manifest: `modbusTcpRemote` → `modbusTcpMaster: true` y `networkSockets`.

Pendiente de E5 `[visto]`: para placas con VPP, `modbusRtuMaster` sale del preset (activo) y no se puede apagar desde el manifest; el
perfil lo limita a las UART libres, que en el JWPLC es `Serial2` (RS-485 del Backplane). Hasta U2 hace falta una comprobación antes de
compilar que rechace un Remote Device RTU en `Serial2` del JWPLC (hecha en U1).

### U1 · maestro Modbus TCP con `JWPLC_Ethernet` (11/12/2026)

```text
U1_FIRMWARE=PASS              # [ejecutado] Test435 + maestro TCP de prueba compila: 583 081 B flash, 267 196 B RAM libre
U1_SIMBOLOS=PASS              # [ejecutado] nm: Connection::advance (modo JWPLC), beginConnectAsync/pollConnectAsync, beginWriteAsync, cancelStopAsync
U1_E5_GUARDA=PASS             # [ejecutado] jest modbus-master-profile 232/232 (2 tests nuevos del JWPLC)
U1_MANIFEST=PASS              # [ejecutado] modbusTcpMaster: true, networkSockets: 3; JSON válido, EOL LF
U1_VPP_FIRMADO=PASS           # [ejecutado] out/jwplc-basic-openplc-a21-u1-tcp.jwcontrol-signed.vpp, 16 archivos, verificación local OK
U1_PLACA=PASS_PHYSICAL        # [ejecutado] T1, T2, T3 y depurador a la vez (11/12/2026); T4-T5 (14/12/2026)
U1_SOCKETS_DEPURADOR_TCP=PENDING  # networkSockets: 3 sin confirmar con el depurador por TCP (en el banco iba por USB)
```

Cambios:

| Dónde | Qué |
|---|---|
| `Baremetal/baremetal_net.h` | Modo nuevo `BM_NET_CONNECT_JWPLC` con `MBETH_JWPLC`; la `Connection` guarda su propia copia del frame (`tx_`, 260 B) |
| `Baremetal/baremetal_net.cpp` | `link_up()` = `JWPLC_Ethernet.isReady()` (en caché, sin SPI). `Connection` con `beginConnectAsync`/`pollConnectAsync`, `beginWriteAsync` sobre `tx_`, `jwplcProbeSocketStatus` (bus ocupado = «más tarde», no «perdida») y `cancelStopAsync` (cierra sin esperar FIN). Sin `<ETH.h>` en el JWPLC |
| `modbus-master-profile/profile.ts` | En el JWPLC Basic `Serial2` no se ofrece para RTU (lo usa el maestro del Backplane): el JWPLC solo ofrece Remote Devices TCP; un dispositivo RTU se rechaza antes de compilar (`transportIssues`) |
| VPP `manifest.json` | `modbusTcpRemote` → `modbusTcpMaster` (true en el JWPLC, false en el esclavo Remote I/O) y `networkSockets: 3` |

Por qué no el `connect()` de upstream: con `MBETH_JWPLC` quedaba `BM_NET_CONNECT_CLIENT`, cuyo `Connection::start()` espera el
`connect()` hasta el timeout del dispositivo dentro del ciclo. Y `BM_SEND_NO_ROOM` el maestro lo cuenta como poll fallido: con el bus SPI
compartido (TFT) `availableForWrite()` da 0 aunque haya espacio, por eso el modo JWPLC no pregunta espacio y deja que el motor de
`JWPLC_Ethernet` espere TX y bus sin bloquear.

`networkSockets: 3` `[inferido]`: el W5500 tiene 8; el servidor Modbus TCP usa 1–2 (escucha + cliente), el descubrimiento 1 (UDP) y el
DHCP 1 al renovar. Se confirma en el banco con el depurador por TCP abierto a la vez.

Banco U1:

1. Instalar el VPP firmado, `npm run dev` en `…/feature/upstream-4.4.1`.
2. JW Modbus Tool: «Servidor Modbus TCP» en la PC, puerto 502, Unit ID 1 (permitir en el firewall de Windows).
3. Test435: Remote Device TCP con la IP de la PC, puerto 502, Slave ID 1, timeout 1000 ms, Reconnect; grupo FC03 HR 0–1 cada 500 ms
   → `%IW`; grupo FC16 HR 10 → `%QW`. Programa: `tcp_out := tcp_in0 + 1`.

| Prueba | Qué se mira | Resultado |
|---|---|---|
| T1 | Lectura: cambiar HR0 en el JW Modbus Tool → cambia en el depurador | PASS_PHYSICAL (HR0 = 10 y 50 se ven en `tcp_in0` del depurador) |
| T2 | Escritura: HR10 del JW Modbus Tool = HR0 + 1 | PASS_PHYSICAL (HR0 = 10 → HR10 = 11; HR0 = 50 → HR10 = 51) |
| T3 | Servidor detenido → las entradas según `errorHandling`; reconecta solo al volver | PASS_PHYSICAL (reconecta solo; no se miró el valor de las entradas durante el corte) |
| T4 | Cable del JWPLC desconectado y reconectado → reconecta solo | PASS_PHYSICAL (14/12): ~10 s sin cable; al reconectar `tcp_slave` vuelve solo y acepta lecturas y escrituras nuevas |
| T5 | El ciclo no se frena: Backplane (BUS, «Bus»), botonera y TFT normales mientras el servidor está caído | PASS_PHYSICAL (14/12): servidor TCP detenido → «Bus» sigue `7/7 OK 89% 218ms`, Q0_3–Q0_5 encendidas; botonera no anotada |
| T6 | Depurador por TCP abierto a la vez que el maestro (sockets) | PASS_PHYSICAL con el depurador conectado a la vez, **por USB** (14/12, R7). Pendiente repetir con el depurador por TCP para confirmar `networkSockets: 3` |

Resultado del banco (11/12/2026) `[ejecutado]`:

- Red: JWPLC `192.168.0.6` por cable al router; PC `192.168.0.180` por Wi-Fi en el mismo router (ping 3–7 ms). JW Modbus Tool
  0.2.0, «Servidor Modbus TCP» en `0.0.0.0:502`, MBAP, dispositivo virtual ID 1.
- Contadores: 728 peticiones, 728 respondidas, 0 excepciones, 0 ignoradas, 0 fallas; 1 cliente TCP.
- Trama de lectura: `01 03 00 00 00 02` → `01 03 04 00 0A 00 0B` (HR0 = 10, HR1 = 11).
- Trama de escritura: `01 10 00 0A 00 01 02 00 0B` → `01 10 00 0A 00 01` (HR10 = 11 = HR0 + 1). El identificador de transacción
  MBAP sube de uno en uno (`05 D1` … `05 DA`), sin huecos ni repeticiones.
- T1/T2: con HR0 = 50 en el JW Modbus Tool, HR10 pasa a 51; el depurador del editor muestra `tcp_in0` y la suma en `tcp_out`.
- T3: «Detener servidor TCP» → las peticiones dejan de llegar; «Iniciar servidor TCP» → el contador sigue subiendo sin reiniciar el
  JWPLC ni volver a subir el programa (Reconnect del maestro).
- Depurador del editor conectado mientras el maestro TCP sondea: valores correctos, sin cortes (regla E5 del jefe: no afectar el
  depurador ni las conexiones).
- Período medido en el tráfico: FC03 cada 489–530 ms (configurado 500 ms); FC16 cada 407–672 ms.
- El LED BUS de la TFT sigue rojo con «TMO»: es el bus RS-485 (`JWPLC_RS485`/Modbus RTU de los módulos sensores de `prueba_s2`), que
  no tiene esclavo conectado en este banco. El maestro TCP no pasa por ese indicador (`JWPLC_Display.cpp`,
  `computeAutomaticBusDiagnosticCode`).

### U2 · Remote Devices RTU en Serial2 con el motor del HAL (11/12/2026)

```text
U2_FIRMWARE=PASS              # [ejecutado] Test435 + Remote Device TCP y RTU de prueba compila: 586 045 B flash, 266 100 B RAM libre
U2_SIMBOLOS=PASS              # [ejecutado] nm: hardwareMbRtuBegin/Submit/Result/Cancel fuertes (T) del HAL; sin begin_bus de upstream
U2_PERFIL=PASS                # [ejecutado] jest modbus-master-profile 231/231: el JWPLC ofrece TCP y RTU en Serial2
U2_VPP_FIRMADO=PASS           # [ejecutado] out/jwplc-basic-openplc-a21-u2-rtu.jwcontrol-signed.vpp, 16 archivos, verificación local OK
U2_PLACA=PASS_PHYSICAL        # [ejecutado] R1-R2 (11/12/2026); R3, R4, R5 y R7 (14/12/2026)
U2_R6_SIN_BACKPLANE=DEFERRED  # proyecto sin módulos en el Backplane: se deja para después (usuario, 14/12/2026)
```

Cómo queda (un solo maestro en el RS-485, regla E5):

```text
modbus_master.cpp (upstream)        elige el grupo vencido, parte en pedidos, valida la respuesta, copia a %IW/%IX en el scan
  └─ modbus_master_rtu.cpp          modo MB_MASTER_RTU_EXTERNAL (JWPLC_BASIC): no abre la UART; deja cada PDU en el HAL
       └─ hardwareMbRtu* (HAL)      buzón de un pedido; lo envía con JWPLC_ModbusRTU (ASYNC) en su turno del bus
            └─ turnos de Serial2    Remote I/O ↔ bloques genéricos ↔ Remote Devices, como los bloques de S1-S3
```

| Dónde | Qué |
|---|---|
| editor `Baremetal/modbus_config.h` | `MB_MASTER_RTU_EXTERNAL` con `JWPLC_BASIC` |
| editor `Baremetal/modbus_master_rtu.h/.cpp` | Modo externo: cada bus pide `hardwareMbRtuBegin` en el primer RUN (uno solo servido); el pedido se arma con `mb_master_next_request` y vuelve por `mb_master_accept`/`mb_master_fail`. Ganchos débiles: un HAL sin ellos compila y el dispositivo no sondea. El camino de upstream (UART propia) queda igual para las demás placas |
| editor `modbus-master-profile/profile.ts` | Se quita la guarda de U1: el JWPLC vuelve a ofrecer RTU en `Serial2` (el depurador sigue en `Serial`) |
| VPP `hal/jwplcbasic.cpp` | Buzón (`hardwareMbRtuSubmit`/`Result`/`Cancel`): FC01–06, 15 y 16 con la API de `JWPLC_ModbusRTU`, respuesta rearmada como PDU. Turno propio en el bus junto a genéricos y Remote I/O (en reposo se alternan). Estado por Slave ID (fuera de línea tras 3 fallos) en el LED BUS y en la línea «Bus» (un caído figura como `S0`). `jwplcBeginBusMaster()` sale de `hardwareInit()` para que, sin módulos en el Backplane, el primer Remote Device RTU inicie Serial2 con su propio formato |

Formato del bus: con módulos en el Backplane manda la sección «RS-485 (Serial2) · Backplane»; un Remote Device RTU con otra velocidad
o formato no sondea y el LED BUS muestra «SER» `[inferido]` (código `0xFE`, rama por defecto de `computeAutomaticBusDiagnosticCode`).
Sin módulos, el bus toma el formato del dispositivo. Pendiente: que el editor lo avise antes de compilar (comparar con
`backplane_rtu` del VPP en `checkModbusMaster`).

Banco U2 (JW Modbus Tool como esclavo RTU por el adaptador USB-RS485, igual que S1–S3):

1. Firmar e instalar el VPP; `npm run dev` en `…/feature/upstream-4.4.1`.
2. JW Modbus Tool, «Puerto serie»: COM del adaptador, Modbus RTU, mismo formato que el Backplane de Test435 (9600 8N2); dispositivo
   virtual ID 2 con HR 0–10.
3. Test435: Remote Device `rtu_sensor`, Modbus RTU, `Serial2`, 9600, sin paridad, 8 bits, **2 bits de parada**, Slave ID 2, timeout
   250 ms; grupo FC03 HR 0–1 cada 500 ms → `rtu_in0`, `rtu_in1`; grupo FC16 HR 10 → `rtu_out`. Programa: `rtu_out := rtu_in0 + 2`.

| Prueba | Qué se mira | Resultado |
|---|---|---|
| R1 | Lectura FC03: HR0 del simulador → `rtu_in0` en el depurador | PASS_PHYSICAL (HR0 = 10 llega y se usa en la suma) |
| R2 | Escritura FC16: HR10 = HR0 + 2 | PASS_PHYSICAL (HR10 = 12) |
| R3 | Bus mixto: módulos genéricos de `prueba_s2` + Remote Device RTU + Remote Device TCP a la vez; ninguno se frena | PASS_PHYSICAL (14/12): Remote I/O + 5 genéricos + `rtu_sensor` + `tcp_slave`, todo «Respondida»; «Bus» `7/7 OK 88% 220ms`; períodos de 500 ms `[no verificado]` en el tráfico |
| R4 | Equipo RTU caído (ID 3 quitado del simulador) → LED BUS rojo «TMO», entradas según «Al perder comunicación»; vuelve solo | PASS_PHYSICAL (14/12): rojo `TMO` en ~1 s, `6/7 S0`, `rtu_in0` conserva el último valor, los demás siguen; al recrear el ID 3 vuelve solo y la escritura se reanuda |
| R5 | Remote Device con 1 bit de parada (distinto del Backplane) → no sondea, LED BUS «SER» | PASS_PHYSICAL (14/12): LED BUS rojo `SER`, «Bus» `6/7 S0 88% 188ms`; de vuelta a 2 bits, todo normal |
| R6 | Proyecto sin módulos en el Backplane: el Remote Device solo inicia Serial2 con su formato | DEFERRED (se deja para después) |
| R7 | Depurador y maestro TCP sin cambios mientras el RTU sondea (regla E5) | PASS_PHYSICAL (14/12): depurador por USB, valores al día sin cortes, con RTU y TCP sondeando |

Resultado del banco (11/12/2026) `[ejecutado]`, tráfico del simulador del JW Modbus Tool (solo el dispositivo virtual ID 2):

- Lectura: `02 03 00 00 00 02 C4 38` → `02 03 04 00 0A 00 08 E8 F7` (HR0 = 10, HR1 = 8).
- Escritura: `02 10 00 0A 00 01 02 00 0C B2 0F` → `02 10 00 0A 00 01 21 F8` (HR10 = 12 = HR0 + 2). Las tramas del maestro de
  upstream salen por el motor del HAL con CRC válido y el simulador las responde todas.
- Un solo maestro en Serial2: las tramas del ID 2 (Remote Device) y las del ID 1 (bloques genéricos de `prueba_s2`: FC03, FC04,
  FC10, FC02 y FC0F) se alternan una a una, sin solaparse. El simulador no tenía el ID 1, así que esas quedan «Ignorada» (timeout).
- Tiempos: una transacción del ID 2 tarda ~25 ms (9600 8N2); cada bloque del ID 1 ocupa ~280 ms (timeout de 250 ms). Con el bus
  cargado por esos timeouts, el FC03 del ID 2 sale cada 829–840 ms (configurado 500 ms) y el FC16 cada 277–554 ms. `[inferido]`
  Es el comportamiento esperado del turno compartido (§4.4 del plan de sensores): los equipos sin respuesta consumen bus; con el ID 1
  respondiendo, el período se acerca al configurado. Se confirma al repetir R3.

Banco R3-R7 (14/12/2026). Cambios en Test435 respecto del banco anterior, hechos por el usuario en el editor:

- `rtu_sensor` pasa a **Slave ID 3**: el Remote I/O del Backplane (slot 7 en la pantalla, índice 6 en `slots`) también usa el
  ID 2. Los 5 bloques genéricos siguen con el ID 1 (su campo es `deviceId`; el `slaveId` que aparece en sus `slotsConfig` es un
  resto sin efecto).
- Grupo `escribir_hr` de `rtu_sensor`: ciclo de 100 ms → **500 ms** (diálogo del lápiz del grupo, «Cycle Time (ms)»).
- `prueba_s2`: se descomenta `tcp_out := tcp_in0 + 1`.
- El editor reasignó las direcciones de los Remote Devices (`rtu_sensor` quedó en `%IW6–%IW7` y `%QW2`). El programa no cambia:
  declara las variables por alias (`rtu_in0 : INT AT rtu_in0`).
- JW Modbus Tool: los dispositivos virtuales responden a la vez por el COM y por TCP. COM7 9600 8N2 + «Servidor Modbus TCP» en el
  puerto 502, con ID 1 Genérico (bloques genéricos por RTU y `tcp_slave` por TCP), ID 2 «REMOTE IO» e ID 3 Genérico (`rtu_sensor`).

Resultado R3 `[ejecutado]`, tráfico del simulador (unos 110 ms, todo «Respondida»):

| Hora | ID | Quién | Trama |
|---|---|---|---|
| .955 | 2 | Remote I/O | FC0F `02 0F 00 00 00 08 01 00 BE 80` |
| .962 | 1 | `tcp_slave` (TCP, MBAP tx `025E`) | FC10 HR10 = `000B` (11 = HR0 10 + 1) |
| .978 / .999 | 2 | Remote I/O | FC01, FC02 |
| .023 | 3 | `rtu_sensor` | FC10 `03 10 00 0A 00 01 02 00 06 3F 98` (HR10 = 6 = HR0 4 + 2) |
| .044 | 1 | bloque genérico (slot 5) | FC02 DI 0–3 |
| .067 | 2 | Remote I/O | FC0F (siguiente ronda) |

- Un solo maestro en Serial2: en cada ronda del Remote I/O (FC0F → FC01 → FC02) el HAL intercala un turno del Remote Device y uno
  de un bloque genérico. FC0F al Remote I/O cada ~112 ms (fail-safe del esclavo: 1000 ms). Transacción RTU: 21–23 ms a 9600 8N2.
- La trama TCP cae entre las del serie sin frenarlas.
- Placa: «Bus» `7/7 OK 88% 220ms` (5 genéricos + Remote I/O + `rtu_sensor`; S3 T1 daba 181–190 ms con 6 equipos, +~30 ms = una
  transacción de `rtu_sensor`). Q0_3, Q0_4 y Q0_5 (`COM_OK` de los genéricos) encendidas. Q0_6 apagada porque la DI0 del ID 2
  estaba en 0 (FC02 del ID 2 responde `00`). En el depurador y en el simulador: `rtu_out` = HR0 + 2 y `tcp_out` = HR0 + 1.
- `RTU: no usado` en la pantalla de sistema es la línea del **servidor** Modbus RTU del proyecto (`JWPLC_SysScreen.cpp`), que Test435
  no tiene; no habla del maestro. Mejora opcional: mostrar «RS-485: maestro del Backplane» (§4.2 del plan de sensores, no hecho).
- `[no verificado]`: períodos de 500 ms del ID 3 y del ID 1 medidos en un tramo largo del tráfico.

Resultado R4 `[ejecutado]` (en vez de detener el simulador, que tumba a todos, se quitó solo el ID 3):

- LED BUS de verde a rojo fijo `TMO` en ~1 s. «Bus» `6/7 S0 94% 443ms`: el caído figura como `S0` (un Remote Device no tiene slot)
  y la ronda suma su timeout de 250 ms, como en S3 T3.
- `[inferido]` ~1 s porque los dos grupos de `rtu_sensor` (500 ms cada uno) suman fallos al mismo Slave ID y caen tras 3 seguidos (D10).
- `rtu_in0` se queda con su último valor (4), como pide «keep-last-value». Q0_3, Q0_4 y Q0_5 siguen encendidas; `tcp_slave`
  sigue respondiendo.
- ID 3 recreado: responde solo, LED BUS verde, «Bus» `7/7 OK 87% 211ms`. Con HR0 = 30, HR10 = 32: la escritura se reanuda sola.
  Tiempo de vuelta no medido.

Resultado R5 `[ejecutado]`: `rtu_sensor` con 1 bit de parada (Backplane en 8N2). El HAL no lo atiende (`hardwareMbRtuBegin` compara
velocidad y formato con el Backplane y marca `jwplcExtLineMismatch`) y lo cuenta como caído con el código `0xFE`: LED BUS rojo **`SER`**
(confirma lo que en U2 estaba `[inferido]`), «Bus» `6/7 S0 88% 188ms` (la ronda vuelve a la de S3, ~185 ms, porque `rtu_sensor` no
ocupa el bus). El editor compiló sin avisar: es lo que cubre U2b. Vuelto a 2 bits de parada y subido, todo normal.

Resultado R7 `[ejecutado]`: depurador del editor **por USB** conectado mientras sondean los genéricos, el Remote I/O, `rtu_sensor` y
`tcp_slave`: valores al día y sin cortes (regla E5).

Resultado U1 T4 y T5 `[ejecutado]` (14/12/2026), con el bus mixto de R3 en marcha:

- T4: cable Ethernet del JWPLC fuera ~10 s y reconectado → `tcp_slave` reconecta solo; cambiar HR0 en el simulador se refleja en
  HR10. Lo RTU no se ve afectado.
- T5: «Detener servidor TCP» → «Bus» sigue `7/7 OK 89% 218ms` y Q0_3–Q0_5 encendidas: el maestro TCP caído no frena el ciclo ni el
  bus RS-485. Botonera no anotada.

Pendientes del banco U1/U2: R6 (proyecto sin módulos en el Backplane, para después), T6 con el depurador por TCP (`networkSockets: 3`),
períodos de 500 ms en un tramo largo del tráfico y tiempo de vuelta en R4.

### U2b · el editor avisa antes de compilar (14/12/2026)

```text
U2B_JEST=PASS                 # [ejecutado] backplane-bus-devices 15/15, backplane-bus-messages 2/2, generate-vendor-plugin-config sin cambios
U2B_TSC_LINT_FORMAT=PASS      # [ejecutado] tsc --noEmit exit 0; eslint y prettier --check en los archivos tocados
U2B_ARCH=PASS_CON_PREEXISTENTES  # [ejecutado] 11 violaciones, las mismas de U0; ninguna de los archivos nuevos
U2B_I18N=PASS                 # [ejecutado] 1472/1472 traducidos; 28 entradas sin uso (igual que antes)
U2B_VPP_FIRMADO=PASS          # [ejecutado] out/jwplc-basic-openplc-a21-u2b-avisos.jwcontrol-signed.vpp, 16 archivos, verificación local OK
                              # (con permiso del usuario, 14/12); sin este VPP el editor no comprueba nada
U2B_EDITOR_MANUAL=PASS        # [ejecutado por el usuario] casos A-D en el editor (npm run dev) con el VPP u2b instalado, 14/12/2026
```

Decisiones del usuario (14/12): formato distinto del bus = **error** (el dispositivo nunca se sondearía, R5); Slave ID repetido =
**aviso**. Lo que el editor necesita saber lo **declara el VPP**, no se escribe en el código del editor.

| Dónde | Qué |
|---|---|
| VPP `manifest.json` | `moduleSystem.busLine`: `section` `backplane_rtu`, `baudField` `baud_rate`, `formatField` `serial_format`, `defaultBaud` 115200 y `defaultFormat` `8N1` (lo que usa el HAL si el proyecto no guardó nada) |
| VPP `screens/jwplc-basic-remote-io.json` y los 4 `modbus-rtu-*.json` | `"busUnitId": true` en el campo del Slave ID (`slaveId` y `deviceId`) |
| editor `backend/shared/utils/vpp/backplane-bus-devices.ts` (nuevo) | `backplaneBusDeviceIssues`: por cada Remote Device RTU en un UART que un módulo del Backplane ocupa (`exclusiveSerialPort`): velocidad o formato distinto de `busLine` → error `line-mismatch`; Slave ID igual al de un módulo → aviso `unit-id-exclusive` (campo con `uniqueAcrossSlots`, el Remote I/O) o `unit-id-shared` (bloque genérico: puede ser el mismo equipo). Sin módulos en ese UART no revisa nada (R6). Sin `busLine` en el manifest solo revisa el Slave ID |
| editor `generate-vendor-plugin-config.ts` | `resolvedSlotFields`: campos del slot con el valor que se codifica (guardado o por defecto), para leer el Slave ID igual que el firmware |
| editor `main/modules/backplane-bus-messages.ts` (nuevo) | Textos con `tr()`. Los mensajes de la consola de compilación no se traducían en ningún lado; el backend del editor no puede importar `locales` (capa `assets`) pero sí `main`, que sí puede |
| editor `compiler-module.ts` | `buildVppArduinoModuleConfig` recibe los Remote Devices: errores junto a los de `validateExclusiveSerialPorts` (detienen la compilación) y avisos a la consola |
| editor `locales/es/ui.json` | 3 textos traducidos |

Ejemplo (Test435 con `rtu_sensor` en 1 bit de parada): *El dispositivo remoto "rtu_sensor" usa 9600 8N1 en Serial2, pero el bus del
Backplane en ese puerto está en 9600 8N2. El dispositivo nunca se sondearía. Pon la misma velocidad y el mismo formato en el dispositivo y
en el bus del Backplane.*

Prueba manual `[ejecutado por el usuario]` (14/12/2026), Test435 compilado desde el editor con el VPP
`out/jwplc-basic-openplc-a21-u2b-avisos.jwcontrol-signed.vpp` instalado:

| Caso | `rtu_sensor` | Resultado |
|---|---|---|
| A | 1 bit de parada | PASS: error en español («usa 9600 8N1 en Serial2, pero el bus del Backplane en ese puerto está en 9600 8N2…») y «Invalid backplane module configuration. Stopping compilation process.» |
| B | Slave ID 2 | PASS: aviso «…el mismo que el slot 7 del Backplane (JWPLC Basic Remote I/O). Sus pedidos llegarían a ese módulo…»; compila y sube |
| C | Slave ID 1 | PASS: 5 avisos, uno por slot genérico (2 a 6) con el nombre de cada módulo; compila y sube |
| D | Slave ID 3, 2 bits de parada | PASS: sin avisos; compila, sube y el bus queda como en R3 |

En B y C el LED BUS quedó rojo `TMO` con «Bus» `0/7 S7 99% ~1750ms` porque el simulador estaba cerrado (7 timeouts de 250 ms por ronda);
no tiene que ver con U2b.

Límite `[visto]`: la comprobación corre en la compilación del editor de escritorio, igual que `validateExclusiveSerialPorts`; la CLI
(`openplc-cli compile`) no pasa por `compiler-module.ts`.

### U2c · la línea «Bus» muestra el Slave ID del equipo caído (14/12/2026)

```text
U2C_FIRMWARE=PASS             # [ejecutado] Test435 compila con el HAL y JWPLC_SysScreen nuevos: 586 237 B flash, 266 068 B RAM libre;
                              # nm: JWPLC_SysScreenClass::noteBus de 6 argumentos enlazado
U2C_VPP_FIRMADO=PASS          # [ejecutado] out/jwplc-basic-openplc-a21-u2c-bus-id.jwcontrol-signed.vpp, 16 archivos, verificación local OK
U2C_PLACA=PASS_PHYSICAL       # [ejecutado por el usuario] casos 1-4, 14/12/2026
```

| Dónde | Qué |
|---|---|
| `JWPLC_SysScreen` (modo fuente, `.h`/`.cpp`) | `noteBus(online, total, offlineSlot, offlineUnit, load, roundMs)` nuevo. El primer caído se muestra como `S7 ID2` (slot del Backplane), `ID3` (Remote Device) o `SER` (Remote Device con otro formato que el bus). El `noteBus` de 5 argumentos sigue mostrando `S7` (VPP anterior). `sBus` pasa de 28 a 32 caracteres |
| VPP `hal/jwplcbasic.cpp` | `JWPLCBusSummary.offlineUnit`: `slaveId` del Remote I/O o del bloque genérico, `unit` del Remote Device, 0 si el formato no coincide |

Prueba `[ejecutado por el usuario]` con Test435 como en el caso D de U2b y el simulador abierto:

| # | En el simulador | «Bus» |
|---|---|---|
| 1 | Todo normal | `7/7 OK` |
| 2 | ID 3 quitado (`rtu_sensor`) | `6/7 ID3` (antes `6/7 S0`) |
| 3 | ID 2 quitado (Remote I/O, slot 7) | `6/7 S7 ID2 51% 392ms` |
| 4 | ID 1 quitado (5 bloques genéricos) | `2/7 S2 ID1 96% 1343ms` (el primero de los caídos es el slot 2; la ronda suma 5 timeouts) |

El caso `SER` no se puede provocar desde el editor desde U2b (no compila); queda cubierto por R5 con el texto `S0`.

### U3 · bloques JW_MB_READ / JW_MB_WRITE (librería `jw-modbus`, 14/12/2026)

```text
U3_HAL_COMPILA=PASS           # [ejecutado] Test435 con el HAL nuevo: 587 057 B flash (+820), 263 916 B RAM libre (-2 152, cola de 8 pedidos)
U3_STLIB=PASS                 # [ejecutado] tools/alpha21/jw_modbus/build-stlib.sh -> out/jw_modbus/jw-modbus.stlib (STruC++ del editor)
U3_CXX_ESP32=PASS             # [ejecutado] programa de prueba con los 2 bloques -> STruC++ -> xtensa g++ con y sin JWPLC_BASIC, sin avisos
U3_ENLACE=PASS                # [ejecutado] Test435 + chunks del .stlib llamados desde hardwareInit(): enlaza; nm muestra
                              # strucpp::JW_MB_READ::operator() y strucpp::jwplc_mb_job_submit en el ELF
U3_VPP_FIRMADO=PASS           # [ejecutado] out/jwplc-basic-openplc-a21-u3-bloques.jwcontrol-signed.vpp, 16 archivos, verificación local OK
U3_PLACA=PASS_PHYSICAL        # [ejecutado por el usuario] B1-B3 en ST, 14/12/2026
U3_SIMULADOR_130=DEFERRED     # B4: Play en el simulador del editor (cambiar el destino de Test435); cubierto en compilación sin JWPLC_BASIC
U3_LADDER=PASS_PHYSICAL       # [ejecutado por el usuario] B5: POU LD prueba_mb_ld (pines ARRAY y celdas con índice), 14/12/2026
U3_LD_ERRORES=PASS_PHYSICAL   # B5c: 0 errores nuevos en régimen (5 min y 5 escrituras); los TMO solo al arrancar (causa por medir)
U3_LD_PINES_ARRAY=PASS_PHYSICAL  # pines DATA ya no salen en rojo (editor, 14/12/2026)
```

Decisiones del usuario (14/12/2026): solo Serial2 por ahora (TCP después), datos del tamaño máximo de Modbus en vez de 32
registros, y distribución como `.stlib` que se instala con el Library Manager.

| Dónde | Qué |
|---|---|
| `tools/alpha21/jw_modbus/src/JW_MB_READ.st`, `JW_MB_WRITE.st` | Los dos bloques, con el cuerpo en `{external}` (C++). Sin `headers`: la librería sirve en cualquier build PLC |
| `tools/alpha21/jw_modbus/build-stlib.sh` | Genera el `.stlib` con `--lib-name jw-modbus --lib-namespace jw_modbus` |
| VPP `hal/jwplcbasic.cpp` | Cola de 8 pedidos (`JWPLCJob`, 125 palabras cada uno) con su turno en `jwplcServiceRemoteRtu()`, alternado con los bloques genéricos y los Remote Devices como ya se alternaban esos dos. API `strucpp::jwplc_mb_job_submit()` / `jwplc_mb_job_poll()` |

Cómo llama el bloque al HAL `[visto]` + `[ejecutado]`: STruC++ emite el código `{external}` tal cual dentro del método del bloque, en
`namespace strucpp`, y el editor lo compila en `src/` junto al HAL (`src/arduino.cpp`). El bloque declara las dos funciones dentro
de su cuerpo (una declaración en un bloque nombra al espacio de nombres que lo contiene, `strucpp`) y el HAL las define en
`namespace strucpp`, el mismo patrón que `strucpp::external_variable` del runtime de STruC++. Las llamadas van bajo
`#if defined(JWPLC_BASIC)` (`-D` del `boards.txt`): en el simulador del editor u otra placa el bloque termina con `STATUS` 130.
Los nombres ST llegan a C++ en mayúsculas (`id` → `ID`), por eso el cuerpo usa los nombres en mayúsculas.

Bloques (estilo TIA: flanco de subida de `REQ`; `DONE` o `ERROR` duran un scan; un flanco con `BUSY` se ignora):

| Bloque | Entradas | Salidas |
|---|---|---|
| `JW_MB_READ` | `REQ`, `UNIT` (1), `FC` (3), `ADDR`, `QTY` (1), `TIMEOUT_MS` (250) | `DONE`, `BUSY`, `ERROR`, `STATUS`, `DATA : ARRAY[0..124] OF WORD` |
| `JW_MB_WRITE` | `REQ`, `UNIT` (1), `FC` (16), `ADDR`, `QTY` (1), `TIMEOUT_MS` (250), `DATA : ARRAY[0..124] OF WORD` | `DONE`, `BUSY`, `ERROR`, `STATUS` |

| FC | Cantidad | `DATA` |
|---|---|---|
| 1, 2 | 1..2000 bits | bit i en `DATA[i / 16]`, bit `i MOD 16` |
| 3, 4 | 1..125 registros | un registro por palabra |
| 5 | 1 bobina | `DATA[0]` bit 0 |
| 6 | 1 registro | `DATA[0]` |
| 15 | 1..1968 bits | como FC 1 |
| 16 | 1..123 registros | como FC 3 |

| `STATUS` | Significado |
|---|---|
| 0 | OK |
| 5 / 6 / 7 / 8 | sin respuesta / CRC / excepción del esclavo / respuesta inválida (`JWPLCModbusRTUError`) |
| 128 | parámetros inválidos (Slave ID fuera de 1..247, FC o cantidad) |
| 129 | RS-485 no disponible (el servidor Modbus RTU del proyecto usa Serial2) |
| 130 | sin soporte en este equipo (simulador u otra placa) |
| 132 | resultado perdido (no se recogió en 10 s) |

Bus: si no hay módulos ni Remote Devices, el primer pedido abre Serial2 con el formato del Backplane (`backplane_rtu`). Con la cola
llena (8 pedidos) el bloque sigue en `BUSY` y reintenta en el scan siguiente. Los esclavos de los bloques no cuentan en la línea
«Bus» ni en el LED BUS: el diagnóstico es `ERROR`/`STATUS` del bloque `[decisión de diseño]`. Límite: sin módulos, si un Remote
Device RTU abre el bus antes que el bloque, el bloque usa el formato de ese dispositivo.

Banco `[ejecutado por el usuario]`, 14/12/2026: Test435 con el VPP `a21-u3-bloques`, la librería instalada con el Library Manager y,
en `prueba_s2` (ST), una instancia `mb_rd` (`REQ := NOT mb_rd.BUSY`, ID 3, FC 3, HR0..HR9: lectura continua) y otra `mb_wr`
(`REQ := mb_go_wr`, ID 3, FC 16, HR20 = `rtu_in0 + 100`), con contadores de `DONE`/`ERROR` y el último `STATUS` de error.

| # | Prueba | Resultado |
|---|---|---|
| B1 | Lectura continua junto al Backplane (5 genéricos + Remote I/O + `rtu_sensor`) | PASS: `mb_ok_rd` sube sin parar, `mb_hr0` sigue al HR0 del ID 3; «Bus» `7/7 OK 90% 226ms` (R3: 88 % 220 ms) |
| B2 | Escritura por flanco | PASS: cada flanco FALSE→TRUE de `mb_go_wr` escribe HR20 = HR0 + 100 (`rtu_in0` lee el HR0); con `mb_go_wr` fijo en TRUE no repite (flanco, como TIA) |
| B3 | ID 3 quitado y vuelto a crear | PASS: LED BUS rojo `TMO`, «Bus» `6/7 ID3 96% 446ms` (por `rtu_sensor`; R4: 94 % 443 ms); al volver, sin errores: `mb_rd.STATUS` = 0 y `mb_err_rd` quieto en 129 (los timeouts del tiempo sin ID 3) |

En B3 la variable del programa `mb_st_rd` quedó en 5 porque el programa la copia solo cuando hay `ERROR`; la salida `STATUS` del
bloque vuelve a 0 con cada lectura buena.

B5 · los mismos bloques en Ladder (14/12/2026). El POU `prueba_mb_ld` se generó con el código del editor (`buildBlockNode`,
`relayoutRung`, `serializePouToText`) desde un script de Jest del scratchpad, porque el editor no crea Ladder por CLI. Antes de
copiarlo a Test435 `[ejecutado]`: el transpilador del editor lo pasa a ST sin errores (`ld_rd_data := ld_rd.DATA`,
`DATA := ld_wr_data`, `ld_rd_data[0]`), ese ST compila en STruC++ con la librería y en el g++ del ESP32, y el parser del editor
relee el archivo (7 rungs, 17 variables, sin avisos).

| # | Prueba | Resultado |
|---|---|---|
| B5a | Lectura continua en LD (`┤/├ ld_rd.BUSY` → `JW_MB_READ`, `DATA` → `ld_rd_data`) junto a la del ST | PASS: `ld_cnt_ok.CV` sube sin parar, `ld_hr0` = HR0 del ID 3; «Bus» `7/7 OK 90% 210ms` |
| B5b | Escritura en LD (`TO_INT` → `ADD 100` → `TO_WORD` → `ld_wr_data[0]`, `JW_MB_WRITE` a HR21) | PASS: HR21 = HR0 + 100 con cada pulso de `ld_go_wr` |
| B5c | Errores de lectura | `ld_cnt_err.CV` = 17 contra 1183 buenas (1,4 %), los 17 TMO (`ld_cnt_tmo`), CRC/EXC/INV/otros en 0; 5 pulsos de `ld_go_wr` no los cambian: el 5 = 5 de antes fue casualidad. JW Modbus Tool: Ignoradas 0, Err CRC 0, Fallas 0, Excepciones 0. Segunda corrida: `ld_cnt_tmo` = `ld_cnt_err` = 12 y `mb_err_rd` (ST) = 12; 5 min sin escribir y luego 5 escrituras buenas: siguen en 12. PASS en régimen: los TMO ocurren al arrancar, no después |

Contadores por tipo (pedido del jefe, 14/12/2026): `prueba_mb_ld` regenerado con 19 rungs y 29 variables `[ejecutado]` (transpila
sin errores, compila en STruC++ y g++, el parser lo relee): `ld_ult_err_rd` / `ld_ult_err_wr` (último código), `EQ` de `ld_st_rd`
con 5/6/7/8 y un `CTU` por tipo (`ld_cnt_tmo`, `ld_cnt_crc`, `ld_cnt_exc`, `ld_cnt_inv`, `ld_cnt_otro`) más `ld_cnt_wr_err`.

Depurador del editor (visto en B5): la gráfica de una variable BOOL no mostraba TRUE/FALSE y la línea no caía en las guías.
`line-chart.tsx` volvió a tener el eje −0.2..1.2 del upstream (marcas en −0.2, 0.5 y 1.2, ninguna con etiqueta); la corrección del
fork (`db3d05506`, eje 0..1) se perdió en las fusiones. Se repone, y la lista de variables gana un margen derecho (`pr-2`) para que
el valor no quede pegado a la barra de scroll. Jest `variables-panel` 8/8, ESLint y Prettier OK `[ejecutado]`; falta verlo en el editor.

En el editor (capturas del 14/12/2026): los pines `DATA` (`ld_rd_data`, `ld_wr_data`) se ven en rojo aunque compila y funciona.
Gráfica BOOL con TRUE/FALSE y valores completos: PASS (confirmado por el usuario).

Causa de los pines rojos `[visto]`: el pin de la librería tiene el tipo `__INLINE_ARRAY_WORD` (nombre que STruC++ da a un array
inline en el manifiesto del `.stlib`); el LSP describe la variable como `ARRAY [0..124] OF WORD`, y `parseScopedCompletionType`
se quedaba con `ARRAY`. `validateVariableType` compara con igualdad exacta, así que no casaban y el pin salía en rojo.
Corrección en el editor (sin commit):

- `completion-type.ts` conserva el array completo (`ARRAY[0..124] OF WORD`).
- `validate-variable-type.ts` compara dos arrays por tipo de elemento, y también por rangos cuando los dos los tienen. Un
  `__INLINE_ARRAY_<T>` solo aporta el elemento.
- Verificación `[ejecutado]`: Jest de 4 suites (61 pruebas, con las nuevas), ESLint, Prettier y `tsc --noEmit`, todo OK.
- Visto en el editor por el usuario: los pines `DATA` ya no salen en rojo (PASS).

### U4 · guía de usuario, librería y VPP final (14/12/2026)

```text
U4_E3=DECIDIDO                # los módulos modbus-rtu-* del Backplane se mantienen (usuario, 14/12/2026); el VPP no cambia por E3
U4_GUIA=PASS                  # [ejecutado] A21_GUIA_MODBUS_MAESTRO_JWPLC_20261214.md; su ejemplo ST compila con STruC++ y la librería del repo
U4_LIBRERIA=PASS              # [ejecutado] libraries/jw-modbus-1.0.0.stlib = build-stlib.sh reproducible (sha256 a0f58fd1…, la probada en placa)
U4_GUIA_USUARIO=DEFERRED      # U4 se cierra sin esta prueba; queda para después (usuario, 14/12/2026)
U4_VPP_VERSION=PASS           # [ejecutado] manifest.json 2.1.0-alpha.17 -> 2.1.0-alpha.21 (compareVersions la ordena como más nueva)
U4_VPP_FIRMADO=PASS           # [ejecutado] out/jwplc-basic-openplc-2.1.0-alpha.21.jwcontrol-signed.vpp, 16 archivos, sha256 7fbea9ed…
U4_VPP_CI=PASS                # [ejecutado] verificador del editor: el .vpp y la carpeta de git archive (como el CI) dan valid
U4_PLATFORM_VPP_SHA=PENDING   # se fija en el editor al commit de platform que lleve este VPP (falta ese commit)
```

Decisiones del usuario (14/12/2026):

- E3: los 4 módulos `modbus-rtu-*` se mantienen para los proyectos que ya los usan. La guía enseña los dispositivos remotos y los
  menciona como la forma anterior.
- La librería `jw-modbus` se versiona en `openplc-editor-installers/v4.2.7/libraries/` (con `SHA256SUMS`). Como el VPP no puede
  llevar librerías `[visto]` (el manifiesto no tiene campo para eso), el usuario la instala con el Gestor de librerías.

`.gitattributes`: el `.stlib` va con `-text` (es JSON, pero su sha256 cuenta los bytes) y `SHA256SUMS` con `eol=lf`.

`[visto]` en `src/main/modules/jwplc-bundled-vpp/index.ts` (`shouldInstallBundled`): el editor instala el VPP del instalador solo
cuando falta o cuando es más nuevo que el instalado. Con `2.1.0-alpha.17` en el manifiesto, quien ya tenga ese VPP no recibe los
dispositivos remotos ni los bloques. Se sube a `2.1.0-alpha.21` y se vuelve a firmar (con permiso del usuario, 14/12/2026).

Fin de línea `[ejecutado]`: `screens/jwplc-basic-remote-io.json` tiene `eol=crlf` en `.gitattributes`, pero la copia de trabajo
quedó en LF desde U2b. El firmador firma los bytes del disco y el CI empaqueta con `git archive`, que lo pasa a CRLF: con la firma de
U3 el CI habría dado «Tampered file detected». Se pasa a CRLF, se vuelve a firmar y la carpeta de `git archive` verifica bien. Los
VPP de U2b–U3 probados en placa salieron del disco, por eso no se vio.

Claves: la privada `jwcontrol-2026` está fuera de los repos y `.gitignore` ignora ahora `*.pem` y `*.key`. En la historia de
`platform-jwplc` (público) sigue la clave `jw-control-dev` (commit `75ffe5ca`, borrada en `6ed5b19f`); el editor no confía en ella
(`trusted-keys.ts` solo tiene `openplc-2026` y `jwcontrol-2026`) `[visto]`.
