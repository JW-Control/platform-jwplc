#ifndef JWPLC_TFT_H
#define JWPLC_TFT_H

#include <Arduino.h>
#include <stdint.h>
#if !defined(JWPLC_LIBRARY_DISCOVERY_PHASE) || !JWPLC_LIBRARY_DISCOVERY_PHASE
#include <atomic>
#endif

#define JWPLC_TFT_VERSION_MAJOR 0
#define JWPLC_TFT_VERSION_MINOR 5
#define JWPLC_TFT_VERSION_PATCH 0

// 0.4.0: recorte, líneas gruesas, polilíneas y sprites (Runtime alpha.16).
// 0.5.0: fuentes grandes (JWPLC_FONT_26, JWPLC_FONT_7SEG_48), scroll de sprite
//        y constantes DATUM_* sin «::» (alpha.16).
#define JWPLC_TFT_HAS_CLIP 1
#define JWPLC_TFT_HAS_WIDE_LINE 1
#define JWPLC_TFT_HAS_SPRITE 1
#define JWPLC_TFT_HAS_FONT16 1
#define JWPLC_TFT_HAS_BIG_FONTS 1

enum class JWPLC_TFTPanel : uint8_t
{
    BASIC_V2_ST7789_170X320 = 0,

    // Target planificado para Basic v3. No se activa en 2.1.x hasta fijar
    // board target, pinout y calificacion fisica de la pantalla 240x320.
    BASIC_V3_ST7789_240X320_RESERVED = 1
};

struct JWPLC_TFTPanelInfo
{
    const char *name;
    uint16_t nativeWidth;
    uint16_t nativeHeight;
    uint16_t logicalWidth;
    uint16_t logicalHeight;
    uint8_t rotation;
    bool bgr;
    bool inverted;
    uint32_t spiHz;
};

// RGB565 publico e independiente del backend.
static constexpr uint16_t JWPLC_TFT_BLACK = 0x0000;
static constexpr uint16_t JWPLC_TFT_WHITE = 0xFFFF;
static constexpr uint16_t JWPLC_TFT_RED = 0xF800;
static constexpr uint16_t JWPLC_TFT_GREEN = 0x07E0;
static constexpr uint16_t JWPLC_TFT_BLUE = 0x001F;
static constexpr uint16_t JWPLC_TFT_YELLOW = 0xFFE0;
static constexpr uint16_t JWPLC_TFT_CYAN = 0x07FF;
static constexpr uint16_t JWPLC_TFT_MAGENTA = 0xF81F;

// Fuentes (0.3.0). Cada fuente es un objeto constante: el enlazador sólo
// incluye en el firmware las fuentes que el sketch nombra.
struct JWPLC_TFTFont
{
    uint8_t kind;      // 0 = GLCD 5x7 clásica, 1 = FreeFont (Adafruit GFX)
    const void *data;  // privado del backend
};

extern const JWPLC_TFTFont JWPLC_FONT_GLCD;
extern const JWPLC_TFTFont JWPLC_FONT_SANS_9;
extern const JWPLC_TFTFont JWPLC_FONT_SANS_BOLD_9;
extern const JWPLC_TFTFont JWPLC_FONT_SANS_12;
extern const JWPLC_TFTFont JWPLC_FONT_SANS_BOLD_12;
extern const JWPLC_TFTFont JWPLC_FONT_SANS_18;
extern const JWPLC_TFTFont JWPLC_FONT_SANS_BOLD_18;
extern const JWPLC_TFTFont JWPLC_FONT_SANS_24;
extern const JWPLC_TFTFont JWPLC_FONT_SANS_BOLD_24;
extern const JWPLC_TFTFont JWPLC_FONT_SERIF_9;
extern const JWPLC_TFTFont JWPLC_FONT_SERIF_BOLD_9;
extern const JWPLC_TFTFont JWPLC_FONT_SERIF_12;
extern const JWPLC_TFTFont JWPLC_FONT_SERIF_BOLD_12;
extern const JWPLC_TFTFont JWPLC_FONT_SERIF_18;
extern const JWPLC_TFTFont JWPLC_FONT_SERIF_BOLD_18;
extern const JWPLC_TFTFont JWPLC_FONT_SERIF_24;
extern const JWPLC_TFTFont JWPLC_FONT_SERIF_BOLD_24;
extern const JWPLC_TFTFont JWPLC_FONT_MONO_9;
extern const JWPLC_TFTFont JWPLC_FONT_MONO_BOLD_9;
extern const JWPLC_TFTFont JWPLC_FONT_MONO_12;
extern const JWPLC_TFTFont JWPLC_FONT_MONO_BOLD_12;
extern const JWPLC_TFTFont JWPLC_FONT_MONO_18;
extern const JWPLC_TFTFont JWPLC_FONT_MONO_BOLD_18;
extern const JWPLC_TFTFont JWPLC_FONT_MONO_24;
extern const JWPLC_TFTFont JWPLC_FONT_MONO_BOLD_24;

