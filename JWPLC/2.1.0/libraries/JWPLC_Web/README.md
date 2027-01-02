# JWPLC_Web

`JWPLC_Web` convierte al **JWPLC Basic** en un pequeño servidor web con **panel de operación**: con
`begin()` y una línea `publish()` por variable, el equipo sirve un panel para el celular o la PC que se arma
solo. **No hay que escribir HTML.**

El panel tiene usuarios con contraseña y roles, alarmas, tendencias, la pantalla del equipo en vivo con su
botonera y una auditoría de quién cambió qué.

Reemplaza a `JWPLC_WebScreen` (alpha.16 a alpha.18): la pantalla en vivo ahora es la pestaña **Pantalla**
del panel y pide sesión.

## ¿Para qué sirve?

- que el operador vea la presión y el estado de las bombas desde el celular, en la sala de máquinas;
- cambiar una consigna (presión, temperatura, tiempo) sin conectar una laptop ni abrir el tablero;
- mostrar y reconocer alarmas con su historial;
- ver la TFT del equipo en grande en un proyector durante una capacitación;
- saber quién cambió una consigna y cuándo.

El panel funciona **dentro de la red de la planta**. Para ver el equipo desde fuera usa `JWPLC_Cloud`.

## Qué hace automáticamente el JWPLC

No necesitas:

- escribir HTML, CSS ni JavaScript: la página (~13 KB comprimida) va dentro del firmware;
- atender conexiones en el `loop()`: una **tarea web** propia atiende al navegador;
- esperar a la red: el panel empieza a escuchar en cuanto hay IP;
- crear usuarios por código: el primer ingreso se hace desde el navegador con un código que muestra el
  equipo;
- guardar contraseñas: el equipo guarda solo una clave derivada, nunca la contraseña.

## Inicio rápido

```cpp
#include <JWPLC_Web.h>

long contador = 0;
long limite = 50;

void setup()
{
    Serial.begin(115200);
    JWPLC_Web.begin("Panel básico");
    JWPLC_Web.publish("contador", contador).label("Contador").unit("u");
    JWPLC_Web.publish("limite", limite).label("Límite").range(1, 1000).writable(WEB_OPERADOR);
    JWPLC_Web.addAlarm("limite", "Contador sobre el límite", WEB_ALARMA_MEDIA);
}

void loop()
{
    JWPLC_Web.setAlarm("limite", contador > limite);
}
```

1. En el monitor serie (o en la TFT) aparece la dirección del panel y, la primera vez, un código de 6
   dígitos.
2. Abre esa dirección en el celular, escribe el código y crea el usuario administrador (contraseña de al
   menos 10 caracteres).
3. En **Inicio** ves el contador en vivo y puedes cambiar el límite.

## Conceptos básicos

### Variables publicadas

`publish(id, variable)` enlaza una variable **global** del programa con el panel. El panel la lee cada
segundo; si es editable, escribe en ella directamente. Tipos admitidos: `bool`, `int`, `long`,
`unsigned long` y `float`.

Las opciones se encadenan con `.`:

```cpp
JWPLC_Web.publish("consigna", consigna)
    .label("Consigna")      // nombre en el panel
    .unit("bar")            // unidad
    .group("Proceso")       // grupo en la pestaña Inicio
    .range(1, 6)            // barra y validación al escribir
    .decimals(2)            // decimales
    .writable(WEB_OPERADOR) // quién puede cambiarla
    .trend();               // guardarla en Tendencias
```

### Pestañas del panel

| Pestaña | Qué hace | Rol mínimo |
|---|---|---|
| Inicio | variables en vivo (1 s), agrupadas con `group()`; «Cambiar valor» si es `writable()` | Visor para mirar; el de `writable()` para cambiar |
| Alarmas | activas, reconocidas e historial (24 eventos) | Visor para mirar; Operador para reconocer |
| Tendencias | hasta 4 variables con `trend()`, 120 puntos cada una, descarga CSV | Visor |
| Pantalla | la TFT en vivo y la botonera | Visor para mirar; Operador para las teclas |
| Programas | estado de las salidas y **Detener el PLC**, para cargar o restaurar un programa. Si hay salidas activas, se confirma con OK en el equipo. Solo por cable | Técnico |
| Equipo | IP, memoria y sesiones; usuarios (admin); auditoría (técnico o más) | Visor |

