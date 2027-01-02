# A22-17 · Fallas de la microSD (v2 y v3) — 02/01/2027

Pedido del propietario (02/01/2027): con una tarjeta puesta que falla, 4 intentos en total cada 500 ms y no insistir más;
reconocer la falla y mostrarla en la pantalla inicial, turnándose cada 3 s con los datos de red. Con la tarjeta bien, nada.
Reemplaza la espera creciente del PR #271 (`v2.1.0-alpha.21/JWPLC-Sim/feature/microsd-reintentos`, f3514954).

```text
A22_17_COMPILA=PASS          (v2 y v3)
A22_17_SIMULADOR=PASS        (11 tarjetas en cada placa, reinserción, PROBAR OTRA VEZ y formato en la v3)
A22_17_PLACA=PENDING         (tarjetas reales; cuánto dura cada intento en la v2)
```

## Regla

- Intentos: el del arranque y 3 más. En el cuarto baja la velocidad (v2: 4 MHz; v3: 20 MHz) y, si falla, se busca la causa.
- Después no se toca la tarjeta. Otros 4 intentos al sacarla y ponerla, al reiniciar, con CONFIG > DIAGNOSTICO > TARJETA
  MICROSD > PROBAR OTRA VEZ o con `JWPLC_SD.retry()`. `begin()` del sketch no reabre los intentos.
- Bus ocupado no cuenta como intento.
- Un solo evento «FALLA DE MICROSD» por falla.
- Aviso: v3, en el sitio de la IP; v2, en el de la fecha, porque su pantalla inicial no muestra la IP.

## Causas (`JW_SD_Fault.cpp`)

| Texto | Cómo se reconoce |
|---|---|
| NO RESPONDE | La tarjeta no contesta a la inicialización |
| ERROR LECTURA | Contesta, pero con error de datos |
| FORMATO EXFAT / FORMATO NTFS | Firma en el arranque del volumen (sector 0 o primera partición) |
| FAT DAÑADA | Firma o partición FAT que FatFs rechaza, o tabla de particiones sin sentido |
| OTRO FORMATO | Partición de otro tipo (Linux, GPT…) |
| SIN FORMATO | Ninguna firma ni partición |
| NO MONTA | Ninguna de las anteriores |
| LLENA / NO GRABA | Tarjeta montada: `ENOSPC` o `EIO` al grabar. Se retira si pasan 10 s y vuelve a grabar bien |

Solo se lee: no hay escritura de prueba. LLENA y NO GRABA salen cuando el programa o el DataLog intentan grabar.

## Límites

- Una tarjeta falsificada puede montar y fallar después; saldrá como NO GRABA o ni siquiera avisará.
- Un mal contacto y una tarjeta muerta se ven igual: NO RESPONDE.
- En la v2, mientras dura un intento la TFT espera, porque comparten bus. En el simulador la última prueba termina a los
  2 s del arranque y, si la tarjeta no contesta, a los 3,7 s. Falta medirlo en placa.
- En la v2 no se formatea desde el equipo: se hace en una PC.
