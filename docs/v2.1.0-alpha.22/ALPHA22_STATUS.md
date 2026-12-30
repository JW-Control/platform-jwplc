# v2.1.0-alpha.22 — JWPLC Sim: estado vivo

Actualizado: `2026-12-28`.

## 1. Ramas

| Repo | Rama | Estado |
|---|---|---|
| platform-jwplc | `v2.1.0-alpha.22/JWPLC-Sim/main` | no existe aún; la feature sale de `v2.1.0-alpha.21/JWPLC-Sim/main` `e820f49` |
| platform-jwplc | `v2.1.0-alpha.22/JWPLC-Sim/feature/placa-v3-s3` | JWPLC Basic v3 (ESP32-S3) |

## 2. Hitos

```text
A22_1_PLACA_V3_S3=IN_PROGRESS     # compila; falta prueba física (A22_1_PLACA_V3_S3_20261228.md)
```

## 3. Librerías en modo fuente

`SPI`, `JWPLC_TFT`, `JW_SD` (regenerar su `.a` de `src/esp32` al cierre) y `Adafruit_BusIO` (regenerar los de `src/esp32` y
`src/esp32s3` al cierre). Las demás de `src/esp32s3` se regeneran si cambian.

## Para retomar

Leer `A22_1_PLACA_V3_S3_20261228.md` §5. Compilar con `arduino-cli compile -b jwplc:esp32:jwplcbasicv3`. Lo siguiente
es la prueba física con la Top completa y, después, recuperación para el S3 y ADS1115.
