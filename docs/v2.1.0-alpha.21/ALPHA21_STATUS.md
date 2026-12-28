# v2.1.0-alpha.21 — JWPLC Sim: estado vivo

Actualizado: `2026-12-28` (cierre de pruebas del JW-Bus y Modbus TCP: PR #276 fusionado, 30 min con `.a`, varios
clientes TCP con reparto por rondas). Las secciones 1–4 conservan el estado del 15/12 salvo donde se indica.

## 0. Cierre JW-Bus y Modbus TCP (28/12)

- PR #276 (`v2.1.0-alpha.21/JWPLC-Sim/feature/modbus-tcp-tarea` → `…/main`) fusionado el 28/12 en `c7a0c044`, con
  SIM_REGRESSION en rojo por el JWPLC IDE fijado en el CI (`921e7eff`, no conoce `JWPLC_SysConfig`/`JWPLC_SysScreen`
  ni las pruebas nuevas de Modbus TCP). El IDE está solo en local: el commit fijado se cambia cuando lo suban.
  Último SHA de la rama fusionada: `f57449ca`.
- Feature `v2.1.0-alpha.21/JWPLC-Sim/feature/jw-bus-cierre-docs`: `jwb_capture.py` espera la duración de la corrida
  (`9a8602f1`); reparto por rondas en `EthernetServer::available()` y `libJWPLC_Ethernet.a` regenerado (`0886305e`);
  resultados y cifras para el datasheet en `A21_JW_BUS_CAPACIDAD_MODULOS_20261228.md`.
- Configuración final: núcleo 0 solo WiFi; JW-Bus núcleo 1 prio 4, periodo 2 ms (≤8 módulos); Modbus TCP núcleo 1
  prio 3, sondeo 1500 µs. `JWPLC_ModbusTCP` y `JWPLC_Ethernet` con `.a` regenerado (precompiled=full).
- El JW-Bus no es todavía librería del package: entra como protocolo validado en banco; librería, periodo automático
  y selector de protocolo del puerto en alpha.22.

```text
A21_JWB_CAPACIDAD_MODULOS=PASS_PHYSICAL
A21_JWB_FIN30_A=PASS_PHYSICAL             # 30 min, 2 esclavos + WiFi + Ethernet, 0 errores bus/TCP
A21_TCP_VARIOS_CLIENTES=PASS_PHYSICAL     # 6 clientes atendidos tras el reparto por rondas
A21_CI_SIM_REGRESSION=BLOCKED             # espera que el JWPLC IDE se suba y se cambie el commit fijado
```

## 1. Ramas y sincronización

