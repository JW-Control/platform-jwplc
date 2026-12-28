# A21 · JW-Bus: capacidad en módulos y periodo recomendado (28/12/2026)

Configuración final de alpha.21: núcleo 0 solo para WiFi; JW-Bus en tarea del núcleo 1, prioridad 4, a periodo fijo
(`JWB_PERIODO_MS`), maestro que duerme hasta TX_DONE y despierta por trama (`JWB_TX_DORMIR=1`, `JWB_RX_LOTE=1`);
Modbus TCP en tarea del núcleo 1, prioridad 3, sondeo de 1500 µs. 500 kbps, CHAIN, trama v1, maestro y esclavos por
interrupción. Banco: laptop WAR-MACHINE, maestro COM3, esclavos COM7 y COM8 (cada esclavo emula varios módulos
lógicos; los slots van alternados entre placas, así que hay un cambio de placa por slot, como con placas reales).

```text
A21_JWB_CAPACIDAD_MODULOS=PASS_PHYSICAL   # 28/12: md1–md5, cx8, cx16b, ce, cw, cw2
A21_JWB_WIFI_SOLO=PASS_PHYSICAL           # cw2: bus perfecto; pérdida WiFi 1,44 % (varía con la red: 0,09–6,8 %)
```

## 1. Cómo funciona el periodo

Cada `JWB_PERIODO_MS` la tarea del bus despierta, hace un ciclo completo (salidas a todos los módulos y respuesta de
cada uno) y duerme hasta el siguiente. El ciclo debe caber en el periodo; el tiempo que sobra queda para TCP, loop() y
el scan del programa en el núcleo 1. Si el ciclo no cabe, el bus no falla: encadena ciclos seguidos como el modo
continuo (md4: 100 % saltados, 0 errores), pero ocupa todo el núcleo 1 y le quita CPU al programa.

Antes de alpha.21 (bus en el núcleo 0 sin periodo) no había tope de módulos: más módulos = menos refrescos por segundo.
El ciclo dura lo mismo en los dos modos (md1 ~1,35 ms vs md2 1,352 ms con 8 módulos): no hubo pérdida de rendimiento,
solo el ritmo de refresco queda fijo.

## 2. Resultados [ejecutado]

| Corrida | Montaje | Ciclo prom / máx | Refrescos/s | Saltados | TCP | WiFi perdido |
|---|---|---|---|---|---|---|
| md1 | 2 esclavos, 8 mód, n0 continuo (antes) | ~1,35 / 1,43 ms | 740 | — | — | — |
| md2 | 2 esclavos, 8 mód, n1, 2 ms | 1,352 / 1,399 ms | 500 | 0 | — | — |
| md3 | 2 esclavos, 16 mód, n0 continuo (antes) | 2,602 / 2,668 ms | 384 | — | — | — |
| md4 | 2 esclavos, 16 mód, n1, 2 ms | 2,604 / 2,652 ms | 384 | 100 % | — | — |
| md5 | 2 esclavos, 16 mód, n1, 3 ms | 2,603 / 2,653 ms | 333 | 0 | — | — |
| ce | 1 esclavo, 8 mód, 2 ms + Ethernet | 1,318 / 1,360 ms | 500 | 0 | 386 req/s, 0 err, p99 7,6 ms | — |
| cw | 1 esclavo, 8 mód, 2 ms + WiFi | 1,316 / 1,424 ms | 500 | 0 | testigo 1 req/s | 6,83 % (red, ver §2.1) |
| cw2 | igual que cw (repetición) | 1,316 / 1,432 ms | 500 | 0 | testigo 1 req/s | 1,44 %, p50 11,7 ms |
| cx8 | 2 esclavos, 8 mód, 2 ms + WiFi + Ethernet | 1,354 / 1,475 ms | 500 | 0 | ~349 req/s, 0 err, p99 8,1 ms | 0,09 % |
| cx16b | 2 esclavos, 16 mód, 3 ms + WiFi + Ethernet | 2,605 / 2,684 ms | 333 | 0 | ~310 req/s, 0 err, p99 9,0 ms | 2,66 % |

