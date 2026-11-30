# JWPLC_MDNS

`JWPLC_MDNS` le da al **JWPLC Basic** un **nombre en la red local**: abres `http://planta1.local` en lugar
de escribir la IP.

## ¿Para qué sirve?

Con DHCP el router puede cambiarle la IP al PLC cada vez que se reinicia. Con mDNS (también llamado
*Bonjour*) el nombre no cambia:

- el operador abre el panel web con `http://bomba-azotea.local` desde el celular;
- un SCADA o Node-RED se conecta a `planta1.local` sin configurar IP fija;
- en una planta con varios tableros, cada uno tiene un nombre fácil de recordar.

## Qué hace automáticamente el JWPLC

No necesitas:

- configurar nada en el router: mDNS funciona dentro de la red local sin servidor DNS;
- volver a anunciar el nombre si cambia la IP: una **tarea aparte** anuncia al tener IP y contesta las
  consultas;
- elegir por qué red responder: por cable usa un socket del W5500; si el sketch incluye `JWPLC_WiFi.h`,
  también responde por WiFi (mDNS del ESP32).

## Inicio rápido

```cpp
#include <JWPLC_MDNS.h>
#include <JWPLC_Web.h>

void setup()
{
    JWPLC_Web.begin();
    JWPLC_MDNS.begin("planta1"); // el panel queda en http://planta1.local
}

void loop()
{
}
```

## Conceptos básicos

### ¿Qué es mDNS?

Cuando la PC busca `planta1.local`, pregunta a **toda la red local** «¿quién es planta1?». El JWPLC responde
con su IP y la PC se conecta. No hace falta un servidor DNS.

```text
PC:      ¿quién es planta1.local?   (a todos)
JWPLC:   soy yo, 192.168.1.37
PC:      abre http://192.168.1.37/
```

### Reglas del nombre

- letras sin tilde, números y guiones, hasta 32 caracteres;
- se pasa a minúsculas (`Planta1` → `planta1.local`);
- debe ser **único en la red**: dos equipos con el mismo nombre se confunden.

### Dónde funciona

Windows 10/11, macOS, iPhone, Linux y Android 12 o más nuevo. Algunos Android antiguos no resuelven
`.local`: ahí usa la IP. mDNS **no cruza routers**: solo funciona dentro de la misma red local.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_MDNS*.

- `01.MDNS_Nombre_En_La_Red`: panel web en `http://planta1.local` con un contador de piezas.

**JWPLC Sim:** responde dentro de la red virtual; el anuncio no sale a la red de la PC (la IP virtual
192.168.250.x no se alcanza desde ahí). Para abrir el panel en el Sim usa la dirección que imprime el
ejemplo.

## Ejemplo 1 — Básico: nombre para el panel web

```cpp
#include <JWPLC_MDNS.h>
#include <JWPLC_Web.h>

void setup()
{
    Serial.begin(115200);
    JWPLC_Web.begin("Planta 1");
    JWPLC_MDNS.begin("planta1");
}

void loop()
{
    static bool avisado = false;
    if (!avisado && JWPLC_Web.url().length() > 0)
    {
        avisado = true;
        Serial.print("Panel web: http://");
        Serial.println(JWPLC_MDNS.hostname());
    }
}
```

## Ejemplo 2 — Intermedio: contador de piezas en `planta1.local`

Basado en `01.MDNS_Nombre_En_La_Red`.

```cpp
#include <JWPLC_MDNS.h>
#include <JWPLC_Web.h>

long piezas = 0;
bool sensorAntes = false;
uint32_t ultimoAviso = 0;

void setup()
{
    Serial.begin(115200);
    JWPLC_Web.begin("Planta 1");
    JWPLC_Web.publish("piezas", piezas).label("Piezas").unit("u");
    JWPLC_MDNS.begin("planta1");
}

void loop()
{
    const bool sensor = digitalRead(I0_0);
    if (sensor && !sensorAntes)
        piezas++;
    sensorAntes = sensor;

    if (millis() - ultimoAviso >= 30000)
    {
        ultimoAviso = millis();
        Serial.print("mDNS: ");
        Serial.print(JWPLC_MDNS.answerCount());
        Serial.println(" consultas");
    }
}
```

`answerCount()` cuenta cuántas veces alguien buscó el nombre: si no sube, la PC no está preguntando (otra
red, o un Android antiguo).

## Ejemplo 3 — Aplicación real: un nombre por tablero

En una planta con varios tableros iguales, elige el nombre con un selector en las entradas para no compilar
un programa por tablero:

```cpp
#include <JWPLC_MDNS.h>

void setup()
{
    const uint8_t numero = 1 + digitalRead(I0_6) + 2 * digitalRead(I0_7); // 1 a 4
    JWPLC_MDNS.begin("tablero" + String(numero));                       // tablero1.local ... tablero4.local
}
```

## Ejemplo 4 — Avanzado de usuario: mDNS por cable y WiFi

```cpp
#include <JWPLC_MDNS.h>
#include <JWPLC_Web.h>
#include <JWPLC_WiFi.h>

void setup()
{
    JWPLC_WiFi.connect("MiRed", "MiClave");
    JWPLC_Red.useAuto();
    JWPLC_Web.begin("Bomba azotea");
    JWPLC_MDNS.begin("bomba-azotea"); // responde por las dos redes
}
```

Con `JWPLC_WiFi.h` incluido, el mismo nombre responde por cable (W5500) y por WiFi.

## API de usuario

| Función | Qué hace — Nivel |
|---|---|
| `begin(nombre)` | empieza a responder como `nombre.local`; `false` si el nombre no es válido — Básico |
| `end()` | deja de responder — Básico |
| `hostname()` | nombre completo, por ejemplo `"planta1.local"` — Básico |
| `isRunning()` | está respondiendo — Intermedio |
| `answerCount()` | respuestas enviadas desde `begin()` — Intermedio |

`nombre` puede ser `const char[]` o `String`.

## Errores comunes

### Escribir `.local` en `begin()`

`begin("planta1")`, no `begin("planta1.local")`: la librería agrega `.local`.

### Usar tildes, espacios o guiones bajos

`begin("Planta Ñ_1")` no es válido. Usa letras sin tilde, números y guiones: `planta-n-1`.

### Dos equipos con el mismo nombre

La PC se conecta a cualquiera de los dos. Cada equipo necesita un nombre distinto.

### Esperar que funcione desde otra red

mDNS no cruza routers ni VPN. Desde fuera de la red local usa JW Cloud o la IP pública.

## Compatibilidad

- Depende de `JWPLC_Red`. Por cable usa un socket del W5500 mientras está activo.
- Se distribuye en código fuente (sin `.a`).

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_MDNS 0.1.0
```