| Repo | Rol | Rama | SHA / estado |
|---|---|---|---|
| platform-jwplc | Base de la línea | `v2.1.0-alpha.21/JWPLC-Sim/main` | `365eb025` (#270, `release/v2.1.x` con `hmi-panel-autonomy`) |
| platform-jwplc | Feature que reúne la línea | `v2.1.0-alpha.21/JWPLC-Sim/feature/upstream-4.4.1` | `e31e1721`, subida; PR hacia `…/main` pendiente |
| openplc-editor | Feature que reúne la línea | `v2.1.0-alpha.21/JWPLC-Sim/feature/upstream-4.4.1` | `a371ee576`, subida; versión `4.4.1-jwplc.1` |
| openplc-editor | Base de la línea | `v2.1.0-alpha.21/JWPLC-Sim/main` | **no existe en el remoto**: la crea el jefe antes del PR |
| openplc-editor | VPP empaquetado | `PLATFORM_VPP_SHA` | `8e4d0c2d` (VPP 2.1.0-alpha.21, firma verificada sobre `git archive`) |
| openplc-editor | Designer empaquetado | `PLATFORM_DESIGNER_SHA` | `bb9ffa1` (alpha.19): **desactualizado**, el Designer cambió en A21 |

`…/feature/upstream-4.4.1` contiene, en los dos repos, todas las features de A21 de este hilo:
- `carga-modbus-tcp`: platform `03cecaae`, editor `53e32caac`;
- `hmi-mejora-openplc`: platform `6d1e5936`, editor `80cb98057`;
- `integracion-tcp-hmi`: platform `78127cc6`, editor `178afb973`;
- `modbus-rtu-sensores`: platform `07f731a2`, editor `178afb973`;
- en el editor, además, `upstream-4.3.5` (`2866cc700`) y `upstream-4.4.0` (`ddce53e75`).

Esas ramas se borran al fusionar el PR. **No están** en ella dos ramas remotas de platform, que hay que revisar con su
autor antes del cierre:
- `…/feature/autocompletado-arduino-ide` (`bef71988`);
- `…/feature/microsd-reintentos` (`f3514954`).

## 2. Qué entra con `…/feature/upstream-4.4.1`

| Tema | Documento | Estado |
|---|---|---|
| Particiones: programa 3,5 MB + recuperación 448 KB, rollback | `A21_TCP_F0_PARTICIONES_20261208.md`, `A21_TCP_FACTORY_MINIMA_20261210.md` | PASS_PHYSICAL (falta B2 de F0) |
| Recuperación `JWPLC_Recovery`: subida por red, historial microSD (20), menú en placa | `A21_TCP_F1_RECUPERACION_20261208.md` | PASS_PHYSICAL |
| Subida desde el editor por Modbus TCP, búsqueda e IP | `A21_TCP_F3_EDITOR_SUBIDA_20261208.md` | PASS_PHYSICAL; falta MD5 y panel de historial |
| Configuración de la placa: NVS, menú ESC+OK, PIN, «Usar la del proyecto», lectura desde el editor | `A21_CONFIG_PLACA_PLAN_20261208.md` | PASS_PHYSICAL |
| HMI: «Ajustar lienzo», contraste de la pantalla de sistema | `A21_PENDIENTES_CARGA_MODBUS_TCP_20261210.md` §6 | PASS_PHYSICAL |
| Sensores RTU como módulos genéricos del Backplane | `A21_MODBUS_RTU_SENSORES_PLAN_20261210.md` | S1–S2 PASS_PHYSICAL; S3 parcial |
| Upstream 4.4.1 + maestro Modbus: TCP con `JWPLC_Ethernet`, Remote Devices RTU en Serial2, avisos, bloques `JW_MB_READ/WRITE` | `A21_MODBUS_MAESTRO_UPSTREAM_441_Y_DISPOSITIVOS_20261211.md` | U0–U3 PASS_PHYSICAL; U4 cerrada |
| Guía y manual de usuario (LaTeX, preparado para varios modelos) | `A21_GUIA_MODBUS_MAESTRO_JWPLC_20261214.md`, `docs/manual/` | PASS |

JW-Bus: banco y plan en `tools/alpha21/jw_bus/` y `A21_JW_BUS_BANCO_Y_PLAN_20261214.md`; cierre en §0.

Librerías en modo fuente durante la línea (cambiaron en A21): `JWPLC_Display`, que tiene `.a` viejo y se regenera en
el cierre. `JWPLC_SysConfig`, `JWPLC_SysScreen` y `JWPLC_GlobalPeripherals` son nuevas o solo fuente: decidir si se
precompilan.

## 3. Gates

```text
A21_TCP_F0_PARTICIONES=IN_PROGRESS        # B2: subir con el editor y el VPP final; IP y retenidas intactas
A21_TCP_F1_RECUPERACION=PASS_PHYSICAL
A21_TCP_F2_ENTRADA_DESDE_PROGRAMA=PASS_PHYSICAL
A21_TCP_F3_EDITOR_SUBIDA=IN_PROGRESS      # P3 MD5 tras subir, P4 panel «Historial del JWPLC»
A21_TCP_F4_RED_Y_DESCUBRIMIENTO=PASS_PHYSICAL
A21_TCP_F5_BANCO=PENDING                  # 20 subidas seguidas; subir con un SCADA consultando
A21_TCP_FACTORY_MINIMA=PASS_PHYSICAL
A21_CFG_PLACA_C0_C5=PASS_PHYSICAL
A21_INTEGRACION_TCP_HMI=PASS
A21_RTU_S1_S2=PASS_PHYSICAL
A21_RTU_S3_BUS_MIXTO_Y_FALLAS=IN_PROGRESS # faltan T6 (CRC) y T7 (período corregido)
A21_RTU_S4_EJEMPLO_Y_GUIA=PASS            # cubierto por la guía y el manual de U4 (sin prueba con usuario)
U0_U3=PASS_PHYSICAL                       # fusión 4.4.1, maestro TCP, Remote Devices RTU, avisos, bloques y Ladder
U1_SOCKETS_DEPURADOR_TCP=PENDING          # T6: depurador por TCP a la vez que el maestro (networkSockets: 3)
U2_R6_SIN_BACKPLANE=DEFERRED
U3_SIMULADOR_130=DEFERRED
U4_VPP_2_1_0_ALPHA_21=PASS                # firmado; verificado como lo arma el CI
U4_GUIA_USUARIO=DEFERRED                  # se cierra sin la prueba con un usuario (decisión del usuario, 14/12)
A21_MANUAL_LATEX=PASS                     # docs/manual, compila sin avisos
A21_EDITOR_CI=PENDING                     # tsc/eslint/prettier/jest completos en el CI del PR
A21_BENCHMARK_PC_PROPIETARIO=PENDING      # tras regenerar el .a de JWPLC_Display
A21_H4_CIERRE=IN_PROGRESS
A21_JWB0_BANCO_COMPILA=PASS               # JW-Bus: 6 variantes x 2 cores
A21_JWB1_BANCO_500K_EN_PLACA=PASS_PHYSICAL # 1 maestro + 1 esclavo, con GND; EXPMIX limpio, DIDO con eventos sueltos
A21_JWB2_ROBUSTEZ=IN_PROGRESS             # 2 esclavos PASS_PHYSICAL (15/12); falta desconectar uno en marcha
A21_JWB3_DECISION_DEL_JEFE=PASS           # 15/12: JB-D1..D5 aprobadas; CHAIN confirmado por JWB2
A21_JWC_CARACTERIZACION=IN_PROGRESS       # JWC1-4, JWC9, JWC10 y rescate PASS_PHYSICAL (15/12): CHAIN 1,359 ms x4,30 / 1,116 ms x9,85; picos = jwplcSystemTask; 500 kbps (JWC5); un protocolo por puerto (JB-D8); vs Alpha14 x4,55/x4,09 (JWC11); runtime completo x4,9-x5,2 (JWC12); bus en tarea nucleo 0 1,319 ms y ritmo 2 ms sin saltos (JWC13)
A21_JWC14_TCP_CABLE=PASS_PHYSICAL         # PC por cable: TCP 752-795 req/s (Wi-Fi ~350); faltan ~0,3 ms/pedido vs Alpha14 (974)
A21_JWC14B_TCP_LOS_0_3_MS=PASS_PHYSICAL   # era la PC: desde PC-MASTER-RACE 950,6 req/s 1,046 ms (98 % de Alpha14); solo TCP 875
A21_JWC15_CAPACIDAD_TCP=PASS_PHYSICAL     # techo ~1280 req/s con pipelining; HMI a 10-100 ms conviven; cliente sin pausa deja sin turno (handover 10 ms)
A21_JWC16_CLIENTE_TCP=PASS_PHYSICAL       # JWPLC cliente FC03/125: 10 ms 0 errores (1 saltado/55 s), 5 ms informativo; bus 0 errores
A21_RTU_PRECOMPILADAS_LENTAS=IN_PROGRESS  # .a de RS485/ModbusRTU (c7b23441): RTU 5,70 ms vs 5,22 desde fuente
```

## 4. Decisiones pendientes del jefe

Detalle en `A21_PENDIENTES_CARGA_MODBUS_TCP_20261210.md` §5 y en el plan de sensores.

| # | Decisión | Estado |
|---|---|---|
| D1 | Cada subida por USB graba también la recuperación (+5,5 s) | En la rama: sí |
| D2 | Versión del VPP | Hecho: 2.1.0-alpha.21 |
| D3 | Live Bridge del Designer y `merged.bin` graban la tabla de particiones vieja | Abierta |
| D4 | La subida por red no pide nada (Modbus TCP en claro en la LAN) | Así está; el manual lo advierte |
| D5 | Depurar por USB en el JWPLC (`enabledWhen: false`) | Abierta |
| D6 | «Asignar IP» online sin cargar programa | Abierta |
| D7 | Wi-Fi en la recuperación | Para después |
| E3 | Módulos `modbus-rtu-*` del Backplane | Se mantienen |
| S-D1–D9 | Decisiones del plan de sensores | Abiertas |

## 5. Riesgos y deuda

- `platform-jwplc` es público y su historia guarda la clave `jw-control-dev` (commit `75ffe5ca`, borrada en
  `6ed5b19f`). El editor no confía en ella. Quitarla exige reescribir la historia: lo decide el jefe.
- `PLATFORM_DESIGNER_SHA` sigue en alpha.19. El instalador lleva un Designer sin los nodos de menú, el PIN ni la
  pantalla de sistema de A21.
- La subida por red: cualquier equipo Modbus TCP de la LAN puede reemplazar el programa (D4).
- OpenPLC compila con el HAL del VPP **instalado**, no con el del repo. Cada cambio del HAL exige firmar e instalar.
- El firmador firma los bytes del disco y el CI arma el VPP con `git archive`. Antes de firmar, revisar
  `git ls-files --eol` de `vpp/`: pasó con `jwplc-basic-remote-io.json`.
- Editor: 28 entradas de `ui.json` sin uso; 11 violaciones de `validate:arch` previas a A21.
- Todo lo de A21 (particiones, recuperación, sockets, puertos) es del JWPLC Basic con ESP32. Los modelos con ESP32-S3
  necesitan sus propios valores (ver «Para retomar», punto 6).

## Para retomar

1. **PR del platform:** `…/feature/upstream-4.4.1` → `v2.1.0-alpha.21/JWPLC-Sim/main`, con **merge commit**, nunca
   squash, para que `PLATFORM_VPP_SHA` (`8e4d0c2d`) siga alcanzable. Antes, revisar con su autor
   `autocompletado-arduino-ide` y `microsd-reintentos`.
2. **Editor:** el jefe crea `v2.1.0-alpha.21/JWPLC-Sim/main`; luego el PR de `…/feature/upstream-4.4.1`. Al fusionar,
   borrar las ramas de origen (§1).
3. **Cierre técnico:**
   - regenerar el `.a` de `JWPLC_Display` y decidir si se precompilan `JWPLC_SysConfig` y `JWPLC_SysScreen`;
   - benchmark en la PC del jefe;
   - fijar `PLATFORM_DESIGNER_SHA` al commit del Designer de A21;
   - si cambia el VPP, volver a firmar con permiso y mover `PLATFORM_VPP_SHA`.
4. **Taller:** gates `PENDING` / `IN_PROGRESS` de §3 (B2 de F0, F5, S3 T6/T7, U1 T6). Prueba de la guía con un usuario
   (U4, diferida). JW-Bus: el jefe revisa `A21_JW_BUS_ESTADO_Y_PROPUESTA_PUERTO_20261215.md` (JB-D6 formato v1, JB-D9 configuración de módulos, JB-D10 selección del protocolo); el motor del bus va en el núcleo 0 al integrar (JWC10, JWC12, JWC13; en el núcleo de loop() lo deja sin CPU); techo TCP ~350 req/s = Wi-Fi de la PC del banco; por cable 752–795 req/s (JWC14, plan §6.2j); con la PC afinada 852 (JWC14-B); desde PC-MASTER-RACE 951 req/s, 1,05 ms (JWC14-B4: la diferencia con Alpha14 era la laptop; medir TCP desde esa PC, maestro COM4 y esclavo COM14); capacidad del servidor ~1280 req/s y reparto entre clientes (JWC15, plan §6.2k, `pc/jwb_jwc15.sh`); cambiar el turno del servidor (ceder tras cada respuesta) solo con permiso; cliente TCP a 10 ms sin errores (JWC16, §6.2l, `pc/jwb_jwc16.sh`, regla de firewall «JWB banco Modbus TCP 502 (python)» en PC-MASTER-RACE); perfilar el servidor TCP solo con permiso; JWC6 (desconectar un esclavo); placas COM3, COM7 y COM4 (en la laptop de JWC14: COM3 y COM6).
5. **Publicación:** feature de cierre (README de versión, `PRE_RELEASE.md`) → `…/main` → `release/v2.1.x`, con
   autorización. Tag del editor `jwplc-editor-v4.4.1-jwplc.1` y PDF del manual como adjunto de la Release.
6. **Modelos futuros (ESP32-S3):** separar por modelo lo que hoy es del JWPLC Basic, empezando por lo que ya existe
   (manual en `docs/manual/modelos/`). El plan va en su propio documento.
