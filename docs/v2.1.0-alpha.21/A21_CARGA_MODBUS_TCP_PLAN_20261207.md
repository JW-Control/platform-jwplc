# A21 · Carga del programa y configuración por Modbus TCP (plan)

Fecha: 07/12/2026 · Revisado: 08/12/2026 (particiones grande + recuperación, pedido del jefe) · Línea:
`v2.1.0-alpha.21/JWPLC-Sim` · Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/carga-modbus-tcp` (la misma en
`platform-jwplc` y en `openplc-editor`).

```text
A21_TCP_F0_PARTICIONES=IN_PROGRESS   # sin placa PASS; banco B0–B7 PASS_PHYSICAL salvo B2 (A21_TCP_F0_PARTICIONES_20261208.md)
A21_TCP_F1_RECUPERACION=PENDING
A21_TCP_F2_ENTRADA_DESDE_PROGRAMA=PENDING
A21_TCP_F3_EDITOR_SUBIDA=PENDING
A21_TCP_F4_RED_Y_DESCUBRIMIENTO=PENDING
A21_TCP_F5_BANCO=PENDING
```

## 1. Qué se pide

Pedido del jefe: desde OpenPLC, **cargar el programa al JWPLC por el puerto Ethernet (Modbus TCP)**, y **configurar y
comunicar por TCP**. Alcance de esta primera versión (decidido el 07/12/2026):

- subir el programa por Modbus TCP, sin cable USB;
- buscar los JWPLC de la red y conectarse por IP (depurar, RUN/STOP, MD5);
- cambiar la IP / red del JWPLC en OpenPLC y aplicarla subiendo por la red.

Cambio del 08/12/2026 (jefe): la memoria **no se parte 50/50** (dos espacios OTA iguales). Se usa **una partición
grande para el programa y una chica de recuperación**: la chica arranca, se conecta por Ethernet (y más adelante WiFi)
y es la que escribe la grande.

Fuera de alcance: el maestro Modbus TCP/RTU (RTOP-410 de upstream 4.5.0, se trae cuando se publique), cifrado del
enlace. WiFi en la recuperación queda para una segunda etapa (§3.6).

## 2. Hechos que condicionan el diseño

| Hecho | Fuente | Consecuencia |
|---|---|---|
| `JWPLC_Ethernet` usa los sockets propios del W5500, no la pila lwIP del ESP32 | `[visto]` `JWPLC/2.1.0/libraries/JWPLC_Ethernet/src` | La subida estándar por red (espota/ArduinoOTA) no funciona por el cable. La recuperación usa Modbus TCP sobre el W5500 (puerto 502). |
| Tabla actual `jwplc_max_app_4mb`: una sola app `app0` (ota_0, 0x10000, 3,875 MB) | `[visto]` `JWPLC/2.1.0/tools/partitions/jwplc_max_app_4mb.csv` | No hay dónde correr un cargador mientras se escribe el programa. |
| La subida por USB escribe siempre la app en `0x10000` y `boot_app0.bin` en `0xE000`; deja libre `upload.extra_flags` | `[visto]` `platform.txt` `tools.esptool_py.upload.pattern_args`, `boards.txt` `jwplcbasic.upload.extra_flags=` | La partición grande **tiene que** quedar en `0x10000`; la de recuperación va al final de la flash. `extra_flags` permite grabar la recuperación en cada subida por USB sin tocar `platform.txt`. |
| `jwplcbasic.upload.erase_cmd=` vacío | `[visto]` `boards.txt` | La subida por USB no borra toda la flash: la recuperación sobrevive. |
| El bootloader del core tiene la vuelta atrás activada (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`) | `[visto]` `esp32-libs/3.3.8/sdkconfig` del package y `bin/bootloader_*_40m.elf` (manejo de `ESP_OTA_IMG_PENDING_VERIFY`) | Si el programa nuevo se cae antes de validarse, el bootloader arranca otra app válida: la recuperación. |
| Arduino valida la app sola al arrancar salvo que `verifyRollbackLater()` (débil) devuelva `true` | `[visto]` `cores/esp32/esp32-hal-misc.c:285`; en `precompiled/core/JWPLCBASIC/core.a` es `W` | El HAL del JWPLC valida el programa recién cuando el loop lleva 5 s corriendo (F0). |
| El editor no fija la tabla ni sube `merged.bin`: manda `boards.txt` y la receta de subida del package | `[visto]` editor `build-arduino-cli-args.ts` (solo `compiler.*` y `upload.maximum_data_size`) | La tabla nueva entra cambiando el package; nada que tocar en el editor para F0. |
| El Baremetal ya atiende el descubrimiento en el loop (`jwplc_net_service()`, `JWPLC_DISCOVER_V1`) | `[visto]` editor `resources/sources/Baremetal/Baremetal.ino` | F4 parte de ahí: falta informar el modo (programa / recuperación). |
| Un `partitions.csv` en la carpeta del sketch reemplaza la tabla | `[visto]` `platform.txt` `recipe.hooks.prebuild.1` | Se puede probar la tabla nueva sin publicar package; al cierre va como esquema del package. |
| La tabla de particiones solo cambia por USB | ESP-IDF | La **primera** subida con la tabla nueva es por USB; desde ahí, por red. |
| El firmware compilado de OpenPLC pesa ~0,5 MB | `[ejecutado]` `Baremetal.ino.bin` de 433–504 KB en proyectos de prueba | Una partición de ~2,9 MB deja mucho margen. |
| Trama Modbus del firmware: 272 bytes en ESP32 | `[visto]` `Baremetal/modbus_types.h` `MAX_MB_FRAME` | ~240 bytes de programa por trama: ~2 100 tramas para 500 KB. Estimado 15–40 s en LAN `[inferido]`, se mide en F1. |
| El firmware ya tiene ganchos de «bloqueo de programación» (`hardwareProgrammingLocked`, `hardwarePromptUnlock`) que el HAL del JWPLC no implementa | `[visto]` `arduino/arduino_runtime_glue.cpp` (weak), `vpp/hal/jwplcbasic.cpp` | La confirmación en la placa se implementa en el HAL con la pantalla y la botonera. |
| Descubrimiento JWPLC ya existe (UDP 54880 `JWPLC_DISCOVER_V1` + barrido del 502) | `[visto]` editor `src/backend/shared/network/jwplc-device-discovery.ts` | La recuperación responde al mismo descubrimiento, marcada como «recuperación». |