// Fuente de 16 px con trazo de 1 px (Font 2 de TFT_eSPI): para listas y textos
// junto a títulos en GLCD x2. Solo se enlaza si el sketch la usa.
extern const JWPLC_TFTFont JWPLC_FONT_16;
// 0.5.0: fuentes grandes sin escalar la GLCD (solo se enlazan si se usan).
// JWPLC_FONT_26: 26 px, misma familia que JWPLC_FONT_16 (Font 4 de TFT_eSPI),
// para valores grandes y títulos. ~2,8 KB.
extern const JWPLC_TFTFont JWPLC_FONT_26;
// JWPLC_FONT_7SEG_48: 48 px de 7 segmentos (Font 7 de TFT_eSPI), para el
// reloj y valores de proceso. Solo « -.0123456789:». ~2 KB.
extern const JWPLC_TFTFont JWPLC_FONT_7SEG_48;

// Punto de anclaje de drawString(). Valores idénticos a TFT_eSPI.
enum class JWPLC_TFTDatum : uint8_t
{
    TOP_LEFT = 0,
    TOP_CENTER = 1,
    TOP_RIGHT = 2,
    MIDDLE_LEFT = 3,
    MIDDLE_CENTER = 4,
    MIDDLE_RIGHT = 5,
    BOTTOM_LEFT = 6,
    BOTTOM_CENTER = 7,
    BOTTOM_RIGHT = 8,
    BASELINE_LEFT = 9,
    BASELINE_CENTER = 10,
    BASELINE_RIGHT = 11
};

// Las mismas posiciones como constantes globales, para escribir en el sketch
// tft.setTextDatum(DATUM_MIDDLE_LEFT) sin «::» (regla del propietario, 01/11).
static constexpr JWPLC_TFTDatum DATUM_TOP_LEFT = JWPLC_TFTDatum::TOP_LEFT;
static constexpr JWPLC_TFTDatum DATUM_TOP_CENTER = JWPLC_TFTDatum::TOP_CENTER;
static constexpr JWPLC_TFTDatum DATUM_TOP_RIGHT = JWPLC_TFTDatum::TOP_RIGHT;
static constexpr JWPLC_TFTDatum DATUM_MIDDLE_LEFT = JWPLC_TFTDatum::MIDDLE_LEFT;
static constexpr JWPLC_TFTDatum DATUM_MIDDLE_CENTER = JWPLC_TFTDatum::MIDDLE_CENTER;
static constexpr JWPLC_TFTDatum DATUM_MIDDLE_RIGHT = JWPLC_TFTDatum::MIDDLE_RIGHT;
static constexpr JWPLC_TFTDatum DATUM_BOTTOM_LEFT = JWPLC_TFTDatum::BOTTOM_LEFT;
static constexpr JWPLC_TFTDatum DATUM_BOTTOM_CENTER = JWPLC_TFTDatum::BOTTOM_CENTER;
static constexpr JWPLC_TFTDatum DATUM_BOTTOM_RIGHT = JWPLC_TFTDatum::BOTTOM_RIGHT;
static constexpr JWPLC_TFTDatum DATUM_BASELINE_LEFT = JWPLC_TFTDatum::BASELINE_LEFT;
static constexpr JWPLC_TFTDatum DATUM_BASELINE_CENTER = JWPLC_TFTDatum::BASELINE_CENTER;
static constexpr JWPLC_TFTDatum DATUM_BASELINE_RIGHT = JWPLC_TFTDatum::BASELINE_RIGHT;

