# A19_RED_4 · Protocolos sobre JWPLC_Red: NTP, MQTT, HTTP y mDNS (28/11/2026)

```text
A19_RED_4_COMPILA_ESP32=PASS
A19_RED_4_SIM_GATE=PASS            (JWSIM_PROTOCOLOS, jwplc-sim feature/alpha19 @ a8fddbd)
A19_RED_4_SIM_JUNTOS=PASS          (los cinco protocolos a la vez en 04.Red_Protocolos_Juntos)
A19_RED_4_SIM_EJEMPLOS=PASS        (8 pruebas jwtest, una por ejemplo nuevo)
A19_RED_4_RAM_JUNTOS_PLACA=PENDING (heap libre con todo activo y con MQTTS + HTTPS a la vez)
A19_RED_4_NTP_PLACA=PENDING        (pool.ntp.org real por cable y por WiFi)
A19_RED_4_MQTT_PLACA=PENDING       (Mosquitto en la LAN y un broker MQTTS con Let's Encrypt)
A19_RED_4_HTTPS_PLACA=PENDING      (Open-Meteo: su cadena de certificados no se verificó contra las raíces incluidas)
A19_RED_4_MDNS_PLACA=PENDING       (http://planta1.local desde Windows, iPhone y Android, por cable y WiFi)
```

## Qué entra

Todo en código fuente (sin `.a`) hasta el cierre de la alpha, como `JWPLC_Red`, `JWPLC_TLS` y `JWPLC_Cloud`.

| Librería | Versión | Para qué | Depende de |
|---|---|---|---|
| `JWPLC_Red` | (cambio) | `JWPLC_RedUDP`: UDP por la red activa (cable o WiFi) | `JWPLC_Ethernet` |
| `JWPLC_NTP` | 0.1.0 | hora exacta por Internet; ajusta la hora del sistema; guardar en el RTC | `JWPLC_Red` |
| `JWPLC_MQTT` | 0.1.0 | MQTT 3.1.1 y MQTTS (QoS 0, retenidos, último deseo, reconexión sola) | `JWPLC_Red`, `JWPLC_TLS` |
| `JWPLC_HTTP` | 0.1.0 | GET y POST por HTTP o HTTPS (webhooks, APIs) con lectura de JSON | `JWPLC_Red`, `JWPLC_TLS` |
| `JWPLC_MDNS` | 0.1.0 | nombre en la red: `http://planta1.local` para el panel web | `JWPLC_Red` |

- `JWPLC_WiFi` agrega tres enganches débiles para `JWPLC_Red`: `WiFiUDP` y el mDNS del ESP32
  (`ESPmDNS`). Sin `#include <JWPLC_WiFi.h>` nada de esto entra al programa.
- Cada librería trabaja en una tarea aparte (como `JWPLC_Cloud`): `loop()` nunca espera a la red.
- API solo con «.» (regla del propietario): `JWPLC_MQTT.publish(...)`, `JWPLC_HTTP.jsonValue(...)`,
  estados como constantes (`MQTT_CONNECTED`, `NTP_SYNCED`) y textos en mayúsculas para la TFT.

Ejemplos (todos con E/S del Basic, I0_x / Q0_x):

| Ejemplo | Qué hace |
|---|---|
| `JWPLC_NTP/01.NTP_Hora` | iluminación Q0_0 de 18:00 a 06:00 con la hora de Internet |
| `JWPLC_NTP/02.NTP_Ajustar_RTC` | guarda la hora de Internet en el RTC (una vez al día) |
| `JWPLC_MQTT/01.MQTT_Publicar_Recibir` | bomba con orden remota ON/OFF, marcha retenida, estado online/offline |
| `JWPLC_MQTT/02.MQTTS_Usuario_Clave` | contador de piezas por MQTTS con usuario y clave; meta recibida del broker |
| `JWPLC_HTTP/01.HTTP_Aviso_Webhook` | aviso JSON a Node-RED cuando dispara el térmico (I0_1), con reintento |
| `JWPLC_HTTP/02.HTTPS_Consultar_API` | pronóstico de Open-Meteo para Lima: si llueve, no riega (Q0_0) |
| `JWPLC_MDNS/01.MDNS_Nombre_En_La_Red` | panel `JWPLC_Web` en `http://planta1.local` |
| `JWPLC_Red/04.Red_Protocolos_Juntos` | todo a la vez: panel web en planta1.local, órdenes MQTT, aviso HTTP con la hora de Internet |

## Qué es obligatorio y qué se incluye a pedido

Respuesta a la consulta del propietario (28/11). En el JWPLC Basic, como en un PLC comercial, las
comunicaciones se agregan cuando se necesitan: con un `#include` de una línea, sin bloques que arrastrar.

- **Siempre (autoload del core):** `JWPLC_GlobalPeripherals` (E/S I0_x/Q0_x, RTC, FRAM, SD, Ethernet
  W5500 en espera, RS-485) y `JWPLC_Display` (TFT y botonera). Son las que el usuario nunca llama.