Runtime completo en ce/cw/cx (TCP, FRAM, SD y pantalla): hueco máximo de loop() 14–23 ms; FRAM peor caso 8–19 ms;
SD 5–9 ms; 0 fallas. cx16 (primer intento) no vale para TCP/WiFi: la carga arrancó contra el programa anterior porque el
script leyó la IP de un log viejo (corregido en `jwb_jwc17_rb_local.sh`); su bus dio 6 saltados de 100 000 con 3 ms.

### 2.1 Pérdida de paquetes WiFi

La pérdida del eco UDP (200 paquetes/s de 512 B) varió entre corridas sin relación con la carga del PLC: cx8 (TCP a
1000 + 2 esclavos) 0,09 %; cw (la de menos carga) 6,83 %; cw2 1,44 %. En cw y cw2 el propio maestro contó menos ecos que
paquetes enviados por la PC (59 268 y 59 854 de 61 000): la mayor parte se pierde antes de llegar al ESP32, en el aire o
en el router (canal 1, RSSI −60 a −65 dBm). Ping desde la PC durante cw2: 0 % perdido, media 10 ms, máximo 36 ms.
El WiFi del maestro trabaja con el ahorro de energía apagado (`WiFi.setSleep(false)`). Para el datasheet: la latencia
y la pérdida por WiFi dependen de la red; el JW-Bus y el TCP por cable no se ven afectados (0 saltados en todas).

## 3. Regla para elegir el periodo (para el JWPLC IDE, JW Modbus Tool y el datasheet)

Costo medido por módulo del patrón B (2DI+2DO+2AI+2AO, AI de 4 canales y AO de 2): **0,156 ms** con 2 placas
(0,151 ms con 1). Ciclo ≈ 0,10 ms + 0,156 ms × N. Periodo recomendado = ciclo / 0,75 redondeado hacia arriba (25 % de
margen para ruido, reintentos y el resto del núcleo 1):

| Módulos (patrón B) | Ciclo estimado | Periodo recomendado | Refrescos/s |
|---|---|---|---|
| hasta 8 | ≤1,35 ms | **2 ms** (por defecto) | 500 |
| 9–12 | ≤1,98 ms | **3 ms** | 333 |
| 13–16 | ≤2,60 ms | **4 ms** | 250 |
| 17–20 | ≤3,22 ms | 5 ms | 200 |
| 21–24 | ≤3,85 ms | 6 ms | 166 |
| 25–32 | ≤5,10 ms | 7 ms | 142 |

Medido hasta 16 módulos; de 17 en adelante es extrapolación lineal [inferido]. Con 16 módulos, 3 ms funcionó (cx16b,
0 saltados) pero el primer intento saltó 6 ciclos: por eso se recomienda 4 ms.

Módulos con más datos que el patrón B (p. ej. AI/AO de 8 canales) cuestan más: a 500 kbps cada byte en el cable son
20 µs y el JW-Bus ya es ~97 % tiempo de bytes (§6.2f del plan). Regla general [inferido]: ciclo ≈ 0,05 ms + 0,02 ms ×
bytes totales en el cable por ciclo (salidas del OUT + respuestas de todos los módulos).

Costo para el resto del núcleo 1 al pasar de 8 a 16 módulos (cx8 → cx16b): TCP 349 → 310 req/s, FRAM 13 → 19 ms,
hueco de loop() 19 → 23 ms.

## 4. Pendiente

- Que el periodo se ajuste solo según los módulos detectados (librería JW-Bus, alpha.22).
- 30 min con el `.a` regenerado de JWPLC_ModbusTCP al cierre del alpha.
- Modbus TCP por WiFi: no aplica (JWPLC_ModbusTCP solo atiende por W5500).