class JWPLC_TFTSprite;

class JWPLC_TFTClass : public Print
{
public:
    JWPLC_TFTClass();

    // Inicializa el ST7789 usando el perfil fisico del board JWPLC actual.
    // Es idempotente.

    /// Uso interno: el core ya arranca la pantalla (320 x 170).
    bool begin(uint32_t timeoutMs = 100);
    /// true cuando la pantalla está lista para dibujar.
    bool isReady() const;

    /// Avanzado: modelo de panel detectado.
    JWPLC_TFTPanel panel() const;
    /// Avanzado: datos del panel (tamaño, rotación…).
    JWPLC_TFTPanelInfo panelInfo() const;

    /// Ancho de la pantalla en píxeles (320).
    int16_t width() const;
    /// Alto de la pantalla en píxeles (170).
    int16_t height() const;
    /// Avanzado: rotación de la pantalla.
    uint8_t rotation() const;

    /// Avanzado: agrupa varias primitivas bajo un unico lock/transaccion SPI.
    /// JWPLC_Display usara esta ruta para los dirty passes.
    bool beginBatch(uint32_t timeoutMs = 50);
    /// Avanzado: termina el grupo de dibujo empezado con beginBatch().
    void endBatch();
    /// Avanzado: true dentro de beginBatch()…endBatch().
    bool batchActive() const;

    /// Pinta toda la pantalla de un color (JWPLC_TFT_BLACK…).
    bool fillScreen(uint16_t color, uint32_t timeoutMs = 50);
    /// Rectángulo relleno en x, y de w x h píxeles.
    bool fillRect(
        int16_t x,
        int16_t y,
        int16_t w,
        int16_t h,
        uint16_t color,
        uint32_t timeoutMs = 50);
    /// Borde de rectángulo en x, y de w x h píxeles.
    bool drawRect(
        int16_t x,
        int16_t y,
        int16_t w,
        int16_t h,
        uint16_t color,
        uint32_t timeoutMs = 50);
    /// Rectángulo relleno con esquinas redondeadas (radius).
    bool fillRoundRect(
        int16_t x,
        int16_t y,
        int16_t w,
        int16_t h,
        int16_t radius,
        uint16_t color,
        uint32_t timeoutMs = 50);
    /// Borde de rectángulo con esquinas redondeadas (radius).
    bool drawRoundRect(
        int16_t x,
        int16_t y,
        int16_t w,
        int16_t h,
        int16_t radius,
        uint16_t color,
        uint32_t timeoutMs = 50);
    /// Círculo relleno con centro en x, y.
    bool fillCircle(
        int16_t x,
        int16_t y,
        int16_t radius,
        uint16_t color,
        uint32_t timeoutMs = 50);
    /// Borde de círculo con centro en x, y.
    bool drawCircle(
        int16_t x,
        int16_t y,
        int16_t radius,
        uint16_t color,
        uint32_t timeoutMs = 50);
    // Elipse centrada en (x, y) con semiejes rx/ry. Alpha15: usada por el
    // codegen del HMI Designer para figuras estáticas.

