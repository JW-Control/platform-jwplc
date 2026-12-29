# A22-3 · Búfer de pantalla en PSRAM con envío por DMA en la JWPLC Basic v3 — 29/12/2026

Rama `v2.1.0-alpha.22/JWPLC-Sim/feature/placa-v3-s3` (PR #278). Pedido del propietario (29/12): corroborar que solo se
actualiza lo que cambia y usar DMA con la PSRAM del ESP32-S3 N16R2.

```text
A22_3_DIBUJO_PARCIAL=PASS        (simulador: IDLE, CONFIG y 3 pantallas del HMI Designer)
A22_3_BUFER_PSRAM=PASS           (simulador; mismas imágenes)
A22_3_ENVIO_DMA=PASS_COMPILE     (GDMA real en placa: PENDING)
A22_3_V2_SIN_CAMBIOS=PASS        (binario del sketch vacío del mismo tamaño: 533 957 B)
A22_3_PLACA=PENDING
```

## 1. Corroborado: solo se redibuja lo que cambia

Píxeles que dibuja el firmware y píxeles que salen al panel, sobre 76 800 de la pantalla [ejecutado en el simulador]:

| Momento | Dibujados | Enviados con el búfer |
|---|---|---|
| IDLE quieto | 192 por segundo (el reloj) | 0 si la hora no cambia |
| CONFIG quieto | 0 | 0 |
| CONFIG, bajar una opción | 34 008 (las dos filas afectadas) | 25 704 |
| CONFIG, entrar a una sección | 97 746 | 51 891 |
| Caldera, valor que cambia | 1 468 | 1 080 |
| Caldera, cambio de página | 105 962 a 138 527 | 27 943 a 65 004 |
| Botonera interactiva, cambio de página | 115 152 a 181 144 | 26 349 a 46 346 |

Títulos, marcos y textos fijos se dibujan una vez, al entrar. Lo que quedaba por mejorar era el cambio de página: se
borra y se redibuja todo, aunque parte de la pantalla sea igual. Eso lo resuelve la comparación del punto 2.

## 2. Cómo funciona (`JWPLC_TFT_Frame.h/.cpp`)

1. TFT_eSPI dibuja en un búfer RGB565 de 320×240 en PSRAM. Ninguna escritura toca el bus.
2. Una segunda copia guarda lo que el panel ya muestra. La tarea `jwplcTFT` (núcleo 1, prioridad 2; hasta el 29/12 iba en el 0) compara las filas
   tocadas y arma rectángulos solo con lo distinto.
3. Cada rectángulo pasa a un búfer de RAM interna de 8 KB y sale por GDMA a 80 MHz: 0,82 ms de bus como máximo. La
   CPU queda libre y entre rectángulos entra la FRAM, que comparte el SPI3.

El búfer de 8 KB es a propósito: leer la PSRAM directo desde el SPI a 80 MHz puede quedarse sin datos si la CPU la está
usando. No se manda la pantalla completa en cada cambio porque ocuparía el bus ~15 ms.

Memoria: 307 200 B de los 2 MB de PSRAM, 8 KB de RAM interna más la pila de la tarea (3 KB), y +9,7 KB de flash.

Si no hay PSRAM se dibuja directo, como antes. Si el DMA falla 3 veces, se envía por la CPU.

## 3. Candados separados

En la v3 el candado `jwplcSPI_acquire()` queda solo para el W5500. La TFT y la FRAM usan `jwplcPanelSPI_acquire()`, y
dibujar solo toma el candado del búfer. Dibujar ya no detiene la red. En la v2 no cambia nada: hay un solo bus.

## 4. Verificación

- [ejecutado] Hueco máximo de `loop()` en el simulador: menos de 1,1 ms al entrar a IDLE, abrir CONFIG y cambiar de
  sección (antes, con el dibujo directo ya recortado, 33,8 ms al abrir CONFIG). **Es optimista:** el simulador no cobra el
  tiempo de CPU de escribir en la PSRAM. La cifra real la da el banco.
- [ejecutado] CONFIG: 9 capturas idénticas a las del dibujo directo. USER: 4 ejemplos × 27 capturas; solo cambian el
  reloj, `millis` y 1 px de una barra en movimiento.
- [ejecutado] Compila para v2 y v3, también con `JWPLC_Web`.
- [no verificado] GDMA y convivencia con la FRAM en placa.

Medidas para el banco: `jwplcFrameStats()` (`JWPLC_TFT_Frame.h`) da rectángulos, píxeles, errores de DMA, avisos de FIFO
vacío, mayor tiempo de bus y mayor tiempo con el candado de dibujo.

## Resultado en placa y pausa de CPU (29/12, tarde)

Hilo del banco, `Prueba_V3_FrameDMA`, ~3 min en 2261b0a0: DMA activo, 0 errores, 0 vaciados del FIFO, bus ≤ 1,01 ms, FRAM 7 877
ciclos de 256 B sin errores. Imagen confirmada por el propietario en IDLE, USER y CONFIG.

Quedaba un hueco del `loop()` de ~22 ms al entrar a CONFIG y ~11 ms al cambiar de página USER: es CPU escribiendo en la PSRAM. Ahora
`JWPLC_TFT_Frame` cede el paso cada 1,5 ms de dibujo seguido (`jwplcSystemPause()`), sin soltar el candado y leyendo las entradas en su
período. En el simulador, forzando ~22 pausas por página, las 9 capturas de CONFIG son idénticas. Falta medir el hueco en placa. Un dibujo
hecho desde el propio `loop()` no se parte.

## Núcleo 1 (29/12, banco)

La tarea de pantalla va en el núcleo 1, prioridad 2 (4ea4fe92), por decisión del propietario. No es por el WiFi: con el banco completo
(JW-Bus, TCP y WiFi, 300 s) la pérdida fue 12,0 % y 2,05 % en el núcleo 0 y 4,48 % en el núcleo 1; varía con la red. Bus y TCP, iguales.

Huecos de `loop()` de 93–158 ms en el banco: no son de la pantalla. Con el registro por tarea (corridas v3g1 y v3g0, 120 s) salen con
la pantalla en el núcleo 1 (8) y en el 0 (3), y `jwplcTFT` no aparece en ninguno [ejecutado, banco]. La tarea del sistema queda lista todo
ese tiempo. Causa (confirmada al medir el cambio): el guardado del DataLog corría ahí y el driver SDMMC consulta la tarjeta sin dormir hasta 100 ms;
eso también detendría la lectura de E/S. Cambio: en la v3 el DataLog y el montaje de la microSD van en la tarea `jwplcSD` (núcleo 0,
prioridad 1, pila de 6 KB) y las operaciones del sketch esperan la tarjeta hasta 500 ms en vez de 100. La v2 no cambia. Medido en
placa (v3s1 y v3s2, 300 s, pantalla en el núcleo 1, microSD, WiFi, TCP y JW-Bus): hueco máximo 15,0 y 15,8 ms, ninguno de más de 20 ms;
DataLog 51 y 52 guardados sin fallos; WiFi 0,78 y 1,07 % de pérdida; JW-Bus y TCP sin errores [ejecutado, banco]. Sin medir: el atraso de
la lectura de E/S (inferido del código) y una microSD lenta o casi llena. La prioridad de la pantalla queda en 2.
