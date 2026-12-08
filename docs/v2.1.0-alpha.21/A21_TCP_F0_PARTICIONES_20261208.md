# A21 · F0 Particiones: programa grande + recuperación

Fecha: 08/12/2026 · Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/carga-modbus-tcp` · Plan:
`A21_CARGA_MODBUS_TCP_PLAN_20261207.md` §3.1, §3.3 (punto 3) y §4.

```text
A21_TCP_F0_PARTICIONES=IN_PROGRESS   # solo falta B2 (editor + VPP de la rama, IP y retenidas)
A21_TCP_F0_SIN_PLACA=PASS            # tabla, boards.txt, HAL, compilación y pruebas de host
A21_TCP_F0_BANCO=PASS_PHYSICAL       # B0, B1, B3–B7 el 08/12/2026 (§5); B2 PENDING
```

## 1. Qué cambia

| Archivo | Cambio |
|---|---|
| `JWPLC/2.1.0/tools/partitions/jwplc_app_recovery_4mb.csv` | Tabla nueva: `app0` (ota_0) 0x10000 · 2,875 MB y `factory` 0x2F0000 · 1 MB. `nvs`, `otadata` y `coredump` en las mismas direcciones que `jwplc_max_app_4mb`. |
| `JWPLC/2.1.0/boards.txt` | `jwplcbasic.build.partitions=jwplc_app_recovery_4mb`, `upload.maximum_size=3014656` y menú **Partition Scheme**: `recovery` (primera, la de OpenPLC) y `maxapp` (la tabla anterior, 4 063 232 bytes). Aún sin `extra_flags`: la recuperación llega en F1. |
| `openplc-editor-installers/v4.2.7/vpp/hal/jwplcbasic.cpp` | Con la tabla nueva (`ARDUINO_PARTITION_jwplc_app_recovery_4mb`): `verifyRollbackLater()` fuerte (`true`) y `jwplcAppValidateTick()`, que marca válido un programa `PENDING_VERIFY` cuando el loop lleva 5 s; se llama en `hardwareService()` y en `updateOutputBuffers()`. Con `maxapp` no se compila nada. |
| `tools/alpha21/particiones.test.cjs` | Prueba sin dependencias: tabla sin solapes y en 4 MB, NVS/otadata/coredump sin mover, `boards.txt` = tabla, menú y HAL coherentes. |
| `tools/alpha21/f0_banco/F0_Factory`, `F0_App` | Sketches de banco: un marcador de la partición `factory` (hace de recuperación hasta F1) y un programa que valida como el HAL pero con 15 s y una orden para caerse. |
| `tools/jwplc-hmi-designer/tests/live-bridge-flasher.test.cjs` | El Live Bridge sigue con `jwplc_max_app_4mb`: el test ahora exige que esa tabla siga como opción `maxapp`. |

Por qué así:

- La partición del programa **tiene que** quedar en 0x10000: la subida por USB del package la escribe ahí.
- El editor no fija la tabla: compila con el FQBN sin opciones. Por eso la tabla nueva es la primera opción del menú.
- La partición se llama `factory` y no `recovery`, porque `recovery` es un subtipo de ESP-IDF y `gen_esp32part` lo
  advierte. El firmware la busca por subtipo.

## 2. Qué pasa con una placa en campo

- La **primera subida por USB** con este package graba la tabla nueva en 0x8000 y `boot_app0.bin` en 0xE000. `otadata`
  apunta a `app0` con estado UNDEFINED, que el bootloader toma como válido: el programa arranca como siempre.
- La NVS no se mueve (0x9000 · 20 KB) y la subida no borra la flash (`upload.erase_cmd=` vacío). La FRAM es un chip
  aparte que la subida no toca `[inferido]`.
- Hasta F1 la partición `factory` está vacía. Si `app0` se daña, el bootloader no tiene a dónde ir, igual que hoy.

## 3. Validado sin placa (08/12/2026)

| Prueba | Resultado |
|---|---|
| `gen_esp32part.py` (esp32 3.3.10) y `gen_esp32part.exe` del package sobre la tabla nueva | `[ejecutado]` sin advertencias, el mismo binario |
| `node tools/alpha21/particiones.test.cjs` | `[ejecutado]` 8/8 OK |
| `node tools/jwplc-hmi-designer/tests/live-bridge-flasher.test.cjs` | `[ejecutado]` 13/13 OK |
| `arduino-cli board details -b jwplc_local:esp32:jwplcbasic` | `[ejecutado]` menú Partition Scheme con `recovery` marcada por defecto |
| Compilar `JWPLC_Display/examples/01.Display_IDLE_Status` con `jwplc_local` | `[ejecutado]` «El máximo es 3014656 bytes»; `partitions.bin` == CSV nuevo |
| Sketch con el bloque de rollback del HAL copiado tal cual, opción `recovery` | `[ejecutado]` compila y enlaza; `nm`: `T verifyRollbackLater` (gana el del HAL) |
| El mismo sketch con `PartitionScheme=maxapp` | `[ejecutado]` máximo 4 063 232; `nm`: `W verifyRollbackLater` (queda el del core) |
| `F0_Factory` y `F0_App` con `jwplc_local` | `[ejecutado]` compilan; `F0_Factory` pesa 489 KB (entra en 1 MB) |
| Bootloader del package con vuelta atrás | `[visto]` `esp32-libs/3.3.8/sdkconfig` (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`) y `bootloader_*_40m.elf` |

