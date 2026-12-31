# A22-15 · Pines internos de la v3 cerrados al sketch — 31/12/2026

Pedido del propietario: que los pines dedicados (TFT, botonera, FRAM, W5500, USB, RS-485, microSD, I2C…) no se puedan usar en un
sketch, igual que ya no se puede configurar una entrada como salida.

```text
A22_15_COMPILA_V3=PASS          (pin interno constante = error; ejemplos, Runtime, Modbus TCP y recuperación)
A22_15_COMPILA_V2=PASS          (sin cambios de comportamiento)
A22_15_SIMULADOR=PASS           (pantalla, red, FRAM, microSD, botonera, RS-485: traza idéntica a la anterior)
A22_15_PLACA=PENDING            (UART, I2C, SPI, SDMMC, LEDC y USB reales: el simulador no ejecuta esos controladores)
```

## Regla

En la v3 todos los GPIO del ESP32-S3 (0 a 48) son de la placa. El sketch usa I0_x, Q0_x, AI0_x y los objetos del package
(`JWPLC_Buzzer`, `JWPLC_RS485`, `JWPLC_SD`…).

| Uso en el sketch | Qué pasa |
|---|---|
| `pinMode`, `digitalWrite`, `digitalRead`, `analogRead`, `ledcAttach`… con un número fijo | No compila: «ese GPIO es interno de la placa; use I0_x, Q0_x o AI0_x» |
| Lo mismo con el pin en una variable o desde una librería ajena | Se ignora, con un aviso por pin en el puerto serie |
| `tone`, `analogWrite`, `pulseIn`, `shiftOut`, `touchRead`, `attachInterrupt`, RMT, I2S, ADC continuo | Se ignora, con aviso |
| `Serial2`, `Wire` o `SPI` con otros pines | Se rechaza; con los de la placa funciona igual |
| `Serial1` | No compila (IO43/44 reservados al JW-Bus) |

## Cómo está hecho

- `Arduino.h`: `jwplc_pinMask(__FILE__)` da los GPIO permitidos según el archivo que llama. El core y las `JWPLC_*`, todos;
  `JW_MatrixButtons`, `JW_SD` y `Adafruit_BusIO`, solo los suyos; el sketch, los ejemplos y las librerías ajenas, ninguno.
- `jwplc_pin_guard.h` y `jwplcBusPinAllowed()`: cada controlador acepta solo los pines cableados para ese uso, lo pida quien lo
  pida. `perimanSetPinBus()` es la última barrera.
- El package usa `__attachInterruptArg()` y `__attachInterrupt()`; los nombres públicos quedan rechazados.
- Los ejemplos 15, 16 y 17 de `JWPLC_Display` usaban el pin del buzzer con LEDC; ahora usan `JWPLC_Buzzer`.
- De paso: `pinMode(AI0_1, …)` ya no cae en el GPIO1 (fila de la botonera) por recorte del número a 8 bits.

## Límites

- No cubre llamadas directas a ESP-IDF (`gpio_set_level`…) ni a registros: no hay forma de impedirlas por completo.
- Solo v3. En la v2 siguen los bloqueos de antes (EN_IO, I0_x, Q0_x y Serial1).
- Una librería nueva del package que no se llame `JWPLC_*` y toque un GPIO debe agregarse a `jwplc_pinMask()`.
