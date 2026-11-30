# JWPLC_UI_Widgets

`JWPLC_UI_Widgets` da **componentes de pantalla listos** para la TFT del **JWPLC Basic**: listas con
scroll, editor de números, diálogos Sí/No, avisos, tendencias, teclado en pantalla y códigos QR.

Cada widget sabe **dibujarse solo cuando cambia** (dirty refresh) y **leer las teclas** que necesita. Son la
base de las pantallas del Runtime y sirven para hacer pantallas propias sin dibujar píxel por píxel.

## ¿Para qué sirve?

- una pantalla de **parámetros** al estilo de un relé programable: lista de tiempos y presets que se editan
  con la botonera;
- una **tendencia** de temperatura o presión con su consigna y umbral de alarma;
- pedir un **texto** (nombre del equipo, clave WiFi) con un teclado en pantalla;
- mostrar un **QR** para unirse a la red del PLC o abrir su panel web;
- confirmar una acción peligrosa («¿Borrar programa?») con un diálogo que arranca en «No».

| Widget | Para qué |
|---|---|
| `JWPLC_UIList` | lista con scroll (▲ ▼) y dos columnas por fila |
| `JWPLC_UIDigitEditor` | edición de un número dígito a dígito, con rango |
| `JWPLC_UIDialog` | confirmación Sí/No o aviso con Aceptar |
| `JWPLC_UIToast` | aviso temporal en una franja (por ejemplo, el pie) |
| `JWPLC_UITrend` | tendencia de hasta 3 canales con umbrales y escala |
| `JWPLC_UIKeyboard` | teclado en pantalla para textos y contraseñas |
| `JWPLC_UIQR` | código QR |

## Qué hace automáticamente el JWPLC

No necesitas:

- tomar el bus SPI: los widgets se dibujan dentro de los callbacks USER de `JWPLC_Display`, que ya corren con
  el bus tomado;
- llevar la cuenta de qué redibujar: la primera llamada a `draw()` dibuja todo el widget y las siguientes solo
  lo que cambió;
- leer teclas a mano: `handleKeys()` consume **solo** las teclas que el widget declara;
- reservar memoria para la tendencia: el widget reserva su historial al recibir la primera muestra;
- elegir colores: el tema `JWPLC_UI_THEME_DARK` usa los mismos colores que la pantalla IDLE.

## Inicio rápido

Una lista de tres valores en la pantalla USER:

```cpp
#include <JWPLC_UI_Widgets.h>

const char nombres[3][12] = {"Presión", "Nivel", "Bomba"};

JWPLC_UIList lista;

void fila(uint16_t i, JWPLC_UIRow f)
{
    f.left(nombres[i]);
    f.right(String(i * 10) + " %");
}

extern "C" void jwplcUIEnter()
{
    JWPLC_TFT.fillScreen(JWPLC_UI_THEME_DARK.background);
    lista.begin(0, 24, 320, 124);
    lista.setRows(3, fila);
}

extern "C" void jwplcUIUpdate()
{
    lista.handleKeys(); // ▲ ▼
    lista.draw();       // solo lo que cambió
}

void setup()
{
}

void loop()
{
}
```

Presiona una tecla para salir de IDLE: la lista aparece y ▲ ▼ mueven la selección.

## Conceptos básicos

### Pantalla USER

`JWPLC_Display` tiene dos pantallas: **IDLE** (la de reposo, con E/S y estado) y **USER** (la tuya). Los
widgets se usan en USER, dentro de tres funciones que defines en el sketch:

| Función | Cuándo corre | Qué poner |
|---|---|---|
| `jwplcUIEnter()` | al entrar a USER | fondo, títulos y `begin()` de los widgets |
| `jwplcUIUpdate()` | periódicamente mientras estás en USER | `handleKeys()` y `draw()` |
| `jwplcUIExit()` | al volver a IDLE | cerrar diálogos, guardar estado |

Ver `JWPLC_Display` (*Dibujo directo USER*) para el detalle.

### Dirty refresh

Redibujar toda la pantalla en cada vuelta hace parpadear la TFT y ocupa el bus SPI que comparten la SD, la
FRAM y el Ethernet. Los widgets guardan lo que ya dibujaron y solo repintan lo que cambió. Si algo tapó el
widget (por ejemplo, un diálogo), llama a `invalidate()` para que se redibuje entero en el próximo `draw()`.

### Teclas de cada widget

