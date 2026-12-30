# A22.12 — Formatear la microSD desde el equipo (30/12/2026)

```text
A22_12_FORMATO_CODIGO=PASS      (compila v2 y v3)
A22_12_FORMATO_SIMULADO=PASS    (64 MB y 128 GB; volumen revisado con fsck.fat)
A22_12_FORMATO_PLACA=PENDING
A22_12_PANTALLA_CONFIG=PENDING  (espera la decisión del propietario)
```

Las microSD de 64 GB o más vienen en exFAT. ESP-IDF trae exFAT apagado (`FF_FS_EXFAT 0`) dentro de `libfatfs.a`, así que no
montan. FAT32 sí admite esos tamaños: lo que falta es una forma simple de formatearlas.

## Cómo funciona (`JW_SD_Format.cpp`, solo v3)

- `JWPLC_SD.format()` deja el pedido. Lo hace una tarea temporal, `jwplcSDfmt` (núcleo 0, prioridad 1). `jwplcSD` sigue viva y
  termina con error los archivos pendientes, para que `loop()` no se quede esperándolos.
- Abre la tarjeta sin montarla (controlador SDMMC, tarjeta y unidad FatFs) y llama a `f_mkfs()`. Por eso sirve aunque no monte;
  `esp_vfs_fat_sdcard_format_cfg()` exige un volumen montado.
- Más de 4 GB: FAT32, dos tablas y datos alineados a 4 MB. Menores: FAT16 o FAT32. El tamaño de bloque lo elige FatFs
  (32 KB en 128 GB) hasta que el banco diga si conviene otro.
- `needsFormat()` solo es `true` si la tarjeta se lee bien y no tiene FAT (`FR_NO_FILESYSTEM`). Un error de lectura no cuenta.
- Ningún montaje formatea por su cuenta.