    /// Elipse rellena con centro en x, y y semiejes rx, ry.
    bool fillEllipse(
        int16_t x,
        int16_t y,
        int16_t rx,
        int16_t ry,
        uint16_t color,
        uint32_t timeoutMs = 50);
    /// Borde de elipse con centro en x, y y semiejes rx, ry.
    bool drawEllipse(
        int16_t x,
        int16_t y,
        int16_t rx,
        int16_t ry,
        uint16_t color,
        uint32_t timeoutMs = 50);
    /// Triángulo relleno con vértices (x0, y0), (x1, y1), (x2, y2).
    bool fillTriangle(
        int16_t x0,
        int16_t y0,
        int16_t x1,
        int16_t y1,
        int16_t x2,
        int16_t y2,
        uint16_t color,
        uint32_t timeoutMs = 50);
    /// Borde de triángulo con vértices (x0, y0), (x1, y1), (x2, y2).
    bool drawTriangle(
        int16_t x0,
        int16_t y0,
        int16_t x1,
        int16_t y1,
        int16_t x2,
        int16_t y2,
        uint16_t color,
        uint32_t timeoutMs = 50);
    /// Línea horizontal desde x, y de w píxeles.
    bool drawFastHLine(
        int16_t x,
        int16_t y,
        int16_t w,
        uint16_t color,
        uint32_t timeoutMs = 50);
    /// Línea vertical desde x, y de h píxeles.
    bool drawFastVLine(
        int16_t x,
        int16_t y,
        int16_t h,
        uint16_t color,
        uint32_t timeoutMs = 50);
    /// Línea de (x0, y0) a (x1, y1).
    bool drawLine(
        int16_t x0,
        int16_t y0,
        int16_t x1,
        int16_t y1,
        uint16_t color,
        uint32_t timeoutMs = 50);
    /// Un píxel en x, y.
    bool drawPixel(
        int16_t x,
        int16_t y,
        uint16_t color,
        uint32_t timeoutMs = 50);

    /// Avanzado: envía un bloque w x h de píxeles RGB565 (valores nativos, como los de
    /// drawPixel) en una sola ventana SPI. Es la forma rápida de pintar una
    /// imagen o un framebuffer parcial: una transferencia en vez de un
    /// drawPixel por píxel.
    bool pushImage(
        int16_t x,
        int16_t y,
        int16_t w,
        int16_t h,
        const uint16_t *pixels,
        uint32_t timeoutMs = 50);

    // --- 0.4.0: recorte -------------------------------------------------

    /// Avanzado: limita el dibujo al rectángulo dado (coordenadas de pantalla). Sólo se
    /// acepta dentro de beginBatch() de la misma tarea, y endBatch() lo quita
    /// siempre: así JWPLC_Display u otra tarea nunca heredan un recorte ajeno.
    bool setClipRect(int16_t x, int16_t y, int16_t w, int16_t h);
    /// Avanzado: quita el recorte de setClipRect().
    void resetClip();
    /// Avanzado: true si hay un recorte activo.
    bool clipActive() const;

    // --- 0.4.0: líneas gruesas -----------------------------------------
    // Línea con grosor y bordes suavizados. `background` es el color sobre
    // el que se suaviza (la TFT no se lee de vuelta).

    /// Línea gruesa (width) con bordes suavizados sobre el color background.
    bool drawWideLine(
        int16_t x0,
        int16_t y0,
        int16_t x1,
        int16_t y1,
        uint8_t width,
        uint16_t color,
        uint16_t background = JWPLC_TFT_BLACK,
        uint32_t timeoutMs = 50);

    /// Polilínea de `points` vértices en `xy` = {x0, y0, x1, y1, ...}. Con
    /// width <= 1 usa líneas finas; si no, drawWideLine. Un solo lock SPI.
    bool drawPolyline(
        const int16_t *xy,
        size_t points,
        uint8_t width,
        uint16_t color,
        uint16_t background = JWPLC_TFT_BLACK,
        uint32_t timeoutMs = 50);

    /// Posición del texto para print().
    void setCursor(int16_t x, int16_t y);
    /// Posición x del cursor de texto.
    int16_t cursorX() const;
    /// Posición y del cursor de texto.
    int16_t cursorY() const;

    /// Tamaño del texto (1 = normal, 2 = doble…).
    void setTextSize(uint8_t size);
    /// Tamaño del texto.
    uint8_t textSize() const;

    /// Color del texto; con dos colores, también el fondo (para borrar lo anterior).
    void setTextColor(uint16_t foreground);
    /// Color del texto; con dos colores, también el fondo (para borrar lo anterior).
    void setTextColor(uint16_t foreground, uint16_t background);
    /// Color del texto.
    uint16_t textColor() const;
    /// Color de fondo del texto.
    uint16_t textBackground() const;

    /// true: el texto que no cabe pasa a la línea siguiente.
    void setTextWrap(bool wrapX, bool wrapY = false);

