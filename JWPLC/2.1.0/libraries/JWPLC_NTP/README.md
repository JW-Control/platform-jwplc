# JWPLC_NTP

Hora exacta por Internet (SNTP) del **JWPLC Basic**, por cable o WiFi. Versión **0.1.0** (línea
`v2.1.0-alpha.19/JWPLC-Sim`).

```cpp
#include <JWPLC_NTP.h>

void setup()
{
    JWPLC_NTP.begin(-5);                    // zona horaria en horas (Perú: -5)
}

void loop()
{
    if (JWPLC_NTP.isSynced() && JWPLC_NTP.hour() >= 18)
        digitalWrite(Q0_0, HIGH);           // iluminación desde las 18:00
}
```

- Una tarea aparte pide la hora a `pool.ntp.org` (u otro servidor) al tener red y luego cada hora;
  sin respuesta reintenta cada 10 s. Entre pedidos la hora sigue con el reloj interno: nada espera a la red.
- También ajusta la hora del sistema (`time()`, `localtime()`).
- Para guardar la hora en el RTC del equipo: `rtc.writeUnix(JWPLC_NTP.localEpoch())`.

| Llamada | Para qué |
|---|---|
| `begin(zona, servidor)` / `end()` | empezar (zona en horas, servidor opcional) o detener |
| `setTimeZone(horas)` / `setInterval(ms)` | cambiar zona; cada cuánto volver a pedir la hora (1 min a 24 h) |
| `update()` | pedir la hora ahora |
| `isSynced()` / `status()` / `statusString()` | `NTP_OFF`, `NTP_WAITING`, `NTP_SYNCED`, `NTP_NO_ANSWER` («ESPERANDO HORA», «EN HORA», «SIN RESPUESTA», «APAGADO») |
| `hour()` `minute()` `second()` `day()` `month()` `year()` `weekday()` | hora local (`weekday()`: 1 = domingo) |
| `timeString()` / `dateString()` | `"14:05:09"` / `"28/11/2026"` |
| `epoch()` / `localEpoch()` | segundos desde 1970 (UTC / hora local) |
| `syncCount()` / `msSinceSync()` | diagnóstico |

**JWPLC Sim:** la consulta sale a Internet por la PC. Ejemplos: `01.NTP_Hora` y `02.NTP_Ajustar_RTC`.
Código fuente (sin `.a`). Depende de `JWPLC_Red` (usa `JWPLC_RedUDP`).