## 3. Diseño

### 3.1 Particiones (F0): grande + recuperación

Hecho en F0 como `JWPLC/2.1.0/tools/partitions/jwplc_app_recovery_4mb.csv` (la partición se llama `factory`: el
nombre `recovery` choca con un subtipo de ESP-IDF y `gen_esp32part` lo advierte; el firmware la busca por subtipo):

```text
# Name,   Type, SubType,  Offset,   Size
nvs,      data, nvs,      0x9000,   0x5000
otadata,  data, ota,      0xE000,   0x2000
app0,     app,  ota_0,    0x10000,  0x2E0000   # programa (OpenPLC), 2,875 MB
factory,  app,  factory,  0x2F0000, 0x100000   # recuperación, 1 MB
coredump, data, coredump, 0x3F0000, 0x10000
```

`boards.txt` la usa por defecto y agrega el menú **Partition Scheme** del JWPLC Basic: `recovery` (primera opción, la
que usa OpenPLC porque su FQBN no lleva opciones) y `maxapp` (la tabla anterior, 3,875 MB, para sketches de Arduino que
no quepan; un programa así pisa la recuperación).

| Esquema | Programa máx. | Recuperación | Si la subida falla |
|---|---|---|---|
| Hoy (una app) | 3,875 MB | no hay | solo USB |
| 50/50 (dos OTA) | 1,94 MB | no hay (la otra mitad es una copia) | sigue el programa anterior |
| **Grande + recuperación (propuesto)** | **2,875 MB** | 1 MB, siempre alcanzable por red | el JWPLC queda en recuperación, sin programa, hasta reintentar |

