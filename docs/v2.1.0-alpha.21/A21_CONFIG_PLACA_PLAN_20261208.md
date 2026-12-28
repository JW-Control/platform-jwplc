# A21 · Pantalla «Configuración / Estado» en la placa (plan)

Fecha: 08/12/2026 · Pedido del jefe, conversado con el usuario · Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/carga-modbus-tcp`
(o una feature propia que salga de ella) · Relacionado: `A21_CARGA_MODBUS_TCP_PLAN_20261207.md`,
`A21_TCP_F3_EDITOR_SUBIDA_20261208.md` §7–§8.

```text
A21_CFG_PLACA_DISENO=IN_PROGRESS  # maqueta aprobada con cambios (§5); decisiones en §5.5
A21_CFG_PLACA_C0_MENU=PASS_PHYSICAL # nodos nuevos del MENU + PIN, firmware y Designer (§6, §6.2)
A21_CFG_PLACA_NVS=PASS_PHYSICAL   # C1: JWPLC_SysConfig + ganchos en el firmware y el HAL (§7)
A21_CFG_PLACA_MENU=PASS_PHYSICAL  # C2: pantalla de sistema en JWPLC_Display + JWPLC_SysScreen + HAL (§10)
A21_CFG_PLACA_C3_PROGRAMAS=PASS_PHYSICAL # «Programas» → recuperación con el historial abierto (§8)
A21_CFG_PLACA_C4_PIN_RED=PASS_PHYSICAL # C4: PIN en HIST_* por la red (§11)
A21_CFG_PLACA_C5_EDITOR=PASS_PHYSICAL # C5: el editor lee la configuración de la placa (§12); UI probada por el usuario el 2026-12-10
```

## 1. Qué se pide

La pantalla de reposo (idle) actual está incompleta. Se crea **otra pantalla por defecto**, diseñada con el **HMI
Designer** (que se vea bien), que funcione como **configuración y estado** del JWPLC, en **árbol**:

| Rama | Contenido |
|---|---|
| Red TCP | DHCP sí/no. Con DHCP: muestra la IP asignada. Sin DHCP: IP, máscara, puerta de enlace y DNS editables. MAC del ESP32 (solo lectura). |
| Modbus RTU | Baudios, formato (8N1, 8E1, 8O1, 8N2…), número de esclavo. |
| Programas (microSD) | Entrar a la recuperación y abrir el historial para elegir una versión desde la placa. |
| Estado | Versión del programa, IP, RUN/STOP, uso de la microSD. |

## 2. Decisiones (08/12/2026)

1. **Dónde se guarda: NVS del ESP32** (lo que en Arduino es «EEPROM»; la librería `EEPROM` del ESP32 la emula sobre
   NVS). La partición `nvs` (0x9000, 20 KB) no se borra al cargar un programa por USB ni por red; la recuperación ya lee
   la red de ahí (`jwnet`). Editar la IP desde la placa o desde OpenPLC escribe en NVS y **no toca la FRAM**: la FRAM
   queda entera para el usuario. (Hoy la IP del proyecto va compilada en el programa y el HAL la copia a `jwnet`.)
2. **Manda la configuración de la placa.** Lo editado en la placa se respeta aunque se cargue un proyecto con otra red
   o otro Modbus RTU, hasta elegir «Usar la del proyecto» (en el menú o en el editor). Como TIA Portal: la IP es del
   equipo.
3. **PIN de administrador** (4–6 dígitos, en NVS). Ver el estado es libre; editar la configuración y entrar a
   «Programas» piden el PIN. **El mismo PIN** protege el acceso por la IP al historial de la microSD (editor o página),
   antes de listar, leer, restaurar o borrar. Limitación: Modbus TCP va en claro en la LAN; el PIN es una protección
   básica, no cifrado.

Zona protegida en la FRAM (`JW_FRAM`, reservar bytes para el sistema con una función solo para desarrolladores): **no
hace falta** con la configuración en NVS. Queda como opción si más adelante el sistema necesita guardar algo en la FRAM.

## 3. Diseño propuesto

- **NVS, espacio `jwcfg`:** `src` (0 = proyecto, 1 = placa), red (`dhcp`, `ip`, `mask`, `gw`, `dns`), Modbus RTU
  (`baud`, `fmt`, `slave`), `pin` (hash), versión del formato. `jwnet` sigue siendo lo que la recuperación lee: el HAL lo
  actualiza desde la configuración vigente.
- **HAL (`vpp/hal/jwplcbasic.cpp`):** al arrancar, si `src = placa`, levanta W5500 y Modbus RTU con `jwcfg` en vez de los
  valores compilados. Respetar el mutex SPI y no llamar al W5500 ni a la SD dentro de `jwplcUIUpdate()`.
- **Pantalla:** diseñada en el HMI Designer, MENU integrado con la botonera (↑↓ moverse, OK entrar/editar, ESC volver),
  edición de IP por octetos. Revisar qué ofrece hoy la pantalla idle y si la nueva la reemplaza o se abre con una tecla.
- **Programas:** «Abrir historial» pide el PIN y reinicia en la recuperación (`esp_ota_set_boot_partition(factory)`),
  que abre el menú del historial directamente (bandera en NVS).
- **Recuperación:** usa `jwcfg` (red de la placa) y exige el PIN en `HIST_*` cuando hay uno configurado (FC nuevo
  `AUTH` o PIN en la trama).
- **Editor:** en Configuration, indicador «Configuración de red: placa / proyecto» con «Usar la del proyecto»; pedir
  el PIN para el panel «Historial del JWPLC».

## 4. Pendiente antes de empezar

- Ver la pantalla idle actual (código y Designer) y qué widgets del Designer sirven para un árbol con edición.
- Confirmar con el jefe: formato del PIN y qué pasa si se olvida (reset por USB).
- Atajo de botonera para entrar a la recuperación sin PC (OK + ESC 3 s al encender) y el comando
  `jwrec.mjs recuperacion <ip>`: se pidieron el 08/12/2026; encajan en «Programas».

## 5. Propuesta de pantalla (paso 1, 08/12/2026)

### 5.1 Lo que hay hoy

| Hecho | Fuente | Consecuencia |
|---|---|---|
| La pantalla idle es un dibujo fijo en C++: título, PWR/RUN/ERR/BUS/ETH, 8 entradas y 8 salidas, hora del RTC. No sale del Designer y no muestra IP, programa ni microSD. | `[visto]` `JWPLC_Display/src/JWPLC_IdleScreen.cpp` | La pantalla nueva no se arma sobre la idle: es otra pantalla, hecha con campos del Designer. |
| El MENU del Display ya es un árbol: 3 niveles, 64 nodos, `SUBMENU`, `VIEW` (float/int32/bool), `EDIT_NUM`, `EDIT_BOOL`, `GO_IDLE`, `GO_VIEW`, estilo tarjetas, confirmación con popup y `menuChanged()`. | `[visto]` `JWPLC_UI_Menu.h` | Sirve de base. **Faltan nodos**: texto de solo lectura (IP, MAC, versión), lista de opciones (baudios, formato), IP por octetos, PIN y acción (Aplicar, Usar la del proyecto, Abrir historial). |
| El header del Designer define símbolos globales fuertes (`jwplcHMISetup`, `jwplcUIPageEnter`, `jwplcUIUpdate`, `jwplcUIPageModeChanged`, `HMI_FIELDS`) y registra todo con setters globales (`setFields`, `setMenus`, `setUserPageCount`). | `[visto]` `examples/06.HMI_Botonera_Interactiva/JWPLC_HMI_Generated.h` | Hoy cabe **una** pantalla del Designer por firmware. Una pantalla de sistema hecha con el Designer choca con el HMI del proyecto si no se cambia el codegen o la librería. |
| La red arranca en `mbconfig_ethernet_iface()` (bloque `JWPLC_BASIC` del fork) con los `MBTCP_*` compilados; el RTU, en `Baremetal.ino` con `MBSERIAL_BAUD` / `MBSERIAL_SLAVE`. Sin `OPLC_NET_ENABLED` la red no se levanta. | `[visto]` editor `resources/sources/Baremetal/modbus_tcp.cpp:177`, `Baremetal.ino:216-246, 293` | Para que mande la placa hace falta un gancho débil en cada punto (red y RTU). |
| El RTU va por RS-485 (`Serial2`) solo sin módulos en el Backplane; `Serial` (USB) comparte puerto con la depuración. | `[visto]` VPP `manifest.json` `serialPortLabels` | La rama Modbus RTU de la placa configura el RS-485; con Backplane activo se muestra «ocupado por el Backplane». |
| `JWPLC_Display` es `precompiled=full`. | `[visto]` `library.properties` | Para cambiar el MENU se pone en modo fuente durante el alpha y el `.a` se regenera al cierre (CLAUDE.md §3.4). |

### 5.2 Maqueta

Hecha con la CLI del Designer (`jwhmi preview`, el mismo dibujo que el firmware), solo con los widgets de hoy: los
valores de IP, formato y las acciones son texto de muestra. Proyecto: `cfg_placa_maqueta/maqueta_sistema.json`.

| Estado (pantalla de inicio) | Red |
|---|---|
| ![Estado](cfg_placa_maqueta/pagina_0_Estado.png) | ![Red](cfg_placa_maqueta/pagina_1_Red.png) |
| **Modbus RTU** | **SD (programas)** |
| ![RTU](cfg_placa_maqueta/pagina_2_RTU.png) | ![SD](cfg_placa_maqueta/pagina_3_SD.png) |

- Barra de título con fecha y hora con segundos a la derecha (`DD/MM/AAAA HH:MM:SS`: dos `VALUE` DATETIME, `DD_MM_YYYY` + `HH_MM_SS`, porque el Designer no tiene un formato de fecha con segundos), una `NAV_BAR` abajo y ◄► para cambiar de página: **Estado · E/S · Red · RTU · SD**.
  `E/S` (no está en la maqueta) son 16 pilotos `BOOL` (I0.0–I0.7, Q0.0–Q0.7) para no perder lo que muestra la idle.
- **Estado** (libre, sin PIN): cuatro tarjetas — programa (nombre, versión del historial, fecha), red (IP, DHCP o
  fija, origen placa/proyecto, enlace), PLC (RUN/STOP, scan, RTU) y microSD (barra de uso, GB, versiones guardadas).
- **Red / RTU / SD**: un MENU de tarjetas cada una. Ver es libre; **OK sobre un valor o una acción pide el PIN**
  (sesión de administrador de 5 min sin teclas). Lo editado queda en borrador hasta **Aplicar** (confirmación);
  **Usar la del proyecto** borra la configuración de la placa (`src = 0`).
- Red: DHCP sí/no; con DHCP, IP / máscara / puerta de enlace / DNS se ven (asignadas) pero no se editan. MAC solo
  lectura. Aplicar guarda `jwcfg`, actualiza `jwnet` y reinicia la red (o el PLC, si reiniciar el W5500 en marcha no
  es seguro: se decide en C1).
- RTU: baudios (1200…115200), formato (8N1, 8E1, 8O1, 8N2; valor entre el centro y la derecha de la fila), **ID** del esclavo (1–247). Cambios del jefe, 08/12/2026: fecha y hora con segundos más a la derecha, «ID» en lugar de «Esclavo», formato más a la derecha.
- SD: «Historial de la microSD» (reinicia en la recuperación con el menú del historial abierto), «Entrar a
  recuperación», «Cambiar PIN».
- Con HMI del proyecto: la pantalla de sistema reemplaza a la idle como «inicio»; el HMI del proyecto se abre como
  hoy (tecla según el Designer) y ESC / tiempo agotado vuelven a Estado.

### 5.3 Cambios que hacen falta

| Fase | Dónde | Qué |
|---|---|---|
| C0 | `JWPLC_Display` (MENU, modo fuente) | Nodos nuevos: `VIEW_TEXT` (texto), `EDIT_ENUM` (lista de textos), `EDIT_IP` (4 octetos: ◄► elige octeto, ▲▼ valor), `EDIT_PIN` (dígitos ocultos), `ACTION` (OK → bandera, con confirmación). Marca de nodo protegido + gancho débil de autorización. Prueba en host (`menu-host-sim`). |
| C0 | Designer | Los mismos nodos en esquema, inspector, lienzo y codegen; **pantalla de sistema**: codegen con prefijo y sin ganchos globales, para convivir con el HMI del proyecto. Es el área de André: coordinar. |
| C1 | Librería nueva `JWPLC_SysConfig` (package) | `jwcfg` en NVS (leer, validar, guardar, PIN con hash y sal), la usan el HAL y `JWPLC_Recovery`. |
| C1 | Firmware del editor (fork) | Ganchos débiles: red (`modbus_tcp.cpp`, bloque `JWPLC_BASIC`) y RTU (`Baremetal.ino`). Lo demás vive en el HAL del VPP. |
| C2 | HAL del VPP | Pantalla de sistema (header generado), datos de Estado fuera de `jwplcUIUpdate()` (W5500 y SD en el loop con el mutex), cambio entre sistema y HMI del proyecto. |
| C3 | HAL + recuperación | PIN; «Historial» reinicia a `factory` con bandera en NVS que abre el menú del historial; atajo OK+ESC 3 s. |
| C4 | Recuperación | Red desde `jwcfg`; PIN en `HIST_*` (FC `AUTH`). |
| C5 | Editor | Indicador «Configuración de red: placa / proyecto», «Usar la del proyecto», PIN en el panel de historial. |

### 5.4 Alternativa más corta (no recomendada)

Hacer la pantalla en C++ a mano en el HAL, como la idle, sin tocar el Designer ni el MENU. Sale antes, pero no
cumple «diseñada con el HMI Designer» y deja dos formas de dibujar menús.

### 5.5 Decisiones (08/12/2026, usuario y jefe)

1. **La idle no se reemplaza: se acompaña.** La idle sigue al encender; la pantalla Configuración / Estado se abre
   desde ella con una tecla (se fija en C2) y vuelve con ESC o por tiempo. La página E/S de la maqueta sobra.
2. **Los nodos nuevos del MENU y la pantalla de sistema en el Designer se hacen en esta rama** (no André), de una vez.
3. **PIN de fábrica `0000`.** Con `jwcfg` vacío el PIN es `0000`; se cambia en SD › Cambiar PIN.
4. **Aplicar reinicia el PLC completo.** Red y RTU son valores importantes: se guardan en NVS («EEPROM») y se aplican
   al arrancar, no en caliente. **OpenPLC los debe reconocer**: el editor lee la configuración de la placa (red, RTU,
   origen placa/proyecto) al conectarse y antes de cargar, la muestra junto a la del proyecto, avisa si difieren y
   permite traerla al proyecto o «Usar la del proyecto» (C5, ampliado).

## 6. C0: nodos nuevos del MENU y bloqueo con PIN (08/12/2026)

| Pieza | Cambio |
|---|---|
| `JWPLC_Display` (`JWPLC_UI_Menu.h/.cpp`, `JWPLC_Display_API.h`) | Nodos `VIEW_TEXT` (`JWPLC_UIMenuViewText`, `char[]`), `EDIT_ENUM` (`JWPLC_UIMenuEditEnum`, índice `int32_t` + tabla de textos), `EDIT_IP` (`JWPLC_UIMenuEditIp`, `uint8_t[4]`: ◄► octeto, ▲▼ valor), `EDIT_PIN` (`JWPLC_UIMenuEditPin`, 4–6 dígitos ocultos, la edición empieza en ceros) y `ACTION` (`JWPLC_UIMenuAction`, OK → `menuChanged`). Nodo protegido con `JWPLC_UIMenuNodeLocked`; API con punto: `JWPLC_Display.setMenuLocked()`, `menuLocked()`, `menuUnlockRequested()`, `menuUnlockMenu()`, `menuUnlockNode()`. La caché de filas pasa de `float` a una clave de 32 bits (texto por hash, IP empaquetada). Macro `JWPLC_UI_HAS_MENU_A21_NODES`. |
| `JWPLC_Display/library.properties` | **Modo fuente** (sin `precompiled=full`) durante el alpha: el `.a` se regenera al cierre (`tools/alpha16/regenerate_precompiled.sh`). |
| Designer (`designer-menu.js`) | Los cinco nodos en el inspector (chips «Ver texto», «Lista», «IP», «PIN», «Acción»), propiedades propias (capacidad y texto, opciones una por línea, IP inicial, dígitos), «Protegido con PIN» para cualquier nodo (🔒 en el árbol), pintor gemelo del firmware y codegen (tabla `HMI_<NODO>_OPCIONES`, arreglos sin `&`, `JWPLC_UIMenuNodeLocked`). |
| Designer (otros) | `designer-sketch-guide.js` lee variables de arreglo y nodos envueltos; `designer-openplc-host.js` no enlaza texto/IP/PIN a variables del PLC y la lista acepta enteros; `?v=` y `CACHE_NAME` (`a17-v33`) subidos. |
| CLI | `spec.cjs`: tipos, `valueType` (`text`, `ip4`, `pin`) y propiedades nuevas; esquema y `REFERENCIA_JWHMI.md` regenerados. |

Verificación `[ejecutado]`:

- `tests/menu-host-sim.cjs` (firmware real en host): todo PASS, con 29 comprobaciones nuevas (texto en vivo, lista con vuelta, IP por octetos y ESC, PIN, acción, bloqueo y solicitud de desbloqueo).
- `tests/menu-smoke.cjs`: PASS; paridad lienzo/firmware de 54 400 px en el menú A21 en reposo y editando la IP.
- `tests/codegen-golden.cjs` y `tests/sketch-guide.test.cjs`: PASS (sin cambios en los golden).
- `tests/agent-cli.test.cjs`: las únicas fallas son las comprobaciones `nm` de `02_figuras_texto` y `04_paginas_navegacion` (ejemplos sin MENU), que ya fallaban por el entorno de esta PC.
- `jwhmi check` del proyecto `tools/alpha21/c0_menu_nodos/nodos_a21.json`: OK; compilación ESP32 real con `jwplc_local` del banco `tools/alpha21/c0_menu_nodos/A21_C0_MenuNodos/`: 502 237 bytes.

Prueba en la placa: §6.2.

Siguiente: C1 (`jwcfg` en NVS, librería `JWPLC_SysConfig`, ganchos de red y RTU) y C2 (pantalla de sistema junto a la idle).
Para C2 queda por resolver cómo se pide el PIN en cada página: el límite es de 4 MENU por pantalla y la maqueta ya usa
3 (una opción es subir el límite a 8; otra, una sola página «PIN» a la que se salta y se vuelve).

### 6.1 Espacio en la NVS de la placa (08/12/2026)

`[ejecutado]` banco `A21_C0_MenuNodos` (informe al arrancar o con `n` por serie) en la placa del usuario (COM4):
partición `nvs` en 0x9000, 20 KB = 5 páginas × 126 entradas de 32 bytes = **630 entradas; usadas 192 (30,5 %), libres
438**. Una página queda siempre reservada para la compactación, así que lo realmente disponible son ~312 entradas
(~10 KB).

| Espacio de nombres | Entradas | Qué es |
|---|---|---|
| `nvs.net80211` | 94 | Configuración WiFi que guarda el propio ESP32 (de un programa anterior con WiFi) |
| `phy` | 67 | Calibración de radio del ESP32 |
| `jwnet` | 19 | Red para la recuperación (A21 F1) |
| `jwweb` | 3 | — |
| `jwf0`, `jwrec` | 1 + 1 | Banco F0 (se puede borrar) y versión actual de la recuperación |

`jwcfg` estimado: ~15 entradas (origen, DHCP, IP/máscara/puerta/DNS como `u32`, baudios, formato, ID, hash + sal del
PIN, versión). Sobra espacio.

### 6.2 Prueba en la placa (08/12/2026, usuario, COM4)

`[ejecutado]` banco `A21_C0_MenuNodos`, registro serie 14:24–14:27:

- Bloqueado: OK sobre DHCP y sobre Aplicar no actúa; el serie informa `pide PIN (nodo 0)` y `(nodo 5)`.
- PIN `0000` + OK: `PIN correcto: desbloqueado`.
- Desbloqueado: IP editada por octetos (`192.168.0.87` → `192.168.0.88`), Formato `8N2` (índice 3), Aplicar informa
  la acción. Los valores siguen al salir y volver a entrar al menú (en RAM: guardarlos en NVS es C1).
- La MAC (`VIEW_TEXT`) se repinta sola al cambiar.
- DHCP desbloqueado no se ejercitó (no hay línea `DHCP:` en el registro); es un `EDIT_BOOL`, igual que antes de A21.

Observaciones para C2 (no son fallas del MENU):

1. **Sin aviso en la pantalla** cuando un nodo pide el PIN: el banco sólo lo informa por serie y el operador cree que
   el ítem no se puede editar. La pantalla de sistema saltará a la vista del PIN con el mensaje «Ingrese el PIN».
2. **Aplicar sin confirmación**: el nodo del banco no tiene `confirmPopupId`. En la pantalla de sistema, Aplicar lleva
   una ventana CONFIRM («¿Guardar y reiniciar el PLC?»).

## 7. C1: configuración del sistema en la NVS `jwcfg` (08/12/2026)

### 7.1 Qué entra

| Archivo | Cambio |
|---|---|
| `JWPLC/2.1.0/libraries/JWPLC_SysConfig/` (nueva, 0.1.0, en fuente) | Espacio NVS `jwcfg`: red (DHCP, IP, máscara, puerta, DNS), Modbus RTU (baudios, formato, ID), origen de cada sección (`placa`/`proyecto`) y PIN de administrador (SHA-256 con sal, de fábrica `0000`, comparación en tiempo constante). Valida antes de guardar (máscara contigua, IP no de red/difusión, puerta en la red, ID 1..247, baudios de la lista). No escribe si el valor no cambió. Nunca usa la FRAM. Núcleo puro en `jwcfg_core.*` (formato y claves en su cabecera). |
| `tools/alpha21/syscfg_host/` | Pruebas de host del núcleo con un almacén en memoria (`node run.cjs`). |
| editor `resources/sources/Baremetal/modbus_tcp.cpp` | Gancho débil `hardwareNetConfig(macFromProject, mac, &dhcp, ip, dns, gateway, subnet)` en el bloque `MBETH_JWPLC`, justo antes de levantar el W5500, con la red que compiló el proyecto (mismos valores por defecto que antes). Sin HAL que lo implemente, nada cambia. |
| editor `resources/sources/Baremetal/Baremetal.ino` | Gancho débil `hardwareSerialConfig(&baud, &config, &slaveId)` (sólo `JWPLC_BASIC` con RTU en `Serial2` = RS-485); `begin(baud, config)` admite paridad y bits de parada. El RTU en el `Serial` por defecto no se toca: es también el del depurador y debe quedar a la velocidad del editor. |
| VPP `hal/jwplcbasic.cpp` | Implementa los dos ganchos con `JWPLC_SysConfig`: si el origen es `placa`, reemplaza red y RTU del proyecto. Incluye la librería sin `__has_include` (como `JWPLC_ModbusRTU`) para que arduino-cli la descubra: **el VPP de A21 exige un package con `JWPLC_SysConfig`**. |
| banco `tools/alpha21/c0_menu_nodos/A21_C0_MenuNodos` | Arranca con lo guardado en `jwcfg`; Aplicar guarda red y RTU y reinicia; PIN contra `JWPLC_SysConfig.checkPin`; MAC reales; serie `c` (config), `p` (usar la del proyecto), `n` (NVS). |

`jwnet` sigue igual: el HAL guarda la red **con la que corre** el programa (ya con la de la placa aplicada), así que
la recuperación aparece en la misma IP y MAC.

### 7.2 MAC del W5500

`[ejecutado]` en la placa del usuario: MAC base del eFuse `C4:D8:D5:8D:13:80`; Ethernet del ESP32
(`esp_read_mac(ESP_MAC_ETH)`) `C4:D8:D5:8D:13:83`.

Hasta ahora, sin MAC en el proyecto, el firmware de OpenPLC usaba `DE:AD:BE:EF:00:01` **en todas las placas** (dos
JWPLC en la misma red chocan) y `JWPLC_Ethernet::generateDefaultMac()` arma `02:4A:57` con los bytes del OUI de
Espressif (no únicos). Con C1 el HAL le da al W5500 la MAC de Ethernet del ESP32 cuando el proyecto no fija una
(`JWPLC_ETH_MAC_FROM_EFUSE=1`, se desactiva con `0`). Efecto: la placa cambia de MAC una vez, y con DHCP el router
puede darle otra IP. `generateDefaultMac()` (librería precompilada) queda pendiente de corregir al cierre.

### 7.3 Verificación

- `[ejecutado]` pruebas de host de `jwcfg_core`: todas PASS.
- `[ejecutado]` Test435 (OpenPLC, red con DHCP) compilado con el Baremetal y el HAL de la rama y `jwplc_local`:
  531 121 B; `nm`: `T hardwareNetConfig` (el del HAL, fuerte).
- `[ejecutado]` la misma copia con `MODBUS_ENABLED` y RTU en `Serial2` (`MBSERIAL_ON_SECONDARY`): 534 025 B;
  `T hardwareNetConfig` y `T hardwareSerialConfig`.
- `[ejecutado]` banco subido a COM4: arranca con `jwcfg` vacío → `red (proyecto): DHCP`, `RTU (proyecto): 19200 8N1
  ID 1; PIN de fabrica`; MAC reales arriba.
- `[no verificado]` en la placa: Aplicar → reinicio → valores de vuelta; programa de OpenPLC con red de la placa
  (IP fija editada) y MAC nueva; RTU con formato 8E1 contra un maestro.

### 7.4 Límites

- Si el proyecto no tiene red (`OPLC_NET_ENABLED`) o no tiene Modbus RTU en `Serial2`, la configuración de la placa
  no se aplica: no hay nada que levantar. Para el RTU, el puerto lo pone el proyecto.
- El editor todavía no sabe que la placa manda (C5): al conectarse por la IP del proyecto puede no encontrarla.

### 7.5 Prueba en la placa y decisiones (08/12/2026, usuario)

- `[ejecutado]` Aplicar guardó en `jwcfg` (DHCP = SÍ) y reinició; al volver, el registro serie lee `red (placa): DHCP`
  y `RTU (placa)`. `jwcfg` ocupa 11 entradas de la NVS. **Persistencia: PASS.**
- Tras el reinicio la IP y el Formato «no se dejaban editar»: el MENU vuelve a arrancar bloqueado y no había aviso en
  la pantalla (observación 1 de §6.2). El banco ahora muestra avisos: «PIN requerido», «Desbloqueado», «PIN incorrecto»
  y «Guardada. Reiniciando el PLC...».
- **MAC (decisión del usuario):** la que importa es la del ESP32. El W5500 (Ethernet al router, por donde se sube el
  programa) usa la MAC de Ethernet propia del ESP32 (`C4:D8:D5:8D:13:83`); queda `JWPLC_ETH_MAC_FROM_EFUSE=1`.
- **Entrada (decisión del usuario):** se ve siempre la IDLE; a la configuración se entra **sólo con ESC + OK juntos
  durante ~3 s** (ninguna otra tecla). ESC en la raíz vuelve a la IDLE y bloquea otra vez. En el banco lo hace el
  sketch (`serviceConfigCombo`); en C2 pasa a `JWPLC_Display` para que funcione con cualquier proyecto, también con un
  HMI propio. Esto reemplaza la idea de «OK + ESC 3 s al encender → recuperación»: a la recuperación se llega por la rama
  «Programas» de la configuración (C3).

## 8. C3: «Programas» → recuperación con el historial de la microSD (08/12/2026)

Recorrido: ESC + OK 3 s → PIN → **Programas** (protegido) → CONFIRM «¿Detener el PLC e ir a Programas (microSD)?» →
aviso «Reiniciando en recuperación...» → la placa reinicia en `JWPLC_Recovery` con el historial abierto (4 filas, la
del PLC en verde) → OK elige, OK confirma y restaura esa versión (~10 s, arranca sola) · **ESC vuelve al programa** sin
cambios. Las salidas quedan apagadas en la recuperación: el core pone `EN_IO` en 0 y los bancos del TCA6424A en 0 en
cada arranque (`[visto]` `cores/jwcontrol/peripherals_init.cpp`).

| Archivo | Cambio |
|---|---|
| `JWPLC_SysConfig` 0.2.0 | `rebootToPrograms()`: deja `jwrec/abrir = 1` en la NVS, pone `factory` como arranque y reinicia (false con `lastError()` si no hay recuperación). `takeProgramsRequest()`: para la recuperación, lee y borra el pedido. |
| `tools/jwplc-recovery/JWPLC_Recovery` | Al arrancar lee el pedido; cuando la microSD está lista abre el historial. Desde ahí ESC arranca el programa (pie «ESC al programa»); entrando por la red o por falla, ESC sigue volviendo a la pantalla principal. |
| `JWPLC/2.1.0/firmware/JWPLC_Recovery.bin` | Build nuevo (538 400 B); cada subida USB con la tabla `recovery` lo graba en 0x2F0000. |
| banco `A21_C0_MenuNodos` | Nodo ACTION «Programas» (protegido) y ventanas CONFIRM para Aplicar y Programas (Designer, `nodos_a21.json`). Combo ESC + OK más estricto (abajo). Serie `g`: Programas sin PIN, sólo banco. |

Combo ESC + OK (observación del usuario: «a veces jugando con ESC y OK sale la configuración»): ahora el intento
empieza con toda la botonera suelta, ESC y OK tienen que bajar casi a la vez (≤ 400 ms) y quedar las dos abajo 3 s sin
soltar; otra tecla, soltar antes o apretar una mucho antes que la otra anulan el intento hasta soltar todo. El serie
informa `ESC+OK <ms> ms: configuracion`.

Verificación:

- `[ejecutado]` recuperación y banco compilan con `jwplc_local`; subida USB graba banco y recuperación.
- `[ejecutado]` serie `g` en el banco: `Programas: reinicio en la recuperacion` → `[REC] pedido del programa: abrir
  Programas` → `[REC] Programas: historial abierto` (20 versiones en la microSD).
- `[no verificado]` por el usuario con la botonera: PIN + Programas + CONFIRM; ESC vuelve al programa; restaurar una
  versión; el pedido no se repite en el siguiente arranque; combo sin disparos falsos.

Pendiente para C2: pasar el combo y «Programas» a `JWPLC_Display` + HAL para que funcionen con cualquier proyecto de
OpenPLC. Para C4: PIN en HIST_* por la red.

## 9. Decisiones para C2 sobre la página Red (08/12/2026, usuario)

- **MAC:** se muestran las dos, de sólo lectura y con etiqueta que dice cuál es cuál: **«MAC router»** (la del W5500,
  `…:13:83` en la placa del usuario; la que aparece en la tabla del router y sirve para reconocer qué JWPLC es) primero,
  y **«MAC chip»** (MAC base del ESP32, `…:13:80`, la del WiFi). Las dos son de fábrica y no cambian con el router; lo
  que el router puede cambiar con DHCP es la IP. Banco actualizado.
- **DHCP:** con SÍ, la fila IP muestra la IP que dio el router y no se edita; con NO se edita la IP fija (más máscara,
  puerta y DNS). La IP fija queda guardada aunque se pase a SÍ. Más «Origen: placa / proyecto» y «Usar la del proyecto».
- Corrección del banco: `cfgPin[0] = '\0'` había quedado con un NUL literal en el archivo (compilaba igual); arreglado.

## 10. C2: pantalla de sistema en cualquier programa de OpenPLC (08/12/2026)

Decisión del usuario: con DHCP en **NO** aparecen IP, máscara, puerta y DNS; con **SÍ** se ocultan.

### 10.1 Qué entra

| Archivo | Cambio |
|---|---|
| `JWPLC_Display/src/JWPLC_UI_Menu.h/.cpp` | Filas condicionales (`JWPLC_UIMenuNodeShowIf(node, &flag, when)`): el MENU se rearma solo al cambiar la variable. Instancia de MENU **de sistema** aparte de los del proyecto, con bloqueo propio y confirmación propia (no usa las ventanas emergentes del proyecto). `executeNode` por referencia. |
| `JWPLC_Display/src/JWPLC_UI_System.cpp` (nuevo) + `JWPLC_UI_SystemMenu.h`, `JWPLC_UI_SystemHooks.h` | Modo sistema: barra de título (JWPLC Basic, ADMIN si está desbloqueado, fecha y hora con segundos), menú de la página, pestañas abajo (◄► en la raíz), recuadro de confirmación (OK sí / ESC no), avisos, página del PIN. ESC en la raíz o 5 min sin teclas → IDLE y vuelve a bloquear. |
| `JWPLC_Display/src/JWPLC_Display.cpp/.h`, `JWPLC_Display_API.h` | `DISPLAY_MODE_SYSTEM`; combo ESC + OK 3 s (estricto, como el banco) desde la IDLE o el HMI del proyecto, sólo si hay páginas de sistema registradas; ganchos débiles (sin pantalla de sistema, nada cambia). API: `setSystemPages`, `setSystemConfirmTexts`, `setSystemPinCheck`, `enterSystem`, `systemActive`, `systemLocked`, `systemChanged`, `systemNotice`. |
| `JWPLC_SysScreen` (librería nueva 0.1.0) | Contenido: **Estado** (PLC RUN/STOP, programa, IP, red, RTU, MAC router), **Red TCP** (DHCP; IP, máscara, puerta y DNS sólo con DHCP en NO; MAC router y chip; origen; usar la del proyecto; aplicar), **Modbus RTU** (baudios, formato, ID; origen; usar la del proyecto; aplicar), **Programas** (historial de la microSD; cambiar PIN). Borrador hasta «Aplicar» (se recarga al abrir), valida con `JWPLC_SysConfig`, guarda en `jwcfg` y reinicia el PLC 1,5 s después del aviso. Acciones en el loop, nunca en la tarea de la pantalla. |
| VPP `hal/jwplcbasic.cpp` | `JWPLC_SysScreen.begin()` en `hardwareInit`, `service()` y RUN/STOP (`runtime_get_plc_state`) en `hardwareService`, RTU aplicado en `hardwareSerialConfig`, programa = `OpenPLC md5 <8>` de `program_md5.h`. |

### 10.2 Verificación

- `[ejecutado]` `menu-host-sim` (motor del MENU en la PC): todas PASS, el HMI de los proyectos sigue igual.
- `[ejecutado]` Test435 (OpenPLC, red DHCP, RTU en Serial2) con el HAL y el Baremetal de la rama: 559 533 B (+25 KB),
  RAM 57 804 B; `nm`: ganchos `jwplcSysScreen*` fuertes y `JWPLC_SysScreenClass::begin`.
- `[ejecutado]` subido a la placa del usuario (COM3, MAC `c4:d8:d5:8d:13:80`): arranca una vez, sin pánico.
- `[no verificado]` por el usuario con la botonera: combo, pestañas, PIN, DHCP sí/no ocultando filas, aplicar red y RTU,
  usar la del proyecto, programas, cambiar PIN, ESC/5 min.

### 10.3 Pendiente

- El Designer todavía no ofrece filas condicionales (`showIf`): por ahora sólo en C++.
- La página del PIN pide 4 dígitos (el PIN admite 4–6).
- Tarjetas de la maqueta en «Estado» (hoy filas de texto) y página E/S: más adelante.
- C4 (PIN en HIST_* por la red) y C5 (el editor lee la configuración de la placa).

### 10.4 Ajustes tras la primera prueba en placa (2026-12-08)

El usuario probó C2 en la placa: combo, PIN, Aplicar (la IP nueva quedó) y Programas funcionan. Cambios pedidos:

- **DHCP en SÍ muestra la red actual.** IP, Máscara, Puerta y DNS siguen en la página Red como filas de solo lectura
  con la red que dio el router (`JWPLC_Ethernet.localIP()`, `subnetMask()`, `gatewayIP()`, `dnsServerIP()`); con NO
  se ven las editables. Si no hay red fija guardada, el borrador parte de la red actual.
- **Combo ESC+OK.** La ventana para que baje la segunda tecla pasa de 400 ms a 1 s. Con 400 ms una pulsación algo
  desfasada anulaba el intento sin aviso y había que soltar y repetir (parecía que tardaba más de 3 s). Los 3 s se
  siguen contando desde que las dos están apretadas.
- **Pantalla de recuperación.** Fuentes proporcionales (Sans 9/12 en negrita) en vez de GLCD x1 y x2, filas
  «etiqueta valor», separador, estado centrado y barra inferior con las teclas. `firmware/JWPLC_Recovery.bin`
  regenerado (547 472 B).

`[ejecutado]` compilado y subido a COM3. `[no verificado]` prueba visual del usuario.

Pendiente: que OpenPLC lea la configuración de la placa es C5 (aún no hecho).

### 10.5 Segunda ronda (2026-12-08)

- Red con DHCP en SÍ: **solo la IP** (la que dio el router, sin editar); Máscara, Puerta y DNS solo aparecen con DHCP
  en NO (editables). Pedido del usuario.
- «ADMIN» en la barra de título va justo después de «JWPLC Basic» (ancho medido), sin taparlo.
- **Combo ESC+OK lento (corregido).** El usuario medía 30 s o más. Causa `[ejecutado]` con trazas por serie: la marca
  de tiempo usaba `now | 1` como «hay hora»; con `millis()` par queda 1 ms en el futuro, `now - firstDownAt` da
  0xFFFFFFFF y el intento se anulaba en la primera lectura (la mitad de los intentos, sin aviso). Los intentos con
  `millis()` impar abrían a los 3,0 s y el dibujo completo tarda 40 ms. Ahora el combo usa banderas aparte. Mismo
  arreglo en el sketch de banco `A21_C0_MenuNodos`.

## 11. C4: PIN en el historial por la red y red de la placa en la recuperación (2026-12-08)

| Pieza | Cambio |
|---|---|
| `rec_protocol.h/.cpp` | FC nuevo `AUTH` = `0x6E`: petición `fc, n, n dígitos ASCII` (1–6); respuesta `fc, estado, segundos` (2 bytes). Estados nuevos `ST_AUTH` = 13 (falta el PIN o caducó), `ST_PIN` = 14 (equivocado), `ST_LOCKED` = 15 (bloqueado). |
| Regla | `HIST_LISTA`, `HIST_LEER`, `HIST_RESTAURAR` y `HIST_BORRAR` piden el PIN **solo si ya no es el de fábrica** (`JWPLC_SysConfig.pinIsDefault()`). El permiso queda para la IP que lo dio, dura 5 min desde el último uso del historial; 5 PIN equivocados seguidos bloquean `AUTH` 1 min (aun con el PIN bueno). Estado, subida y arrancar no piden PIN (decisión del 08/12: subir por red no pide nada). |
| `Platform` | `pinRequired()` y `checkPin()` virtuales con valor por defecto (sin PIN), así las pruebas viejas siguen igual. `EspPlatform` las resuelve con `JWPLC_SysConfig`. |
| Red | Si la red la manda la placa (`jwcfg`, origen placa), la recuperación la usa aunque `jwnet` no esté al día. Sin MAC guardada usa la Ethernet propia del ESP32 (`JWPLC_SysConfig.ethernetMac()`), también en la IP de fábrica sin DHCP; antes `DE:AD:BE:EF:00:01`. |
| `jwrec.mjs` | `--pin <dígitos>` en historial, leer, restaurar y borrar: si la placa contesta `ST_AUTH`, manda `AUTH` y repite una vez. |

`[ejecutado]` pruebas de host `tests/run-host-tests.cjs`: 103/103 (nuevas: sin PIN de fábrica no pide nada; con PIN
cada `HIST_*` devuelve `ST_AUTH`; formato; PIN malo; permiso por IP; renovación y caducidad a los 5 min; bloqueo tras
5 intentos y desbloqueo al minuto). Recuperación compilada (553 616 B) y grabada en COM3 con el programa de prueba.
`[ejecutado]` en la placa (PIN 0001 puesto por el usuario, IP fija 192.168.0.251): `jwrec.mjs recuperacion` (nuevo:
FC 0x4C con la palabra mágica en la unidad 0, como el editor) reinicia en la recuperación; `historial` sin PIN →
«la placa pide el PIN»; `--pin 1234` → «PIN equivocado»; `--pin 0001` → lista de 20 versiones; `arrancar` vuelve
al programa. Si el programa está corriendo, `jwrec` ahora lo dice y sugiere `recuperacion`.

```text
A21_CFG_PLACA_C4_PIN_RED=PASS_PHYSICAL
```

Para probar: cambiar el PIN en la pantalla de sistema (Programas › Cambiar PIN), entrar a la recuperación
(Programas › Historial) y desde la PC: `node tools/jwplc-recovery/jwrec.mjs historial <ip>` (debe pedir el PIN) y
`... historial <ip> --pin <PIN>` (lista).

## 12. C5: el editor lee la configuración de la placa (2026-12-08)

```text
A21_CFG_PLACA_C5_EDITOR=PASS_PHYSICAL
```

### 12.1 Protocolo (programa en marcha, Modbus TCP)

Dos funciones de la extensión JWPLC, fuera del rango del editor de upstream (0x41–0x50) y del de la recuperación
(0x64–0x6E). Se contestan en cualquier unidad que el servidor TCP acepte (el editor usa la 0).

| FC | Petición | Respuesta |
|---|---|---|
| `0x70` CFG_LEER | `fc` | `fc, estado, versión (1), banderas, IP 4, máscara 4, puerta 4, DNS 4, baudios 4 (BE), formato, ID, MAC 6` (32 bytes de PDU) |
| `0x71` CFG_PROYECTO | `fc, qué (b0 red, b1 RTU), n, n dígitos del PIN` | `fc, estado, segundos de bloqueo (2)` |

- Banderas: b0 red de la placa, b1 RTU de la placa, b2 PIN cambiado, b3 DHCP, b4 RTU en uso, b5 red lista.
- La red y el RTU son **los que están en uso** (la red del W5500; el RTU que anotó `hardwareSerialConfig`).
- Formato: 0 8N1, 1 8E1, 2 8O1, 3 8N2, 4 8E2, 5 8O2.
- Estados: 0 OK (el PLC reinicia a los 0,5 s, cuando la respuesta ya salió), 5 formato, 8 error de NVS, 14 PIN
  equivocado, 15 bloqueado (5 intentos seguidos, 1 min). Con el PIN de fábrica no se pide PIN (n = 0).

### 12.2 Piezas

| Repo | Pieza | Cambio |
|---|---|---|
| openplc-editor | `resources/sources/Baremetal/modbus_pdu.cpp` | Gancho débil `hardwareModbusExtension(frame, &len, cap)` en el `default` del despacho: un FC desconocido se ofrece al HAL antes de contestar ILLEGAL_FUNCTION. Único cambio en Baremetal de upstream. |
| platform-jwplc | `vpp/hal/jwplcbasic.cpp` | `jwplcCfgRead` / `jwplcCfgUseProject` con `JWPLC_SysConfig`; reinicio diferido en `hardwareService()`; el RTU en uso queda anotado en el HAL. |
| platform-jwplc | `tools/jwplc-recovery/jwrec.mjs` | `config <ip>` y `usar-proyecto <ip> <red\|rtu\|todo> [--pin]`. |
| openplc-editor | `backend/shared/jwplc-recovery/board-config.ts` | Armado y lectura de las tramas, `readJwplcBoardConfig` / `applyJwplcProjectConfig` sobre el transporte TCP (no lanzan). |
| openplc-editor | `middleware/shared/utils/jwplc/board-config-view.ts` | Filas placa/proyecto, «coincide», «Traer la red al proyecto». |
| openplc-editor | `DevicePort` + IPC `hardware:read-jwplc-board-config`, `hardware:apply-jwplc-project-config` | El `main` solo conecta, llama a la función compartida y cierra. |
| openplc-editor | Configuration › Ethernet: `jwplc-board-config.tsx` | «Configuración de la placa»: Leer de la placa, tabla en uso / proyecto con diferencias en ámbar, aviso si manda la placa, RTU y PIN, «Traer la red al proyecto», «Usar la red/el RTU del proyecto» con PIN. |

### 12.3 Pruebas

- `[ejecutado]` en la placa (COM3, programa de prueba con el HAL y `modbus_pdu.cpp` nuevos): `jwrec config` lee red
  de la placa 192.168.0.251 fija, MAC C4:D8:D5:8D:13:83, RTU 19200 8N1 ID 1, PIN cambiado; `usar-proyecto rtu` sin
  PIN → «pide el PIN», con 1234 → «PIN equivocado», con 0001 → OK, reinicia y vuelve con RTU «proyecto»; destino
  inválido → uso.
- `[ejecutado]` el código compartido del editor (`readJwplcBoardConfig`, `applyJwplcProjectConfig` con el transporte
  TCP real) contra la placa: lee lo mismo; PIN equivocado → `needPin`.
- `[ejecutado]` Jest: `board-config.test.ts` y `board-config-view.test.ts` (8 nuevas) y las del módulo y del
  adaptador, 53/53; `tsc --noEmit` limpio; ESLint sin errores en los archivos tocados; `validate:arch` sin
  violaciones nuevas (las 11 que informa no tocan estos archivos).
- `[ejecutado]` la caja en la interfaz del editor (prueba del usuario con `npm run dev`, 2026-12-10): PASS.
  Pendientes y decisiones al cierre: `A21_PENDIENTES_CARGA_MODBUS_TCP_20261210.md`.

### 12.4 Pendiente

- Panel de historial del editor con PIN (el editor aún no tiene panel de historial; `jwrec` sí).
- Aviso antes de subir si la placa usa su propia red (hoy se ve en Configuration).
- Comparar el RTU con el servidor Modbus del proyecto (hoy solo se muestra el de la placa).
- Un programa subido con un editor sin el gancho contesta ILLEGAL_FUNCTION: la caja lo explica.

## 13. Para retomar (2026-12-08)

**Ramas.** `v2.1.0-alpha.21/JWPLC-Sim/feature/carga-modbus-tcp` en platform-jwplc y en openplc-editor (checkouts
principales, sin worktrees). Commits como k23n0, sin `Co-Authored-By`; no tocar `release/v2.1.x` ni `…/main`.

**Hecho y probado en la placa** (JWPLC del usuario en COM3, IP fija de la placa 192.168.0.251, PIN 0001):
C0 nodos del MENU, C1 `jwcfg`, C2 pantalla de sistema (ESC+OK 3 s), C3 «Programas» → recuperación, C4 PIN en el
historial por red, C5 lado placa (FC 0x70/0x71) y código compartido del editor contra la placa.

**Falta**
1. C5: prueba de la caja «Configuración de la placa» con `npm run dev` (Configuration › Ethernet › Leer de la placa).
2. C5: panel de historial en el editor con PIN; aviso al subir si la placa usa su propia red; comparar el RTU con el
   servidor Modbus del proyecto.
3. Designer: filas condicionales (`showIf`) y nodos de sistema; PIN de 4–6 dígitos en la página del PIN; tarjetas en
   «Estado».
4. Quitar el comando serie `g` del banco `A21_C0_MenuNodos` antes de publicar.
5. Cierre: regenerar el `.a` de `JWPLC_Display` (hoy en modo fuente) y `JWPLC_SysConfig`/`JWPLC_SysScreen` si se
   precompilan; versión del VPP (sigue 2.1.0-alpha.17) y firma (preguntar antes de usar la clave); fijar
   `PLATFORM_VPP_SHA` en el editor.

**Cómo probar sin el editor**

```text
node tools/jwplc-recovery/jwrec.mjs config <ip>                  # red y RTU en uso (programa)
node tools/jwplc-recovery/jwrec.mjs usar-proyecto <ip> rtu --pin <PIN>
node tools/jwplc-recovery/jwrec.mjs recuperacion <ip>            # el programa reinicia en la recuperación
node tools/jwplc-recovery/jwrec.mjs historial <ip> --pin <PIN>
node tools/jwplc-recovery/jwrec.mjs arrancar <ip>                # vuelve al programa
node tools/jwplc-recovery/tests/run-host-tests.cjs               # protocolo de la recuperación (103)
```

Compilar un proyecto OpenPLC fuera del editor: copiar `<proyecto>/build/JWPLC BASIC [2.0.0]/{src,examples}`, poner el
HAL (`vpp/hal/jwplcbasic.cpp`) como `src/arduino.cpp` y el `Baremetal` del fork en `examples/`, y
`arduino-cli compile --fqbn jwplc_local:esp32:jwplcbasic --library src --build-path <out> examples/Baremetal`.
La subida USB graba también `firmware/JWPLC_Recovery.bin` en 0x2F0000.
