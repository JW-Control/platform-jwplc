# JWPLC_TFT

`JWPLC_TFT` es la API de dibujo directo de la pantalla integrada del
**JWPLC Basic**.

Úsala cuando necesitas colocar texto, líneas, rectángulos, círculos o píxeles
manualmente. Para una HMI industrial normal, páginas y Fields, normalmente es
más sencillo usar `JWPLC_Display`.

## ¿Para qué sirve?

Con `JWPLC_TFT` puedes:

- limpiar la pantalla;
- dibujar figuras geométricas;
- mostrar texto en posiciones libres;
- medir texto para centrarlo;
- crear indicadores gráficos personalizados;
- construir una interfaz que no encaja en los Fields de `JWPLC_Display`.

Es una API de usuario **avanzada**, pero no requiere conocer el controlador
físico de la TFT.

## Qué hace automáticamente el JWPLC

No necesitas:

- escribir `#include <JWPLC_TFT.h>`: el package ya la carga;
- crear un objeto ST7789;
- configurar pines;
- elegir frecuencia del bus;
- controlar el chip select;
- instalar ni configurar otra librería gráfica para la TFT integrada.

La pantalla ya forma parte del JWPLC y normalmente queda inicializada antes de
que empiece tu `setup()`.

Por eso, en un sketch normal **no debes llamar `JWPLC_TFT.begin()`**.

Con `JWPLC_Display` se dibuja con este mismo objeto, `JWPLC_TFT`, dentro de los
callbacks `jwplcUIEnter()`/`jwplcUIUpdate()`. (`JWPLC_Display.tft()` devuelve
el mismo objeto; no hace falta usarlo.)

## Inicio rápido

Este ejemplo muestra un título y un círculo.

```cpp
void setup()
{

    JWPLC_TFT.fillScreen(
        JWPLC_TFT_BLACK);

    JWPLC_TFT.setCursor(
        20, 20);

    JWPLC_TFT.setTextColor(
        JWPLC_TFT_WHITE);

    JWPLC_TFT.setTextSize(2);

    JWPLC_TFT.println(
        "Hola JWPLC");

    JWPLC_TFT.fillCircle(
        160,
        100,
        20,
        JWPLC_TFT_GREEN);
}

void loop()
{
}
```

## Conceptos básicos

### Coordenadas

La esquina superior izquierda es:

```text
x = 0
y = 0
```

- `x` aumenta hacia la derecha;
- `y` aumenta hacia abajo.

Puedes consultar el tamaño lógico actual con:

```cpp
JWPLC_TFT.width();
JWPLC_TFT.height();
```

### Colores

La librería incluye colores RGB565 listos para usar:

```text
JWPLC_TFT_BLACK
JWPLC_TFT_WHITE
JWPLC_TFT_RED
JWPLC_TFT_GREEN
JWPLC_TFT_BLUE
JWPLC_TFT_YELLOW
JWPLC_TFT_CYAN
JWPLC_TFT_MAGENTA
```

Ejemplo:

```cpp
JWPLC_TFT.fillScreen(
    JWPLC_TFT_BLUE);
```

### Relleno y contorno

Muchas figuras tienen dos variantes:

```text
fill...  -> figura rellena
draw...  -> sólo contorno
```

Por ejemplo:

```cpp
JWPLC_TFT.fillCircle(...);
JWPLC_TFT.drawCircle(...);
```

### Texto

Antes de imprimir puedes elegir:

- posición;
- tamaño;
- color.

```cpp
JWPLC_TFT.setCursor(20, 20);
JWPLC_TFT.setTextSize(2);
JWPLC_TFT.setTextColor(JWPLC_TFT_WHITE);

JWPLC_TFT.println("RUN");
```

## Ejemplos del package

`JWPLC_TFT` no trae carpeta de ejemplos propia: los ejemplos de dibujo directo están en
*Archivo → Ejemplos → JWPLC_Display* (`04.Display_TFT_Direct`, `10.Display_Fuentes_Grandes`,
`11.Display_Graficos_Sprite`, `12.Display_Efficient_Redraw` y `14.Display_UserUI_Callbacks`).

