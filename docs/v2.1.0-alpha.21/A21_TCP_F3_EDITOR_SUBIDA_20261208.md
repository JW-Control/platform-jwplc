# A21 · F3 Subida del programa desde OpenPLC por Modbus TCP

Fecha: 08/12/2026 · Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/carga-modbus-tcp` (la misma en `platform-jwplc` y en
`openplc-editor`) · Plan: `A21_CARGA_MODBUS_TCP_PLAN_20261207.md` §3.3 y §3.4.

```text
A21_TCP_F3_EDITOR_SUBIDA=IN_PROGRESS     # código, Jest y subida real a la placa PASS; falta la prueba desde la interfaz
A21_TCP_F3_PROTOCOLO_EDITOR=PASS         # Jest 16/16 (transporte falso), tsc, eslint, prettier
A21_TCP_F3_SUBIDA_PLACA=PASS_PHYSICAL    # 513 KB por TCP desde el código del editor: 27 s en total, sin OK (§4)
A21_TCP_F3_INTERFAZ=PASS_PHYSICAL        # npm run dev 08/12/2026: subida por red OK con el VPP anterior y con el nuevo (§6)
A21_TCP_F3_ACCESO_ONLINE=PASS_PHYSICAL   # selector USB/Ethernet en Configuration + búsqueda con IP pista (§6)
A21_TCP_F3_PANEL_HISTORIAL=PENDING       # panel «Historial del JWPLC» en el editor (§3.8 del plan)
```

## 1. Decisión del 08/12/2026: sin confirmación en la placa para subir

Pedido del usuario: **subir por Modbus TCP (Ethernet o, más adelante, WiFi) no pide OK en la placa**. El OK/ESC queda
solo para **restaurar una versión de la microSD** (menú de la placa o `HIST_RESTAURAR`). Esto reemplaza el diseño de
§3.3 del plan (STOP + permiso en NVS + OK) y deja F2 reducido a la entrada desde el programa:

| Antes (plan §3.3) | Ahora |
|---|---|
| El programa recibe `0x64`, pide OK, guarda un permiso de un solo uso y reinicia en recuperación | El programa recibe el **`0x4C` de upstream** (reinicio al cargador, magia `B0 07 10 AD`) y reinicia en recuperación |
| La recuperación pide OK si no hay permiso | La recuperación acepta la subida sin OK (`takePermit` devuelve siempre `true`) |
| Gancho nuevo en `Baremetal/modbus_pdu.cpp` | Ningún cambio en archivos de upstream: el HAL implementa el gancho débil `hardwareRebootToBootloader()` que ya existe |

Consecuencia que se acepta: cualquier equipo de la LAN que hable Modbus TCP puede reemplazar el programa. Mientras se
sube, el programa no corre (salidas en reposo) y, si la subida falla, el JWPLC queda en recuperación hasta reintentar.

## 2. Qué hay

### platform-jwplc

| Archivo | Cambio |
|---|---|
| `tools/jwplc-recovery/JWPLC_Recovery/JWPLC_Recovery.ino` | `takePermit()` devuelve `true`: la subida por red no pide OK. `-DJWREC_DEV_AUTO_OK` solo afecta a las restauraciones. Tamaño: 535 969 bytes. |
| `openplc-editor-installers/v4.2.7/vpp/hal/jwplcbasic.cpp` | `hardwareRebootToBootloader()` (con `JWPLC_APP_ROLLBACK`): si existe la partición `factory`, **arma** el reinicio y responde; `jwplcRecoveryRebootTick()` (desde `hardwareService()`) lo hace 300 ms después con `esp_ota_set_boot_partition(factory)` + `esp_restart()`, para que la respuesta `0x7E` alcance a salir. Sin `factory`, no arma nada. |
| `openplc-editor-installers/v4.2.7/vpp/screens/network.json` | Campos nuevos, visibles con la red activa: **Upload Program Via** (`upload_via`: `usb` por defecto / `network`) y **Save Upload In microSD History** (`upload_history`, por defecto sí; visible solo con `network`). |
| `openplc-editor-installers/v4.2.7/vpp/signature.json` | Firmado de nuevo con `jwcontrol-2026` el 08/12/2026 (el anterior era de alpha.17 y ya no coincidía desde F0). `package.version` sigue en `2.1.0-alpha.17`. |

### openplc-editor

| Archivo | Qué es |
|---|---|
| `src/backend/shared/jwplc-recovery/protocol.ts` | Códigos 0x64–0x6D y 0x4C, estados, fases, flujos; armado y lectura de tramas. Puro. |
| `src/backend/shared/jwplc-recovery/network-upload.ts` | `uploadJwplcOverNetwork`: sondea con `ESTADO`; si responde el programa (excepción), manda `0x4C` y espera la recuperación (hasta 30 s); `INICIO` → metadatos, proyecto, firmware en bloques de 240 B (reanuda si la placa pide otro offset) → `FIN` → espera que responda el programa nuevo. Si algo falla, `CANCELAR`. `buildJwplcUploadMeta`: metadatos del historial (proyecto, md5, editor, hora local de la PC). |
| `src/middleware/shared/utils/jwplc/resolve-network-upload.ts` | ¿Esta compilación sube por red? Solo para `jwplc[_local]:esp32:jwplcbasic` con `upload_via = network` y la red activa. IP: `Debug IP Address`, si no la IP estática, si no la del dispositivo. Lo usan el pipeline y la barra de actividad. |
| `src/backend/shared/compile/pipeline.ts` | Antes de la subida por USB: si el resolvedor aplica, sube por red (`port.uploadJwplcNetwork`). |
| `src/middleware/shared/ports/compiler-platform-port.ts` | Método opcional `uploadJwplcNetwork(args, log)`; la web no lo tiene y el pipeline lo informa. |
| `src/backend/editor/compiler/editor-compiler-platform-port.ts` | Adaptador: lee `Baremetal.ino.bin` del build (`findBuildArtifactInCompilationPath`), el proyecto comprimido (`buildUploadSnapshot`) y llama a la lógica compartida. |
| `src/backend/editor/jwplc-recovery/tcp-transport.ts` | Conexión Modbus TCP (MBAP, unidad 0, una trama a la vez, reensamblado). |
| `src/frontend/components/_organisms/workspace-activity-bar/default.tsx` | Con subida por red: no suelta el puerto serie; desconecta el depurador antes y lo reconecta después (como la subida por Ethernet existente). |
| Pruebas | `network-upload.test.ts` (placa falsa: programa → recuperación → programa, ya en recuperación, firmware sin `0x4C`, placa apagada, recuperación que no vuelve, bloque rechazado + `CANCELAR`, reanudación por offset), `upload-meta.test.ts`, `resolve-network-upload.test.ts`. |

## 3. Cómo se usa

1. Una vez por USB, con el package y el VPP de esta rama, para que el programa conozca `0x4C` y quede instalada la
   recuperación (§3.7 del plan; hasta que sea automático, a mano como en F1).
2. En el dispositivo, pantalla **Network**: `Enable Network`, IP en `Debug IP Address` (o IP estática) y
   **Upload Program Via = Red (Modbus TCP)**.
3. Compilar y subir como siempre. La consola muestra: reinicio a recuperación, avance cada 10 %, «Firmware written in
   … s and saved in the microSD history», «The new program is running».

Mensajes de error que ve el usuario:

| Caso | Mensaje |
|---|---|
| Nadie responde en la IP | `No JWPLC answers on <ip>:502. Check the IP and the Ethernet cable.` |
| Programa viejo, sin `0x4C` | `… cannot be updated over the network yet. Upload it once over USB with this version.` |
| No vuelve en recuperación | `… did not come back in recovery mode. Its recovery may be missing: upload once over USB …` |
| Red desactivada / sin IP | Lo dice el resolvedor antes de subir. |

## 4. Evidencia

```text
[ejecutado] Jest jwplc-recovery + utils/jwplc + compile + workspace-activity-bar + editor/compiler: 54 suites, 1016 tests PASS
[ejecutado] npx tsc --noEmit: sin errores · eslint (archivos tocados): 0 errores · prettier --check: OK
[ejecutado] validate:arch: 11 violaciones, todas previas y en archivos no tocados (p. ej. ports/device-port.ts)
[ejecutado] firma: la llave jwcontrol-2026-private.pem corresponde a la pública de confianza del editor
            (src/backend/shared/utils/vpp/trusted-keys.ts)