- `nvs` y `otadata` quedan en su lugar: no se pierde la NVS.
- Recuperación de 1 MB para que entre WiFi más adelante (la pila WiFi de Arduino suma ~0,5 MB `[inferido]`). Si en F1
  la recuperación solo con Ethernet mide < 450 KB y se decide no usar WiFi, se puede bajar a 640 KB y el programa sube a
  3,25 MB. Se decide con el tamaño medido.
- `boot_app0.bin` de la subida por USB deja `otadata` apuntando a `app0`: tras subir por USB arranca el programa.
- Con `otadata` vacío o `app0` inválido, el bootloader arranca la recuperación (subtipo `factory`).

### 3.2 Recuperación (F1): firmware `JWPLC_Recovery`

Un sketch propio en `platform-jwplc` (como `JWPLC_HMI_Live_Bridge`), compilado una vez por JW y publicado con el
package en el formato de exportación (`flash_args`).

- Arranca, muestra en la TFT «Modo recuperación · IP x.x.x.x · esperando programa» y levanta el W5500 con la red
  guardada en NVS (§3.5); sin red guardada, IP de fábrica documentada.
- Responde al descubrimiento UDP 54880 como `mode=recovery`, y a Modbus TCP en el 502 con:

| FC | Petición | Respuesta | Qué hace |
|---|---|---|---|
| `0x64` INICIO | `magic[4] tamaño:u32 sha256[32]` | `estado` | Valida tamaño (≤ `app0`) y permiso (§3.3); borra `app0` sector a sector. |
| `0x65` BLOQUE | `offset:u32 largo:u8 datos[≤240]` | `estado siguiente_offset:u32` | `esp_ota_write` secuencial. Un offset fuera de orden devuelve el esperado (permite reanudar). |
| `0x66` FIN | — | `estado` | SHA-256 + `esp_ota_end` (valida la imagen), `esp_ota_set_boot_partition(app0)` y reinicia tras responder. |
| `0x67` ESTADO | — | `estado fase:u8 bytes:u32 modo:u8` | Fases: libre, esperando OK, recibiendo, verificando, error (con motivo). `modo` = recuperación. |
| `0x68` CANCELAR | — | `estado` | Aborta. Si `app0` aún no se borró, vuelve a arrancarlo; si ya se borró, queda en recuperación. |

- Una sola sesión a la vez; 30 s sin tramas = cancelada.
- La recuperación nunca se escribe a sí misma por red: solo se actualiza por USB.
- Mínima: sin OpenPLC, sin HMI; solo W5500, TFT (mensajes), botonera y NVS. Respeta el mutex del bus SPI.

### 3.3 Entrada a la recuperación y seguridad (F2)

Decidido el 07/12/2026: **PLC en STOP + confirmación en el editor + OK en la placa**. Con la recuperación queda así:

1. **Desde el programa (camino normal).** El editor pide confirmación y pone el PLC en STOP (`0x4B`). El programa
   recibe `0x64` (gancho del HAL): en RUN lo rechaza; en STOP muestra «¿Actualizar programa desde <IP>?» con OK / ESC
   (60 s). Con OK guarda en NVS un permiso de un solo uso (IP del editor, tamaño, SHA-256, vence en 2 min), apunta el
   arranque a la recuperación (`esp_ota_set_boot_partition(factory)`) y reinicia. La recuperación acepta `0x64` solo de
   esa IP y con ese tamaño y SHA-256.
2. **Programa dañado o vacío.** El bootloader arranca la recuperación solo (§3.1). Sin permiso guardado, la
   recuperación pide OK en la placa antes de aceptar `0x64`.