- **A pedido:** `JWPLC_Red`/`JWPLC_WiFi`, `JWPLC_TLS`, `JWPLC_MQTT`, `JWPLC_HTTP`, `JWPLC_NTP`, `JWPLC_MDNS`,
  `JWPLC_Web`, `JWPLC_Cloud`, Modbus. Las dependencias entran solas (`depends=` en `library.properties`).
- **Precompilada no significa más pesada.** El `.a` solo ahorra tiempo de compilación; el enlazador
  (`--gc-sections`) deja en el programa únicamente lo que el sketch usa. Lo que suma flash es lo que se
  incluye y se llama: TLS (~145 KB) y WiFi (~650 KB) son los grandes, por eso quedan a pedido.
- Al cierre de la alpha se decide cuáles de las nuevas pasan a `.a` (benchmark en la PC del propietario).

## Evidencia

[ejecutado] Compilación real `jwplc_local:esp32:jwplcbasic` (arduino-esp32 3.3.8). Flash / RAM global:

| Ejemplo | Flash | RAM |
|---|---|---|
| `01.NTP_Hora` | 489 025 B | 47 812 B |
| `02.NTP_Ajustar_RTC` | 489 881 B | 47 828 B |
| `01.MQTT_Publicar_Recibir` | 641 461 B | 48 940 B |
| `02.MQTTS_Usuario_Clave` | 640 993 B | 48 932 B |
| `01.HTTP_Aviso_Webhook` | 640 485 B | 48 412 B |
| `02.HTTPS_Consultar_API` | 648 081 B | 48 420 B |
| `01.MDNS_Nombre_En_La_Red` | 546 645 B | 61 612 B |
| `04.Red_Protocolos_Juntos` | 703 517 B | 62 732 B |

Referencia: `02.Red_Solo_Cable` (solo Ethernet) 493 233 B. Los ejemplos de `JWPLC_Red`, `JWPLC_WiFi`,
`JWPLC_TLS`, `JWPLC_Cloud` y `JWPLC_Web` (11) siguen compilando con el cambio de `JWPLC_Red`.
`--warnings all`: sin avisos de las librerías nuevas (se agrandaron dos buffers de texto de `JWPLC_NTP`).
`JWPLC_MQTT` y `JWPLC_HTTP` enlazan TLS aunque se use sin cifrar, porque el puerto se elige en tiempo de
ejecución.

[ejecutado] JWPLC Sim, gate `JWSIM_PROTOCOLOS` (`scripts/gate-protocolos.mjs`) con servidores locales:

```text
ntp: OK {"linea":"28/11/2026 18:30:06 EN HORA","consultas":1}
mqtt: OK {"cliente":"jwplc-4a5701","keepalive":30,"suscripcion":"jwplc/bomba/orden"}
mqtt_reconecta: OK {"reconecto":true}
http: OK {"cuerpo":"{\"equipo\":\"motor1\",\"falla\":true,\"texto\":\"Térmico disparado\"}"}
https: OK {"linea":"Lima: 21.4 °C, lluvia 0.3 mm"}
mdns: OK {"anuncio":true,"respuesta":"123484000001000100000000"}
juntos: OK {"linea":"Red: web http://planta1.local | MQTT CONECTADO | hora 18:30:16 | mDNS 1 | avisos 1",
  "pasos":{...todos true, "cuatro_navegadores":"200,200,200,200"},"sockets_max":4}
JWSIM_PROTOCOLOS=PASS
```

- MQTT: CONNECT con último deseo «offline», «online» retenido, SUBSCRIBE, orden ON recibida y marcha=1
  retenida; el broker se cae y regresa y el PLC vuelve a conectarse y suscribirse solo.
- HTTPS en el gate va sin cifrar a la PC (la parte TLS la cubre `A19_RED_2`); prueba la respuesta chunked y
  `jsonValue("current.temperature_2m")` con `current_units` antes de `current`, como responde Open-Meteo.
- mDNS: anuncio a 224.0.0.251:5353 con la IP del PLC y respuesta unicast a una consulta con id. En el Sim el
  multicast no sale a la red de la PC (anunciaría una IP virtual inalcanzable).
- Todos a la vez (`04.Red_Protocolos_Juntos`): con MQTT conectado, NTP en hora y mDNS activo, el
  térmico se normaliza y llega la orden ON por MQTT → la bomba arranca y publica marcha=1; el aviso HTTP
  sale con la hora de Internet; una consulta mDNS se contesta; cuatro navegadores piden el panel a la vez
  y los cuatro reciben 200 (el panel los atiende de a uno). Sockets del W5500 abiertos a la vez: 4 de 8.
- Uso de memoria con todo junto [inferido]: pilas de las tareas NTP 4 KB + MQTT 8 KB + HTTP 8 KB + mDNS
  3 KB, más ~40 KB por cada conexión TLS abierta (MQTTS queda abierta; HTTPS solo mientras consulta).
- `tests/examples/JWPLC_{NTP,MQTT,HTTP,MDNS}` y `JWPLC_Red/04`: arranque sin red de cada ejemplo («ESPERANDO HORA»,
  «MQTT: SIN RED», reintento de aviso cada 10 s...), 8/8. Paridad del package actualizada.

[no verificado] Todo lo marcado PENDING arriba: requiere la placa con Internet y un celular en la misma red.