Los fragmentos de abajo explican la API paso a paso.

## Ejemplo 1 — Básico: texto y estado

Este ejemplo muestra `RUN` o `STOP` según `I0_0`.

```cpp
bool ultimoEstado = false;
bool primeraVez = true;

void setup()
{
    pinMode(I0_0, INPUT);

    JWPLC_TFT.fillScreen(
        JWPLC_TFT_BLACK);
}

void loop()
{
    const bool estado =
        digitalRead(I0_0);

    if (primeraVez ||
        estado != ultimoEstado)
    {
        primeraVez = false;
        ultimoEstado = estado;

        JWPLC_TFT.fillRect(
            20, 40,
            180, 50,
            JWPLC_TFT_BLACK);

        JWPLC_TFT.setCursor(
            20, 50);

        JWPLC_TFT.setTextSize(3);

        JWPLC_TFT.setTextColor(
            estado
                ? JWPLC_TFT_GREEN
                : JWPLC_TFT_RED);

        JWPLC_TFT.println(
            estado ? "RUN" : "STOP");
    }
}
```

Sólo redibujamos cuando cambia el estado.

## Ejemplo 2 — Intermedio: figuras e indicador de nivel

```cpp
uint8_t nivel = 0;
uint32_t ultimaActualizacion = 0;

void dibujarNivel(uint8_t valor)
{
    JWPLC_TFT.drawRect(
        20, 80,
        200, 30,
        JWPLC_TFT_WHITE);

    JWPLC_TFT.fillRect(
        22, 82,
        196, 26,
        JWPLC_TFT_BLACK);

    const int16_t ancho =
        (196 * valor) / 100;

    JWPLC_TFT.fillRect(
        22, 82,
        ancho, 26,
        JWPLC_TFT_GREEN);
}

void setup()
{

    JWPLC_TFT.fillScreen(
        JWPLC_TFT_BLACK);

    JWPLC_TFT.setCursor(
        20, 30);

    JWPLC_TFT.setTextColor(
        JWPLC_TFT_WHITE);

    JWPLC_TFT.setTextSize(2);

    JWPLC_TFT.println("Nivel");

    dibujarNivel(nivel);
}

void loop()
{
    if (millis() - ultimaActualizacion >= 500)
    {
        ultimaActualizacion = millis();

        nivel += 10;

        if (nivel > 100)
        {
            nivel = 0;
        }

        dibujarNivel(nivel);
    }
}
```

## Ejemplo 3 — Aplicación real: pequeño panel de proceso

El ejemplo muestra:

- entrada I0_0;
- salida Q0_0;
- un indicador circular;
- un contador de segundos.

```cpp
bool ultimoInput = false;
bool primeraVez = true;
uint32_t ultimoSegundo = 0;

void dibujarEstado(bool estado)
{
    JWPLC_TFT.fillCircle(
        40, 90,
        15,
        estado
            ? JWPLC_TFT_GREEN
            : JWPLC_TFT_RED);

    JWPLC_TFT.fillRect(
        70, 75,
        120, 30,
        JWPLC_TFT_BLACK);

    JWPLC_TFT.setCursor(
        70, 82);

    JWPLC_TFT.setTextColor(
        JWPLC_TFT_WHITE);

    JWPLC_TFT.setTextSize(2);

    JWPLC_TFT.print(
        estado ? "ACTIVO" : "PARADO");
}

void setup()
{
    pinMode(I0_0, INPUT);
    pinMode(Q0_0, OUTPUT);

    JWPLC_TFT.fillScreen(
        JWPLC_TFT_BLACK);

    JWPLC_TFT.setCursor(
        20, 20);

    JWPLC_TFT.setTextColor(
        JWPLC_TFT_CYAN);

    JWPLC_TFT.setTextSize(2);

    JWPLC_TFT.println(
        "Panel de proceso");
}

void loop()
{
    const bool entrada =
        digitalRead(I0_0);

    digitalWrite(
        Q0_0,
        entrada ? HIGH : LOW);

    if (primeraVez ||
        entrada != ultimoInput)
    {
        primeraVez = false;
        ultimoInput = entrada;

        dibujarEstado(entrada);
    }

    const uint32_t segundos =
        millis() / 1000;

    if (segundos != ultimoSegundo)
    {
        ultimoSegundo = segundos;

        JWPLC_TFT.fillRect(
            20, 125,
            200, 25,
            JWPLC_TFT_BLACK);

        JWPLC_TFT.setCursor(
            20, 130);

        JWPLC_TFT.setTextSize(1);
        JWPLC_TFT.setTextColor(
            JWPLC_TFT_YELLOW);

        JWPLC_TFT.print("Tiempo: ");
        JWPLC_TFT.print(segundos);
        JWPLC_TFT.print(" s");
    }
}
```