    /// Fuente activa para print() y drawString(). Con FreeFonts el origen de
    /// print()/setCursor() es la línea base; drawString() con datum TOP_* no.
    /// Restaurar JWPLC_FONT_GLCD al terminar (JWPLC_Display dibuja en GLCD).
    void setFont(const JWPLC_TFTFont &font);
    /// Fuente activa.
    const JWPLC_TFTFont &font() const;

    /// Punto de anclaje de drawString(): DATUM_TOP_LEFT, DATUM_MIDDLE_CENTER…
    void setTextDatum(JWPLC_TFTDatum datum);
    /// Punto de anclaje de drawString().
    JWPLC_TFTDatum textDatum() const;

    /// Ancho mínimo que drawString() rellena con el color de fondo.
    void setTextPadding(uint16_t width);
    /// Ancho mínimo que drawString() rellena con el fondo.
    uint16_t textPadding() const;

    /// Dibuja texto anclado en (x, y) según el datum. Devuelve el ancho
    /// dibujado o -1 si no se pudo adquirir el bus.
    int16_t drawString(
        const char *text,
        int16_t x,
        int16_t y,
        uint32_t timeoutMs = 50);

    /// Ancho en píxeles que ocupará text con la fuente activa.
    int16_t textWidth(const char *text) const;
    /// Alto en píxeles de la fuente activa.
    int16_t fontHeight() const;

    // Helper compatible con la necesidad actual de JWPLC_Display.
    // En H3E.3 se validara su paridad pixel a pixel con el layout existente.

    /// Uso interno: rectángulo que ocupa un texto.
    void getTextBounds(
        const char *text,
        int16_t x,
        int16_t y,
        int16_t *x1,
        int16_t *y1,
        uint16_t *w,
        uint16_t *h) const;

    /// Uso interno de print()/println().
    size_t write(uint8_t value) override;
    /// Uso interno de print()/println().
    size_t write(const uint8_t *buffer, size_t size) override;
    using Print::write;

private:
    // JWPLC_TFTSprite::push() comparte el lock/batch de la TFT global.
    friend class JWPLC_TFTSprite;

    bool _ready;
    // NULL = sin batch. La tarea propietaria se publica de forma atomica.
    // No se expone al sketch ni cambia la API publica.
    std::atomic<void *> _batchOwner;
    uint8_t _textSize;
    uint16_t _textColor;
    uint16_t _textBackground;
    bool _textBackgroundEnabled;
    bool _wrapX;
    bool _wrapY;
    int16_t _cursorX;
    int16_t _cursorY;

    bool acquireForOperation(uint32_t timeoutMs);
    void releaseAfterOperation();
    void syncTextState();
    void syncCursorState();
};

// --- 0.4.0: sprites ------------------------------------------------------
// Lienzo en RAM: se dibuja sin tocar el bus SPI y se envía a la TFT de una
// vez con push(). Evita parpadeos y barridos al redibujar zonas que cambian
// (mapa FBD, listas con scroll, tendencias).
//
// Profundidad de color y RAM aproximada para un área de 320x140:
//   16 bits: RGB565 directo           ~87.5 KB  (sólo zonas pequeñas)
//    8 bits: RGB332 (colores RGB565 convertidos)  ~43.8 KB
//    4 bits: paleta de 16 colores (los colores son ÍNDICES 0..15)  ~21.9 KB
//    1 bit : monocromo (0 = fondo, 1 = tinta)  ~5.5 KB
// La memoria se reserva en create() y se libera en destroy() o al destruir
// el objeto. Dibujar en el sprite no necesita el bus; push() sí.
class JWPLC_TFTSprite
{
public:
    JWPLC_TFTSprite();
    ~JWPLC_TFTSprite();

    JWPLC_TFTSprite(const JWPLC_TFTSprite &) = delete;
    JWPLC_TFTSprite &operator=(const JWPLC_TFTSprite &) = delete;

    /// Reserva el sprite de width x height píxeles (colorDepth 16, 8, 4 o 1). false si no hay memoria.
    bool create(int16_t width, int16_t height, uint8_t colorDepth = 16);
    /// Libera la memoria del sprite.
    void destroy();
    /// true si el sprite tiene memoria reservada.
    bool created() const;
    /// Ancho del sprite en píxeles.
    int16_t width() const;
    /// Alto del sprite en píxeles.
    int16_t height() const;
    /// Bits por píxel del sprite (16, 8, 4 o 1).
    uint8_t colorDepth() const;

