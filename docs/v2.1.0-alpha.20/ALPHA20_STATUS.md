# v2.1.0-alpha.20 — JWPLC Sim: estado vivo

Actualizado: `2026-12-04` (feature de cierre del platform: #266 fusionado, `.a` regenerado, workflow de release y
documentación)

## 1. Ramas y sincronización

| Repo | Rol | Rama | SHA / estado |
|---|---|---|---|
| platform-jwplc | Base de la línea | `v2.1.0-alpha.20/JWPLC-Sim/main` | `9ccd55e` (#266), creada 04/12 desde `main` `6d15d59` |
| platform-jwplc | Cierre | `v2.1.0-alpha.20/JWPLC-Sim/feature/cierre` | PR hacia `…/main` |
| openplc-editor | Línea | `v2.1.0-alpha.20/JWPLC-Sim/main` | `216ff62` (#26), creada 04/12 desde `1fb5c6d`; versión y tag: Kenyi |
| openplc-editor | Designer / VPP empaquetados | `PLATFORM_DESIGNER_SHA` / `PLATFORM_VPP_SHA` | sin cambios (alpha.20 no toca Designer ni VPP) |
| jwplc-sim | Línea | `feature/alpha20` (PR #73) | `871e00e` fijado en el CI del platform; cierre y publicación: Kenyi |

Ramas fusionadas por borrar (el proxy de la nube no deja borrar): platform
`v2.1.0-alpha.20/JWPLC-Sim/feature/modbus-tcp-ejemplos` (último SHA `7b53389`) y openplc-editor
`v2.1.0-alpha.20/JWPLC-Sim/feature/modbus-tcp-unit-id` (último SHA `2ffceab`).

## 2. Qué entró en `…/main`

| PR | Rama | Merge | Contenido |
|---|---|---|---|
| #266 | `…/feature/modbus-tcp-ejemplos` | `9ccd55e` | ejemplos Modbus TCP 01/03, `clientConnected()` ([A20_MODBUS_TCP_EJEMPLOS_20261204.md](A20_MODBUS_TCP_EJEMPLOS_20261204.md)) |
| — | `…/feature/cierre` | — | `.a` de `JWPLC_ModbusTCP`, ESP Board en el workflow de release, README, `PRE_RELEASE.md` y este estado |

Librerías en modo fuente durante la línea: `JWPLC_ModbusTCP`. En el cierre vuelve a `precompiled=full` con su `.a`
regenerado (ABI compatible: 0 símbolos fuertes quitados). Las 9 librerías de red de alpha.19 siguen en fuente.

## 3. Gates

```text
A20_MBTCP_01_SERVER_SIM=PASS
A20_MBTCP_03_ESPEJO_SIM=PASS
A20_MBTCP_JWTEST=PASS
A20_MBTCP_CLIENTCONNECTED_SIM=PASS
A20_OPENPLC_UNIT_ID_SIM=PASS
A20_OPENPLC_EDITOR_CI=PASS
A20_MBTCP_ESP32_COMPILE=PASS
A20_MBTCP_ABI=PASS
A20_RELEASE_ESP_BOARD_WORKFLOW=PASS          # jwplc_esp32_generico.py + prepare --generic-folder simulados en la nube
SIM_REGRESSION=PASS                          # 147/147 y paridad (PR #266)
A20_MBTCP_PLACA=PENDING                      # taller: JW Modbus Tool contra la placa, dos JWPLC con 01 y 03
A20_OPENPLC_TCP_WINDOWS=PENDING              # taller: Conectar y depurar por TCP en Windows
A20_BENCHMARK_PC_PROPIETARIO=PASS            # A20_BENCHMARK_COMPILACION_20261204.md: sin regresión, 02 con bytes idénticos
A20_H4_CIERRE=IN_PROGRESS
```

## 4. Riesgos y deuda

- El arreglo del Slave ID cambia el comportamiento de OpenPLC: un SCADA que consultaba con otro Unit ID deja de
  recibir respuesta. Avisado en `PRE_RELEASE.md`.
- Deuda de alpha.19 sin cambios: WiFi, mDNS, MQTTS y HTTPS sin prueba en placa; 9 librerías de red en fuente;
  `JWPLC_UI_Widgets.h` 0.3.0 frente a 0.5.0 en `library.properties`.
- La placa oculta `jwplc:esp32:esp32` se retira en una alpha futura.

## Para retomar

1. Al fusionar la feature de cierre: PR `…/main` → `release/v2.1.x` (publica la Release, ahora con
   `jwesp-esp32-2.1.0-alpha.20.zip`, y el tag `v2.1.0-alpha.20` por Actions); luego `release/v2.1.x` → `main` con
   merge commit y avance de `release/v2.1.x` por fast-forward. Revisar que el PR de índices traiga las entradas
   `jwplc` y `jwesp`.
2. openplc-editor y jwplc-sim: versión, tags e instaladores los publica Kenyi. Al tenerlos, actualizar las filas del
   editor y del Sim en el README del platform.
3. Taller: gates `PENDING` de §3.