| Widget | Teclas que usa |
|---|---|
| `JWPLC_UIList` | ▲ ▼ (con repetición) |
| `JWPLC_UIDigitEditor` | ◄ ► (dígito), ▲ ▼ (valor), OK, ESC |
| `JWPLC_UIDialog` | ◄ ► (elegir), OK, ESC |
| `JWPLC_UIKeyboard` | ◄ ► ▲ ▼ (tecla), OK, ESC |

Si tu pantalla usa ESC, desactiva la vuelta automática a IDLE:

```cpp
JWPLC_Display.setIdleReturnMode(IDLE_RETURN_DISABLED);
```

### Resultados como constantes

Los widgets de edición devuelven constantes globales:

| Constante | Significa |
|---|---|
| `UI_EDIT_NONE` | nada nuevo |
| `UI_EDIT_CHANGED` | el valor cambió; la edición sigue |
| `UI_EDIT_ACCEPTED` | OK |
| `UI_EDIT_CANCELLED` | ESC: el valor vuelve al original |
| `UI_DIALOG_YES` / `UI_DIALOG_NO` | respuesta del diálogo (ESC = No) |

### Tema

`JWPLC_UITheme` reúne los colores (fondo, superficies, texto, acento, ok, warn, error, cabecera). Úsalo
también en tus dibujos para que todo combine:

```cpp
JWPLC_UITheme T = JWPLC_UI_THEME_DARK;
JWPLC_TFT.fillRect(0, 0, 320, 22, T.header);
```

### Fuentes

Títulos, botones y dígitos van en GLCD ×2 (la de la IDLE); filas, mensajes y avisos en `JWPLC_FONT_16`. Al
terminar, los widgets dejan `JWPLC_FONT_GLCD` activa.

## Ejemplos del package

En Arduino IDE: *Archivo → Ejemplos → JWPLC_UI_Widgets*. Todos corren en placa y en JWPLC Sim.

| Ejemplo | Qué muestra |
|---|---|
| `Widgets_Parametros` | lista + editor + diálogo + aviso: pantalla de parámetros completa |
| `Widgets_Tendencia` | temperatura y consigna con umbral de alarma |
| `Widgets_Teclado` | nombre y clave con el teclado en pantalla |
| `Widgets_QR` | vinculación con un código que expira y confirmación con OK |

## Ejemplo 1 — Básico: tendencia de temperatura

Basado en `Widgets_Tendencia`.

```cpp
#include <JWPLC_UI_Widgets.h>

const uint16_t NARANJA = 0xFD20;
const uint16_t CIAN = 0x07FF;
const uint16_t ROJO = 0xF800;

JWPLC_UITrend tendencia;
float temperatura = 25;
float consigna = 60;
uint32_t ultimaMuestra = 0;

extern "C" void jwplcUIEnter()
{
    JWPLC_TFT.fillScreen(JWPLC_UI_THEME_DARK.background);
    tendencia.begin(0, 44, 320, 104, 0, 100); // rango 0 a 100
    tendencia.showScale(0);                   // escala con enteros
    tendencia.addChannel(NARANJA);            // canal 1: temperatura
    tendencia.addChannel(CIAN);               // canal 2: consigna
    tendencia.addThreshold(85, ROJO);         // línea de alarma
}

extern "C" void jwplcUIUpdate()
{
    if (millis() - ultimaMuestra >= 1000)
    {
        ultimaMuestra = millis();
        tendencia.push(temperatura, consigna); // una muestra por canal
    }
    tendencia.draw();
}

void setup()
{
}

void loop()
{
}
```

La gráfica avanza como un registrador: cada muestra dibuja solo su columna y borra un hueco por delante.
Nunca se redibuja toda la gráfica.

## Ejemplo 2 — Intermedio: editar un tiempo con confirmación

Un tiempo de 12,5 s se guarda como entero escalado (125 con 1 decimal):

```cpp
#include <JWPLC_UI_Widgets.h>

JWPLC_UIDigitEditor editor;
JWPLC_UIDialog dialogo;
int32_t retardo = 125; // 12.5 s
bool confirmando = false;

extern "C" void jwplcUIEnter()
{
    JWPLC_Display.clearPendingInput();
    JWPLC_TFT.fillScreen(JWPLC_UI_THEME_DARK.background);
    editor.begin(100, 60, 4, 1, "s"); // 4 dígitos, 1 decimal
    editor.setRange(0, 9999);
    editor.setValue(retardo);
    confirmando = false;
}

extern "C" void jwplcUIUpdate()
{
    if (confirmando)
    {
        const uint8_t r = dialogo.handleKeys();
        if (r == UI_DIALOG_YES)
            retardo = editor.value();
        if (r != UI_DIALOG_NONE)
        {
            confirmando = false;
            JWPLC_TFT.fillScreen(JWPLC_UI_THEME_DARK.background);
            editor.invalidate();
        }
        else
            dialogo.draw();
        return;
    }

    const uint8_t r = editor.handleKeys();
    if (r == UI_EDIT_ACCEPTED)
    {
        confirmando = true;
        dialogo.open("Guardar cambio?", "Retardo T1", true);
        return;
    }
    editor.draw();
}

void setup()
{
    JWPLC_Display.setIdleReturnMode(IDLE_RETURN_DISABLED); // la pantalla usa ESC
}

void loop()
{
}
```