## Ejemplo 4 — Avanzado de usuario: batching y texto centrado

Un **batch** agrupa varias operaciones gráficas.

Es útil cuando quieres dibujar una vista completa con varias primitivas
consecutivas.

```cpp
void setup()
{

    const char *titulo =
        "JWPLC";

    const int16_t anchoTexto =
        JWPLC_TFT.textWidth(titulo);

    const int16_t x =
        (JWPLC_TFT.width() -
         anchoTexto) / 2;

    if (JWPLC_TFT.beginBatch())
    {
        JWPLC_TFT.fillScreen(
            JWPLC_TFT_BLACK);

        JWPLC_TFT.drawRoundRect(
            20, 20,
            280, 120,
            10,
            JWPLC_TFT_BLUE);

        JWPLC_TFT.setCursor(
            x, 65);

        JWPLC_TFT.setTextColor(
            JWPLC_TFT_WHITE);

        JWPLC_TFT.print(titulo);

        JWPLC_TFT.endBatch();
    }
}

void loop()
{
}
```

No necesitas batching para dibujos aislados.

## API de usuario

### Estado y geometría — Básico

| Función | Qué hace | Nivel |
|---|---|---|
| `isReady()` | Indica si la TFT está lista | Básico |
| `width()` | Ancho lógico | Básico |
| `height()` | Alto lógico | Básico |
| `rotation()` | Rotación actual | Intermedio |

En JWPLC Basic normal la inicialización pertenece a la plataforma.

### Pantalla y rectángulos — Básico

```cpp
JWPLC_TFT.fillScreen(color);

JWPLC_TFT.fillRect(
    x, y,
    width, height,
    color);

JWPLC_TFT.drawRect(
    x, y,
    width, height,
    color);
```

Rectángulos redondeados:

```cpp
JWPLC_TFT.fillRoundRect(
    x, y,
    width, height,
    radius,
    color);

JWPLC_TFT.drawRoundRect(
    x, y,
    width, height,
    radius,
    color);
```

### Círculos — Básico

```cpp
JWPLC_TFT.fillCircle(
    x, y,
    radius,
    color);

JWPLC_TFT.drawCircle(
    x, y,
    radius,
    color);
```

### Elipses y triángulos — Intermedio (0.2.0)

```cpp
JWPLC_TFT.fillEllipse(
    x, y,        // centro
    rx, ry,      // semiejes
    color);

JWPLC_TFT.drawEllipse(x, y, rx, ry, color);

JWPLC_TFT.fillTriangle(
    x0, y0,
    x1, y1,
    x2, y2,
    color);

JWPLC_TFT.drawTriangle(x0, y0, x1, y1, x2, y2, color);
```

Las usa el código que genera el HMI Designer para las figuras estáticas.

### Fuentes — Intermedio (0.3.0)

```cpp
JWPLC_TFT.setFont(JWPLC_FONT_SANS_BOLD_12);
JWPLC_TFT.setTextDatum(JWPLC_TFTDatum::TOP_LEFT);
JWPLC_TFT.setTextColor(JWPLC_TFT_WHITE);
JWPLC_TFT.drawString("25.6 C", 10, 10);
JWPLC_TFT.setFont(JWPLC_FONT_GLCD);   // volver a la fuente clásica
```

Fuentes disponibles: `JWPLC_FONT_GLCD` y las FreeFonts
`JWPLC_FONT_{SANS|SERIF|MONO}[_BOLD]_{9|12|18|24}`.

