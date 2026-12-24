# A21 · F1 Recuperación por Modbus TCP e historial en la microSD

Fecha: 08/12/2026 · Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/carga-modbus-tcp` · Plan:
`A21_CARGA_MODBUS_TCP_PLAN_20261207.md` §3.2, §3.5 (NVS `jwnet`), §3.7 y §3.8.

```text
A21_TCP_F1_RECUPERACION=PASS_PHYSICAL # F1a, F1b y F1c en placa el 08/12/2026; lo de §5 queda fuera del criterio
A21_TCP_F1A_SUBIDA_RED=PASS_PHYSICAL  # 501 KB en 16 s por TCP, arranca y queda VALID; cancelar y reset a mitad (§4)
A21_TCP_F1B_HISTORIAL=PASS_PHYSICAL   # respaldo USB, guardar, listar, leer, restaurar, borrar, poda (§4)
A21_TCP_F1C_MENU_PLACA=PASS_PHYSICAL  # lista, desplazamiento, confirmar, restaurar y salir con la botonera (§4)
```

## 1. Qué hay

| Archivo | Qué es |
|---|---|
| `tools/jwplc-recovery/JWPLC_Recovery/JWPLC_Recovery.ino` | Firmware de la partición `factory` (0x2F0000). W5500 con la red del programa (NVS `jwnet`), Modbus TCP 502 con los códigos 0x64–0x6D, búsqueda UDP 54880 con `run=recovery`, TFT («MODO RECUPERACION», IP, estado, barra de progreso, confirmación) y botonera. |
| `…/rec_protocol.h/.cpp` | Protocolo puro C++ (sin Arduino): sesiones, bloques, SHA-256, fases, historial y restauración. Se prueba en la PC. |
| `…/rec_sha256.h/.cpp` | SHA-256 portátil. |
| `…/rec_history.h/.cpp` | Historial en la microSD (§3 abajo). Solo placa. |
| `tools/jwplc-recovery/tests/` | `rec_protocol_host_test.cpp` + `run-host-tests.cjs`: g++ `-Wall -Wextra -Werror`, plataforma falsa. **78/78**. |
| `tools/jwplc-recovery/jwrec.mjs` | Cliente de prueba en Node, sin dependencias: `buscar`, `estado`, `subir`, `cancelar`, `arrancar`, `historial`, `leer`, `restaurar`, `borrar`. Hace de editor hasta F3. |
| `openplc-editor-installers/v4.2.7/vpp/hal/jwplcbasic.cpp` | `jwplcNetSaveTick()`: con la tabla de recuperación y `MBTCP_ETHERNET`, el programa guarda su red (modo, IP, máscara, puerta de enlace, DNS, MAC) en NVS `jwnet` una vez por arranque y solo si cambió. Así la recuperación aparece con la misma MAC y, con DHCP, con la misma IP. |

Tamaño de la recuperación: **535 969 bytes** de 1 MB (52 %), RAM global 59 628 bytes. Programa de prueba
(Test435, sin HMI) con el HAL nuevo: 513 297 bytes (+9 KB por `Preferences`).

## 2. Cómo se usa (banco)

```text
node tools/jwplc-recovery/jwrec.mjs estado 192.168.0.159
node tools/jwplc-recovery/jwrec.mjs subir 192.168.0.159 Baremetal.ino.bin --proyecto proyecto.zip --nombre Test435 --historial
node tools/jwplc-recovery/jwrec.mjs historial 192.168.0.159
node tools/jwplc-recovery/jwrec.mjs leer 192.168.0.159 2 proyecto p.zip
node tools/jwplc-recovery/jwrec.mjs restaurar 192.168.0.159 1
```

Compilar e instalar a mano (hasta que §3.7 lo haga en cada subida por USB):

```text
arduino-cli compile --fqbn jwplc_local:esp32:jwplcbasic --build-path <dir> tools/jwplc-recovery/JWPLC_Recovery
esptool --chip esp32 -p COM4 -b 921600 write-flash 0x2F0000 <dir>/JWPLC_Recovery.ino.bin
```

`-DJWREC_DEV_AUTO_OK` acepta sin la botonera (solo banco; lo avisa por serie). `-DJWREC_PROFILE` imprime cada 2 s
el máximo de cada tramo del loop. Para entrar a la recuperación hasta F2: borrar `otadata`
(`esptool erase-region 0xE000 0x2000`) o un programa que no se valida.

## 3. Historial en la microSD

- `/JWPLC/HIST/<id 5 cifras>/{firmware.bin, proyecto.zip, meta.json, info.bin}`; se escribe en `/JWPLC/HIST/tmp`
  y se renombra con `FIN`. Al arrancar se borra un `tmp` que haya quedado.
- `info.bin` es el registro fijo para armar el índice rápido; `meta.json` es legible (id, versión, proyecto, fecha,
  origen, IP, SHA-256 del firmware y del zip, y el JSON que mandó el editor en `"editor"`).
- Versión: v1, v2… por nombre de proyecto. Antes de pisar `app0`, si su SHA-256 no está en el historial, se guarda
  como «anterior (USB)».
- Máximo 20; se borra la más vieja que no esté en `app0`.
- **Fecha:** hora local del RTC de la placa en segundos «como si fuera UTC» (el RTC no sabe de zona). Si el RTC no
  tiene hora, se usa `fecha_pc_unix` del editor, que el editor manda con la misma convención (hora local de la PC).
  Mostrarla sin convertir de zona.
- **Cuál está en el PLC:** el id se guarda en NVS (`jwrec`/`cur`) al guardar o restaurar; al arrancar vale si su
  SHA-256 coincide con `app0` (dos versiones pueden tener el mismo binario). Si no coincide, la más nueva con ese
  SHA-256.

## 4. Resultado del banco (08/12/2026, COM4, Ethernet al router)

Red: el JWPLC en 192.168.0.x (DHCP del router), la PC por WiFi en 192.168.1.13; hay ruta entre ambas (un salto).

| Prueba | Resultado |
|---|---|
| Arranque de la recuperación | Lee la SD, toma DHCP en ~1,6 s y muestra la IP. Sin enlace: a los 15 s pasa a 192.168.1.250. |
| Red del programa en NVS | Tras correr Test435 (DHCP), la recuperación aparece con su MAC y su IP (192.168.0.159). |
| Subida por TCP, 501 KB | **16 s (31,5 KB/s)**; USB tarda 12 s. El JWPLC reinicia en el programa, el HAL lo valida (`otadata` = VALID). |
| Respaldo del programa USB | Guardado como «anterior (USB)» antes de escribir (~0,6 s). |
| Historial: listar / leer | Lista con versión, fecha, tamaños y marca de cuál está en el PLC. `leer` de firmware y proyecto: SHA-256 igual al original. Leer 501 KB tarda 30 s (abre y cierra el archivo por bloque; para el zip del proyecto alcanza). |
| Restaurar desde la SD | 10 s, verifica el SHA-256, arranca y queda VALID. La marca «en el PLC» pasa a esa versión y sobrevive al reinicio. |
| Borrar | La que está en el PLC → «ocupado»; otra → OK; un id que no existe → «no existe». |
| `arrancar` | Arranca el `app0` que ya está, sin subir nada. |
| Poda a 20 | 19 subidas seguidas sin fallas (15,4–18,4 s cada una): con 21 versiones se borra la más vieja y quedan 20. Versiones por proyecto correctas (Poda0 v1…v6, Poda1 v1…v7). |
| Sesión abandonada | Se corta el cliente a los 117 KB: a los 30 s queda en «error: sin sesión», `app0` vacío; el reintento sube bien. |
| `cancelar` | Desde otra conexión de la misma IP: fase libre al instante; el reintento sube bien. |
| Reset a mitad (como corte de energía) | Arranca la recuperación (`app0` vacío), borra la carpeta temporal del historial y el reintento sube bien. |
| Menú en la placa (F1c) | OK abre el historial (4 filas, se desplaza; la que está en el PLC en verde), OK pide confirmación, OK restaura (versión 24: ~10 s y arranca), ESC vuelve; en la principal, ESC arranca el programa. |

### Fallas encontradas y corregidas en el banco

1. **«Sin sesión» a los 11 KB.** `EthernetClient::remoteIP()` y `remotePort()` devuelven 0 si no consiguen el mutex del
   bus SPI en 20 ms (lo comparten SD, TFT y W5500). Con IP 0 la sesión no reconoce al dueño; con puerto 0 se
   descartaba la trama a medias. Ahora la IP y el puerto se guardan por socket y `write()` reintenta.
2. **1,3 KB/s (6 min para 500 KB).** La pantalla del sistema llama a `jwplcUIUpdate()` **con el bus SPI tomado**, y
   ahí se pedía `JWPLC_Ethernet.localIP()`: el W5500 esperaba 20 ms al mismo bus cada 200 ms y, al devolver 0,
   forzaba otro redibujado. Ahora el loop lee la red y la pantalla usa lo guardado. Ida y vuelta de un `ESTADO`:
   **158 ms → 1,9 ms**. Regla para F2/F3: dentro de los callbacks de la TFT no se llama a nada del W5500 ni de la SD.
3. **El historial no se guardaba en la primera subida.** `JWPLCFile::write/read` también devuelven 0 si no consiguen el
   bus; el historial se abortaba en silencio. Ahora lectura y escritura reintentan (40 × 2 ms).
4. **La TFT es de 320×170**, no 320×240: la última fila de la lista y «OK = si / ESC = no» quedaban fuera. Ahora se
   lee el alto al arrancar (`[REC] TFT 320x170, 4 filas de historial`) y todo entra en 170 px.
5. **Fechas mezcladas.** El RTC guarda hora local y la PC mandaba UTC (5 h de diferencia). Se unificó en hora local.

## 5. Pendiente

- **Instalar la recuperación con cada subida por USB** (§3.7, `upload.extra_flags`): suma ~5,5 s a cada subida
  (12 → ~17,5 s, medido en F0). Se decide con el responsable antes de tocar `boards.txt`.
- **Búsqueda por broadcast** no cruza de subred (PC en 192.168.1.x, JWPLC en 192.168.0.x): no respondió a
  `buscar`, pero sí por IP directa. Va en F4 (barrido unicast o IP a mano).
- Lectura rápida del historial (dejar el archivo abierto entre bloques), si F3 necesita bajar firmwares.
- Live Bridge y `merged.bin` (riesgos del plan, sin cambios).