### Roles

Cada usuario tiene un rol. Un rol puede todo lo que puede el anterior:

```text
WEB_VISOR  <  WEB_OPERADOR  <  WEB_TECNICO  <  WEB_ADMIN
  mirar        operar          ajustar          usuarios
```

`writable(rol)` dice desde qué rol se puede cambiar la variable. Sin `writable()` la variable es solo de
lectura. Ejemplo típico: la consigna la cambia el Operador y un parámetro de calibración, el Técnico.

### Primer ingreso

El equipo **no tiene clave de fábrica**. Mientras no hay usuarios, el panel pide un código de 6 dígitos que
cambia cada 60 s. El código se ve:

- en la TFT (Runtime: *MENU › Red › Conectar celular*);
- en un sketch propio, con `JWPLC_Web.pairingCode()` o el QR de `JWPLC_Web.pairingURL()`;
- en el monitor serie.

Quien lee el código tiene el equipo delante: eso prueba que puede reclamarlo.

### Seguridad

- **La contraseña no viaja por la red.** El navegador deriva una clave con PBKDF2-HMAC-SHA256 (2000 vueltas,
  sal de 16 bytes) y en cada ingreso firma un reto de un solo uso. El equipo guarda solo la sal y la clave
  derivada (NVS).
- **Sesiones:** cookie `HttpOnly` y `SameSite=Strict`, 30 min sin uso, hasta 4 abiertas. Todo POST exige la
  cabecera `X-JW` (contra CSRF).
- **Bloqueo:** 5 intentos fallidos bloquean el ingreso 5 minutos. A un usuario que no existe se le contesta
  igual que a uno que existe.
- **Cabeceras:** CSP sin recursos externos, `X-Frame-Options: DENY`, `nosniff`, `no-referrer`.
- **Auditoría:** quién cambió qué variable (valor anterior y nuevo), ingresos, fallidos y cambios de
  usuarios (últimos 16).

**Límite:** el panel va por HTTP (sin TLS) dentro de la red de la planta. **No abras puertos del router hacia
el equipo**: para verlo desde afuera usa JW Cloud o una VPN.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_Web*. Los cuatro corren en placa y en JWPLC Sim (en el Sim el
panel se abre en `http://127.0.0.1:1080/` o desde el celular con la casilla «Panel web desde el celular»).

| Ejemplo | Qué muestra |
|---|---|
| `01.Panel_Basico` | un contador, un límite editable y una alarma |
| `02.Bombeo_Presion_Constante` | bombeo de dos bombas con consigna, alarmas, tendencia y QR de primer ingreso en la TFT |
| `03.Pantalla_Web` | solo la pantalla en vivo (antes `JWPLC_WebScreen` 01) |
| `04.Runtime_En_Vivo` | Runtime de panel con IP fija y el panel web (antes `JWPLC_WebScreen` 02) |

## Ejemplo 1 — Básico: contador con límite

Es el Inicio rápido, más el aviso de la dirección y del código (de `01.Panel_Basico`):

```cpp
void loop()
{
    JWPLC_Web.setAlarm("limite", contador > limite);

    static bool avisado = false;
    if (!avisado && JWPLC_Web.url().length() > 0)
    {
        avisado = true;
        Serial.print("Panel web: ");
        Serial.println(JWPLC_Web.url());
        if (!JWPLC_Web.hasUsers())
        {
            Serial.print("Código de primer ingreso: ");
            Serial.println(JWPLC_Web.pairingCode());
        }
    }
}
```

`url()` está vacía mientras no hay red.

## Ejemplo 2 — Intermedio: bombeo con consigna, grupos y tendencia

Basado en `02.Bombeo_Presion_Constante`.

