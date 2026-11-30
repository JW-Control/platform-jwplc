# A19 RED 5 · JWPLC_Cloud: conexión persistente (29/11/2026)

```text
A19_RED_5_CLOUD_KEEPALIVE_SIM=PASS
A19_RED_5_CLOUD_KEEPALIVE_PLACA=PASS
```

## Qué cambia

Antes, `JWPLC_Cloud` abría una conexión nueva en cada envío (`Connection: close`): con envíos cada
10 s eran 360 saludos TLS por hora, y en cada uno la RAM libre bajaba al mínimo (~63–66 kB de pico
medidos en placa, por cable y por WiFi).

Ahora la conexión se reusa entre envíos:

- Se lee la respuesta completa (estado, cabeceras y cuerpo con `Content-Length` o `chunked`) para
  dejar la conexión lista. Si el servidor responde `Connection: close` o sin largo, se cierra.
- Si el servidor o la red cortaron la conexión mientras tanto, se abre otra y se reintenta una vez.
- Cada hora se abre otra con saludo TLS completo (vuelve a verificar el certificado). Sin
  reanudación por tickets: en TLS 1.2 se saltaría el intercambio ECDHE.
- Sin red o al terminar la tarea, se cierra.
- `connectCount()` cuenta las conexiones abiertas desde `begin()` (diagnóstico).

Servidor: JW Cloud sube `keepAliveTimeout` de Node de 5 s a 75 s (si no, cerraba entre envíos).

## Evidencia

- `[ejecutado]` Sim (`cli/jwsim-net.mjs`, arquitectura 01 contra `scripts/cloud-dev.mjs` local,
  sin TLS): con `keepAliveTimeout` de 5 s, `envios=5 conexiones=5`; con 75 s, `envios=8 conexiones=1`.
- `[ejecutado]` placa (JWPLC Basic, COM4, solo Ethernet, ota.jw-control.com con TLS, 29/11):
  ~44 min en línea, 260 envíos OK y 0 errores con **2 conexiones TLS** (la inicial y la de la
  reconexión); antes habrían sido 260. Railway no cortó la conexión inactiva (servidor aún con
  `keepAliveTimeout` de 5 s). Heap mínimo 176 256 B y bloque máximo 110 580 B, iguales a la base
  (176 300 / 110 580); libre estable 183 896 B con la sesión abierta (~55 kB fijos). Flash 16 %.
  Sin resets ni errores TLS.
- `[ejecutado]` cable desconectado ~47 s: «SIN RED» a los 5,4 s, 5 muestras guardadas; al
  reconectar, «EN LINEA» 9,5 s después con saludo completo y las 5 pendientes en un solo envío.
- `[no verificado]` cierre forzado a la hora (la sesión más larga duró ~43 min) y WiFi con esta rama.
