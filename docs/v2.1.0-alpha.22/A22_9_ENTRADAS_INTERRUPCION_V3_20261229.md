# A22.9 — Entradas de la v3 por interrupción (29/12/2026)

```text
A22_9_ENTRADAS_INT_CODIGO=PASS        (compila v2 y v3)
A22_9_ENTRADAS_INT_SIMULADO=PASS
A22_9_ENTRADAS_INT_PLACA=PENDING
A22_9_SPI3_TURNO_FRAM_PLACA=PENDING
```

## Cómo funciona

1. El TCA6424A baja TCA-INT (IO42) cuando cambia una entrada. No dice cuál.
2. La ISR solo despierta a la tarea `jwplcDI` (núcleo 1, prioridad 5), que lee el banco 0 por I2C y suelta la interrupción.
3. La lectura de cada 20 ms queda de respaldo. Si `jwplcDI` no arranca o el I2C falla, las entradas se leen como antes.

Cambios que lo acompañan, solo en la v3:

- I2C a 400 kHz (`JWPLC_I2C_HZ`, antes 100 kHz). TCA6424A, DS3232M y ADS1115 lo admiten.
- P20..P27 del TCA6424A no están conectados: pasan a salida en 0, porque al aire generarían interrupciones falsas.
- Filtro de entradas: `JWPLC_IO.setInputFilter(ms)`, 5 ms de fábrica. Sin él, los rebotes de un pulsador, que antes la
  lectura cada 20 ms casi siempre ocultaba, se contarían como pulsos. Con 0 se reconocen pulsos rápidos.
- TCA-RST (IO21) sigue igual: un pulso al arrancar.

La v2 no cambia.

## Simulado [ejecutado]

Sketch `tools/alpha22/Prueba_V3_Entradas_PWM`, onda cuadrada en I0_0, sin filtro:

| Aplicado | Contado |
|---|---|
| 20 / 200 / 500 / 1000 Hz | 20,0 / 200,0 / 500,0 / 1000,0 Hz |
| 2000 Hz | 1984,7 Hz |
| 3000 Hz | 2814,0 Hz |

Tres pulsaciones con 2 ms de rebote: 3 con el filtro de 5 ms y 27 sin filtro. El simulador no modela el optoacoplador ni el
filtro RC de la entrada, así que en placa el límite puede ser menor.

## Turno del SPI3 entre la pantalla y la FRAM

En placa (hilo de banco, a924e8c, pantalla en el núcleo 1) `loop()` se detuvo hasta 28,4 ms y la FRAM tardó hasta 28,2 ms.
`jwplcTFT` tiene más prioridad que `loop()` y volvía a tomar el bus antes de que `loop()` corriera [inferido del código].
`jwplcPanelSPI_yield()` le da el turno a quien espera entre un trozo de imagen y el siguiente. En el simulador la imagen no
cambia y la FRAM no da errores, pero ahí no se usa DMA y el problema no se reproduce: falta medirlo en placa.