```

Subida real (placa JWPLC Basic, DHCP 192.168.0.87, PC por WiFi en 192.168.1.13), con el transporte y la lógica del
editor y el programa Test435 con red (`Baremetal.ino.bin`, 525 152 bytes):

```text
[0.0s]  Asking the program to restart into recovery mode...
[5.8s]  Sending firmware: 0% (0 / 513 KB)
[21.6s] Sending firmware: 100% (513 / 513 KB)
[22.1s] Firmware written in 15.8 s and saved in the microSD history. The JWPLC is restarting.
[27.1s] The new program is running.
RESULT {"ok":true,"seconds":15.832,"programBack":true}
```

Antes, en la misma placa: `0x4C` al programa → `4c 7e` y la placa volvió en recuperación con la misma IP.

## 5. Pendiente

- **Prueba desde la interfaz** (`npm run dev`, instalar el VPP firmado de `out/`): subir con el programa corriendo, con
  la placa ya en recuperación y con la IP mal; ver la reconexión del depurador.
- **Verificar el MD5** del programa nuevo (`0x45`) tras la subida (§3.4 del plan); hoy se comprueba que el programa
  responde.
- **Panel «Historial del JWPLC»** en el editor (lista, abrir proyecto, restaurar con OK en la placa).
- **Textos de la interfaz**: los campos del VPP vienen del JSON; los mensajes de consola están en inglés como el resto
  del pipeline (sin claves de i18n nuevas).
- Para el jefe: si el VPP debe salir con `package.version` nuevo y si la recuperación se graba en cada subida por USB
  (+5,5 s, §3.7).

## 6. Prueba desde la interfaz y acceso online (08/12/2026)

Primer intento fallido, causa: el editor compiló con el package **publicado** `jwplc:esp32 2.1.0-alpha.19` (tabla vieja,
sin `factory`). Con esa tabla el HAL no compila `hardwareRebootToBootloader()` y el `0x4C` cae en el gancho vacío de
upstream: responde `0x7E` y no reinicia. Se corrige eligiendo **Package Source = Local Development**
(`jwplc_local`, enlazado a `JWPLC/2.1.0` de esta rama). El editor ahora lo detecta: si el programa sigue respondiendo
6 s después del `0x4C`, dice «did not restart … Select the JWPLC package with recovery (Package Source)».

`[ejecutado]` 12:36: subida por red desde `npm run dev` con Local Development: reinicio a recuperación en 6 s, firmware
513 KB en 16,3 s, guardado en el historial, programa nuevo en 5 s. Probado por el usuario con el VPP anterior y con el
VPP nuevo: las dos cargas funcionaron.

Cambios después de esa prueba (pedido del usuario, «como TIA Portal»):

| Dónde | Cambio |
|---|---|
| Editor, Configuration (`configuration/components/jwplc-online-access.tsx`, lógica en `middleware/shared/utils/jwplc/online-access.ts`) | **Interfaz de carga: USB / Ethernet (Modbus TCP)**. Con Ethernet: «Dispositivos accesibles» (buscar, tabla IP / equipo / MAC / modo programa o recuperación, clic para elegir), «IP del JWPLC», «Guardar cada carga en el historial de la microSD», aviso y botón «Activar red» si la red está apagada. Escribe `upload_via`, `upload_history` y `tcp_debug_ip_address` en la sección Network. |
| Editor, búsqueda (`backend/shared/network/jwplc-device-discovery.ts`) | IP pista (`hintIps`: Debug IP, IP estática, IP del dispositivo): barre también su /24 y le manda la consulta UDP directa (unicast), que sí cruza el router. Lee `run=` como `runMode`. Lo usan los dos botones de búsqueda (Configuration y Network). |
| VPP `screens/network.json` | Se quitan `upload_via` y `upload_history` (ahora en Configuration). Firmado de nuevo con `jwcontrol-2026`: `out/jwplc-basic-a21-carga-tcp.jwcontrol-signed.vpp`. |
| Package `boards.txt` (opción `recovery`) | `upload.extra_flags=0x2F0000 "{runtime.platform.path}/firmware/JWPLC_Recovery.bin"`: **cada subida por USB graba la recuperación** (+~5,5 s); `firmware/JWPLC_Recovery.bin` = build de esta rama (535 969 bytes, sin OK para subir). A confirmar por el jefe. |

Primera vez sin USB: **no se puede** en una placa con la tabla vieja (la tabla de particiones solo se cambia por USB).
Con lo de arriba basta **una** subida por USB con el package nuevo; o JW graba tabla + recuperación al fabricar.

## 7. Cambiar la IP del JWPLC (estado al 08/12/2026)

Funciona, pero no como «Asignar dirección IP» de TIA Portal (que cambia la IP online sin cargar programa):

1. En Network: desactivar DHCP y poner la IP nueva (o activar DHCP). La «IP del JWPLC» de Configuration sigue siendo la
   **actual**, porque la carga va a la placa donde está ahora.
2. Cargar por Ethernet. El programa nuevo arranca con la IP nueva y la guarda en NVS (`jwnet`): la recuperación también
   aparece en esa IP desde entonces.
3. El editor espera el programa en la IP vieja y avisa «did not answer yet»: la carga está hecha. Cambiar la «IP del
   JWPLC» a la nueva (o Buscar) para depurar y para la próxima carga.

Falta (F4): que el editor siga la IP nueva solo, y un «Asignar IP» online sin cargar programa (código propio en el
programa y la recuperación que escriba `jwnet` y reinicie la red).

## 8. Acceso a la microSD (estado al 08/12/2026)

Hoy no hay acceso a la SD por navegador ni por la IP en modo programa. Lo que hay:

- **Desde la placa:** menú del historial en la recuperación (ver, restaurar con OK/ESC).
- **Desde la PC, por red:** `tools/jwplc-recovery/jwrec.mjs` (`historial`, `leer <id> proyecto|firmware|meta`,
  `restaurar`, `borrar`) con la placa en recuperación. Solo el historial (`/JWPLC/HIST/`), no toda la SD.
- **Sin seguridad:** Modbus TCP va en claro y sin contraseña dentro de la LAN.

Propuesta pendiente de decisión: panel «Historial del JWPLC» en el editor (lista, abrir proyecto, descargar,
restaurar) sobre el mismo protocolo, y una **clave de acceso** sencilla (PIN en NVS, se pide al cargar, restaurar y
leer). Una página web propia en la placa se evalúa aparte: un servidor HTTP en el programa comparte el bus SPI con la TFT
y la SD y ocupa un socket del W5500.