Dato para F1: el core del JWPLC solo ya pesa ~490 KB. A `JWPLC_Recovery` le quedan ~500 KB para W5500, TFT y
protocolo dentro de 1 MB.

## 4. Banco (taller)

Material:

- JWPLC Basic por USB;
- `platform-jwplc` en esta rama, con `jwplc_local` apuntando al repo (unión de carpetas, como en las alphas
  anteriores);
- monitor serie a 115200.

`esptool` del package (5.x):

```powershell
$esptool = "$env:LOCALAPPDATA\Arduino15\packages\jwplc\tools\esptool_py\5.2.0\esptool.exe"
$port = "COM5"   # el puerto del JWPLC
$cli = "$env:LOCALAPPDATA\Programs\OpenPLC Editor - JWPLC Edition\resources\bin\arduino-cli.exe"
& $cli compile -b jwplc_local:esp32:jwplcbasic --output-dir out\F0_Factory tools\alpha21\f0_banco\F0_Factory
& $cli compile -b jwplc_local:esp32:jwplcbasic --output-dir out\F0_App tools\alpha21\f0_banco\F0_App
```

| Paso | Qué se hace | PASS cuando |
|---|---|---|
| B0 Base | Con la tabla anterior (Arduino IDE, Partition Scheme = `maxapp`, o el package publicado) subir `F0_App` por USB dos veces. Subir un programa de OpenPLC con el package publicado y **cronometrar la subida** (desde «Subiendo» hasta «Hard resetting»). | `F0_App` muestra `arranques guardados en NVS` en aumento y `factory en la tabla: no`. Tiempo base anotado. |
| B1 Migración | Subir `F0_App` por USB con `recovery` (por defecto). | El contador de NVS **sigue** (no vuelve a 1), `factory en la tabla: sí`, estado `UNDEFINED` y «nada que validar». |
| B2 OpenPLC | En OpenPLC, Package Source = Local Development, con el VPP de esta rama instalado (HAL nuevo). Compilar y subir un programa con IP fija y retenidas en FRAM. Cronometrar. | Compila con «máximo 3014656»; el programa corre, responde en su IP y conserva las retenidas. Tiempo ≈ B0, porque F0 no suma nada a la subida. |
| B3 Factory | `& $esptool --chip esp32 --port $port write-flash 0x2F0000 out\F0_Factory\F0_Factory.ino.bin` y luego reset. | Sigue arrancando el programa de B2 (otadata apunta a `app0`). |
| B4 app0 borrado | `& $esptool --chip esp32 --port $port erase-region 0x10000 0x1000` y luego reset. | Monitor: `FACTORY corriendo: factory @0x2F0000`, `app0 imagen: no válida`. |
| B5 Programa nuevo que valida | `& $esptool --chip esp32 --port $port write-flash 0x10000 out\F0_App\F0_App.ino.bin` (arranca `F0_App` en `UNDEFINED`: otadata sigue en `app0`). En el monitor, `f` (pasa a factory) y luego `a`, como hará la recuperación. | `F0_App` arranca con estado `PENDING_VERIFY`; a los 15 s, `validando: ESP_OK` y estado `VALID`. Otro reset: sigue en `F0_App`. |
| B6 Programa que se cae | En `F0_App`, `f` (vuelve a factory) y luego `a`. Antes de los 15 s, `c`. | `abort()`, reinicio y **factory** con `app0 estado: ABORTED`. Con `a` otra vez, sin `c`, `F0_App` vuelve a validar. |
| B7 HAL real | Copiar el `.bin` del programa de B2 (carpeta de compilación de OpenPLC, `Baremetal.ino.bin`). Grabarlo con `write-flash 0x10000`, borrar otadata (`erase-region 0xE000 0x2000`: sin otadata el bootloader arranca factory), reset y dar `a`. Primero reset **antes** de 5 s; luego repetir (borrar otadata, `a`) y esperar más de 5 s antes del reset. | Antes de 5 s: vuelve a factory (`ABORTED`). Después de 5 s: el programa sigue tras el reset, porque el HAL lo validó. En los dos casos el contador de NVS de `F0_Factory` sigue. |

En B7 la factory solo muestra el contador y los estados. Para ver el programa de OpenPLC, usar su IP o la IDLE.

Al terminar, una subida normal por USB de OpenPLC deja la placa como en B2, con `F0_Factory` todavía en 0x2F0000 (no
estorba: solo arranca si `app0` falla).

