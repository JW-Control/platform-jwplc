# A19 RED 5 · JWPLC_Cloud: conexión persistente (29/11/2026)

```text
A19_RED_5_CLOUD_KEEPALIVE_SIM=PASS
A19_RED_5_CLOUD_KEEPALIVE_PLACA=PENDING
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
- `[no verificado]` placa: 30 min por cable contra ota.jw-control.com (TLS), prueba desconectando
  el cable y por WiFi. Referencia anterior por cable: mínimo libre 176 300 B, 18/18 envíos en 3 min.
