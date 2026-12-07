# A21 · Carga del programa y configuración por Modbus TCP (plan)

Fecha: 07/12/2026 · Línea: `v2.1.0-alpha.21/JWPLC-Sim` · Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/carga-modbus-tcp`
(la misma en `platform-jwplc` y en `openplc-editor`).

```text
A21_TCP_F0_PARTICIONES=PENDING
A21_TCP_F1_OTA_FIRMWARE=PENDING
A21_TCP_F2_CONFIRMACION_PLACA=PENDING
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

Fuera de alcance: el maestro Modbus TCP/RTU (RTOP-410 de upstream 4.5.0, se trae cuando se publique), carga por WiFi,
cifrado del enlace.

## 2. Hechos que condicionan el diseño

| Hecho | Fuente | Consecuencia |
|---|---|---|
| `JWPLC_Ethernet` usa los sockets propios del W5500, no la pila lwIP del ESP32 | `[visto]` `JWPLC/2.1.0/libraries/JWPLC_Ethernet/src` | La subida estándar por red (espota/ArduinoOTA, `uploadMethod: "ethernet"` de upstream) no funciona por el cable. Se usa el servidor Modbus TCP del firmware (puerto 502), que ya existe. |
| Tabla actual `jwplc_max_app_4mb`: una sola app (`app0`, 3,9 MB), sin `ota_1` | `[visto]` `tools/partitions/jwplc_max_app_4mb.csv` | No se puede escribir la app que está corriendo. Hacen falta **dos espacios** (`ota_0` / `ota_1`). |
| El firmware compilado de OpenPLC pesa ~0,5 MB | `[ejecutado]` `Baremetal.ino.bin` de 433–504 KB en proyectos de prueba | Dos espacios de ~1,9 MB entran con margen. |
| Un `partitions.csv` en la carpeta del sketch reemplaza la tabla | `[visto]` `platform.txt` `recipe.hooks.prebuild.1` | El cambio de tabla no exige publicar un package nuevo: lo agrega el VPP/editor en `examples/Baremetal/`. |
| La tabla de particiones solo cambia por USB | ESP-IDF | La **primera** subida con la tabla nueva es por USB; desde ahí, por red. |
| Trama Modbus del firmware: 272 bytes en ESP32 | `[visto]` `Baremetal/modbus_types.h` `MAX_MB_FRAME` | ~240 bytes de programa por trama: ~2 100 tramas para 500 KB. Estimado 15–40 s en LAN `[inferido]`, se mide en F1. |
| El firmware ya tiene ganchos de «bloqueo de programación» (`hardwareProgrammingLocked`, `hardwarePromptUnlock`) y el HAL del JWPLC no los implementa | `[visto]` `arduino/arduino_runtime_glue.cpp` (weak), `vpp/hal/jwplcbasic.cpp` | La confirmación en la placa se implementa en el HAL con la pantalla y la botonera. |
| Descubrimiento JWPLC ya existe (UDP 54880 `JWPLC_DISCOVER_V1` + barrido del 502) | `[visto]` editor `src/backend/shared/network/jwplc-device-discovery.ts` | F4 completa y pule lo que hay. |

## 3. Diseño

### 3.1 Particiones (F0)

```text
# Name,   Type, SubType, Offset,   Size
nvs,      data, nvs,     0x9000,   0x5000
otadata,  data, ota,     0xE000,   0x2000
app0,     app,  ota_0,   0x10000,  0x1F0000
app1,     app,  ota_1,   0x200000, 0x1F0000
coredump, data, coredump,0x3F0000, 0x10000
```

