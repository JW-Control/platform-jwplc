# A21 · Partición `factory` mínima: versión 1 (Ethernet + microSD), consumo y memoria libre

Fecha: 10/12/2026 · Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/integracion-tcp-hmi` (medido sobre `f1a98829`) ·
Relacionado: `A21_TCP_F0_PARTICIONES_20261208.md`, `A21_TCP_F1_RECUPERACION_20261208.md`,
`A21_PENDIENTES_CARGA_MODBUS_TCP_20261210.md`.

```text
A21_TCP_FACTORY_DESGLOSE=PASS        # tamaño de la recuperación repartido por librería, desde el mapa del enlazador
A21_TCP_FACTORY_MINIMA=PASS_PHYSICAL # ruta 1 hecha: tabla de 2 apps (app0 3,5 MB + factory 448 KB), sin coredump (§10)
A21_TCP_FACTORY_RESTAURAR_SD=PASS_PHYSICAL # restaurar desde la microSD (OK en la placa), historial con PIN (§10.3)
A21_TCP_FACTORY_ROLLBACK=PASS_PHYSICAL     # tras la corrección de otadata en bootApp0() (§10.5)
A21_TCP_FACTORY_V1=PASS_PHYSICAL           # versión 1 aceptada por el usuario (10/12): Ethernet + microSD, 427 056 B (§0)
```

## 0. Versión 1: qué consume y qué queda libre

Decisión del usuario (10/12/2026): **esta es la primera versión**. La `factory` solo recibe el programa por
**Ethernet** y restaura desde la **microSD**; los recortes de §12 (`-fno-exceptions`, driver mínimo de TFT, ESP-IDF
propio) quedan para después. Todo `[ejecutado]` en la placa de COM3 (§10.3) y medido con la tabla nueva (§11).

### 0.1 Flash de 4 MB: dos particiones de programa

| Partición | Dirección | Tamaño | Consume | Libre |
|---|---|---|---|---|
| Bootloader + tabla | 0x1000 / 0x8000 | 36 KB | fijo | — |
| `nvs` (red, configuración, PIN, registro, EEPROM) | 0x9000 | 20 KB | pocos KB | no medido |
| `otadata` (selector de arranque y rollback) | 0xE000 | 8 KB | fijo | — |
| **`app0`** (programa de OpenPLC o sketch) | 0x10000 | **3 670 016 B (3,5 MB)** | 558–574 KB con un programa de OpenPLC (§0.3) | **~2,95–2,97 MB** |
| **`factory`** (recuperación) | 0x390000 | **458 752 B (448 KB)** | **427 056 B (93,1 %)** | **31 696 B (6,9 %)** |

Antes: `app0` 2,875 MB, `factory` 1 MB (recuperación de 553 616 B) y `coredump` 64 KB. `app0` gana **640 KB**.

### 0.2 Qué consume la `factory` (427 KB)

| Bloque | KB | Para qué |
|---|---|---|
| Ethernet (`JWPLC_Ethernet`: W5500, DHCP, búsqueda UDP, Modbus TCP 502) | 29 | Recibir el programa, historial por red |
| microSD (`libfatfs`, `SD`, `FS`, `JW_SD`) | 34 | Historial de 20 versiones y restaurar |
| NVS (`libnvs_flash`, `Preferences`, `JWPLC_SysConfig`) | 25 | Red y PIN de la placa, registro de la recuperación |
| TFT (`TFT_eSPI` + `JWPLC_TFT`, 3 fuentes FreeSans) | 27 | Pantalla «MODO RECUPERACION», progreso, confirmación |
| Botonera y SPI | 7 | OK/ESC y menú del historial; bus compartido |
| Código propio (protocolo, historial, SHA-256, pantalla) | ~20 | — |
| `libc` (`printf`/`scanf`, hora de FAT) | 59 | Lo trae el IDF precompilado |
| C++ (`libstdc++`: excepciones, `std::string`) | 16 | Se puede quitar con `-fno-exceptions` (−11,6 KB, §12) |
| Del IDF sin uso: coredump, consola UART, Bluetooth/coexistencia | ~22 | Lo trae el arranque del IDF precompilado |
| Base del IDF + textos (FreeRTOS, flash, heap, arranque) | ~188 | Fijo |

Fuera de la `factory` (§10.2): RTC, FRAM, RS-485, Modbus RTU, `JWPLC_Display`/HMI, TCA6424A/I2C, entradas y
salidas, y los logs por Serial.

RAM de la `factory`: 44 332 B de variables globales de 327 680 B; quedan **283 348 B** para pila y heap.

### 0.3 Qué queda libre en `app0`

| Programa | Consume | Libre en `app0` | Libre antes |
|---|---|---|---|
| Ejemplo IDLE de Arduino | 493 312 B (13,4 %) | 3 176 704 B (3,03 MB) | 2 521 344 B |
| OpenPLC Test435 sin pantalla (IDLE, menú ESC+OK, Modbus TCP/RTU, Ethernet, retenidas) | 558 576 B (15,2 %) | **3 111 440 B (2,97 MB)** | 2 456 080 B |
| OpenPLC Test435 con su pantalla del HMI Designer | 560 304 B (15,3 %) | **3 109 712 B (2,97 MB)** | 2 454 352 B |
| OpenPLC Test435 con la pantalla de Caldera (más grande) | 573 952 B (15,6 %) | 3 096 064 B (2,95 MB) | 2 440 704 B |

- HMI Designer en `app0`: **+1,7 KB** (pantalla de Test435) a **+15,4 KB** (Caldera), porque `JWPLC_Display` y
  `JWPLC_TFT` ya van en todo programa de OpenPLC por la IDLE y el menú ESC+OK.
- RAM de un programa de OpenPLC: 57–58 KB de variables globales de 320 KB; quedan **~270 KB** para pila y heap.

### 0.4 Lo que hace la versión 1

| Función | Estado |
|---|---|
| Caer a la `factory` si `app0` está dañado o vacío | PASS |
| Recibir el programa por Ethernet (482 KB en 14,8 s) | PASS |
| Historial de la microSD por red (con PIN) y en la placa | PASS |
| Restaurar una versión con OK en la placa | PASS |
| Rollback: un programa nuevo que se cae antes de 5 s vuelve a la `factory` | PASS (con la corrección de §10.5) |
| Del programa a la recuperación (FC 0x4C) y volver con «arrancar» | PASS |
| Relés quietos al arrancar la `factory` en frío | `[no verificado]` |

El resto del documento es el análisis que llevó a esta versión (§1–§9), la implementación y las pruebas (§10), la
medición de memoria (§11) y lo que se podría recortar después (§12).

## 1. Resumen del análisis previo (antes de la versión 1)

- Objetivo: la partición `factory` (recuperación) solo tiene que **recibir un programa por Ethernet** y **restaurar
  un respaldo de la microSD**. Todo lo demás debe ir a `app0`.
- Hoy la recuperación pesa **553 616 B** (`JWPLC/2.1.0/firmware/JWPLC_Recovery.bin`) y la `factory` mide **1 MB**
  (25 % de la flash). `app0` tiene 2,875 MB.
- Unos **100 KB** de la recuperación son cosas que no usa (RTC, RS-485, Modbus RTU, FRAM, I2C, UART, el motor de
  UI de `JWPLC_Display`). Entran porque el core del JWPLC enlaza los periféricos globales en todo sketch.
- Con dos cambios se puede llegar a:

| Ruta | Recuperación | `factory` | `app0` |
|---|---|---|---|
| Hoy | 553 KB | 1 MB (25 %) | 2,875 MB |
| **1. Arduino con «modo recuperación»** | ~430–440 KB `[inferido]` | **448 KB (10,9 %)** | **3,44 MB** |
| **2. ESP-IDF puro** | ~250–300 KB `[inferido]` | **256–320 KB (6,3–7,8 %)** | **3,56–3,63 MB** |

- **Hacer las pantallas de la recuperación con el HMI Designer cuesta +60 KB `[ejecutado]`**, porque obliga a
  enlazar `JWPLC_Display`. Es incompatible con la `factory` mínima: con el Designer la `factory` queda en ~576 KB (§6).

## 2. Cómo se midió

- `[ejecutado]` Compilación con `arduino-cli` del editor y `jwplc_local:esp32:jwplcbasic` (package del repo).
- `[ejecutado]` Desglose del `.map` del enlazador con `tools/alpha21/factory_desglose/desglose-map.cjs`, que agrupa
  por librería y mide por direcciones. Los textos fusionados de todo el programa (~48 KB) el enlazador los pone a
  nombre del primer objeto que los trae (`JWPLC_Recovery.ino.cpp.o`); el script los cuenta una sola vez. El total
  contado (547 924 B) difiere del tamaño de la imagen (553 253 B) solo en el relleno entre secciones.
- Referencias del mismo día:

| Programa | Tamaño |
|---|---|
| Sketch vacío, core genérico `esp32:esp32` 3.3.10 | 267 200 B |
| Sketch vacío, core del JWPLC | 481 957 B |
| Copia SD → `app0` sin red ni pantalla, core del JWPLC | 485 589 B |
| `JWPLC_Recovery` actual | 553 509 B |

El core del JWPLC pesa **215 KB más que el genérico en un sketch vacío**: `Arduino.h` incluye
`JWPLC_Display_Auto.h` en todo sketch, que enlaza Display, periféricos globales, RTC, FRAM, SD, botonera, RS-485 y
Modbus RTU.

## 3. Desglose de la recuperación actual (553 KB)

| Bloque | KB | ¿Lo necesita la recuperación? |
|---|---|---|
| Base ESP-IDF + Arduino (FreeRTOS, heap, flash, arranque, C++ `libstdc++`, `libm`, núcleo Arduino) | ~152 | Sí: piso de cualquier programa en el ESP32. |
| `libc` (`printf`/`snprintf`, `scanf`, `strtod`) | ~59 | En parte: lo traen el core, el IDF y los `printf` de los logs. |
| Textos de todo el programa (logs, errores del IDF, mensajes) | ~48 | En parte. |
| Ethernet `JWPLC_Ethernet` (W5500, DHCP) | 29,5 | Sí. |
| microSD: `libfatfs` 17,8 + `FS` 5,9 + `SD` 5,8 + `JW_SD` 7,3 | 36,8 | Sí (respaldos). |
| NVS: `libnvs_flash` 18,8 + `Preferences` 2,2 | 21 | Sí (`jwnet`, `jwcfg`, `jwrec`). |
| Código propio: protocolo, historial, SHA-256, sketch | ~26 | Sí. |
| SPI, botonera, `JWPLC_SysConfig` | ~16 | Sí. |
| `JWPLC_TFT` (TFT_eSPI + FreeSans 9, 9 negrita y 12 negrita) | 30,4 | Lo mínimo es texto en la TFT. |
| `JWPLC_Display` (IDLE, motor de UI: campos, tendencias, registro de eventos) | 36,4 | **No.** La recuperación dibuja con `JWPLC_TFT`; Display solo la llama cada 200 ms. |
| I2C: driver 10,2 + I2C esclavo 3,7 + `i2c-ng` 1,6 + `Wire` 2,8 + puente 1,0 | 19,3 | **No** (§4). |
| UART / `Serial`: driver 13,6 + `esp32-hal-uart` 5,8 + `HardwareSerial` 2,9 + ringbuf 4,5 | 26,8 | **No**: solo logs de banco. |
| RS-485 + Modbus RTU (`JWPLC_RS485`, `JW_RS485`, `JWPLC_ModbusRTU`, `JW_ModbusRTU`) | 6,2 | **No.** |
| RTC `JW_RTC` | 2,5 | **No**: la fecha del historial la manda el editor. |
| FRAM `JW_FRAM` + `Adafruit_BusIO` | 3,8 | **No.** |
| Periféricos globales, `jwplc_peripherals`, `chip-debug-report` | 7,5 | No. |
| Del IDF sin uso: coredump 8,3, Bluetooth 5,4, diagnóstico 2,0, coexistencia 1,3 | ~17 | No, pero vienen en las librerías precompiladas de arduino-esp32: no se quitan sin salir de Arduino. |

### Pruebas de recorte

| Prueba | Resultado |
|---|---|
| `JWPLC_HAS_RTC=0`, `JWPLC_HAS_FRAM=0`, `JWPLC_HAS_RS485=0` por `build.defines` | `[ejecutado]` 551 577 B: **−2 KB**. Las banderas no evitan que el autoload enlace las librerías. |
| Sin autoload (cambio temporal en `Arduino.h`, ya revertido) y sin `JWPLC_Display`, en una copia de la recuperación que dibuja con `JWPLC_TFT` | `[ejecutado]` **493 105 B: −60 KB**. RS-485 y Modbus RTU salen solos (los traía Display). Quedan I2C, UART, RTC y periféricos globales. |

## 4. Salidas en estado seguro sin I2C

- `[visto]` `cores/jwcontrol/peripherals_init.cpp:126-138`: lo primero que hace el core es `EN_IO = 0`. Con
  `EN_IO` en 0 los relés no se activan aunque el TCA6424A no esté configurado (el propio core lo usa así cuando falla
  el I2C, líneas 40-48).
- La recuperación puede dejar `EN_IO = 0` y **no tocar I2C**: sin TCA6424A, RTC ni FRAM. Se quitan ~19 KB de I2C.
- Módulos de expansión (Backplane RS-485): sin maestro que los consulte, cada esclavo pasa a su failsafe de
  salidas por tiempo (`JWPLC_RemoteIO_Slave_RTU`). La recuperación no necesita RS-485.
- `[no verificado]` Confirmar en placa que con `EN_IO = 0` y el TCA6424A sin configurar ninguna salida conmuta al
  encender (medir los relés en un arranque en frío de la recuperación).

## 5. Las dos rutas

Las particiones de programa van en bloques de 64 KB. Con `nvs`, `otadata` y `coredump` en su lugar,
`app0 = 0x3E0000 − factory`:

| `factory` | Dirección de `factory` | `app0` |
|---|---|---|
| 1 MB (hoy) | 0x2F0000 | 0x2E0000 = 3 014 656 B (2,875 MB) |
| 576 KB | 0x360000 | 0x350000 = 3 473 408 B (3,31 MB) |
| 512 KB | 0x370000 | 0x360000 = 3 538 944 B (3,375 MB) |
| 448 KB | 0x380000 | 0x370000 = 3 604 480 B (3,44 MB) |
| 384 KB | 0x390000 | 0x380000 = 3 670 016 B (3,5 MB) |
| 320 KB | 0x3A0000 | 0x390000 = 3 735 552 B (3,56 MB) |
| 256 KB | 0x3B0000 | 0x3A0000 = 3 801 088 B (3,625 MB) |

Quitar `coredump` (64 KB, registro de caídas) suma 64 KB a `app0` en cualquier fila.

### Ruta 1 · Arduino con «modo recuperación» (riesgo bajo, días)

1. Core: una bandera de compilación (por ejemplo `JWPLC_RECOVERY_BUILD`) que no incluya el autoload en `Arduino.h`
   y que en `initPeripherals()` deje `EN_IO = 0` y no arranque I2C, TCA6424A, RTC ni FRAM. Sin la bandera, el
   core no cambia.
2. Recuperación: sin `JWPLC_Display` (su propio ciclo de dibujo a 200 ms), sin `Serial` (o solo `ets_printf` de
   la ROM en el build de banco), una sola fuente y textos más cortos. La fecha del historial sale de un cálculo
   propio, sin `JW_RTC`.
3. Instancias propias de SD y botonera, sin `JWPLC_GlobalPeripherals` (que también crea RTC y FRAM).
4. Opcional: un driver mínimo de texto para la ST7789 en lugar de TFT_eSPI (~5 KB en vez de 30 KB): unos 20 KB más.
5. Tabla nueva `factory` de 448 KB, `boards.txt` (`upload.maximum_size`, dirección de `extra_flags`), prueba
   `tools/alpha21/particiones.test.cjs` y el `.bin` publicado.

Estimación `[inferido]`, desde los 493 KB medidos: −19 KB de I2C, −15 a −25 KB de UART y `printf`, −5 KB de RTC y
periféricos, −5 KB de fuentes y −3 KB de reporte de chip: **~430–440 KB**, y ~410–420 KB con el driver mínimo de
TFT. No baja de ~400 KB: la base del IDF que trae arduino-esp32 ya viene compilada (~260 KB con un sketch vacío del
core genérico) y no se puede recortar desde Arduino.

### Ruta 2 · ESP-IDF puro (lo mínimo, semanas)

1. La recuperación como proyecto ESP-IDF 5.x aparte, con `sdkconfig` propio: sin Bluetooth, coredump ni
   diagnóstico; `printf` reducido (`CONFIG_NEWLIB_NANO_FORMAT`); optimización por tamaño; logs y textos de
   aserción apagados.
2. Solo lo necesario: W5500 con DHCP (driver propio o ioLibrary de WIZnet), FAT en la microSD, NVS, SHA-256 (la
   ROM del ESP32 lo trae), texto en la TFT y botonera.
3. No reutiliza las librerías JWPLC del package (son de Arduino): se reescriben los drivers de W5500, SD y TFT.
4. El build entra al flujo de publicación (ESP-IDF en la PC del responsable o en CI) y deja el mismo
   `JWPLC_Recovery.bin`.

Estimación `[inferido]`: un programa base de ESP-IDF ronda 150–170 KB; con los drivers y el protocolo, **~250–300
KB**: `factory` de 320 KB y, con más ajuste, 256 KB.

Se puede hacer por etapas: primero la ruta 1 (448 KB) y luego la ruta 2 sin cambiar el protocolo ni el editor;
cada cambio de tabla obliga a una subida por USB (§7).

## 6. Decisión: pantalla con el HMI Designer o `factory` mínima

- Cada partición es un programa aparte: la `factory` **no puede usar las librerías de `app0`**. Lo que la recuperación
  dibuje con el HMI Designer lo carga ella misma.
- El HMI Designer genera código para `JWPLC_Display`/`JWPLC_UI`. Usarlo en la recuperación mantiene `JWPLC_Display`
  enlazado: **+60 KB medidos**. Con la ruta 1 más el Designer, la `factory` queda en ~500 KB y la tabla en 512 o
  576 KB.
- Opciones:

| Opción | `factory` | `app0` |
|---|---|---|
| Pantalla de texto simple (ruta 1) | 448 KB | 3,44 MB |
| Pantalla de texto simple (ruta 2) | 256–320 KB | 3,56–3,63 MB |
| Pantalla con el HMI Designer (ruta 1 + Display) | 512–576 KB | 3,31–3,375 MB |

## 7. Lo que no cambia

- **NVS** (0x9000, 20 KB): sigue en la misma dirección en todas las opciones. Ahí están la red, la configuración de
  la placa, el registro de la recuperación y la `EEPROM` de Arduino (que en el ESP32 se emula en la NVS).
- **FRAM** (variables retenidas de OpenPLC): es un chip aparte; la subida no lo toca.
- **Historial de la microSD**: mismo formato.
- **Placas en campo**: la tabla nueva se instala con una subida por USB (graba tabla, `factory` en su nueva
  dirección y `app0`). Por red no se cambia la tabla. La recuperación ya rechaza un programa más grande que su
  `app0` (`tools/jwplc-recovery/JWPLC_Recovery/rec_protocol.cpp:144`), así que una subida por red a una placa con la
  tabla vieja falla sin dañar nada y pide pasar una vez por USB.

## 8. Qué se pide decidir

1. **Ruta**: 1 (448 KB), 2 (256–320 KB) o 1 y luego 2.
2. **Pantalla**: texto simple o HMI Designer (+60 KB, §6).
3. **coredump**: conservarlo o pasar sus 64 KB a `app0`.
4. **Logs por `Serial`** en el build publicado de la recuperación: apagados (recomendado) o solo en el build de banco.

## 9. Cómo repetir la medición

```powershell
$cli = "$env:LOCALAPPDATA\Programs\OpenPLC Editor - JWPLC Edition\resources\bin\arduino-cli.exe"
& $cli compile -b jwplc_local:esp32:jwplcbasic --build-path out\rec tools\jwplc-recovery\JWPLC_Recovery
node tools\alpha21\factory_desglose\desglose-map.cjs out\rec\JWPLC_Recovery.ino.map grupo 60
```

## 10. Implementado: dos particiones de programa (ruta 1, sin coredump)

Sobre `f1a98829`, sin commit todavía.

### 10.1 Tabla `jwplc_app_recovery_4mb` (mismo nombre: el HAL del VPP no cambia)

| Partición | Tipo | Dirección | Tamaño |
|---|---|---|---|
| `nvs` | datos | 0x9000 | 20 KB (igual que antes) |
| `otadata` | datos | 0xE000 | 8 KB (igual que antes) |
| `app0` | `ota_0` | 0x10000 | **0x380000 = 3 670 016 B (3,5 MB)** |
| `factory` | `factory` | 0x390000 | **0x70000 = 448 KB** (hasta el final de la flash) |

- Antes: `app0` 2,875 MB, `factory` 1 MB y `coredump` 64 KB. `app0` gana **640 KB**.
- `otadata` (8 KB) no se puede quitar: es lo que el bootloader lee para elegir entre `app0` y `factory`, y donde
  queda el registro del rollback.
- Sin `coredump`, el IDF escribe al arrancar `E esp_core_dump_flash: No core dump partition found!`. Es solo un aviso:
  ni el programa ni la recuperación lo usan.
- `boards.txt`: `upload.maximum_size=3670016` y `extra_flags=0x390000 …/JWPLC_Recovery.bin`.

### 10.2 Recuperación con `JWPLC_RECOVERY_BUILD`

| Archivo | Cambio (solo con la bandera; sin ella el core y las librerías no cambian) |
|---|---|
| `cores/jwcontrol/Arduino.h` | Sin autoload de Display: solo `JWPLC_GlobalPeripherals`. |
| `cores/jwcontrol/main.cpp` | Sin reporte de chip, `Serial0`, `ScanIO` ni pantalla IDLE; la tarea de sistema solo atiende Ethernet. |
| `cores/jwcontrol/peripherals_init.cpp` | `EN_IO = 0`, TFT en reposo, microSD y botonera; sin I2C, TCA6424A, RTC ni FRAM. |
| `cores/jwcontrol/jwplc_peripherals.cpp` | `digitalWrite` sobre un `Q0_x` no hace nada (sin esto el driver I2C quedaba enlazado). |
| `JWPLC_GlobalPeripherals` | Sin `JWPLC_RTC`, `JWPLC_FRAM`, RS-485 ni Modbus RTU. |
| `tools/jwplc-recovery/JWPLC_Recovery/` | Dibuja con `JWPLC_TFT` (sin `JWPLC_Display`); logs por `Serial` solo con `-DJWREC_SERIAL_LOG`; fecha del historial desde `fecha_pc_unix` que manda el editor (sin RTC). |
| `tools/jwplc-recovery/build-recovery.cjs` | Compila con `jwplc_local:esp32:jwplcbasiccore` (core desde las fuentes; el `core.a` precompilado no lleva la bandera), comprueba que cabe en la `factory` y con `--install` lo copia a `firmware/`. |

Tamaño `[ejecutado]`:

| Build | Bytes | En 448 KB |
|---|---|---|
| Antes (`firmware/JWPLC_Recovery.bin`) | 553 616 | no cabe |
| `JWPLC_RECOVERY_BUILD`, publicado (con la corrección de §10.5) | **427 056** | 93,1 % (margen 31 696 B) |
| Ídem con `--serial-log` (solo banco) | 455 152 | 99,2 % |

```powershell
node tools\jwplc-recovery\build-recovery.cjs --install          # el que se publica
node tools\jwplc-recovery\build-recovery.cjs --serial-log --build-path out\rec-log   # banco
```

### 10.3 Pruebas en la placa (COM3, 10/12/2026)

| Prueba | Resultado |
|---|---|
| Subida USB de `JWPLC_Display/examples/01.Display_IDLE_Status` con `jwplc_local:esp32:jwplcbasic` | `[ejecutado]` PASS: graba tabla (0x8000), `boot_app0` (0xE000), `app0` (0x10000) y la recuperación en **0x390000** (427 040 B, 4,0 s). Arranca el programa. |
| `esptool erase-region 0x10000 0x1000` y reset | `[ejecutado]` PASS: `image at 0x10000 has invalid magic byte`, `OTA app partition slot 0 is not bootable` → arranca la `factory`. |
| Build de banco en la `factory`: log por Serial | `[ejecutado]` PASS: `modo recuperación`, `historial: 20 versiones en la microSD`, `TFT lista 320x170`, `red lista: 192.168.0.6`. |
| `jwrec.mjs estado 192.168.0.6` con la `factory` publicada | `[ejecutado]` PASS: `modo: recuperación`, `app0: vacío`. |
| `jwrec.mjs subir … --historial` (482 KB) | `[ejecutado]` PASS: 14,8 s (32,4 KB/s), reinicia y arranca el programa nuevo desde `app0`. |
| `jwrec.mjs buscar` (UDP 54880) desde otra subred | Sin respuesta: la PC estaba en 192.168.1.x y la placa en 192.168.0.x (difusión no cruza el router). No es de este cambio. |
| `jwrec.mjs historial --pin 0001` | `[ejecutado]` PASS: 20 entradas; la subida de hoy con fecha 2026-12-10T12:12:38 (sale de `fecha_pc_unix`, sin RTC). |
| `jwrec.mjs restaurar 31` (Test435 v3, OpenPLC, 513 KB) + OK en la placa | `[ejecutado]` PASS: `esperando OK` → `listo`, arranca el programa. Antes, el usuario restauró con la botonera la versión IDLE. |
| Rollback A: subir Test435 por red y reset a los ~2,5 s (antes de validar) | `[ejecutado]` PASS (tras §10.5): vuelve a la `factory`, `app0: abortado`; otadata sector 0 `seq=1 ABORTED`. |
| Rollback B: subir Test435 y reset a los 12 s | `[ejecutado]` PASS: sigue en el programa; otadata sector 0 `seq=1 VALID` (lo validó el HAL). |
| Programa → recuperación (`jwrec recuperacion`, FC 0x4C) y `arrancar` | `[ejecutado]` PASS: recuperación con `app0: válido`; `ARRANCAR` vuelve al programa. |
| Relés quietos al arrancar la recuperación en frío (`EN_IO = 0`, TCA6424A sin configurar) | `[no verificado]` (§4). |

### 10.4 Pendiente

- Placas con la tabla anterior: una subida USB las pasa a la nueva (§7). Por red, la recuperación vieja (1 MB)
  acepta programas de hasta 2,875 MB.
- El aviso «No core dump partition found!» también sale en `app0`; si molesta, se apaga con el `sdkconfig` de las
  librerías precompiladas (no desde el sketch).
- Fase siguiente del responsable: menú del historial en `app0` (pantalla de sistema) y `factory` solo con restaurar por id.

### 10.5 Corrección: rollback cuando se llega a la `factory` porque `app0` no arranca

- `[ejecutado]` Tras restaurar con `app0` dañado, otadata quedó así: sector 0 `seq=1`, estado `0xFFFFFFFF` (el de
  `boot_app0.bin` de la subida USB) y sector 1 `seq=1`, estado `NEW` (lo escribió la recuperación). Con una sola
  partición OTA, `esp_ota_set_boot_partition(app0)` siempre escribe la secuencia 1 en el otro sector. Empatan, el
  bootloader elige el sector 0, que no tiene estado, y **el programa nuevo arranca sin `PENDING_VERIFY`: sin rollback**.
- En F0 (B5–B7) no se vio porque se entraba a la `factory` con `esp_ota_set_boot_partition(factory)`, que borra otadata.
  Afecta justo el caso que pide el responsable (si `app0` está dañado, la placa cae a la `factory`), y también a la
  primera subida por red después de una subida USB.
- Corrección en `JWPLC_Recovery.ino` (`bootApp0()`): elegir antes la `factory` (borra otadata) y luego `app0`, así
  la entrada nueva (sector 0, `NEW`) es la única. Si se corta la energía entre las dos, arranca la `factory`.

## 11. Memoria libre con la tabla nueva

`[ejecutado]` 10/12/2026, compilando con `jwplc_local:esp32:jwplcbasic` (package de esta rama). Los programas de
OpenPLC son **Test435** compilado por el editor (`build/JWPLC BASIC [2.0.0]`, VPP instalado del día), con y sin
pantalla del HMI Designer; el `jwplc_hmi.h` «con HMI» se generó con `generateJwplcHmi()` del editor (sin enlaces a
variables: los enlaces suman unos pocos bytes).

### 11.1 Flash (4 MB)

| Zona | Tamaño | Usado | Libre |
|---|---|---|---|
| Bootloader + tabla | 36 KB | fijo | — |
| `nvs` + `otadata` | 20 KB + 8 KB | configuración, red, registro de la recuperación | — |
| `app0` (programa) | **3 670 016 B (3,5 MB)** | según el programa (§11.2) | **~2,95–3,04 MB** |
| `factory` (recuperación) | 458 752 B (448 KB) | 427 056 B (93,1 %) | 31 696 B |

### 11.2 `app0` según el programa

| Programa | `.bin` | Usa de `app0` | Libre en `app0` | Libre con la tabla anterior |
|---|---|---|---|---|
| Sketch vacío de Arduino (core del JWPLC) | 481 957 B | 13,1 % | 3 188 059 B (3,04 MB) | 2 532 699 B |
| Ejemplo `01.Display_IDLE_Status` | 493 312 B | 13,4 % | 3 176 704 B (3,03 MB) | 2 521 344 B |
| IDLE + menú ESC+OK (`JWPLC_SysScreen`) | 533 136 B | 14,5 % | 3 136 880 B (2,99 MB) | 2 481 520 B |
| **OpenPLC Test435, sin pantalla** (IDLE, menú ESC+OK, Modbus TCP/RTU, Ethernet, retenidas) | **558 576 B** | 15,2 % | **3 111 440 B (2,97 MB)** | 2 456 080 B |
| **OpenPLC Test435 con su pantalla del HMI Designer** | **560 304 B** | 15,3 % | **3 109 712 B (2,97 MB)** | 2 454 352 B |
| OpenPLC Test435 con la pantalla del ejemplo `05.HMI_Plantilla_Caldera` (más grande) | 573 952 B | 15,6 % | 3 096 064 B (2,95 MB) | 2 440 704 B |

- La tabla nueva da **+640 KB** libres a cualquier programa.
- **El HMI Designer en `app0` cuesta poco: +1,7 KB** con la pantalla de Test435 y **+15,4 KB** con la de Caldera.
  `JWPLC_Display` (49,7 KB) y `JWPLC_TFT` (24,8 KB) ya van en todo programa de OpenPLC por la IDLE y el menú
  ESC+OK; el Designer solo suma la pantalla generada (widgets, textos, imágenes). En la `factory` sería al revés:
  +60 KB, porque ahí Display no está (§6).
- El menú ESC+OK (`JWPLC_SysScreen` + `JWPLC_SysConfig`) cuesta +39,8 KB en un sketch de Arduino que no lo traía.

Lo más grande del programa de OpenPLC sin pantalla (558 KB, desde el `.map`): `libc` 58,8 KB · `JWPLC_Display` 49,7 ·
programa + runtime de OpenPLC (`Baremetal.ino.cpp.o`) 47,2 · `JWPLC_Ethernet` 30,3 · `JWPLC_TFT` 24,8 · FreeRTOS 19,4 ·
NVS 18,7 · FAT de la microSD 17,8 · el resto, base del IDF y librerías chicas.

### 11.3 RAM (DRAM estática, 320 KB)

| Programa | Variables globales | Libre para pila y heap |
|---|---|---|
| OpenPLC Test435 sin pantalla | 57 348 B (17 %) | 270 332 B |
| Con su pantalla del HMI Designer | 57 356 B | 270 324 B |
| Con la pantalla de Caldera | 58 428 B | 269 252 B |

- La pantalla del Designer suma entre 8 B y 1 KB de RAM estática. La tabla de particiones no cambia la RAM.
- `[no verificado]` Heap libre real en marcha (tareas, sockets del W5500, buffers de la TFT): medir en la placa con
  `ESP.getFreeHeap()` / `ESP.getMinFreeHeap()` si hace falta el número.

### 11.4 Cómo repetir

```powershell
$cli = "$env:LOCALAPPDATA\Programs\OpenPLC Editor - JWPLC Edition\resources\bin\arduino-cli.exe"
# copia de <proyecto>\build\JWPLC BASIC [2.0.0]\{src,examples} en out\prog
& $cli compile -b jwplc_local:esp32:jwplcbasic --build-path out\b --library out\prog\src out\prog\examples\Baremetal
node tools\alpha21\factory_desglose\desglose-map.cjs out\b\Baremetal.ino.map grupo 40
```

## 12. Qué queda en la `factory` de 427 KB y qué más se puede quitar

`[ejecutado]` Desglose del `.map` del build publicado (`desglose-map.cjs`) y de quién trae cada miembro de las
librerías (sección «Archive member included» del `.map`).

| Bloque | KB | ¿Hace falta? |
|---|---|---|
| Ethernet (`JWPLC_Ethernet`: W5500, DHCP, UDP de búsqueda, servidor 502) | 29,1 | Sí |
| microSD (`libfatfs` 17,7 + `SD` 5,9 + `FS` 5,8 + `JW_SD` 4,5) | 33,9 | Sí (historial) |
| NVS (`libnvs_flash` 18,8 + `Preferences` 2,2 + `JWPLC_SysConfig` 4,2) | 25,2 | Sí (red, PIN, registro) |
| TFT (`TFT_eSPI` 13,9 + `JWPLC_TFT` 11,4 + espejo 1,3) | 26,7 | Sí, pero se puede achicar |
| Botonera, SPI | 6,8 | Sí |
| Código propio (protocolo, historial, SHA-256, pantalla) | ~20 | Sí |
| `libc`: `printf` de flujo 11,5 (lo usa el log del IDF), `snprintf` 11,3 (lo usan también `FS`, `Print`, el IDF), `sscanf` 7,6 y `mktime` (los trae la hora de los archivos FAT), `dtoa` 3,3 | ~59 | Fijo: viene con el IDF precompilado |
| Excepciones de C++ y `std::string` (`libstdc++`) | 15,9 | No (§12.1) |
| coredump 8,4 · UART 6,5 (consola) · Bluetooth/coexistencia ~6,7 | ~21,6 | No, pero los trae el arranque del IDF precompilado |
| Base del IDF (FreeRTOS, flash, heap, arranque, textos) | ~130 | Fijo |

Ya no queda ninguna librería del JWPLC que no se use: RTC, FRAM, RS-485, Modbus RTU, Display, I2C/TCA6424A y los
logs por Serial salieron en §10.

### 12.1 Pruebas de recorte

| Prueba | Resultado |
|---|---|
| `-fno-exceptions` en el build de la recuperación | `[ejecutado]` compila: **415 456 B (−11,6 KB)**. Sin probar en placa; no entra en la versión 1 (decisión del usuario, 10/12). |
| No liberar la RAM de Bluetooth en `initArduino()` | `[ejecutado]` −1,1 KB: la coexistencia la sigue trayendo el arranque del IDF. Descartado (revertido). |
| Cambiar los `snprintf` propios por un formateador propio | `[inferido]` ~0 KB: `snprintf`/`vsnprintf` los siguen usando `FS`, `Print` y el IDF. Descartado. |
| Driver mínimo de texto para la ST7789 con una sola fuente, en vez de `TFT_eSPI` + `JWPLC_TFT` | `[inferido]` −18 a −22 KB. Días de trabajo y una prueba de pantalla. |

### 12.2 Hasta dónde llega

Las particiones de programa crecen de a 64 KB: para pasar a una `factory` de **384 KB** (y `app0` de 3,5625 MB, +64 KB)
la recuperación tiene que bajar de 393 216 B.

| Cambios | Recuperación | ¿Entra en 384 KB? |
|---|---|---|
| Hoy | 427 056 B | No |
| + `-fno-exceptions` | 415 456 B | No |
| + driver mínimo de TFT | ~393–397 KB `[inferido]` | Justo: sin margen |
| Ruta 2 (ESP-IDF propio, §5) | ~250–300 KB `[inferido]` | Sí, y entra en 320 KB |

- Con Arduino el piso es ~395 KB: lo que queda es el IDF precompilado de arduino-esp32 (`printf`, log, coredump,
  consola UART, coexistencia), que no se puede quitar sin compilar otro IDF.
- **WiFi en la recuperación (pendiente D7) no entra en una `factory` mínima**: la pila WiFi + lwIP suma del orden de
  300 KB o más. Si D7 sigue en pie, la `factory` volvería a ~768 KB–1 MB.
