# v2.1.0-alpha.19 — Panel web con usuarios, red por cable o WiFi y una placa por package

**Canal:** PreRelease de desarrollo (índice dev). No sustituye a `v2.0.0` estable.
**Origen:** línea `JWPLC-Sim`, rama `v2.1.0-alpha.19/JWPLC-Sim/main`. Se publica sobre la 2.1.0-alpha.18.

## Antes de actualizar: cambia el FQBN de ESP32 Board

**Quien usa la placa «ESP32 Board» (ESP32 genérico) en Arduino IDE o en un script tiene que cambiar de package.**

| | Hasta alpha.18 | Desde alpha.19 |
|---|---|---|
| Package en el gestor de placas | «JW Control ESP32 Boards» | **«ESP Board»** (packager `jwesp`) |
| FQBN de ESP32 Board | `jwplc:esp32:esp32` | **`jwesp:esp32:esp32`** |
| Package del JWPLC Basic | «JW Control ESP32 Boards» | **«JWPLC»** (mismo packager `jwplc`, mismo FQBN `jwplc:esp32:jwplcbasic`) |

Qué hacer:

1. En **Herramientas › Placa › Gestor de placas**, actualizar **JWPLC** a 2.1.0-alpha.19 (el JWPLC Basic no
   cambia de FQBN).
2. Si se usa un ESP32 genérico: instalar también **ESP Board** 2.1.0-alpha.19 y volver a elegir
   **Herramientas › Placa › ESP Board › ESP32 Board**. El IDE no la cambia solo.
3. En scripts (`arduino-cli compile --fqbn …`), cambiar `jwplc:esp32:esp32` por `jwesp:esp32:esp32`.

`jwplc:esp32:esp32` sigue compilando (placa oculta, «ESP32 Board (compatibilidad)») para no romper los scripts
que lo fijan, como Laundry (`jwplc:esp32:esp32:PartitionScheme=no_fs`). No sale en el menú y se retirará en una
alpha futura. Con esa placa oculta, `JW_RTC` del package no enlaza (ya pasaba en alpha.18): usar la `JW_RTC` de
`JW-Control/JW-Libraries` en la carpeta `libraries` del usuario. Detalle en
[A19_LIBRERIAS_POR_PLACA_20261128.md](A19_LIBRERIAS_POR_PLACA_20261128.md) §3 y §5.

## Qué trae