Resultado: anotar en este documento los tiempos de B0 y B2 y el PASS/FAIL de cada paso, y pasar
`A21_TCP_F0_PARTICIONES` a `PASS_PHYSICAL` en el plan.

## 5. Resultado del banco (08/12/2026)

JWPLC Basic por USB (CH340, COM4). Las órdenes al monitor y los resets (pulso en EN por RTS) los dio un script con
pyserial; esptool 5.2.0 del package. `[ejecutado]` en todos los pasos.

| Paso | Resultado | Evidencia |
|---|---|---|
| B0 | PASS | `F0_App` con `maxapp`: NVS 2 → 3, `factory en la tabla: no`, `UNDEFINED`. Subida completa por `arduino-cli upload`: **12,4 s** (app 500 KB en 4,8 s). |
| B1 | PASS | Con `recovery`: el contador de NVS **siguió** (5), `factory en la tabla: sí`, `UNDEFINED`, «nada que validar». Subida: **12,0 s**, la misma que la base. |
| B2 | PENDING | Requiere el editor con el VPP de esta rama, IP fija y retenidas en FRAM. B7 ya compila y corre un programa de OpenPLC con la tabla nueva. |
| B3 | PASS | `F0_Factory` (500 816 B) en 0x2F0000: **5,5 s** (8,8 s con la conexión). Sigue arrancando `F0_App`. |
| B4 | PASS | Con 0x10000 borrado: `esp_image: image at 0x10000 has invalid magic byte`, `boot: OTA app partition slot 0 is not bootable` y arranca `factory @0x2F0000`. NVS intacta. |
| B5 | PASS | `f` → factory; `a` → `F0_App` en `PENDING_VERIFY`; a los 15 s `validando: ESP_OK` y `VALID`; tras un reset sigue en `VALID`. |
| B6 | PASS | `c` antes de validar: `abort()`, reinicio y factory con `app0 estado: ABORTED`. `a` otra vez **sin volver a grabar**: `PENDING_VERIFY` → `VALID`. Reset por EN en la ventana (como un corte de energía): también vuelve a factory con `ABORTED`. |
| B7a | PASS | Programa de OpenPLC (Test435 sin el HMI de OpenPLC, que no cabe en la DRAM) compilado con el HAL de la rama y `jwplc_local`: 503 881 B, `nm` `T verifyRollbackLater`. Desde factory con `a` y reset ~2 s después: factory con `ABORTED`. |
| B7b | PASS | Igual, reset tras 12 s: el programa sigue (dos resets, sin factory). `otadata[0]` leído con `read-flash`: `seq=1 VALID`. Lo validó el HAL. |

Datos para F1:

- Grabar la recuperación suma **~5,5 s por cada 500 KB** a la subida USB (12 s hoy). Con una recuperación de
  ~600–700 KB serían ~7 s más: vale la pena grabarla en cada subida solo si no pesa más que eso; si no, va a
  «Instalar recuperación».
- `esp_ota_set_boot_partition(factory)` borra otadata: desde factory, `app0` se lee `ESP_ERR_NOT_FOUND` hasta el
  siguiente `a`. La recuperación no debe tomarlo como «sin programa».
- `esp_app_desc_t.project_name` es siempre `arduino-lib-builder` (viene de las librerías precompiladas): no sirve para
  identificar el programa. La recuperación guarda su propio registro (tamaño, SHA-256, MD5 de OpenPLC) en NVS.
- Una app en `ABORTED` se vuelve a arrancar con `esp_ota_set_boot_partition(app0)`, sin grabarla de nuevo: así la
  recuperación ofrece «reintentar el programa» tras un corte de energía en los primeros 5 s.

Estado de la placa al terminar: tabla nueva, `F0_Factory` en 0x2F0000 y el programa de Test435 (sin HMI) en `app0`,
validado. Una subida normal desde OpenPLC la deja con el programa del proyecto.

## 6. Pendiente y riesgos de F0

- `merged.bin` sale rellenado a 4 MB con 0xFF. Grabarlo en 0x0 borra la `factory` (y la NVS, como ya pasa hoy). El editor
  no lo usa; algunos scripts internos sí (`tools/dev/alpha30_*`). Se resuelve en F1: se agrega la recuperación a
  `merged.bin` o se documenta que no se use.
- El flasheo del Live Bridge (HMI Designer) graba la tabla vieja. La `factory` queda fuera de la tabla hasta la próxima
  subida del programa por USB. El Live Bridge se recompila con la tabla nueva en F1, y se prueba en placa antes de
  publicarlo.
- Un corte de energía en los primeros 5 s de un programa recién subido por red cuenta como falla: vuelve a la
  recuperación. La recuperación de F1 tendrá «volver a arrancar `app0`» sin volver a subirlo.
- Sketches de Arduino de más de 2,875 MB: elegir `maxapp` (sin recuperación).