    /// Sólo con colorDepth 4: asigna el color RGB565 del índice 0..15.
    void setPaletteColor(uint8_t index, uint16_t color);

    /// Pinta todo el sprite de un color.
    void fill(uint16_t color);
    /// Rectángulo relleno en x, y de w x h píxeles.
    void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
    /// Borde de rectángulo en x, y de w x h píxeles.
    void drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
    /// Rectángulo relleno con esquinas redondeadas (radius).
    void fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t radius, uint16_t color);
    /// Borde de rectángulo con esquinas redondeadas (radius).
    void drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t radius, uint16_t color);
    /// Círculo relleno con centro en x, y.
    void fillCircle(int16_t x, int16_t y, int16_t radius, uint16_t color);
    /// Borde de círculo con centro en x, y.
    void drawCircle(int16_t x, int16_t y, int16_t radius, uint16_t color);
    /// Triángulo relleno con vértices (x0, y0), (x1, y1), (x2, y2).
    void fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t color);
    /// Línea horizontal desde x, y de w píxeles.
    void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color);
    /// Línea vertical desde x, y de h píxeles.
    void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color);
    /// Línea de (x0, y0) a (x1, y1).
    void drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color);
    // En sprites de 16 y 8 bits el borde se suaviza contra `background`; en 4
    // y 1 bit se dibuja sin suavizado (los colores son índices).
    /// Línea gruesa (width); en sprites de 16 y 8 bits el borde se suaviza contra background.
    void drawWideLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t width, uint16_t color, uint16_t background = JWPLC_TFT_BLACK);
    /// Un píxel en x, y.
    void drawPixel(int16_t x, int16_t y, uint16_t color);

    /// 0.5.0: desplaza todo el contenido dx, dy píxeles (negativo = hacia la
    /// izquierda o hacia arriba) y rellena el hueco con fillColor. Es el
    /// scroll de región: se mueve lo ya dibujado, se pinta solo lo nuevo y se
    /// envía con push().
    void scroll(int16_t dx, int16_t dy, uint16_t fillColor = 0);

    /// Fuente activa para print() y drawString(). Con FreeFonts el origen de print()/setCursor() es la línea base; drawString() con datum TOP_* no. Restaurar JWPLC_FONT_GLCD al terminar (JWPLC_Display dibuja en GLCD).
    void setFont(const JWPLC_TFTFont &font);
    /// Color del texto; con dos colores, también el fondo (para borrar lo anterior).
    void setTextColor(uint16_t foreground, uint16_t background);
    /// Color del texto; con dos colores, también el fondo (para borrar lo anterior).
    void setTextColor(uint16_t foreground);   // fondo transparente
    /// Punto de anclaje de drawString(): DATUM_TOP_LEFT, DATUM_MIDDLE_CENTER…
    void setTextDatum(JWPLC_TFTDatum datum);
    /// Tamaño del texto (1 = normal, 2 = doble…).
    void setTextSize(uint8_t size);
    /// Dibuja texto en el sprite anclado en (x, y) según el datum. Devuelve el ancho dibujado.
    int16_t drawString(const char *text, int16_t x, int16_t y);
    /// Ancho en píxeles que ocupará text con la fuente activa.
    int16_t textWidth(const char *text);
    /// Alto en píxeles de la fuente activa.
    int16_t fontHeight();

    /// Envía el sprite a la TFT con su esquina en (x, y). Respeta el recorte
    /// activo. La variante con `transparent` no pinta ese color.
    bool push(int16_t x, int16_t y, uint32_t timeoutMs = 50);
    /// Envía el sprite a la TFT en (x, y) sin pintar el color transparent.
    bool push(int16_t x, int16_t y, uint16_t transparent, uint32_t timeoutMs);

private:
    void *_impl;
    uint8_t _depth;
};

extern JWPLC_TFTClass JWPLC_TFT;

#endif // JWPLC_TFT_H