`nvs` y `otadata` quedan en su lugar (no se pierde la NVS). Se verifica en F0 si el bootloader del core tiene
habilitada la vuelta atrás (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`); si no, la protección es la validación de la imagen
antes de cambiar de espacio (§3.2) y la recuperación por USB, que siempre queda.

### 3.2 Protocolo de carga (F1)

Códigos de función del rango definido por el usuario de Modbus (100–110), lejos de los 0x41–0x50 del editor de
upstream para no chocar con códigos futuros. Solo por Modbus TCP.

| FC | Petición | Respuesta | Qué hace |
|---|---|---|---|
| `0x64` INICIO | `magic[4] tamaño:u32 sha256[32]` | `estado` | Exige PLC en STOP; pide confirmación en la placa (§3.3). |
| `0x65` BLOQUE | `offset:u32 largo:u8 datos[≤240]` | `estado siguiente_offset:u32` | Escribe en el espacio libre (`esp_ota_write`, borrado secuencial). Un offset fuera de orden devuelve el esperado (permite reanudar). |
| `0x66` FIN | — | `estado` | Comprueba SHA-256 y la imagen (`esp_ota_end`), marca el espacio nuevo para arrancar y reinicia tras responder. |
| `0x67` ESTADO | — | `estado fase:u8 bytes:u32` | Fases: libre, esperando OK, recibiendo, verificando, error (con motivo). El editor lo consulta. |
| `0x68` CANCELAR | — | `estado` | Aborta (`esp_ota_abort`); el programa actual sigue. |

Reglas: una sola sesión a la vez; 30 s sin tramas = cancelada; cualquier error deja corriendo el programa anterior. El
espacio activo nunca se toca.

Dónde vive el código:

- **Editor (fork, archivos de upstream):** un único gancho débil en `Baremetal/modbus_pdu.cpp` para los códigos que el
  core no conoce (`hardwareHandleVendorFc`), más el rango en `mb_pdu_is_editor_fc`. Cambio mínimo para no complicar la
  fusión de 4.5.0, que toca esos archivos.
- **VPP (`platform-jwplc`):** la carga, la verificación y la confirmación en el HAL del JWPLC (`vpp/hal/`), y
  `partitions.csv` + la capacidad `networkUpload` en el manifiesto.

### 3.3 Seguridad (F2)

Decidido el 07/12/2026: **PLC en STOP + confirmación en el editor + OK en la placa**.

1. El editor pide confirmación al usuario y pone el PLC en STOP (`0x4B`).
2. `0x64` en RUN se rechaza.
3. La pantalla del JWPLC muestra «¿Actualizar programa desde <IP del editor>?» con OK / ESC; sin respuesta en 60 s se
   cancela. Mientras tanto el editor consulta `0x67` y muestra «Confirma en la placa».
4. Limitación conocida: Modbus TCP va en claro dentro de la LAN; no hay contraseña ni cifrado en esta versión.

### 3.4 Editor (F3)

- Opción de subida **«Por red (Modbus TCP)»** cuando el JWPLC tiene IP configurada o está conectado por Ethernet; USB
  sigue siendo la opción por defecto.
- Compila igual que hoy y, en vez de `arduino-cli upload`, envía `Baremetal.ino.bin` con el protocolo de §3.2:
  progreso en la consola, «Confirma en la placa», reconexión tras el reinicio y verificación del MD5 del programa
  (`0x45`) contra el compilado.
- La lógica del protocolo (bloques, estados, reintentos, SHA-256) va en el lado compartido
  (`src/backend/shared/...`) con pruebas contra un transporte falso; el adaptador solo envía tramas por el
  `ModbusTcpClient` existente.
- Firmware viejo (sin `0x64`): «excepción función ilegal» → el editor indica subir una vez por USB.

### 3.5 Red y descubrimiento (F4)

- «Buscar JWPLC en la red» lista los equipos (IP, MAC, modelo) y fija la IP de conexión con un clic.
- Cambiar IP / máscara / puerta de enlace en la pantalla de red del VPP y subir por la red: el editor sigue a la IP
  nueva tras el reinicio. Si la IP nueva queda en otra subred, el descubrimiento UDP por broadcast la encuentra igual
  `[inferido, se prueba en F4]`; si no, recuperación por USB.

## 4. Fases y criterios de aceptación

| Fase | Entrega | Acepta cuando |
|---|---|---|
| F0 | `partitions.csv` de dos espacios por la carpeta del sketch | Subida por USB con la tabla nueva; arranca, NVS/FRAM/IP intactas; tamaño libre medido; rollback del bootloader comprobado. |
| F1 | Protocolo §3.2 en el firmware; script de prueba en Node | 500 KB subidos por TCP, la placa arranca el programa nuevo y el MD5 cambia. Cancelar a medias y cortar la energía a medias: arranca el programa anterior. Tiempo de subida medido. |
| F2 | Confirmación en la TFT + STOP | En RUN se rechaza; ESC y el tiempo agotado cancelan; OK continúa. La TFT no se traba (bus SPI con mutex). |
| F3 | Opción de subida en el editor | Desde `npm run dev`: compilar y subir por red con progreso, confirmación y MD5 verificado; Jest del protocolo; `i18n:check`. |
| F4 | Buscar/conectar y cambio de IP | Encuentra la placa, cambia su IP por la red y el editor reconecta solo. |
| F5 | Banco y documento de gate | 20 subidas seguidas sin fallo; subida con tráfico Modbus de un SCADA; gate en `docs/v2.1.0-alpha.21/`. |

Pruebas en placa (F0–F2, F4–F5): las ejecuta el operador en taller. Sin hardware se valida con compilación, pruebas de
host y Jest.

## 5. Riesgos

- **Borrado de flash y tiempo de scan.** Escribir flash detiene la caché unos ms. Mitigación: solo en STOP y borrado
  sector a sector.
- **Fusión con upstream 4.5.0.** RTOP-410 toca `Baremetal.ino`, `baremetal_net.h` y `modbus_tcp.cpp`. Mitigación:
  un solo gancho en `modbus_pdu.cpp`; el resto vive en el VPP.
- **Primera migración.** Las placas en campo necesitan una subida por USB con la tabla nueva antes de poder subir por
  red; el editor lo detecta y lo explica.
