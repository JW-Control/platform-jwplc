# A19 · Benchmark de compilación del cierre (Arduino IDE y JWPLC Sim) — 30/11/2026

`[ejecutado]` en la PC del propietario (PC-MASTER-RACE, i5-13400F, 24 GB, Windows), package
`v2.1.0-alpha.19/JWPLC-Sim/main` en `bb9ffa1` (árbol limpio) por la junction `jwplc_local`, arduino-cli 1.5.1,
FQBN `jwplc_local:esp32:jwplcbasic`; jwplc-sim `feature/alpha19` en `5410f08`. 39 compilaciones, todas con exit 0 y sin
`warning` ni `error` en los registros del IDE.

## 1. Arduino IDE (arduino-cli, build-path propio por sketch)

| Sketch | Limpia | Editar y compilar | Sin cambios | Bytes («Sketch uses») |
|---|---|---|---|---|
| JWPLC_Display 05.HMI_Plantilla_Caldera | 23,1 s (17,3 s en copia fuera del repo) | 11,7 s | 8,6 s | 495 337 |
| JWPLC_Display 01.Display_IDLE_Status | 16,4 s | 10,5 s | 8,3 s | 484 889 |
| JWPLC_Red 04.Red_Protocolos_Juntos | 34,5 s | 11,4 s | 9,0 s | 703 517 |
| JWPLC_Cloud 01.Cloud_Variables_Alarmas | 23,6 s | 11,1 s | 8,8 s | 643 269 |
| JWPLC_Web 01.Panel_Basico | 24,1 s | 10,8 s | 8,5 s | 545 033 |

Contra alpha.18 (A18_COMPILACION_RAPIDA §4, `c7b2344`, misma PC): el 05 en copia limpia 17,5 → 17,3 s, editar
12,1 → 11,7 s, sin cambios 8,8 → 8,6 s; el 01 17,0 → 16,4 s y 11,1 → 10,5 s. Bytes idénticos (495 337 y 484 889):
alpha.19 no tocó el código de las librerías precompiladas (solo comentarios de `JWPLC_TFT` y `JW_MatrixButtons`), así
que sus `.a` no se regeneran. Las librerías de red nuevas (`JWPLC_Red`, `JWPLC_WiFi`, `JWPLC_TLS`, `JWPLC_Cloud`,
`JWPLC_Web`, `JWPLC_NTP`, `JWPLC_MQTT`, `JWPLC_HTTP`, `JWPLC_MDNS`) van en fuente: son las que suben la limpia del
04 a 34,5 s. Precompilarlas queda para la 2.1.x siguiente, una vez estables.

## 2. JWPLC Sim (`node cli/jwsim-cli.mjs build`, binario nativo)

| Sketch | Primera | Sin cambios | Editar y compilar |
|---|---|---|---|
| 05.HMI_Plantilla_Caldera | 72,0 s | 0,6 s | 1,1 s (copia fuera del repo) · 27,1 s (dentro del repo) |
| 01.Display_IDLE_Status | 27,6 s | 0,6 s | — |
| 04.Red_Protocolos_Juntos | 82,9 s | 0,6 s | — |
| 01.Cloud_Variables_Alarmas | 43,3 s | 0,6 s | — |
| 01.Panel_Basico | 77,2 s | 0,7 s | — |

Notas:

1. Editar un ejemplo **dentro** de platform-jwplc marca el package como `-dirty` y el Sim recompila las 17 librerías
   del sketch (27,1 s). El caso real del usuario es el sketch fuera del repo: 1,1 s.
2. La primera compilación desde la CLI no reutiliza los objetos entre carpetas de salida (`--out`): una copia del 05
   en otra carpeta volvió a tardar 73,7 s `[inferido]`. La app usa la caché compartida y sembrada por el instalador,
   que no se midió aquí. Revisar en jwplc-sim que la CLI use la misma caché que la app.
3. `--package` debe apuntar a la raíz del repo de platform-jwplc, no a `JWPLC/2.1.0` (exit 5).

```text
A19_BENCHMARK_PC_PROPIETARIO=PASS   # IDE: 05 limpia 17,3 s, editar 11,7 s; bytes idénticos a alpha.18
A19_BENCHMARK_SIM_CLI=PASS          # sin cambios 0,6 s, editar 1,1 s; primera 28–83 s (caché de la CLI por carpeta)
```