3. **Programa que se cae al arrancar.** El HAL implementa `verifyRollbackLater()` y valida la app cuando el loop del PLC
   lleva 5 s corriendo (en RUN o en STOP; desde `hardwareService()` y, de respaldo, `updateOutputBuffers()`); si se
   reinicia antes, el bootloader vuelve a la recuperación (se comprueba en el banco de F0). Un corte de energía en esos
   5 s también cuenta como falla: la recuperación de F1 debe poder volver a arrancar `app0` sin subirlo de nuevo.
   Limitación: un programa que se cuelga sin reiniciar (sin watchdog) no vuelve solo; para eso está el punto 4.
4. **A mano.** OK + ESC apretados al encender (3 s) entran a la recuperación desde el programa, con OK en la placa.
5. **USB** sigue funcionando siempre como hoy.

Limitación conocida: Modbus TCP va en claro dentro de la LAN; no hay contraseña ni cifrado en esta versión. El OK en
la placa es la protección.

### 3.4 Editor (F3)

- Opción de subida **«Por red (Modbus TCP)»** cuando el JWPLC tiene IP configurada o está conectado por Ethernet; USB
  sigue siendo la opción por defecto.
- Flujo: compilar igual que hoy → STOP → `0x64` al programa → «Confirma en la placa» → espera que el JWPLC vuelva en
  recuperación (descubrimiento / `0x67` con `modo` = recuperación) → `0x64..0x66` con progreso en la consola →
  reconexión al programa nuevo → verifica el MD5 del programa (`0x45`) contra el compilado.
- Si el JWPLC ya está en recuperación (programa dañado), el editor lo muestra en la búsqueda y sube directo (con OK en
  la placa).
- La lógica del protocolo (bloques, estados, reintentos, SHA-256, espera del reinicio) va en el lado compartido
  (`src/backend/shared/...`) con pruebas contra un transporte falso; el adaptador solo envía tramas por el
  `ModbusTcpClient` existente.
- Firmware viejo (sin `0x64`): «excepción función ilegal» → el editor indica subir una vez por USB.
- En el fork (archivos de upstream) el cambio es un único gancho débil en `Baremetal/modbus_pdu.cpp` para los códigos
  que el core no conoce (`hardwareHandleVendorFc`), más el rango en `mb_pdu_is_editor_fc`. Lo demás vive en el HAL del
  VPP (`vpp/hal/`), para no complicar la fusión de 4.5.0.

### 3.5 Red y descubrimiento (F4)

- El programa guarda en NVS, al arrancar, la red con la que fue compilado (IP, máscara, puerta de enlace, MAC). La
  recuperación la lee de ahí, así que aparece en la misma IP aunque se haya entrado por falla del programa.
- «Buscar JWPLC en la red» lista los equipos (IP, MAC, modelo, **modo: programa / recuperación**) y fija la IP de
  conexión con un clic.
- Cambiar IP / máscara / puerta de enlace en la pantalla de red del VPP y subir por la red: el programa nuevo arranca
  con la IP nueva y el editor la sigue. Si queda en otra subred, el descubrimiento UDP por broadcast la encuentra
  `[inferido, se prueba en F4]`; si no, recuperación por USB.

### 3.6 WiFi (segunda etapa)

La recuperación reserva espacio para WiFi. Falta definir de dónde salen el SSID y la clave (NVS escrita por el
programa desde la configuración del VPP) y si el JWPLC Basic tiene la antena habilitada. Se plantea después de F5.

### 3.7 Instalación de la recuperación

- `boards.txt`: la tabla nueva y `upload.maximum_size=3014656` ya están (F0). En F1 se agrega
  `jwplcbasic.menu.PartitionScheme.recovery.upload.extra_flags=0x2F0000 "{runtime.platform.path}/firmware/JWPLC_Recovery.bin"`
  (solo en la opción `recovery`). Así **cada subida por USB** también graba la recuperación (se autorrepara si se
  borró). F0 mide el tiempo de subida de hoy como base; F1 mide cuánto suma y, si es mucho, pasa a una acción aparte
  «Instalar recuperación» en el editor.
