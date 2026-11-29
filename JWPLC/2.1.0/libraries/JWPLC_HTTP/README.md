# JWPLC_HTTP

GET y POST por HTTP o HTTPS del **JWPLC Basic**, por cable o WiFi, sin detener el `loop()`. Versión
**0.1.0** (línea `v2.1.0-alpha.19/JWPLC-Sim`).

```cpp
#include <JWPLC_HTTP.h>

void loop()
{
    if (alarmaNueva && !JWPLC_HTTP.busy())
        JWPLC_HTTP.post("http://192.168.1.10:1880/alarma", "{\"equipo\":\"bomba1\",\"falla\":true}");

    if (JWPLC_HTTP.done())                 // terminó (bien o mal), una vez por petición
        Serial.println(JWPLC_HTTP.code()); // 200, 404... o negativo si no hubo respuesta
}
```

- `get()` y `post()` solo inician la petición; una tarea aparte la manda y espera la respuesta. Una
  petición a la vez (`busy()`).
- `jsonValue("current.temperature_2m")` lee un valor de la respuesta JSON (con puntos se entra a un
  objeto); `jsonNumber()` lo da como número.
- HTTPS verifica el certificado como `JWPLC_TLS`. Respuesta guardada hasta 4 KB (`setMaxResponse`, hasta
  16 KB). Admite `Content-Length`, respuestas por partes (chunked) y cierre del servidor.

| Llamada | Para qué |
|---|---|
| `get(url)` / `post(url, cuerpo, tipo)` | iniciar la petición (`tipo` por defecto `application/json`) |
| `setHeader(nombre, valor)` / `clearHeaders()` | hasta 4 cabeceras propias (por ejemplo, una clave de API) |
| `setTimeout(ms)` / `setMaxResponse(bytes)` | 2 a 60 s (10 por defecto) / 256 B a 16 KB |
| `setCACert(pem)` / `setInsecure()` | CA propia / sin verificar (solo pruebas) |
| `busy()` `done()` `ok()` `code()` | estado y resultado (`ok()` = 200 a 299) |
| `response()` `jsonValue(clave)` `jsonNumber(clave)` | respuesta |
| `errorString()` | «SIN RED», «SIN RESPUESTA», «ERROR TLS», «URL NO VALIDA» (`HTTP_ERROR_*`) |
| `requestCount()` | contador |

**JWPLC Sim:** sale por la PC; HTTPS lo cifra la PC. Ejemplos: `01.HTTP_Aviso_Webhook` (Node-RED, n8n,
Make...) y `02.HTTPS_Consultar_API` (pronóstico de Open-Meteo para el riego). Código fuente (sin `.a`).
Depende de `JWPLC_Red` y `JWPLC_TLS`.