```cpp
#include <JWPLC_Web.h>

float presion = 2.0;
float consigna = 3.5;
bool bomba1 = false;
bool bomba2 = false;

void setup()
{
    JWPLC_Web.begin("Bombeo Edificio A");
    JWPLC_Web.publish("presion", presion).label("Presión de red").unit("bar").range(0, 8).decimals(2).trend();
    JWPLC_Web.publish("consigna", consigna).label("Consigna").unit("bar").range(1, 6).decimals(2).writable(WEB_OPERADOR);
    JWPLC_Web.publish("bomba1", bomba1).label("Bomba 1").group("Motores");
    JWPLC_Web.publish("bomba2", bomba2).label("Bomba 2").group("Motores");
    JWPLC_Web.addAlarm("baja", "Presión baja (< 1 bar)", WEB_ALARMA_ALTA);
    JWPLC_Web.addAlarm("alta", "Presión alta (> 6 bar)", WEB_ALARMA_MEDIA);
    JWPLC_Web.trendEvery(5); // un punto cada 5 s: 120 puntos = 10 min
}

void loop()
{
    if (presion < consigna - 0.3f)
        bomba1 = true;
    if (presion > consigna)
        bomba1 = false;
    bomba2 = presion < consigna - 0.8f;

    digitalWrite(Q0_0, bomba1);
    digitalWrite(Q0_1, bomba2);

    JWPLC_Web.setAlarm("baja", presion < 1.0f);
    JWPLC_Web.setAlarm("alta", presion > 6.0f);
}
```

La consigna escrita desde el panel llega directo a la variable `consigna`, siempre dentro de `range(1, 6)`.
En el ejemplo del package la presión se simula en el programa.

## Ejemplo 3 — Aplicación real: QR de primer ingreso en la TFT

En una instalación nueva, el técnico escanea el QR con el celular y crea el administrador sin escribir la
IP. `02.Bombeo_Presion_Constante` lo dibuja con `JWPLC_UIQR`:

```cpp
#include <JWPLC_UI_Widgets.h>
#include <JWPLC_Web.h>

JWPLC_UIQR qr;

void dibujarPrimerIngreso()
{
    qr.setText(JWPLC_Web.pairingURL().c_str()); // abre el panel con el código ya puesto
    qr.draw(8, 24, 4);
    JWPLC_TFT.drawString(JWPLC_Web.pairingCode().c_str(), 160, 60);
}
```

`pairingCode()` y `pairingURL()` quedan vacíos cuando ya hay usuarios: ahí la pantalla puede pasar a mostrar
el proceso. Redibuja solo cuando el código cambia (cada 60 s).

## Ejemplo 4 — Avanzado de usuario: recuperar el acceso

Si se olvida la contraseña del administrador, `resetUsers()` borra usuarios y sesiones y el próximo ingreso
vuelve a pedir el código. Pide una acción física para que no se pueda hacer desde la red, por ejemplo
mantener OK al encender:

```cpp
#include <JWPLC_Web.h>

void setup()
{
    JWPLC_Web.begin("Bomba 1");

    if (JWPLC_Buttons.isDown(BTN_OK))
        JWPLC_Web.resetUsers();
}
```

Para una exposición en la que solo se mira la pantalla, puedes bloquear la botonera remota:

```cpp
JWPLC_Web.allowKeys(false);
```

## API de usuario

### Iniciar — Básico

| Función | Qué hace |
|---|---|
| `begin(nombre)` / `begin(nombre, puerto)` | arranca el panel (puerto 80 por defecto); escucha en cuanto hay red |
| `isRunning()` | el panel está activo |
| `url()` | `http://IP/` (vacía sin red) |
| `port()` | puerto |

### Publicar variables — Básico

| Función | Qué hace |
|---|---|
| `publish(id, variable)` | publica un `bool`, `int`, `long`, `unsigned long` o `float` global |
| `.label(texto)` | nombre en el panel |
| `.unit(texto)` | unidad |
| `.group(texto)` | grupo en Inicio |
| `.range(mín, máx)` | barra y validación al escribir |
| `.decimals(n)` | decimales |
| `.writable(rol)` | rol mínimo para cambiarla (sin llamar: solo lectura) |
| `.trend()` | guardarla en Tendencias |

