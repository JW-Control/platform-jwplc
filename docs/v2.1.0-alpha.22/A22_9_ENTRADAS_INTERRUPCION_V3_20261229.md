# A22.9 — Entradas de la v3 por interrupción (29/12/2026)

```text
A22_9_ENTRADAS_INT_CODIGO=PASS        (compila v2 y v3)
A22_9_ENTRADAS_INT_SIMULADO=PASS
A22_9_ENTRADAS_INT_PLACA=PENDING      (sin señal: 0 Hz y entradas fijas; falta generador de 24 V)
A22_9_ARRANQUE_IPC1_PLACA=PASS        (reinicio por USB; falta en frío, cortando los 24 V)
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

[ejecutado, placa] Con 4e9fe5e4 algunas veces la placa se reiniciaba al arrancar. Con el arreglo de abajo no volvió a ocurrir en
la prueba de arranques seguidos por USB; falta repetirla cortando la alimentación.

[visto, ESP-IDF 5.5 `gpio.c`] La primera interrupción de GPIO se registra con `esp_ipc_call_blocking()`, desde la tarea
`ipc1`, que tiene 1024 B de pila fijos en las librerías precompiladas. [inferido] Un cambio de tarea en ese instante, con el
I2C, el DMA de la TFT y las tareas del runtime activos, la desborda.

`jwplcSystemPrepareInputInterrupt()` la registra al inicio de `initPeripherals()`, antes del I2C y de la TFT, justo después
de un tick y con la prioridad máxima. Un `attachInterrupt()` posterior (Modbus TCP o el sketch) ya no pasa por `ipc1`.

## Simulado [ejecutado]

Con `tools/alpha22/Prueba_V3_Entradas_PWM` (onda cuadrada en I0_0, sin filtro) la cuenta es exacta hasta 1000 Hz, y el filtro de
fábrica elimina los rebotes de un pulsador. El simulador no modela el optoacoplador ni el filtro RC de la entrada: en placa el
límite puede ser menor.

## Turno del SPI3 entre la pantalla y la FRAM

`jwplcTFT` tiene más prioridad que `loop()` y volvía a tomar el bus antes de que `loop()` corriera [inferido del código].
`jwplcPanelSPI_yield()` le da el turno a quien espera entre un trozo de imagen y el siguiente. Además, `jwplcTFT` baja de
prioridad 2 a 1, la del `loop()`. Desde el 30/12 va en el núcleo 0 (A22_3).

Medido en placa: los paros de `loop()` al cambiar de página bajaron, sin errores de DMA ni de FRAM.

## Primera pantalla al encender (v2 y v3)

Regla del propietario (29/12/2026): la pantalla queda en negro durante `setup()` y la IDLE aparece completa al terminar.
Antes `initPeripherals()` dibujaba solo la primera de sus 4 partes y se veían las líneas hasta que `setup()` acababa.

- `jwplcSystemShowFirstFrame()` (loopTask, después de `setup()`) lee entradas y reloj y dibuja las 4 partes con el bus tomado.
- v3: el búfer se envía al soltar el bus y la luz (IO45) se enciende después del primer envío.
- v2: dibuja directo, así que el panel se apaga (DISPOFF) mientras tanto.
- Lo que el sketch dibuje en `setup()` se ve: si entra a USER, la IDLE no lo reemplaza; si usa `JWPLC_TFT` directo, se ve
  hasta que termina `setup()`.

## Benchmarks para la placa

- `tools/alpha22/Prueba_Ciclo_Perifericos`: tiempo del `loop()` con cada periférico por separado y con todos (v2 y v3).
- `tools/alpha22/Prueba_Runtime_vs_Cpp`: el mismo programa en el motor del Runtime y en C++ con 16, 32 y 64 bloques.

Simulados pasan, pero el simulador no cobra tiempo de CPU: los tiempos válidos salen de la placa.

## Esperas y archivos sin detener el equipo

- `delay()` en `setup()` o `loop()` espera en esa línea; mientras tanto el core atiende el Modbus RTU que inició esa misma tarea
  (`jwplcSetLoopService()`, una vez por ms). Lo demás ya va en tareas propias. El Modbus TCP copia sus tablas solo en el borde de
  cada vuelta, para no cambiar variables a mitad del programa.
- `JWPLC_Cycle.setMinimum(ms)`: ciclo mínimo de `loop()`, apagado de fábrica.
  En la v3 (30/12) un `esp_timer` despierta a `loopTask` en su hora y la deja una prioridad por encima de la tarea del sistema,
  como máximo medio ciclo; el resto queda para el sistema y la pantalla. Una vuelta que no llega a tiempo hace que la siguiente corra
  con prioridad normal. Con el ciclo libre no cambia nada. Medido en placa con WiFi, Modbus TCP y pantalla: cada vuelta empieza a su
  hora, con a lo más 1 ms de atraso, si `loop()` usa menos de la mitad del ciclo. Falta medirlo con esclavos RTU.
- Abrir CONFIG (v3): la tarea del sistema lee los ajustes de la NVS y arma los textos por partes, cediendo el paso cada 1 ms.
- microSD con las funciones de siempre: desde `loop()`, `JWPLCFile` guarda por detrás (cola circular en RAM y la
  tarea de la microSD). Se eligió no aplazar la lectura: devolver vacío mientras carga haría creer que el archivo está vacío.
- `JWPLCFileJob` (JW_SD), opcional para archivos grandes: lee, guarda o agrega a un archivo completo por partes. v3: 32 KB por vuelta (16 o 4 si al tomarlos quedarían menos de 80 KB de RAM interna, lo que cuida las conexiones TLS), y lee con `read()` para que la tarjeta reciba la parte entera. Comprobado en placa sin y con WiFi en la tarea `jwplcSD`
  (núcleo 0, prioridad 1); v2: 1 KB por vuelta en la tarea del sistema, porque comparte el SPI.
- `enterUserUI()` desde `loop()` (v3): solo deja el pedido y dibuja la tarea del sistema por partes. Si `loop()` dibuja con
  `JWPLC_TFT` antes, se completa primero la página (`jwplcFrameSetPending()`), así lo del programa queda encima. La v2 dibuja
  directo, como antes.
- `JWPLCDataLog`: graba cada 1 s (antes 5 s) y tiene registro automático (`addColumn()`, `addPin()`, `start(ms)`). Toma los
  datos la tarea del sistema y no la que graba, para que una pausa de la tarjeta no atrase los registros.
- Banco de la pantalla con 16 valores y red que no responde: `tools/alpha22/Prueba_Pantalla_Datos`.
- Red (v3): HTTP, MQTT, Cloud, NTP, OTA y mDNS corren en el núcleo 0 (`JWPLC_NETWORK_CORE`), como el WiFi. Son pedidos: `loop()`
  no espera. Una conexión directa (`cliente.connect()`) sí espera en esa línea, sin importar el núcleo.
- Pantalla y FRAM comparten SPI3 con un candado que vale entre núcleos: la pantalla lo suelta en cada trozo (0,8 ms) y cede si
  alguien espera. La FRAM se queda en la tarea que la llama: escribir por detrás le quitaría que el dato quede guardado al volver.
- Motor del Runtime: fuentes en una sola tabla y solo las salidas conectadas. Mismos resultados que el anterior en 3000 programas
  al azar de 200 vueltas; tiempo en placa pendiente.
- En la v2 los dos primeros se activan al regenerar el core precompilado, en el cierre de la alpha.
- Banco: `tools/alpha22/Prueba_microSD_Pedidos`. Estado: PASS_PHYSICAL en la v3; falta la v2.
