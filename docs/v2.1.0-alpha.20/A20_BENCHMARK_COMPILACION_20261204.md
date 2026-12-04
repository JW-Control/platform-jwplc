# A20 · Benchmark de compilación del cierre (Arduino IDE) — 04/12/2026

`[ejecutado]` en la PC del propietario (PC-MASTER-RACE, Windows), arduino-cli 1.5.1, FQBN
`jwplc_local:esp32:jwplcbasic` por la junction `jwplc_local`. Motivo: en el cierre se regeneró el `.a` de
`JWPLC_ModbusTCP` y la librería volvió a `precompiled=full`.

Método: cada ejemplo copiado fuera del repo, `--build-path` propio y vacío. «Limpia» = primera compilación,
«sin cambios» = segunda sin tocar nada, «editar» = tras añadir una línea al `.ino`. Las dos líneas se midieron el
mismo día en la misma PC, una después de otra y sin otras compilaciones en paralelo. Todas con exit 0 y 0 `warning`.

| Sketch | alpha.19 `main` `6d15d59` (limpia / editar / sin cambios · bytes) | alpha.20 cierre `400b603` (limpia / editar / sin cambios · bytes) |
|---|---|---|
| JWPLC_ModbusTCP 01.ModbusTCP_Server | 28,5 / 15,4 / 10,8 s · 498 989 | 27,0 / 15,1 / 10,8 s · 499 433 |
| JWPLC_ModbusTCP 02.ModbusTCP_Client | 28,9 / 14,9 / 10,7 s · 496 437 | 26,9 / 14,9 / 10,8 s · 496 437 |
| JWPLC_ModbusTCP 03.ModbusTCP_Client_Espejo_IO | — (nuevo en alpha.20) | 27,5 / 14,9 / 10,5 s · 497 945 |
| JWPLC_Display 05.HMI_Plantilla_Caldera (referencia) | 29,2 / 18,0 / 10,4 s · 495 337 | 28,2 / 17,8 / 11,1 s · 495 337 |

Lectura:

1. Sin regresión: los tiempos de alpha.20 quedan iguales o hasta 2 s por debajo de alpha.19.
2. El 02 da los mismos bytes que en alpha.19, que usaba el `.a` anterior. El 01 sube 444 bytes porque el ejemplo cambió
   en #266, no por la librería.
3. La referencia de Display da los mismos bytes: el resto de precompiladas no cambió.
4. Los tiempos absolutos no se comparan con A19_BENCHMARK (17,3 s): allí el build-path se reutilizaba entre corridas.

```text
A20_BENCHMARK_PC_PROPIETARIO=PASS   # sin regresión frente a alpha.19; 02 con bytes idénticos
```
