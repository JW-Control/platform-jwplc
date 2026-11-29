# JWPLC_MDNS

Nombre del **JWPLC Basic** en la red local (mDNS / Bonjour): `http://planta1.local` en lugar de la IP.
Versión **0.1.0** (línea `v2.1.0-alpha.19/JWPLC-Sim`).

```cpp
#include <JWPLC_Web.h>
#include <JWPLC_MDNS.h>

void setup()
{
    JWPLC_Web.begin();
    JWPLC_MDNS.begin("planta1");    // el panel queda en http://planta1.local
}
```

- Sirve aunque el router le cambie la IP al JWPLC (DHCP).
- Nombre: letras sin tilde, números y guiones, hasta 32; se pasa a minúsculas. Debe ser único en la red.
- Por cable responde una tarea aparte con un socket del W5500 (anuncia al tener IP y contesta las
  consultas). Si el sketch incluye `JWPLC_WiFi.h`, también responde por WiFi (mDNS del ESP32).
- Funciona en Windows 10/11, macOS, iPhone, Linux y Android 12 o más nuevo. Algunos Android viejos no
  resuelven `.local`: ahí usar la IP.

| Llamada | Para qué |
|---|---|
| `begin(nombre)` / `end()` | empezar a responder como `nombre.local` / dejar de hacerlo |
| `hostname()` | `"planta1.local"` |
| `isRunning()` / `answerCount()` | diagnóstico |

**JWPLC Sim:** responde dentro de la red virtual; el anuncio no sale a la red de la PC (la IP virtual
192.168.250.x no se alcanza desde ahí). Ejemplo: `01.MDNS_Nombre_En_La_Red`. Código fuente (sin `.a`).
Depende de `JWPLC_Red`.
