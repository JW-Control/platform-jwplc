# A22.9 — Entradas de la v3 por interrupción (29/12/2026)

```text
A22_9_ENTRADAS_INT_CODIGO=PASS        (compila v2 y v3)
A22_9_ENTRADAS_INT_SIMULADO=PASS
A22_9_ENTRADAS_INT_PLACA=PENDING      (sin señal: 0 Hz y entradas fijas; falta generador de 24 V)
A22_9_ARRANQUE_IPC1_PLACA=PENDING     (falla vista con 4e9fe5e4; arreglo por medir: 20 arranques por versión)
A22_9_SPI3_TURNO_FRAM_PLACA=PASS      (falta el banco completo con prioridad 1)
A22_9_I2C_400K_ADS1115_PLACA=PENDING  (la Bottom del banco no tiene el ADS1115 soldado: hace falta una que lo tenga)
A22_9_PRIMERA_IDLE_SIMULADO=PASS      (v2 y v3; falta medir en placa)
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

La v2 no usa interrupción. Sus P20..P27, también sin conectar (PCB v2.0.0 y v2.1.0), pasan igual a salida en 0.

## Reinicio en bucle al arrancar («Stack canary watchpoint triggered (ipc1)»)

[ejecutado, placa] Con 4e9fe5e4 algunas veces la placa se reiniciaba al arrancar: 5 reinicios seguidos en un caso y 52 en
60 s en otro. No pasaba con a924e8c.

[visto, ESP-IDF 5.5 `gpio.c`] La primera interrupción de GPIO se registra con `esp_ipc_call_blocking()`, desde la tarea
`ipc1`, que tiene 1024 B de pila fijos en las librerías precompiladas. [inferido] Un cambio de tarea en ese instante, con el
I2C, el DMA de la TFT y las tareas del runtime activos, la desborda.

`jwplcSystemPrepareInputInterrupt()` la registra al inicio de `initPeripherals()`, antes del I2C y de la TFT, justo después
de un tick y con la prioridad máxima. Un `attachInterrupt()` posterior (Modbus TCP o el sketch) ya no pasa por `ipc1`.

## Simulado [ejecutado]

Sketch `tools/alpha22/Prueba_V3_Entradas_PWM`, onda cuadrada en I0_0, sin filtro:

| Aplicado | Contado |
|---|---|
| 20 / 200 / 500 / 1000 Hz | 20,0 / 200,0 / 500,0 / 1000,0 Hz |
| 2000 Hz | 1984,7 Hz |
| 3000 Hz | 2814,0 Hz |

Tres pulsaciones con 2 ms de rebote: 3 con el filtro de 5 ms y 27 sin filtro. El simulador no modela el optoacoplador ni el
filtro RC de la entrada, así que en placa el límite puede ser menor.

Cálculo del circuito (TLP185, 1,9 kΩ de carga) [inferido]: enciende en ~36 µs y apaga en ~123 µs. Con esos retardos la
simulación cuenta exacto hasta 1000 Hz, 1483 de 1500, 1813 de 2000 y ~2510 de 3000. Los umbrales del 74VHC9541 son supuestos.

## Turno del SPI3 entre la pantalla y la FRAM

En placa (hilo de banco, a924e8c, pantalla en el núcleo 1) `loop()` se detuvo hasta 28,4 ms y la FRAM tardó hasta 28,2 ms.
`jwplcTFT` tiene más prioridad que `loop()` y volvía a tomar el bus antes de que `loop()` corriera [inferido del código].
`jwplcPanelSPI_yield()` le da el turno a quien espera entre un trozo de imagen y el siguiente. Además, `jwplcTFT` baja de
prioridad 2 a 1, la del `loop()`, y sigue en el núcleo 1.

Paro máximo de `loop()` en placa, 90 s por corrida, 0 errores de DMA y FRAM [ejecutado]:

| Pantalla | a924e8c | 4e9fe5e4, prioridad 2 (2 corridas) | 4e9fe5e4, prioridad 1 (2 corridas) |
|---|---|---|---|
| IDLE | 17,9 ms | 8,6 / 6,3 ms | 5,1 / 4,1 ms |
| USER p0 | 28,4 ms | 17,4 / 15,9 ms | 12,7 / 12,6 ms |
| USER p1 | 9,5 ms | 11,0 / 12,9 ms | 3,5 / 3,5 ms |
| CONFIG | 24,2 ms | 7,4 / 7,1 ms | 12,5 / 6,7 ms |

## Primera pantalla al encender (v2 y v3)

La IDLE se dibuja en 4 partes. Antes de `setup()` solo salía la primera (marco y divisiones) y el resto esperaba a que
`setup()` terminara: con `delay(1500)` se veían solo las líneas ese tiempo. `jwplcSystemFinishFirstFrame()` termina las 4
antes de `setup()`, con las entradas ya leídas. Simulado: completa a los 1200 ms, con `setup()` aún en curso; en la v2
`setup()` empieza unos 9 ms después. Durante un `setup()` largo la IDLE se ve completa, pero no se actualiza.

## Benchmarks para la placa

- `tools/alpha22/Prueba_Ciclo_Perifericos`: tiempo del `loop()` con cada periférico por separado y con todos (v2 y v3).
- `tools/alpha22/Prueba_Runtime_vs_Cpp`: el mismo programa en el motor del Runtime y en C++ con 16, 32 y 64 bloques.

Simulados pasan, pero el simulador no cobra tiempo de CPU: los tiempos válidos salen de la placa.