- Sólo se agregan al firmware las fuentes que el sketch nombra
  (una FreeFont de 12 pt ocupa unos 4-5 KB de flash).
- Con FreeFonts, `print()` usa la línea base como origen; `drawString()` con
  datum `TOP_*` no.
- Restaurar `JWPLC_FONT_GLCD` al terminar: los campos de `JWPLC_Display`
  se dibujan en GLCD.
- `setTextPadding(ancho)` rellena con el color de fondo hasta ese ancho.

### Líneas y píxeles — Básico / Intermedio

```cpp
JWPLC_TFT.drawLine(
    x0, y0,
    x1, y1,
    color);

JWPLC_TFT.drawFastHLine(
    x, y,
    width,
    color);

JWPLC_TFT.drawFastVLine(
    x, y,
    height,
    color);

JWPLC_TFT.drawPixel(
    x, y,
    color);

// Bloque de píxeles RGB565 (uint16_t, w * h) en una sola transferencia.
JWPLC_TFT.pushImage(
    x, y,
    width, height,
    pixels);
```

### Cursor y texto — Básico

```cpp
JWPLC_TFT.setCursor(x, y);
JWPLC_TFT.cursorX();
JWPLC_TFT.cursorY();

JWPLC_TFT.setTextSize(2);
JWPLC_TFT.textSize();

JWPLC_TFT.setTextColor(
    JWPLC_TFT_WHITE);
```

Color de texto con fondo:

```cpp
JWPLC_TFT.setTextColor(
    JWPLC_TFT_WHITE,
    JWPLC_TFT_BLUE);
```

Consultar:

```cpp
JWPLC_TFT.textColor();
JWPLC_TFT.textBackground();
```

Ajuste de línea:

```cpp
JWPLC_TFT.setTextWrap(
    true,
    false);
```

### Imprimir — Básico

Como `JWPLC_TFT` hereda de `Print`:

```cpp
JWPLC_TFT.print("Temperatura: ");
JWPLC_TFT.println(25.4);
```

También están disponibles los overloads de `write()`:

```cpp
JWPLC_TFT.write(
    (uint8_t)'A');

JWPLC_TFT.write(
    buffer,
    length);
```

### Medir texto — Intermedio

```cpp
int16_t ancho =
    JWPLC_TFT.textWidth("RUN");

int16_t alto =
    JWPLC_TFT.fontHeight();
```

Bounds completos:

```cpp
int16_t x1;
int16_t y1;
uint16_t w;
uint16_t h;

JWPLC_TFT.getTextBounds(
    "JWPLC",
    10,
    10,
    &x1,
    &y1,
    &w,
    &h);
```

### Batching — Avanzado de usuario

```cpp
if (JWPLC_TFT.beginBatch())
{
    // varias operaciones
    JWPLC_TFT.endBatch();
}
```

Consultar:

```cpp
JWPLC_TFT.batchActive();
```

`beginBatch(timeoutMs)` devuelve `false` si no puede comenzar dentro del
timeout indicado.

### Información del panel — Avanzado de usuario

```cpp
JWPLC_TFTPanel panel =
    JWPLC_TFT.panel();

JWPLC_TFTPanelInfo info =
    JWPLC_TFT.panelInfo();
```

`panelInfo()` permite consultar datos como dimensiones lógicas del panel.

No uses esa información para reconfigurar físicamente la pantalla.

## Errores comunes

### Llamar `JWPLC_TFT.begin()` desde un sketch normal

No es necesario. La plataforma inicializa la TFT antes de `setup()`.

### Redibujar toda la pantalla en cada `loop()`

Evita:

```cpp
void loop()
{
    JWPLC_TFT.fillScreen(
        JWPLC_TFT_BLACK);

    // volver a dibujar todo siempre
}
```

Actualiza sólo cuando cambia el dato o sólo la región necesaria.

### Usar `delay()` para animaciones o indicadores

Prefiere `millis()` para programar actualizaciones periódicas.

### Mezclar `JWPLC_Display` y dibujo directo sin una estrategia

Si tu proyecto usa una HMI con Fields, deja a `JWPLC_Display` gestionar la
interfaz principal. Usa dibujo directo sólo donde realmente lo necesites.

