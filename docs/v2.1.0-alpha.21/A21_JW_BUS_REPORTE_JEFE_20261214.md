# JW-Bus v0 frente a Modbus RTU — resultados del banco (14/12/2026)

Banco del 10/12 (`JWBusTest_Master` / `JWBusTest_Slave`) corrido en dos JWPLC Basic a 500 kbps. Detalle técnico,
diagnóstico y bitácora en `A21_JW_BUS_BANCO_Y_PLAN_20261214.md`.

## Conclusión

- **JW-Bus en modo CHAIN es ×2,1 más rápido que Modbus RTU con módulos mixtos y ×4,6 con 8 módulos DI/DO.** En
  5 minutos de corrida tuvo menos errores que RTU: 0 con módulos mixtos y 2 ciclos malos en 119 926 con DI/DO.
- **El modo POLL casi no gana con módulos mixtos (×1,11).** Lo que limita no son los bytes sino el tiempo que el
  ESP32 tarda en reaccionar a cada trama (~250 µs). POLL sigue teniendo una pregunta y una respuesta por módulo.
- Antes de decidir falta una medición: CHAIN con **2 esclavos reales**. Con uno solo, la cadena es el mejor caso.

## Resultados (con GND común, 300 s por corrida)

Montaje: 1 maestro (COM3) y 1 esclavo (COM7), A/B/GND, 500 kbps 8N1, core 2.1.0-alpha.20. Las librerías RS-485 y
Modbus RTU de ese core son idénticas a las de alpha.21.

| Perfil | Modbus RTU | JW-Bus POLL | JW-Bus CHAIN |
|---|---|---|---|
| **EXPMIX** (2DI+2DO+2AI+2AO, como Alpha14 R3) | 5,693 ms · 175,7 ciclos/s | 5,098 ms · 196,2 ciclos/s · **×1,12** | **2,675 ms · 373,8 ciclos/s · ×2,13** |
| **DIDO** (8 módulos 8DI-8DO) | 11,211 ms · 89,2 ciclos/s | 4,640 ms · 215,5 ciclos/s · **×2,42** | **2,461 ms · 406,4 ciclos/s · ×4,56** |

Errores por corrida:

| Corrida | Ciclos | Buenos | Errores |
|---|---|---|---|
| RTU · EXPMIX | 52 235 | 52 229 | 8 timeouts |
| POLL · EXPMIX | 58 276 | 58 276 | 0 |
| CHAIN · EXPMIX | 109 910 | 109 910 | 0 (ni una recuperación) |
| RTU · DIDO | 26 601 | 26 597 | 10 timeouts, 1 de verificación |
| POLL · DIDO | 63 439 | 63 437 | 2 timeouts |
| CHAIN · DIDO | 119 926 | 119 924 | 10 rescates por picos de latencia (pico de 24,6 ms); 0 CRC |

El 99 % de los ciclos de CHAIN termina antes de 3,4 ms (EXPMIX) y de 3,0 ms (DIDO). El peor ciclo fue 6,9 ms en
EXPMIX y 24,6 ms en DIDO, por un pico de latencia del ESP32 que obligó a rescatar un módulo.

Sin GND común (solo A/B) los tiempos fueron los mismos: la tierra no cambia la velocidad.

## Qué hubo que corregir en el banco

El banco original no daba corridas limpias en este hardware. Dos ajustes, sin cambiar el protocolo:

1. **El parser descartaba una trama si pasaban más de 200 µs sin bytes.** El ESP32 a veces entrega los bytes al
   programa con más retraso, así que se perdían tramas buenas: POLL tenía ~70 % de ciclos malos. Con 5 ms, ninguno.
   Una pausa de cambio de dirección (20–100 µs) no ayudaba: el transceptor no era el problema.
2. **En CHAIN, el maestro esperaba 1,5 ms antes de pedir a mano la respuesta de un módulo.** Con los picos de latencia
   del ESP32, la consulta salía mientras la respuesta ya venía y chocaban en el bus (errores de CRC). Con 3 ms queda
   limpio y a la misma velocidad.

También: la salida analógica pasó a escribir 2 registros, como en Alpha14 R3, para que RTU sea comparable. Y el
maestro guarda los bytes que sobran de cada lectura en vez de tirarlos.

## Qué limita a JW-Bus hoy

| Factor | Efecto |
|---|---|
| Latencia del ESP32 por trama recibida (~250 µs, de la interrupción hasta `loop()`) | POLL rinde ~3,8 ms calculado y 5,1 ms medido |
| Picos de latencia del ESP32 (hasta 10–25 ms en algunos ciclos, con RTU y con JW-Bus) | Obligan a esperas más largas; un bus de expansión con tiempo de ciclo garantizado tiene que resolverlos |
| CHAIN con varios módulos | Cada salto suma la reacción de un módulo (~250 µs hoy): con 8 módulos reales puede perder parte de la ventaja |
| MAX13487E de la v2 | ~500 kbps máximo; el salto a 4 Mbps (THVD1426, v3) sirve solo si se baja la latencia por trama |

RTU midió 5,69 ms en estas placas y 5,16 ms en Alpha14 con el mismo perfil. **El sketch original de Alpha14
(`a14_final_rtu_expmix_*`, patrón 2-2-2-2), corrido hoy en estas placas, da 5,699 ms** (21 059 scans en 120 s, 0
errores). El banco mide bien, y los 5,16 ms de Alpha14 no se repiten hoy: la diferencia (~10 %) viene del core
actual o de las placas. Es un hallazgo aparte, que también toca a RTU en OpenPLC. Para separar las dos causas,
correr el mismo sketch con el core de alpha.14.

## Cómo encaja con lo que ya está en OpenPLC

- Los sensores de terceros (módulos `modbus-rtu-*`, Remote Devices, bloques `JW_MB_READ/WRITE`) **siguen en Modbus**.
  JW-Bus sería solo para nuestras expansiones.
- Hoy el Backplane de OpenPLC solo admite 9600–115200 baudios, y Serial2 lo comparten las expansiones y los sensores
  con un solo baudrate. Los 500 kbps se midieron con la librería sola, no desde OpenPLC.

## Decisiones

| # | Pregunta | Propuesta |
|---|---|---|
| JB-D1 | ¿JW-Bus comparte cable con los sensores Modbus? | No: segmento propio para expansiones. En CHAIN las tramas van sin las pausas que necesita un equipo Modbus, y compartir obliga a un solo baudrate |
| JB-D2 | Direccionamiento y configuración | Modbus para descubrir y configurar (ID 247, registros 224–236 del Remote I/O v2); JW-Bus solo para el ciclo |
| JB-D3 | Watchdog y valores seguros | Los del Remote I/O v2; el OUT broadcast hace de latido |
| JB-D4 | ¿POLL o CHAIN? | **CHAIN**, si se confirma con 2 esclavos. POLL no justifica un protocolo nuevo |
| JB-D5 | 4 Mbps con la v3 | Medir aparte; antes bajar la latencia por trama |

## Próximos pasos

1. CHAIN con 2 esclavos y con un esclavo desconectado en marcha (JWB2). Hace falta una tercera placa.
2. RTU ~10 % más lento que en Alpha14 con el mismo sketch: probar con el core de alpha.14 para ver si es una
   regresión del core.
3. Con el OK de JB-D1..D5: esclavo JW-Bus en `JWPLC_Expansion`, motor en el HAL y opción en el Backplane del editor
   (fases JWB4–JWB7 del plan).