Al cerrar el diálogo hay que redibujar lo que quedó debajo: por eso se llama a `editor.invalidate()`.

## Ejemplo 3 — Aplicación real: pantalla de parámetros

`Widgets_Parametros` combina los cuatro widgets básicos en una pantalla completa:

- `JWPLC_UIList` muestra los parámetros con su valor y unidad;
- OK abre `JWPLC_UIDigitEditor` con el rango del parámetro;
- OK en el editor abre `JWPLC_UIDialog` («¿Guardar cambio?»);
- `JWPLC_UIToast` confirma «Guardado» o «Sin cambios» en el pie.

La lista no guarda las filas: pide el texto de cada fila a una función, así no ocupa RAM:

```cpp
void filaParametro(uint16_t i, JWPLC_UIRow fila)
{
    fila.left(g_param[i].nombre);
    fila.right(formatear(i, g_param[i].valor));
}

g_lista.begin(0, 24, 320, 124, 20, T);
g_lista.setRows(N_PARAM, filaParametro);
```

Para volver a IDLE con ESC, el ejemplo pide `JWPLC_Display.goIdle()` desde `loop()`, fuera del dibujo.

## Ejemplo 4 — Avanzado de usuario: teclado y QR

Pedir el nombre del equipo (de `Widgets_Teclado`):

```cpp
JWPLC_UIKeyboard teclado;
String nombre = "Bomba 1";

extern "C" void jwplcUIEnter()
{
    teclado.begin(26);
    teclado.open("Nombre", nombre.c_str(), 16);        // hasta 16 caracteres
    // teclado.open("Clave", "", 8, true);             // contraseña: muestra «*»
}

extern "C" void jwplcUIUpdate()
{
    const uint8_t r = teclado.handleKeys();
    if (r == UI_EDIT_ACCEPTED)
        nombre = teclado.text();
    teclado.draw();
}
```

Mostrar un QR (por ejemplo, el de la red propia del PLC con `JWPLC_WiFi.qrText()` o el de primer ingreso
del panel web con `JWPLC_Web.pairingURL()`):

```cpp
JWPLC_UIQR qr;

void dibujarQR()
{
    if (!qr.setText("http://192.168.1.37/"))
        return; // el texto no cabe

    uint8_t escala = 134 / qr.drawSize(1);   // lo más grande que quepa en 134 px
    if (escala < 1)
        escala = 1;
    qr.draw(8, 24, escala);
}
```

`setText()` calcula el código una vez; `draw()` lo dibuja en negro sobre blanco con su margen, para que lo
lea cualquier celular.

## API de usuario

### `JWPLC_UIList` — Básico

| Función | Qué hace |
|---|---|
| `begin(x, y, ancho, alto, altoFila, tema)` | ubica la lista (fila de 20 px por defecto) |
| `setRows(cantidad, funcion)` | cantidad de filas y la función que escribe cada una |
| `handleKeys()` | ▲ ▼ mueven la selección; `true` si cambió |
| `selected()` / `setSelected(i)` | fila seleccionada |
| `rowCount()` | cantidad de filas |
| `invalidate()` / `invalidateRow(i)` | redibujar todo o una fila |
| `draw()` | dibuja lo que cambió |

La función de fila recibe `(uint16_t i, JWPLC_UIRow fila)` y escribe con `fila.left(texto)` y
`fila.right(texto)`.

### `JWPLC_UIDigitEditor` — Básico / Intermedio

| Función | Qué hace |
|---|---|
| `begin(x, y, digitos, decimales, unidad, tema)` | hasta 9 dígitos |
| `setRange(mín, máx)` | rango permitido (entero escalado) |
| `setValue(v)` | valor inicial (también el que restaura ESC) |
| `value()` | valor actual |
| `handleKeys()` | devuelve `UI_EDIT_*` |
| `width()` / `height()` | tamaño, para centrarlo |
| `invalidate()` / `draw()` | redibujar |

