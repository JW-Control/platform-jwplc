# A22.12 — Formatear la microSD desde el equipo (30/12/2026)

```text
A22_12_FORMATO_CODIGO=PASS      (compila v2 y v3)
A22_12_FORMATO_SIMULADO=PASS    (64 MB y 128 GB; volumen revisado con fsck.fat)
A22_12_FORMATO_PLACA=PENDING
A22_12_PANTALLA_CONFIG=PASS     (simulado; falta placa)
```

Las microSD de 64 GB o más vienen en exFAT. ESP-IDF trae exFAT apagado (`FF_FS_EXFAT 0`) dentro de `libfatfs.a`, así que no
montan. FAT32 sí admite esos tamaños: lo que falta es una forma simple de formatearlas.

## Cómo funciona (`JW_SD_Format.cpp`, solo v3)

- `JW_SDFormat::start()` (interna, `JW_SD_Format.h`) deja el pedido. Lo hace una tarea temporal, `jwplcSDfmt` (núcleo 0, prioridad 1). `jwplcSD` sigue viva y
  termina con error los archivos pendientes, para que `loop()` no se quede esperándolos.
- Abre la tarjeta sin montarla (controlador SDMMC, tarjeta y unidad FatFs) y llama a `f_mkfs()`. Por eso sirve aunque no monte;
  `esp_vfs_fat_sdcard_format_cfg()` exige un volumen montado.
- Más de 4 GB: FAT32, dos tablas y datos alineados a 4 MB. Menores: FAT16 o FAT32. Bloque de
  32 KB en las de más de 4 GB: con partes de 32 KB fue de los más rápidos en placa y el formateo es mucho más corto que con 4 KB.
- `needsFormat()` solo es `true` si la tarjeta se lee bien y no tiene FAT (`FR_NO_FILESYSTEM`). Un error de lectura no cuenta.
- Ningún montaje formatea por su cuenta.

## Protección (decisión del propietario, 30/12/2026)

- Solo desde CONFIG > DIAGNOSTICO > TARJETA MICROSD, detrás del PIN de administrador (el mismo de RESTAURAR FIRMWARE) y con
  una confirmación que muestra el tamaño y empieza en CANCELAR (`choose`). Prohibido desde la pantalla del usuario y el HMI Designer.
- `JWPLC_SD` no tiene función para formatear: un sketch no puede hacerlo ni por error. Queda `needsFormat()`, que solo informa.
- La opción solo sale con una tarjeta sin FAT: los datos que grabó el equipo (FAT32) no se pueden borrar desde CONFIG.
- No exige STOP (decidido el 30/12, 00:38): el programa no puede estar usando una tarjeta que no monta.
- CONFIG muestra ESTADO «NO COMPATIBLE» y FORMATO «EXFAT» o «NINGUNO»: el equipo reconoce exFAT, pero no trabaja con él.
- Aviso en la pantalla inicial: «MICROSD / NO COMPATIBLE» se turna con la IP cada 3 s, sin cuadros encima.

## FAT32 por defecto (decisión del propietario, 30/12/2026)

Con particiones MBR y sectores de 512 bytes, FAT32 llega a 2 TB: una de 128 GB se usa completa. Su límite es de 4 GB por
archivo; el DataLog pasa solo al siguiente (`nombre_2.csv`…) antes de llegar (`JW_SD_DATALOG_FILE_LIMIT`).