- `merged.bin` (receta `postobjcopy.3`) sale rellenado a 4 MB con 0xFF: grabarlo en 0x0 borra la recuperación (y la
  NVS, como ya pasa hoy). El editor no lo usa; sí algunos scripts internos (`tools/dev/alpha30_*`). En F1 se agrega la
  recuperación a `merged.bin` o se documenta que no se use en placas con recuperación.
- Placas en campo: una subida por USB con el package nuevo cambia la tabla e instala la recuperación; desde ahí, por red.

## 4. Fases y criterios de aceptación

| Fase | Entrega | Acepta cuando |
|---|---|---|
| F0 | Tabla grande + recuperación en el package (menú Partition Scheme); `verifyRollbackLater()` en el HAL; sketches de banco | Subida por USB con la tabla nueva; arranca el programa; NVS/FRAM/IP intactas; tiempo extra de la subida medido; con `app0` borrado arranca la recuperación; un programa que se cae antes de validarse vuelve a la recuperación. |
| F1 | `JWPLC_Recovery` (§3.2) + script de prueba en Node | 500 KB subidos por TCP a la recuperación, arranca el programa nuevo y el MD5 cambia. Cancelar a medias y cortar la energía a medias: el JWPLC vuelve a la recuperación y acepta reintentar. Tamaño de la recuperación y tiempo de subida medidos. |
| F2 | Entrada desde el programa (§3.3) | En RUN se rechaza; ESC y el tiempo agotado cancelan; OK reinicia en recuperación con permiso; un permiso vencido o de otra IP se rechaza. La TFT no se traba (mutex SPI). |
| F3 | Opción de subida en el editor | Desde `npm run dev`: compilar y subir por red con progreso, confirmación y MD5 verificado, también con el JWPLC ya en recuperación; Jest del protocolo; `i18n:check`. |
| F4 | Buscar/conectar, modo y cambio de IP | Encuentra la placa en programa y en recuperación, cambia su IP por la red y el editor reconecta solo. |
| F5 | Banco y documento de gate | 20 subidas seguidas sin fallo; subida con tráfico Modbus de un SCADA; gate en `docs/v2.1.0-alpha.21/`. |

Pruebas en placa (F0–F2, F4–F5): las ejecuta el operador en taller. Sin hardware se valida con compilación, pruebas de
host y Jest.

## 5. Riesgos

- **Sin programa durante la actualización.** A diferencia del 50/50, el programa se borra al empezar: si la subida
  falla, el JWPLC queda en recuperación (salidas apagadas) hasta reintentar. Mitigación: solo en STOP y con OK en la
  placa; la recuperación siempre acepta reintentar; el editor avisa antes.
- **Recuperación dañada.** Solo se escribe por USB y cada subida por USB la vuelve a grabar (§3.7).
- **Borrado de flash y tiempo de scan.** Escribir flash detiene la caché unos ms; en la recuperación no hay scan, así que
  no afecta al PLC.
- **Fusión con upstream 4.5.0.** RTOP-410 toca `Baremetal.ino`, `baremetal_net.h` y `modbus_tcp.cpp`. Mitigación: un
  solo gancho en `modbus_pdu.cpp`; el resto vive en el VPP y en `JWPLC_Recovery`.
- **Primera migración.** Las placas en campo necesitan una subida por USB con el package nuevo; el editor lo detecta
  (firmware sin `0x64`) y lo explica.
- **Live Bridge del HMI Designer.** Su firmware (`poc/firmware/`) sigue compilado con `jwplc_max_app_4mb` y su flasheo
  graba esa tabla: la recuperación queda fuera de la tabla hasta la siguiente subida por USB del programa. Se recompila
  con la tabla nueva (y se prueba en placa) junto con F1.
- **Sketches de Arduino grandes.** El máximo baja de 3,875 a 2,875 MB; los que no quepan eligen `maxapp` en el menú.