### `JWPLC_UIDialog` — Básico

| Función | Qué hace |
|---|---|
| `open(titulo, mensaje, siNo, tema)` | abre el diálogo (`siNo = false`: solo Aceptar) |
| `selectNo()` | deja el cursor en «No» (para acciones que borran o detienen) |
| `handleKeys()` | devuelve `UI_DIALOG_*`; se cierra solo al responder |
| `isOpen()` / `close()` | estado |
| `draw()` | dibuja |

### `JWPLC_UIToast` — Básico

| Función | Qué hace |
|---|---|
| `begin(x, y, ancho, alto, tema)` | franja reservada |
| `show(texto, ms, color)` | muestra el aviso (1500 ms por defecto) |
| `visible()` | se está mostrando |
| `draw()` | dibuja o borra; `true` en la vuelta en que se borró (para redibujar la franja) |

### `JWPLC_UITrend` — Intermedio

| Función | Qué hace |
|---|---|
| `begin(x, y, ancho, alto, mín, máx, tema)` | área y rango vertical |
| `showScale(decimales)` | escala a la izquierda (ocupa 26 px) |
| `addChannel(color)` | hasta 3 canales |
| `addThreshold(valor, color)` | hasta 2 líneas punteadas (umbral o consigna) |
| `push(v1)` / `push(v1, v2)` / `push(v1, v2, v3)` | una muestra por canal |
| `lastValue(canal)` | última muestra |
| `clear()` / `invalidate()` / `draw()` | borrar historial, redibujar, dibujar |
| `plotWidth()` | muestras visibles en una pantalla |
| `setLineWidth(1 o 2)` / `setAutoScale(bool)` | grosor y escala automática |

Memoria: un byte por columna y canal (unos 300 B por canal a ancho completo).

### `JWPLC_UIKeyboard` — Intermedio

| Función | Qué hace |
|---|---|
| `begin(y, tema)` | ocupa todo el ancho desde `y` hasta abajo |
| `open(titulo, inicial, largoMáx, clave)` | abre el teclado (hasta 32 caracteres; `clave = true` muestra «*») |
| `handleKeys()` | devuelve `UI_EDIT_*` |
| `text()` | texto escrito |
| `isOpen()` / `close()` / `invalidate()` / `draw()` | estado y dibujo |

### `JWPLC_UIQR` — Intermedio

| Función | Qué hace |
|---|---|
| `setText(texto, nivel)` | calcula el QR; `false` si no cabe (hasta 213 caracteres en nivel M) |
| `drawSize(escala)` | lado en píxeles con el margen, para centrarlo |
| `draw(x, y, escala)` | dibuja (3 px por módulo por defecto) |
| `version()` / `size()` / `clear()` | datos del código |

Niveles de corrección: `QR_LEVEL_L` (7 %), `QR_LEVEL_M` (15 %, por defecto), `QR_LEVEL_Q` (25 %),
`QR_LEVEL_H` (30 %).

## Errores comunes

### Llamar a `draw()` desde `loop()`

Los widgets se dibujan en `jwplcUIEnter()` y `jwplcUIUpdate()`, que ya tienen el bus SPI. Desde `loop()`
chocarían con el Ethernet, la SD o la FRAM.

### Olvidar `invalidate()` después de un diálogo

El diálogo tapa lo que hay debajo. Al cerrarlo, invalida la lista o el editor para que se redibujen.

### ESC vuelve a IDLE en lugar de cancelar

Si la pantalla usa ESC, llama a `JWPLC_Display.setIdleReturnMode(IDLE_RETURN_DISABLED)` en `setup()`.

### Teclas que vienen de IDLE

La tecla que despertó la pantalla puede llegar al primer widget. Llama a
`JWPLC_Display.clearPendingInput()` en `jwplcUIEnter()`.

### Llamar a `JWPLC_Display.goIdle()` desde `jwplcUIUpdate()`

Pide la vuelta con una bandera y llama a `goIdle()` desde `loop()`, como en `Widgets_Parametros`.

## Compatibilidad

- Depende de `JWPLC_TFT` y `JWPLC_Display`.
- Lo usan `JWPLC_Runtime`, `JWPLC_WiFi` (QR de la red) y `JWPLC_Web` (QR de primer ingreso).
- Se distribuye en código fuente (sin `.a`). Detalle: `docs/v2.1.0-alpha.16/A16_UI1_WIDGETS_RUNTIME_20261101.md`
  y `A16_F0_GATES_RESTANTES_20261101.md`.

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_UI_Widgets 0.5.0
```
