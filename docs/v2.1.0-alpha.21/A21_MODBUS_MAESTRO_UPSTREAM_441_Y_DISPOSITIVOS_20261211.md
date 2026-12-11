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
U1_PLACA=PASS_PHYSICAL        # [ejecutado] T1, T2, T3 y depurador a la vez (11/12/2026); T4-T5 pendientes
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
| T4 | Cable del JWPLC desconectado y reconectado → reconecta solo | Pendiente |
| T5 | El ciclo no se frena: Backplane (BUS, «Bus»), botonera y TFT normales mientras el servidor está caído | Pendiente |
| T6 | Depurador por TCP abierto a la vez que el maestro (sockets) | PASS_PHYSICAL con el depurador conectado a la vez; transporte del depurador (TCP o USB) no anotado |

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
