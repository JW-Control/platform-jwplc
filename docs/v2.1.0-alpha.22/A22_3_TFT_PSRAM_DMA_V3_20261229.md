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

Con la pantalla quieta no se envía nada, salvo el reloj cuando cambia. Títulos, marcos y textos fijos se dibujan una vez, al
entrar. Lo que quedaba por mejorar era el cambio de página: se borra y se redibuja todo, aunque parte de la pantalla sea
igual. Eso lo resuelve la comparación del punto 2.

## 2. Cómo funciona (`JWPLC_TFT_Frame.h/.cpp`)

1. TFT_eSPI dibuja en un búfer RGB565 de 320×240 en PSRAM. Ninguna escritura toca el bus.
2. Una segunda copia guarda lo que el panel ya muestra. La tarea `jwplcTFT` (núcleo 0, prioridad 1) compara las filas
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

- El simulador no cobra el tiempo de CPU de escribir en la PSRAM: los tiempos válidos salen de la placa.
- [ejecutado] CONFIG: 9 capturas idénticas a las del dibujo directo. USER: 4 ejemplos × 27 capturas; solo cambian el
  reloj, `millis` y 1 px de una barra en movimiento.
- [ejecutado] Compila para v2 y v3, también con `JWPLC_Web`.
- [no verificado] GDMA y convivencia con la FRAM en placa.

Medidas para el banco: `jwplcFrameStats()` (`JWPLC_TFT_Frame.h`) da rectángulos, píxeles, errores de DMA, avisos de FIFO
vacío, mayor tiempo de bus y mayor tiempo con el candado de dibujo.

## Resultado en placa y pausa de CPU (29/12)

Probado en placa: DMA activo y sin errores, FRAM sin errores e imagen confirmada por el propietario en IDLE, USER y CONFIG.

`JWPLC_TFT_Frame` cede el paso cada 1,5 ms de dibujo seguido (`jwplcSystemPause()`), sin soltar el candado y leyendo las entradas
en su período. Un dibujo hecho desde el propio `loop()` no se parte.

## Valores: solo se escribe lo que cambia

El dibujo en la PSRAM lo hace la tarea del sistema en el núcleo 1, con prioridad sobre `loop()`: es lo que un refresco le quita
al programa. Antes, cada valor limpiaba su región y volvía a escribir todo el texto. Ahora (30/12):

- Un valor en la fuente clásica no se limpia: el texto ya lleva fondo. Cada campo recuerda el texto que está en pantalla (hasta 15
  caracteres) y solo repinta los que cambiaron; si el texto se acorta o se corre, borra lo que sobra. Vale también en la v2.
- Las demás fuentes, los textos más largos y los que llevan tildes se repintan enteros, como antes.
- En la v3 cada fila de un carácter se arma en RAM interna y pasa entera a la PSRAM, en vez de ir por tramos o píxel a píxel.

- Lo tocado se anota por trozos de 16 píxeles en cada fila, no como un solo tramo: dos campos de la misma fila salen en dos
  rectángulos y no se manda lo que hay entre ellos.

- En la v3 los rellenos y los caracteres con fondo (GLCD y Font 2) no se escriben en la PSRAM al pedirlos: se anotan en una lista
  de 192 entradas en RAM interna y los dibuja `jwplcTFT` en el núcleo 0, antes de enviar y de a 0,5 ms. Lo demás (imágenes,
  FreeFonts, texto sin fondo, píxeles sueltos) y una lista llena la vacían primero en quien dibuja, así que el orden se conserva.
  Se hizo porque escribir en la PSRAM costaba más por la espera de la memoria que por el trabajo.

Comprobado en el simulador: la imagen es idéntica, píxel a píxel, a la de antes y a la de repintar la página completa.
Medición: `tools/alpha22/Prueba_Pantalla_Datos` (con `-DPRUEBA_PERFIL=1` separa limpiar, escribir y esperar; la línea `NUCLEOS` da la
carga de cada núcleo). `tools/alpha22/Prueba_V3_Imagen` comprueba la imagen por el monitor serie, sin mirar la TFT.

Medido en placa el 30/12 [ejecutado]: los cuatro cambios suman; cada uno baja lo que la pantalla le quita a `loop()` y ninguno
empeora la red. Con el dibujo y el envío en el núcleo 0, la pantalla ya no agrega paros a `loop()`. La imagen coincide con la del
simulador en las 20 rondas de `Prueba_V3_Imagen`.

## Núcleo y prioridades

La tarea de pantalla `jwplcTFT` va en el núcleo 0 desde el 30/12 (antes en el 1), con prioridad 1: por debajo de la pila WiFi y TCP/IP, y sin competir con `loop()`.

En la v3 el DataLog y el montaje de la microSD van en la tarea `jwplcSD` (núcleo 0, prioridad 1, pila de 6 KB): el driver SDMMC
consulta la tarjeta sin dormir mientras esta graba, y dentro de la tarea del sistema eso detenía `loop()`. Las operaciones del
sketch esperan la tarjeta hasta 500 ms en vez de 100. La v2 no cambia.