### Crear otro driver de pantalla

No crees otra instancia para el mismo panel integrado.

### Dibujar fuera de las dimensiones

Consulta:

```cpp
JWPLC_TFT.width();
JWPLC_TFT.height();
```

antes de calcular layouts dinámicos.

## API avanzada

### Acceso desde JWPLC_Display

Con `JWPLC_Display` se usa el mismo objeto global `JWPLC_TFT` dentro de sus
callbacks; `JWPLC_Display.tft()` devuelve ese objeto y queda solo por
compatibilidad.

### Colores personalizados

Las funciones reciben un `uint16_t` RGB565.

Puedes usar un valor propio:

```cpp
uint16_t miColor = 0x7BEF;

JWPLC_TFT.fillCircle(
    100, 80,
    15,
    miColor);
```

## Mejoras de estabilidad en Alpha13

La gestión de operaciones batch del display distingue mejor qué tarea
FreeRTOS tiene el control del SPI. Esto evita que dos tareas crean
simultáneamente que poseen una operación gráfica pendiente.

Los ejemplos y las funciones de dibujo continúan igual. Para una pantalla
de aplicación usa normalmente `JWPLC_TFT` y evita dibujar
desde varios tasks sin coordinar sus accesos. El backend y los pines
físicos siguen administrados por el package.

## Compatibilidad

`JWPLC_TFT.begin(timeoutMs)` sigue siendo público para escenarios de
integración aislada o pruebas donde la TFT no haya sido inicializada por el
autoload normal.

Para un sketch normal de JWPLC Basic **no se recomienda llamarlo**.

`JWPLC_Display.display()` sigue devolviendo la misma API gráfica como alias
histórico:

```cpp
auto &tft =
    JWPLC_Display.display();
```

Para código nuevo se recomienda dibujar con el objeto global `JWPLC_TFT`
(`JWPLC_TFT.fillRect(...)`, `JWPLC_TFT.print(...)`), sin `::`, `*` ni `&` en el
sketch. Código antiguo con `auto &tft = JWPLC_Display.tft();` sigue compilando.

## Novedades de 0.5.0 (2.1.0-alpha.17)

- **`beginBatch()` / `endBatch()` anidados por profundidad**: la misma tarea FreeRTOS puede anidar llamadas de batch sin liberar prematuramente el lock SPI ni el recorte hasta el último `endBatch()` correspondiente.

## Novedades de 0.4.0 y 0.5.0 (2.1.0-alpha.16)

- **Recorte:** `setClipRect(x, y, w, h)` / `resetClip()` / `clipActive()`, dentro de un batch (los callbacks USER
  ya corren dentro de uno). `endBatch()` quita siempre el recorte.
- **Líneas gruesas:** `drawWideLine(x0, y0, x1, y1, ancho, color, fondo)` y `drawPolyline(xy, puntos, ancho,
  color, fondo)` con un solo lock del bus.
- **Sprites:** `JWPLC_TFTSprite` de 16/8/4/1 bits para redibujar zonas sin parpadeo; `push()` respeta el batch y el
  recorte, y `scroll()` desplaza una región (ejemplo `JWPLC_Display › 11.Display_Graficos_Sprite`).
- **Fuentes grandes:** `JWPLC_FONT_26` y `JWPLC_FONT_7SEG_48` (ejemplo `JWPLC_Display › 10.Display_Fuentes_Grandes`).
- TFT_eSPI 2.5.43 va **dentro** de la librería (`src/`): no hay que instalarla ni configurarla.
- Defines para detectar la API: `JWPLC_TFT_HAS_CLIP`, `JWPLC_TFT_HAS_WIDE_LINE` y `JWPLC_TFT_HAS_SPRITE`.

## Versión

Documentado para:

```text
JWPLC ESP32 v2.1.0-alpha.19
JWPLC_TFT 0.5.0 (precompilada: src/esp32/libJWPLC_TFT.a)
```

Esta guía documenta la API gráfica de usuario. Los detalles del controlador
físico y de la arquitectura interna pertenecen a la documentación del package.
