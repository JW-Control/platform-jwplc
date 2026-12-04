# A21 — microSD no compatible frena la TFT al arrancar (04/12/2026)

Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/microsd-reintentos` → `v2.1.0-alpha.21/JWPLC-Sim/main`.

## Síntoma

Reporte del propietario (04/12): en un JWPLC Basic con una microSD insertada, la pantalla de estado
tarda ~2 s en armarse al arrancar y se ve por partes (marco, PWR/RUN/ERR, IN/OUT, valores). Pasa igual
en alpha.18, alpha.19 y alpha.20; otro JWPLC sin microSD arranca normal.

## Causa

- `[visto]` Entre alpha.19 y alpha.20 los zips publicados solo difieren en `JWPLC_ModbusTCP`; no es regresión.
- `[visto]` `JWPLC_IdleScreen::draw()` arma la pantalla en 4 fases, una por vuelta de `jwplcSystemTask`.
- `[visto]` En la misma vuelta, `jwplcDataLogTickCallback()` → `JW_SD::serviceDataLogs()` →
  `serviceCardLifecycle()`. Con la tarjeta presente (detección GPIO39) pero sin montar, reintentaba
  `mountCard(true)` (`SD.end()` + `SD.begin()` con el bus SPI tomado) cada `REMOUNT_RETRY_MS = 500 ms`,
  para siempre.
- `[inferido]` Cada reintento retiene la tarea del sistema y el bus compartido con la TFT: ~0,5 s por fase.
  Coincide con el video del propietario; la medición en placa queda pendiente.

## Cambio

`JW_SD` 1.0.4 (modo fuente durante alpha.21; regenerar `.a` y volver a `precompiled=full` al cierre):

- Tras cada montaje fallido el plazo se duplica: 0,5 s, 1 s, 2 s… hasta `REMOUNT_RETRY_MAX_MS = 30 s`.
- Un fallo en `begin()` cuenta como el primer intento (el primer reintento espera 0,5 s).
- Retirar o reinsertar la tarjeta (flanco de la detección) vuelve el plazo a 0,5 s; un montaje exitoso también.
- Sin cambios de API pública. Miembros nuevos privados; `JWPLC_Display` (precompilada) solo llama
  métodos fuera de línea de `JW_SD`, así que su `.a` no se ve afectado.

## Estado

```text
A21_MICROSD_REINTENTOS=IN_PROGRESS
A21_MICROSD_SIM=PENDING
A21_MICROSD_PLACA=PENDING   (JWPLC con la microSD no compatible: la TFT debe armarse de golpe)
```