### Alarmas — Básico

| Función | Qué hace |
|---|---|
| `addAlarm(id, texto, prioridad)` | declara una alarma (`WEB_ALARMA_BAJA`, `_MEDIA`, `_ALTA`) |
| `setAlarm(id, activa)` | la enciende o apaga; se puede llamar en cada vuelta (barato si no cambia) |
| `alarmActive(id)` | está activa |
| `activeAlarms()` | cuántas hay activas |

### Tendencias — Intermedio

`trendEvery(segundos)`: cada cuánto se guarda un punto (5 s por defecto; 120 puntos = 10 min).

### Usuarios y primer ingreso — Intermedio

| Función | Qué hace |
|---|---|
| `pairingCode()` | código de primer ingreso (vacío si ya hay usuarios) |
| `pairingURL()` | dirección para un QR que abre el panel con el código |
| `hasUsers()` | ya hay usuarios creados |
| `resetUsers()` | borra usuarios y sesiones |
| `sessions()` | sesiones abiertas |

### Pantalla en vivo — Intermedio

| Función | Qué hace |
|---|---|
| `allowKeys(permitir)` | permite o no la botonera desde la web |
| `keysAllowed()` | estado de ese permiso |
| `viewerConnected()` | alguien está mirando la pantalla |

### Límites

| Elemento | Límite |
|---|---|
| Variables | 32 (`WEB_MAX_VARIABLES`) |
| Alarmas | 16 (`WEB_MAX_ALARMAS`) |
| Usuarios | 6 (`WEB_MAX_USUARIOS`) |
| Variables en tendencia | 4 (`WEB_MAX_TENDENCIAS`) |
| id | letras, dígitos, `_` y `-` |

## Red

Atiende por cable, por WiFi o por los dos según `JWPLC_Red` (`useEthernet()`, `useWiFi()`, `useAuto()`).
Para WiFi incluye también `JWPLC_WiFi.h`. Con `JWPLC_MDNS` el panel se abre con un nombre
(`http://planta1.local`) aunque cambie la IP.

## Errores comunes

### Publicar una variable local

```cpp
void setup()
{
    float presion = 0;                  // incorrecto: deja de existir al salir de setup()
    JWPLC_Web.publish("presion", presion);
}
```

La variable debe ser **global** (o `static`).

### Esperar que `writable()` sin rol permita escribir a todos

`writable()` sin argumento usa `WEB_OPERADOR`. Un Visor nunca puede escribir.

### Abrir el puerto 80 del router hacia Internet

El panel no tiene TLS. Usa JW Cloud o una VPN para el acceso remoto.

### Llamar a `resetUsers()` sin una acción física

Si lo llamas por una condición que se puede provocar desde la red, cualquiera podría reclamar el equipo.

### Usar el mismo id en dos variables

El segundo `publish()` no se registra. Cada variable necesita un id distinto.

## Memoria

JWPLC Basic v2 (ESP32 de 4 MB, sin PSRAM):

- Página: ~11 KB comprimida dentro del firmware (no usa sistema de archivos).
- RAM: ~13 KB fijos (variables, alarmas, tendencia, sesiones y búferes HTTP) + 54 KB de la copia de la
  pantalla + 7 KB de pila de la tarea web. Si no hay memoria para la copia, el panel funciona sin la pestaña
  Pantalla.
- Sin actualización del firmware por la web en la v2 (la partición no tiene segundo espacio de OTA).

## Desarrollo

La página está en `extras/panel.html`. Después de cambiarla, regenerar el header embebido:

```bash
node extras/generar_pagina.mjs   # escribe src/JWPLC_Web_Page.h
```

## Compatibilidad

- Depende de `JWPLC_Red`; `JWPLC_WiFi` y `JWPLC_MDNS` son opcionales.
- Reemplaza a `JWPLC_WebScreen`.
- Se distribuye en código fuente (sin `.a`).

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_Web 0.1.0
```
