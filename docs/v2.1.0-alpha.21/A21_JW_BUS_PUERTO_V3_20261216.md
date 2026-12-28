# JW-Bus: puerto nativo en la v3 / v3.1 (ESP32-S3) — 16/12/2026

Decisiones y propuesta acordadas con el propietario (Jeykco) sobre la placa
JWPLC Basic v3 (ESP32-S3-WROOM-1U-N16R2, ya fabricada) y la v3.1.

```text
A21_JWB_PUERTO_V3=PROPUESTA_ACEPTADA (pendiente de placa para medir)
A21_JWB_NOMBRE_LIBRERIA=JW_Bus (genérica) + JWPLC_Bus (instancia del Basic)
A21_JWB_EXCLUSIVIDAD_PUERTO=PENDIENTE (JB-D10)
```

## Mapa de puertos (mismo firmware y mismos pines en v3 y v3.1)

| Pines | Periférico interno | Uso | Logs del sistema |
|---|---|---|---|
| IO19/IO20 (USB nativo) | USB-Serial/JTAG | Carga, `Serial`, logs, panic | Todo va aquí |
| IO47/IO48 | UART2 | RS-485: `JWPLC_RS485` / Modbus RTU / terceros | Nunca |
| IO43/IO44 (TXD0/RXD0) | UART1 por matriz GPIO | JW-Bus (v3.1, transceptor con auto-dirección) | Solo la ráfaga de la ROM al encender |
| — | UART0 | Sin pin | Se pierde dentro del chip |

- La v3 ya trae BOOT y EN accesibles; IO45 (TFT-PWM, VDD_SPI) e IO46 (ENABLE de relés)
  quedan en bajo al arrancar; IO3 (SD-DETECT) sin eFuse de JTAG. No se quema ningún eFuse.
- Recomendado en la v3: pads de prueba en TXD0, RXD0 y GND (plan B de carga).
- El símbolo de Altium dice N8R2: lapsus de etiqueta, la placa es N16R2 (PSRAM quad, IO35–37 libres).

## Cómo se evita que los logs lleguen a los buses (desde el package, sin eFuse)

1. Placa v3 en `boards.txt`: USB CDC On Boot = Enabled, USB Mode = Hardware CDC and JTAG,
   Core Debug Level = None.
2. Bootloader propio del package con log en «none» (verificar el de arduino-esp32 para S3).
3. El core asigna IO43/IO44 a la UART1 en `initPeripherals()`, antes de `setup()`: desde ahí
   la UART0 (consola del IDF, `ets_printf`, panic) queda sin pin.
4. Sin eFuse, la ROM imprime siempre ~20–30 ms a 115200 por IO43 al encender/resetear.
   Es ASCII (nunca F8/F9/FA; a 500 kbps el bit de inicio largo da bytes con 4 ceros bajos),
   el CRC16 la rechaza y el maestro aún no sondea. Regla del esclavo: valores seguros hasta
   la primera trama válida del maestro.

## Pruebas pendientes (v3.1, con placa)

- Analizador lógico en IO43 durante el arranque: tramo app → `initPeripherals()` y panic forzado
  (que el panic se vea por USB).
- Reiniciar un esclavo S3 con el bus en marcha (su propia ráfaga de ROM): el maestro debe
  recuperarse con su reintento.
- Exclusividad del puerto: `begin()` de RS-485/RTU/JW-Bus reclama el puerto y el segundo falla
  con error claro (propuesta para JB-D10).
