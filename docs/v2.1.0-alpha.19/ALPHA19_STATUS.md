# v2.1.0-alpha.19 — JWPLC Sim: estado vivo

Actualizado: `2026-11-30` (feature de cierre: todas las features fusionadas, READMEs, benchmark y publicación)

## 1. Ramas y sincronización

| Repo | Rol | Rama | SHA / estado |
|---|---|---|---|
| platform-jwplc | Base de la línea | `v2.1.0-alpha.19/JWPLC-Sim/main` | `e97e35e` (#261) + #258 |
| platform-jwplc | Cierre | `v2.1.0-alpha.19/JWPLC-Sim/feature/cierre` | PR #258 hacia `…/main` |
| openplc-editor | Designer / VPP empaquetados | `PLATFORM_DESIGNER_SHA` / `PLATFORM_VPP_SHA` | platform `bb9ffa1` (PR #24, 4.3.3-jwplc.4) |
| jwplc-sim | Línea | `feature/alpha19` | 0.7.0; `package.lock` pasa a `v2.1.0-alpha.19` al publicar |
| JW-Page | Web y wiki | `feature/curso-unidad-8-web` | PR #30 (lecciones 49–51 y 58–63, package «JWPLC») |

## 2. Qué entró en `…/main`

| PR | Rama | Merge | Contenido |
|---|---|---|---|
| #253 | `…/feature/librerias-por-placa` | `462f60e` | ESP32 Board como segundo package `jwesp`; Basic Core oculta ([A19_LIBRERIAS_POR_PLACA_20261128.md](A19_LIBRERIAS_POR_PLACA_20261128.md)) |
| #256 | `…/feature/nombres-packages` | `98de843` | nombres «JWPLC» y «ESP Board» en el gestor de placas |
| #257 | `…/feature/servidor-web` | `ebad2da` | `JWPLC_Web` 0.1.0, reemplaza a `JWPLC_WebScreen` ([A19_WEB_1](A19_WEB_1_SERVIDOR_WEB_20261128.md)) |
| #255 | `…/feature/wifi-y-red` | `9bfacac` | `JWPLC_WiFi`, `JWPLC_Red`, `JWPLC_TLS`, `JWPLC_Cloud` 0.1.0 ([A19_RED_1](A19_RED_1_WIFI_RED_20261128.md)–[3](A19_RED_3_CLOUD_20261128.md)) |
| #259 | `…/feature/protocolos` | `d68efe2` | `JWPLC_NTP`, `JWPLC_MQTT`, `JWPLC_HTTP`, `JWPLC_MDNS` 0.1.0 ([A19_RED_4](A19_RED_4_PROTOCOLOS_20261128.md)) |
| #260 | `…/feature/cloud-keepalive` | `bb9ffa1` | JW Cloud con conexión persistente ([A19_RED_5](A19_RED_5_CLOUD_CONEXION_PERSISTENTE_20261129.md)) |
| #261 | `…/feature/readmes-educativos` | `e97e35e` | READMEs educativos de las librerías ([A19_DOCS_1](A19_DOCS_1_READMES_EDUCATIVOS_20261130.md)) |
| #258 | `…/feature/cierre` | — | README del package, `PRE_RELEASE.md`, benchmark y este estado |

Librerías en modo fuente durante la línea: las 9 de red nuevas (`JWPLC_Red`, `JWPLC_WiFi`, `JWPLC_TLS`, `JWPLC_Cloud`,
`JWPLC_Web`, `JWPLC_NTP`, `JWPLC_MQTT`, `JWPLC_HTTP`, `JWPLC_MDNS`) se publican en fuente. Las precompiladas de
alpha.18 no cambiaron de código (solo comentarios en `JWPLC_TFT` y `JW_MatrixButtons`): sus `.a` siguen válidos y los
bytes del benchmark son idénticos a alpha.18.

## 3. Gates

```text
A19_LIBRERIAS_POR_PLACA=PASS
A19_LIBRERIAS_POR_PLACA_IDE=PENDING          # Arduino IDE 2.3.10 con el índice de la PreRelease publicada
A19_RED_1_RED_CABLE_SIM=PASS
A19_RED_1_WIFI_PLACA=PENDING                 # taller: router, cambio de cable a WiFi, punto de acceso con QR
A19_RED_2_TLS_SIM_CABLE=PASS
A19_RED_3_SIM_JW_CLOUD_LOCAL=PASS
A19_RED_4_SIM_GATE=PASS                      # JWSIM_PROTOCOLOS
A19_RED_4_PLACA=PENDING                      # NTP, MQTT(S), HTTPS y mDNS contra servicios reales
A19_RED_5_CLOUD_KEEPALIVE_PLACA=PASS         # RAM con TLS, conexión persistente, reconexión a 47 s (propietario)
A19_WEB_1_JWSIM_WEB=PASS
A19_WEB_1_PLACA=PENDING                      # celular y PC contra la placa por cable y WiFi
A19_DOCS_1_READMES=PASS                      # PR #261
A19_CURSO_UNIDAD_10=PASS                     # jwplc-sim 6510af6: lecciones 58–63, 6 jwtest y compilación ESP32
A19_BENCHMARK_PC_PROPIETARIO=PASS            # A19_BENCHMARK_COMPILACION_20261130.md
A19_BENCHMARK_SIM_CLI=PASS
A19_H4_CIERRE=IN_PROGRESS
```

## 4. Riesgos y deuda

- WiFi, mDNS desde celulares, MQTTS y HTTPS contra internet siguen sin prueba en placa: el Sim no simula la radio
  WiFi. Correrlos en taller antes de recomendar WiFi a un cliente.
- Las 9 librerías de red van en fuente: la limpia de `04.Red_Protocolos_Juntos` tarda 34,5 s. Precompilarlas cuando
  su API quede estable.
- La CLI del Sim no reutiliza la caché entre carpetas de salida (primera compilación 28–83 s); la app sí. Revisar.
- `JWPLC_UI_Widgets.h` dice 0.3.0 y su `library.properties` 0.5.0: alinear en la próxima alpha.
- La placa oculta `jwplc:esp32:esp32` se retira en una alpha futura (avisado en `PRE_RELEASE.md`).

## Para retomar

1. Al fusionar #258: PR `…/main` → `release/v2.1.x` (publica la Release y el tag `v2.1.0-alpha.19` por Actions);
   luego `release/v2.1.x` → `main` con merge commit y avance de `release/v2.1.x` por fast-forward.
2. jwplc-sim: `package.lock` a `v2.1.0-alpha.19`, PR `feature/alpha19` → `main`, tag `v0.7.0` (propietario).
3. openplc-editor: tag `jwplc-editor-v4.3.3-jwplc.4` (propietario) para publicar el instalador del PR #24.
4. JW-Page #30 se fusiona con la publicación (despliega la web).