- **Una placa por package** (#253, #256):
  - **JWPLC** (`jwplc`): solo el JWPLC Basic. **Archivo › Ejemplos** muestra solo las librerías `JW_` y
    `JWPLC_`; las de arduino-esp32 siguen instaladas y compilan (`#include <WiFi.h>` compila en el Basic).
  - **ESP Board** (`jwesp`): ESP32 Board con los ejemplos originales de arduino-esp32 3.3.8 y sin librerías JW.
    Usa las mismas herramientas de `jwplc`: no descarga el compilador otra vez.
  - **JWPLC Basic Core** queda oculta (decisión del propietario, 28/11: solo se vende y se mantiene el Basic). El
    FQBN sigue compilando.
- **`JWPLC_WiFi` y `JWPLC_Red` 0.1.0** (PR #255, 9bfacac): red por cable o por WiFi con la misma API, punto
  de acceso con QR (`JWPLC_Red` incluye `JWPLC_RedServer`). Entran con ellas `JWPLC_TLS` y `JWPLC_Cloud` 0.1.0.
- **`JWPLC_Web` 0.1.0** (PR #257): panel web con usuarios y contraseña (reemplaza a
  `JWPLC_WebScreen`). Variables publicadas, consignas con rol y rango, alarmas con reconocimiento, tendencias con
  CSV y la pantalla en vivo. Sin clave de fábrica: el primer ingreso pide el código de 6 dígitos del equipo.
  **`JWPLC_WebScreen` sale del package:** los sketches que la usen pasan a `JWPLC_Web` (la pantalla en vivo es su
  pestaña **Pantalla**).

- **Protocolos de internet 0.1.0** (PR #259, d68efe2): `JWPLC_NTP` (hora exacta con zona horaria), `JWPLC_MQTT`
  (publicar, suscribirse, último deseo y MQTTS), `JWPLC_HTTP` (GET/POST, HTTPS para webhooks y APIs) y `JWPLC_MDNS`
  (`equipo.local`). Trabajan en una tarea aparte: el `loop()` nunca espera a la red. El ejemplo
  `JWPLC_Red/04.Red_Protocolos_Juntos` usa los cinco a la vez.
- **JW Cloud con conexión persistente** (PR #260, bb9ffa1): un saludo TLS por hora en lugar de uno por envío, y
  reconexión sola (47 s tras cortar la red, en placa).
- **READMEs educativos** (PR #261): cada librería nueva trae su guía (qué hace, cómo se usa, ejemplos y límites) y las
  antiguas listan sus ejemplos del package.

## Instalación

1. Package: en Arduino IDE, con el índice dev (ver README), actualizar **JWPLC** a 2.1.0-alpha.19. Opcional:
   **ESP Board** para un ESP32 genérico (ver arriba).
2. OpenPLC Editor: la JWPLC Edition **4.3.3-jwplc.4** trae el HMI Designer y el VPP de esta alpha (el VPP no cambia
   desde 2.1.0-alpha.17; el Designer limita el QR de WiFi a 32 caracteres de red y 63 de clave). Mientras su Release
   no esté publicada, sirve la 4.3.3-jwplc.3.
3. JWPLC Sim 0.7.0 trae el curso C++ completo: 63 lecciones en 10 unidades, con la Unidad 8 (Ethernet, Modbus TCP y
   panel web) y la nueva **Unidad 10 Conectividad e IoT** (red, NTP, mDNS, MQTT, HTTP y JW Cloud), la Unidad 5 del
   curso IEC (Comunicaciones) y la arquitectura 04 (tablero de dos variadores y un motor con inversión).

## Verificación

Detalle y gates en [ALPHA19_STATUS.md](ALPHA19_STATUS.md) §3. Resumen:

- **En placa (JWPLC Basic, propietario):** RAM suficiente con TLS, conexión persistente a JW Cloud y reconexión a
  los 47 s.
- **Compilación ESP32 real** de todos los ejemplos nuevos (arduino-cli, nube) y **benchmark en la PC del
  propietario** ([A19_BENCHMARK_COMPILACION_20261130.md](A19_BENCHMARK_COMPILACION_20261130.md)): 39 compilaciones
  sin errores ni warnings; `05.HMI_Plantilla_Caldera` limpia en 17,3 s y editar en 11,7 s, mismos bytes que alpha.18.
- **JWPLC Sim:** pruebas de cada ejemplo nuevo, `JWSIM_PROTOCOLOS` (NTP, MQTT, HTTP y mDNS reales contra servicios
  locales), `JWSIM_WEB` y `SIM_REGRESSION` en verde.
- Pendiente en taller: WiFi real (cambio de cable a WiFi, punto de acceso con QR), mDNS desde celulares, MQTTS y
  HTTPS contra servicios de internet, y Arduino IDE 2.3.10 con el índice de la PreRelease.

## Limitaciones conocidas

- El IDE no migra solo la placa elegida: quien tenía ESP32 Board de `jwplc` debe elegirla otra vez en **ESP Board**.
- `JW_RTC` del package no enlaza con `jwplc:esp32:esp32` (ver arriba).
- Sólo Windows x64 para los instaladores.

## Versiones que forman esta Release

| Componente | Versión | Commit |
|---|---|---|
| Package `jwplc:esp32` («JWPLC») | 2.1.0-alpha.19 | `release/v2.1.x` al publicar |
| Package `jwesp:esp32` («ESP Board») | 2.1.0-alpha.19 | armado al publicar desde el mismo árbol (`jwplc_esp32_generico.py`) |
| HMI Designer | 2.1.0-alpha.19 | `bb9ffa1` |
| VPP JWPLC Basic | 2.1.0-alpha.17 (sin cambios) | `bb9ffa1` |
| OpenPLC Editor – JWPLC Edition | 4.3.3-jwplc.4 | openplc-editor PR #24 |
| JWPLC Sim (gate `SIM_REGRESSION`) | 0.7.0 | jwplc-sim `feature/alpha19` |
