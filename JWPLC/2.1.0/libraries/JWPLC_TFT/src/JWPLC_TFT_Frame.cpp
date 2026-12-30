// JWPLC_TFT_Frame.cpp: búfer de pantalla en PSRAM y envío por DMA de la v3 (ver el .h).
#include "JWPLC_TFT_Frame.h"

#if defined(JWPLC_TFT_HAS_FRAME)

#include <Arduino.h>
#include <SPI.h>
#include <string.h>

#include <esp_heap_caps.h>
#include <esp_system.h>
#include <esp32-hal-periman.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "jwplc_peripherals.h"
#include "jwplc_spi_bus.h"
#include "tft_setup.h"

#if !defined(JWSIM)
#include <esp_private/gdma.h>
#include <hal/dma_types.h>
#include <hal/spi_ll.h>
#include <soc/gdma_channel.h>
#endif

// Núcleo 0 (propietario, 29/12/2026, a condición de que el WiFi conserve la prioridad; medido en placa el 30/12): así la
// pantalla no compite con loop(). Prioridad 1: la pila WiFi y TCP/IP pasan antes; se turna con las tareas de
// HTTP, MQTT, web y microSD, que también son de prioridad 1. Mientras el GDMA envía, la tarea duerme.
// Los tres valores se pueden cambiar al compilar, para el banco.
#ifndef JWPLC_TFT_FRAME_CORE
#define JWPLC_TFT_FRAME_CORE 0
#endif
#ifndef JWPLC_TFT_FRAME_PRIO
#define JWPLC_TFT_FRAME_PRIO 1
#endif
#ifndef JWPLC_TFT_FRAME_DMA
#define JWPLC_TFT_FRAME_DMA 1 // 0 = la CPU envía los píxeles
#endif

volatile bool jwplcFrameOn = false;

namespace
{
constexpr uint16_t MAX_ROWS = 320;
constexpr uint32_t DESC_BYTES = 4092;                    // máximo por descriptor, múltiplo de 4
constexpr uint32_t BOUNCE_BYTES = 2 * DESC_BYTES;        // 8184 B = 0,82 ms a 80 MHz
constexpr uint32_t BOUNCE_PIXELS = BOUNCE_BYTES / 2;
constexpr uint8_t SCAN_ROWS = 32;                        // filas comparadas por toma del candado
constexpr uint32_t DMA_TIMEOUT_MS = 100;
constexpr uint16_t MAX_GLYPH = 48;                       // ancho máximo de un carácter de la lista, en píxeles

uint16_t *g_frame = nullptr; // lo dibujado, en el orden de bytes del cable
uint16_t *g_shown = nullptr; // lo que ya muestra el panel
uint16_t *g_bounce = nullptr;
int32_t g_w = 0;
int32_t g_h = 0;

SemaphoreHandle_t g_lock = nullptr;
TaskHandle_t g_task = nullptr;

// Trozos de 16 píxeles tocados en cada fila desde el último envío (bit 0 = los de la izquierda). Lo protege g_lock.
// Dos campos lejanos de la misma fila salen en dos rectángulos, sin mandar lo que hay entre ellos.
constexpr uint8_t TILE_SHIFT = 4;
constexpr int32_t MAX_WIDTH = 32 << TILE_SHIFT;
uint32_t g_tiles[MAX_ROWS];
volatile bool g_dirty = false;
volatile bool g_sending = false;
uint16_t g_scan = 0; // siguiente fila que revisa el envío: recorre en círculo para no dejar filas atrás
uint8_t g_stay = 0;  // rectángulos seguidos que empezaron en la misma fila

JWPLC_FrameStats g_stats = {};

// Estado del decodificador (lo que el ST7789 recuerda).
bool s_command = false;
uint8_t s_cmd = 0;
uint8_t s_np = 0;
uint8_t s_par[4];
int32_t s_xs = 0, s_xe = 0, s_ys = 0, s_ye = 0;
int32_t s_x = 0, s_y = 0;
bool s_ram = false;
bool s_half = false;
uint8_t s_first = 0;

// Dibujar una página entera en la PSRAM ocupa ~20 ms de CPU. La tarea del sistema tiene más prioridad que el loop() y comparte su
// núcleo: cada SLICE_US de dibujo seguido le cede el paso. El candado no se suelta, así nadie dibuja en medio de la página.
constexpr uint32_t SLICE_US = 1500;
constexpr uint32_t SLICE_WORK = 1024; // píxeles (más un costo fijo por tramo) entre miradas al reloj
uint32_t g_work = 0;
constexpr uint32_t OP_WORK = 128;     // lo que cuenta anotar un relleno o un carácter
uint32_t g_sliceStart = 0;

inline void worked(uint32_t amount)
{
    g_work += amount;
    if (g_work < SLICE_WORK)
    {
        return;
    }
    g_work = 0;
    if ((uint32_t)(micros() - g_sliceStart) >= SLICE_US)
    {
        jwplcSystemPause();
        g_sliceStart = micros();
    }
}

inline void drawn(uint32_t pixels) { worked(pixels + 16); }

// Bits de los trozos que tocan los píxeles [a, b), con b > a.
inline uint32_t tileMask(int32_t a, int32_t b)
{
    return (0xFFFFFFFFUL << (a >> TILE_SHIFT)) & (0xFFFFFFFFUL >> (31 - ((b - 1) >> TILE_SHIFT)));
}

inline uint16_t swap16(uint16_t v) { return (uint16_t)(v << 8 | v >> 8); }

// Tramo de la ventana que sigue en la fila actual: destino, píxeles visibles y salto de los que quedan fuera.
struct Run
{
    uint16_t *dst;
    uint32_t skip;
    uint32_t visible;
};

// Toma hasta n píxeles de la fila actual, los marca como tocados y avanza el cursor. Devuelve cuántos tomó (0 = fin).
uint32_t nextRun(uint32_t n, Run *run)
{
    if (s_y > s_ye || s_xe < s_xs)
    {
        return 0; // el ST7789 descarta lo que sobra de la ventana
    }
    uint32_t span = (uint32_t)(s_xe - s_x + 1);
    if (span > n)
    {
        span = n;
    }
    const int32_t a = s_x < 0 ? 0 : s_x;
    int32_t b = s_x + (int32_t)span;
    if (b > g_w)
    {
        b = g_w;
    }
    run->visible = 0;
    if (s_y >= 0 && s_y < g_h && b > a)
    {
        run->dst = g_frame + s_y * g_w + a;
        run->skip = (uint32_t)(a - s_x);
        run->visible = (uint32_t)(b - a);
        g_tiles[s_y] |= tileMask(a, b);
        g_dirty = true;
        g_stats.drawn += run->visible;
    }
    s_x += (int32_t)span;
    if (s_x > s_xe)
    {
        s_x = s_xs;
        s_y++;
    }
    return span;
}

void drawAllNow();
bool addFill(uint16_t wire, uint32_t len);

void putFill(uint16_t wire, uint32_t n)
{
    if (addFill(wire, n))
    {
        return;
    }
    drawAllNow();
    Run run;
    while (n)
    {
        const uint32_t taken = nextRun(n, &run);
        if (taken == 0)
        {
            return;
        }
        n -= taken;
        uint16_t *p = run.dst;
        uint32_t k = run.visible;
        if (k && ((uintptr_t)p & 2))
        {
            *p++ = wire;
            k--;
        }
        const uint32_t pair = ((uint32_t)wire << 16) | wire;
        uint32_t *q = (uint32_t *)p;
        for (uint32_t i = k >> 1; i; i--)
        {
            *q++ = pair;
        }
        if (k & 1)
        {
            *(uint16_t *)q = wire;
        }
        drawn(run.visible);
    }
}

// ---------------------------------------------------------------- lista de dibujo
// Escribir en la PSRAM cuesta más por la espera de la memoria que por el trabajo (medido el 30/12: ~0,1 ms por carácter ×2).
// Los rellenos y los caracteres se anotan aquí, en RAM interna, y los dibuja la tarea de envío en su núcleo. Todo lo protege
// g_lock y se dibuja en orden; lo que no entra en la lista (imágenes, otras fuentes) primero la vacía.
struct DrawOp
{
    int16_t x, y;
    uint16_t w, h;             // relleno: tamaño; carácter: celda en puntos de la fuente
    uint16_t wire, background; // en el orden del cable
    uint8_t size;              // 0 = relleno; si no, píxeles por punto de la fuente
    bool columns;              // la fuente guarda columnas (GLCD) o filas
    const uint8_t *bits;       // en la flash
};
constexpr uint16_t MAX_OPS = 192;
constexpr uint16_t MAX_FILL = 4096; // píxeles de un relleno que se dibujan de una vez
DrawOp g_ops[MAX_OPS];
uint16_t g_opHead = 0; // siguiente por dibujar
volatile uint16_t g_opCount = 0;

// Marca [a, b) de la fila y devuelve dónde empieza la fila en el búfer.
inline uint16_t *touchRow(int32_t y, int32_t a, int32_t b)
{
    g_tiles[y] |= tileMask(a, b);
    g_stats.drawn += (uint32_t)(b - a);
    return g_frame + y * g_w;
}

void drawOp(const DrawOp &op)
{
    const int32_t scale = op.size == 0 ? 1 : op.size;
    const int32_t a = op.x < 0 ? 0 : op.x;
    int32_t b = op.x + (int32_t)op.w * scale;
    if (b > g_w)
    {
        b = g_w;
    }
    if (b <= a)
    {
        return;
    }
    const size_t bytes = (size_t)(b - a) * 2;
    uint16_t line[MAX_GLYPH];
    for (int32_t row = 0; row < (int32_t)op.h; row++)
    {
        if (op.size != 0)
        {
            uint16_t *p = line;
            for (uint16_t k = 0; k < op.w; k++)
            {
                const bool on = op.columns ? (k < 5 && ((op.bits[k] >> row) & 1))
                                           : ((op.bits[row * ((op.w + 6) >> 3) + (k >> 3)] & (0x80 >> (k & 7))) != 0 &&
                                              (k >> 3) < ((op.w + 6) >> 3));
                const uint16_t v = on ? op.wire : op.background;
                for (int32_t i = 0; i < scale; i++)
                {
                    *p++ = v;
                }
            }
        }
        for (int32_t i = 0; i < scale; i++)
        {
            const int32_t y = op.y + row * scale + i;
            if (y < 0 || y >= g_h)
            {
                continue;
            }
            uint16_t *dst = touchRow(y, a, b) + a;
            if (op.size != 0)
            {
                memcpy(dst, line + (a - op.x), bytes);
                continue;
            }
            uint32_t n = (uint32_t)(b - a);
            if ((uintptr_t)dst & 2)
            {
                *dst++ = op.wire;
                n--;
            }
            uint32_t *q = (uint32_t *)dst;
            const uint32_t pair = (uint32_t)op.wire << 16 | op.wire;
            for (uint32_t k = n >> 1; k; k--)
            {
                *q++ = pair;
            }
            if (n & 1)
            {
                *(uint16_t *)q = op.wire;
            }
        }
    }
    g_dirty = true;
}

// Dibuja lo anotado hasta vaciar la lista o pasar maxUs. Devuelve true si queda algo.
bool drawPending(uint32_t maxUs)
{
    if (g_opCount == 0)
    {
        return false;
    }
    const uint32_t t0 = micros();
    uint32_t work = 0; // píxeles más un costo fijo: el reloj no se mira en cada operación
    while (g_opCount)
    {
        DrawOp &next = g_ops[g_opHead];
        DrawOp op = next;
        // Un relleno grande (el fondo de una página son ~8 ms) va por franjas, para soltar el candado entre una y otra.
        const uint16_t strip = op.w >= MAX_FILL ? 1 : (uint16_t)(MAX_FILL / op.w);
        const bool partial = op.size == 0 && op.h > strip;
        if (partial)
        {
            op.h = strip;
            next.y = (int16_t)(next.y + strip);
            next.h = (uint16_t)(next.h - strip);
        }
        drawOp(op);
        const uint32_t scale = op.size == 0 ? 1 : op.size;
        work += 16 + (uint32_t)op.w * op.h * scale * scale;
        if (!partial)
        {
            g_opHead = (uint16_t)((g_opHead + 1) % MAX_OPS);
            g_opCount = (uint16_t)(g_opCount - 1);
        }
        if (work >= 512)
        {
            work = 0;
            if ((uint32_t)(micros() - t0) >= maxUs)
            {
                break;
            }
        }
    }
    return g_opCount != 0;
}

// Desde quien dibuja: deja la lista vacía, cediendo el paso igual que al dibujar directo.
void drawAllNow()
{
    while (g_opCount)
    {
        drawPending(0); // un trozo de 512 píxeles o algo más
        worked(512);
    }
}

void addOp(const DrawOp &op)
{
    // Anotar no pinta, pero preparar una página entera (textos, formatos) también es tiempo que se le quita a loop().
    worked(OP_WORK);
    while (g_opCount == MAX_OPS)
    {
        drawPending(0); // solo hace lugar: el resto lo sigue dibujando el otro núcleo
        worked(512);
    }
    g_ops[(g_opHead + g_opCount) % MAX_OPS] = op;
    g_opCount = (uint16_t)(g_opCount + 1);
}

// Si lo que falta de la ventana es la ventana entera de un color, lo anota como relleno.
bool addFill(uint16_t wire, uint32_t len)
{
    const int32_t w = s_xe - s_xs + 1;
    const int32_t h = s_ye - s_ys + 1;
    if (w <= 0 || h <= 0 || s_x != s_xs || s_y != s_ys || len != (uint32_t)w * (uint32_t)h)
    {
        return false;
    }
    s_y = s_ye + 1;
    addOp({(int16_t)s_xs, (int16_t)s_ys, (uint16_t)w, (uint16_t)h, wire, 0, 0, false, nullptr});
    return true;
}

void feedByte(uint8_t b)
{
    if (s_command)
    {
        s_cmd = b;
        s_np = 0;
        s_half = false;
        s_ram = (b == 0x2C);
        if (s_ram)
        {
            s_x = s_xs;
            s_y = s_ys;
        }
        return;
    }
    if (s_ram)
    {
        if (!s_half)
        {
            s_first = b;
            s_half = true;
        }
        else
        {
            s_half = false;
            putFill((uint16_t)(s_first | (uint16_t)b << 8), 1); // primer byte del cable = byte bajo en memoria
        }
        return;
    }
    if ((s_cmd == 0x2A || s_cmd == 0x2B) && s_np < 4)
    {
        s_par[s_np++] = b;
        if (s_np == 4)
        {
            const int32_t from = (int32_t)((uint16_t)s_par[0] << 8 | s_par[1]);
            const int32_t to = (int32_t)((uint16_t)s_par[2] << 8 | s_par[3]);
            if (s_cmd == 0x2A)
            {
                s_xs = from;
                s_xe = to;
            }
            else
            {
                s_ys = from;
                s_ye = to;
            }
        }
    }
}

// ---------------------------------------------------------------- envío
struct Rect
{
    uint16_t x, y, w, h;
};

// Olvida los trozos de la fila que quedaron igual a lo que muestra el panel. Devuelve los que sí cambiaron.
uint32_t checkRow(uint16_t y)
{
    uint32_t left = g_tiles[y];
    if (left == 0)
    {
        return 0;
    }
    const uint16_t *f = g_frame + (uint32_t)y * (uint32_t)g_w;
    const uint16_t *s = g_shown + (uint32_t)y * (uint32_t)g_w;
    uint32_t changed = 0;
    while (left)
    {
        const uint32_t t = (uint32_t)__builtin_ctz(left);
        left &= left - 1;
        const int32_t from = (int32_t)(t << TILE_SHIFT);
        const int32_t n = g_w - from < (1 << TILE_SHIFT) ? g_w - from : (1 << TILE_SHIFT);
        if (memcmp(f + from, s + from, (size_t)n * 2) != 0)
        {
            changed |= 1UL << t;
        }
    }
    g_tiles[y] = changed;
    return changed;
}

// Trozos seguidos de mask que incluyen al trozo t.
uint32_t runAround(uint32_t mask, uint32_t t)
{
    uint32_t run = 1UL << t;
    for (uint32_t b = run << 1; b & mask; b <<= 1)
    {
        run |= b;
    }
    for (uint32_t b = run >> 1; t > 0 && (b & mask & ~run); b >>= 1)
    {
        run |= b;
        t--;
    }
    return run;
}

// Píxeles [x0, x1) que cambiaron dentro de esos trozos (cada extremo tiene al menos uno).
void trimRun(uint16_t y, uint32_t run, uint16_t *x0, uint16_t *x1)
{
    const uint16_t *f = g_frame + (uint32_t)y * (uint32_t)g_w;
    const uint16_t *s = g_shown + (uint32_t)y * (uint32_t)g_w;
    int32_t a = __builtin_ctz(run) << TILE_SHIFT;
    int32_t b = (32 - __builtin_clz(run)) << TILE_SHIFT;
    if (b > g_w)
    {
        b = g_w;
    }
    while (a < b - 1 && f[a] == s[a])
    {
        a++;
    }
    while (b - 1 > a && f[b - 1] == s[b - 1])
    {
        b--;
    }
    *x0 = (uint16_t)a;
    *x1 = (uint16_t)b;
}

// Con g_lock tomado: junta filas seguidas en un rectángulo que quepa en el búfer intermedio y lo copia.
// false = no encontró nada en este tramo; g_dirty dice si queda algo por revisar.
bool collect(Rect *out)
{
    uint16_t y = g_scan;
    uint16_t seen = 0;
    while (seen < SCAN_ROWS && checkRow(y) == 0)
    {
        y = (uint16_t)((y + 1) % g_h);
        seen++;
    }
    if (seen == SCAN_ROWS)
    {
        g_scan = y;
        g_dirty = false;
        for (int32_t i = 0; i < g_h; i++)
        {
            if (g_tiles[i] != 0)
            {
                g_dirty = true;
                break;
            }
        }
        return false;
    }

    uint16_t x0;
    uint16_t x1;
    uint32_t run = runAround(g_tiles[y], (uint32_t)__builtin_ctz(g_tiles[y]));
    trimRun(y, run, &x0, &x1);
    g_tiles[y] &= ~run;
    uint32_t changed = (uint32_t)(x1 - x0);
    uint16_t rows = 1;
    while (y + rows < g_h && rows < SCAN_ROWS)
    {
        const uint16_t r = (uint16_t)(y + rows);
        const uint32_t mask = checkRow(r);
        const uint32_t under = mask & tileMask(x0, x1); // solo lo que sigue debajo del rectángulo
        if (under == 0)
        {
            break;
        }
        run = runAround(mask, (uint32_t)__builtin_ctz(under));
        uint16_t from;
        uint16_t to;
        trimRun(r, run, &from, &to);
        const uint16_t a = from < x0 ? from : x0;
        const uint16_t b = to > x1 ? to : x1;
        const uint32_t area = (uint32_t)(b - a) * (uint32_t)(rows + 1);
        const uint32_t sum = changed + (uint32_t)(to - from);
        // Abrir otra ventana cuesta como ~100 píxeles: se junta mientras no se manden muchos de más.
        if (area > BOUNCE_PIXELS || area > sum + sum / 2 + 100)
        {
            break;
        }
        x0 = a;
        x1 = b;
        changed = sum;
        g_tiles[r] &= ~run;
        rows++;
    }

    const uint32_t w = (uint32_t)(x1 - x0);
    for (uint16_t i = 0; i < rows; i++)
    {
        const uint32_t at = (uint32_t)(y + i) * (uint32_t)g_w + x0;
        uint16_t *line = g_bounce + (uint32_t)i * w;
        memcpy(line, g_frame + at, w * 2);
        memcpy(g_shown + at, line, w * 2);
    }
    // Si en la fila queda otro tramo (el campo de al lado), sigue con él; con un tope, para no dejar filas atrás.
    if (g_tiles[y] != 0 && g_stay < 8)
    {
        g_scan = y;
        g_stay++;
    }
    else
    {
        g_scan = (uint16_t)((y + rows) % g_h);
        g_stay = 0;
    }
    *out = {x0, y, (uint16_t)w, rows};
    return true;
}

#if !defined(JWSIM)
gdma_channel_handle_t g_dma = nullptr;
dma_descriptor_t *g_desc = nullptr;
SemaphoreHandle_t g_dmaDone = nullptr;

bool onDmaEof(gdma_channel_handle_t, gdma_event_data_t *, void *)
{
    BaseType_t wake = pdFALSE;
    xSemaphoreGiveFromISR(g_dmaDone, &wake);
    return wake == pdTRUE;
}

// Se llama desde la tarea de envío, para que la interrupción quede en su núcleo.
bool dmaBegin()
{
    g_dmaDone = xSemaphoreCreateBinary();
    g_desc = (dma_descriptor_t *)heap_caps_calloc(2, sizeof(dma_descriptor_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (g_dmaDone == nullptr || g_desc == nullptr)
    {
        return false;
    }
    gdma_channel_alloc_config_t cfg = {};
    cfg.direction = GDMA_CHANNEL_DIRECTION_TX;
    if (gdma_new_ahb_channel(&cfg, &g_dma) != ESP_OK)
    {
        g_dma = nullptr;
        return false;
    }
    gdma_trigger_t trigger = {};
    trigger.periph = GDMA_TRIG_PERIPH_SPI;
    trigger.instance_id = SOC_GDMA_TRIG_PERIPH_SPI3;
    trigger.bus_id = SOC_GDMA_TRIG_PERIPH_SPI3_BUS;
    gdma_strategy_config_t strategy = {};
    strategy.eof_till_data_popped = true;
    gdma_transfer_config_t transfer = {};
    transfer.max_data_burst_size = 16;
    gdma_tx_event_callbacks_t cbs = {};
    cbs.on_trans_eof = onDmaEof;
    return gdma_connect(g_dma, trigger) == ESP_OK &&
           gdma_apply_strategy(g_dma, &strategy) == ESP_OK &&
           gdma_config_transfer(g_dma, &transfer) == ESP_OK &&
           gdma_register_tx_event_callbacks(g_dma, &cbs, nullptr) == ESP_OK;
}

// Envía el búfer intermedio con la ventana ya abierta. La tarea duerme mientras el GDMA alimenta al SPI3.
bool dmaSend(uint32_t bytes)
{
    spi_dev_t *hw = &GPSPI3;
    uint32_t left = bytes;
    for (uint8_t i = 0; i < 2 && left; i++)
    {
        const uint32_t n = left > DESC_BYTES ? DESC_BYTES : left;
        left -= n;
        dma_descriptor_t &d = g_desc[i];
        d.dw0.size = (n + 3) & ~3u;
        d.dw0.length = n;
        d.dw0.err_eof = 0;
        d.dw0.suc_eof = left == 0;
        d.dw0.owner = DMA_DESCRIPTOR_BUFFER_OWNER_DMA;
        d.buffer = (uint8_t *)g_bounce + i * DESC_BYTES;
        d.next = left ? &g_desc[i + 1] : nullptr;
    }

    const uint32_t user = hw->user.val; // SPIClass y la FRAM esperan encontrar el bus como lo dejaron
    xSemaphoreTake(g_dmaDone, 0);
    gdma_reset(g_dma);
    spi_ll_enable_miso(hw, 0);
    spi_ll_enable_mosi(hw, 1);
    spi_ll_set_half_duplex(hw, true);
    spi_ll_dma_tx_fifo_reset(hw);
    spi_ll_cpu_tx_fifo_reset(hw);
    spi_ll_outfifo_empty_clr(hw);
    spi_ll_dma_tx_enable(hw, true);
    spi_ll_set_mosi_bitlen(hw, bytes * 8);
    spi_ll_clear_int_stat(hw);
    bool ok = gdma_start(g_dma, (intptr_t)&g_desc[0]) == ESP_OK;
    if (ok)
    {
        spi_ll_apply_config(hw);
        spi_ll_user_start(hw);
        xSemaphoreTake(g_dmaDone, pdMS_TO_TICKS(DMA_TIMEOUT_MS));
        // El EOF llega cuando el GDMA entregó todo; al SPI le quedan unos bytes de su FIFO.
        const uint32_t t0 = micros();
        while (!spi_ll_usr_is_done(hw) && (uint32_t)(micros() - t0) < 2000)
        {
        }
        ok = spi_ll_usr_is_done(hw);
        if (hw->dma_int_raw.outfifo_empty_err)
        {
            g_stats.underflows++;
        }
    }
    if (!ok)
    {
        gdma_stop(g_dma);
        gdma_reset(g_dma);
    }
    spi_ll_dma_tx_enable(hw, false);
    spi_ll_dma_tx_fifo_reset(hw);
    spi_ll_cpu_tx_fifo_reset(hw);
    spi_ll_clear_int_stat(hw);
    hw->user.val = user;
    spi_ll_apply_config(hw);
    return ok;
}
#endif

void sendCommand(uint8_t c)
{
    digitalWrite(TFT_DC, LOW);
    JWPLC_SPI_PANEL.write(c);
    digitalWrite(TFT_DC, HIGH);
}

void openWindow(const Rect &r)
{
    sendCommand(0x2A);
    JWPLC_SPI_PANEL.write32((uint32_t)r.x << 16 | (uint32_t)(r.x + r.w - 1));
    sendCommand(0x2B);
    JWPLC_SPI_PANEL.write32((uint32_t)r.y << 16 | (uint32_t)(r.y + r.h - 1));
    sendCommand(0x2C);
}

void sendRect(const Rect &r)
{
    const uint32_t bytes = (uint32_t)r.w * (uint32_t)r.h * 2;
    jwplcPanelSPI_acquire(0xFFFFFFFFUL);
    const uint32_t t0 = micros();
    jwplcSPI_prepareForTFT();
    JWPLC_SPI_PANEL.beginTransaction(SPISettings(SPI_FREQUENCY, MSBFIRST, TFT_SPI_MODE));
    digitalWrite(TFT_CS, LOW);
    openWindow(r);
    bool sent = false;
#if !defined(JWSIM)
    if (g_stats.dma && bytes > 64) // hasta 64 B caben en el FIFO del SPI
    {
        sent = dmaSend(bytes);
        if (!sent)
        {
            g_stats.dmaErrors++;
            if (g_stats.dmaErrors >= 3)
            {
                g_stats.dma = false;
            }
            digitalWrite(TFT_CS, HIGH);
            digitalWrite(TFT_CS, LOW);
            openWindow(r);
        }
    }
#endif
    if (!sent)
    {
        JWPLC_SPI_PANEL.writeBytes((const uint8_t *)g_bounce, bytes);
    }
    digitalWrite(TFT_CS, HIGH);
    JWPLC_SPI_PANEL.endTransaction();
    const uint32_t us = micros() - t0;
    jwplcPanelSPI_release();
    g_stats.rects++;
    g_stats.pixels += bytes / 2;
    if (us > g_stats.maxBusUs)
    {
        g_stats.maxBusUs = us;
    }
}

// Antes de un reinicio por software, deja que el panel termine de mostrar el último dibujo (p. ej. «REINICIANDO»).
void flushBeforeRestart()
{
    const uint32_t t0 = millis();
    while ((g_opCount || g_dirty || g_sending) && (uint32_t)(millis() - t0) < 150)
    {
        vTaskDelay(1);
    }
}

void frameTask(void *)
{
#if !defined(JWSIM)
    g_stats.dma = JWPLC_TFT_FRAME_DMA && dmaBegin();
#endif
    bool lit = false;
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        bool sent = false;
        bool more = true;
        while (more)
        {
            Rect r;
            xSemaphoreTake(g_lock, portMAX_DELAY);
            const uint32_t t0 = micros();
            // Primero lo anotado, de a poco para no retener el candado; recién con todo dibujado se envía.
            const bool pending = drawPending(500);
            const bool found = !pending && collect(&r);
            more = pending || found || g_dirty;
            g_sending = more;
            const uint32_t us = micros() - t0;
            xSemaphoreGive(g_lock);
            if (us > g_stats.maxCopyUs)
            {
                g_stats.maxCopyUs = us;
            }
            if (found)
            {
                sendRect(r);
                sent = true;
                jwplcPanelSPI_yield();
            }
        }
        if (sent && !lit)
        {
            // Primera imagen completa: recién ahora la luz. Si JWPLC_Display ya la maneja por PWM, esto no la cambia.
            lit = true;
            if (perimanGetPinBusType(JWPLC_TFT_BL) == ESP32_BUS_TYPE_GPIO)
            {
                digitalWrite(JWPLC_TFT_BL, HIGH);
            }
        }
    }
}
} // namespace

void jwplcFrameCommand(bool command) { s_command = command; }

void jwplcFrameWrite(uint32_t wireBits, uint8_t bits)
{
    if (s_ram && !s_command && !s_half && bits >= 16)
    {
        putFill((uint16_t)wireBits, 1);
        if (bits == 32)
        {
            putFill((uint16_t)(wireBits >> 16), 1);
        }
        return;
    }
    for (uint8_t i = 0; i < bits; i = (uint8_t)(i + 8))
    {
        feedByte((uint8_t)(wireBits >> i));
    }
}

void jwplcFrameBlock(uint16_t color, uint32_t len)
{
    if (s_ram)
    {
        s_half = false;
        putFill(swap16(color), len);
    }
}

void jwplcFramePixels(const void *data, uint32_t len, bool hostOrder)
{
    if (!s_ram)
    {
        return;
    }
    s_half = false;
    drawAllNow();
    const uint8_t *src = (const uint8_t *)data;
    Run run;
    while (len)
    {
        const uint32_t taken = nextRun(len, &run);
        if (taken == 0)
        {
            return;
        }
        len -= taken;
        if (run.visible)
        {
            const uint8_t *from = src + run.skip * 2;
            memcpy(run.dst, from, run.visible * 2);
            if (hostOrder)
            {
                for (uint32_t i = 0; i < run.visible; i++)
                {
                    run.dst[i] = swap16(run.dst[i]);
                }
            }
        }
        src += taken * 2;
        drawn(run.visible);
    }
}

bool jwplcFrameGlyph(int32_t x, int32_t y, uint16_t w, uint16_t h, uint8_t size, const uint8_t *bits, bool columns,
                     uint16_t color, uint16_t background)
{
    if (size == 0 || (uint32_t)w * size > MAX_GLYPH)
    {
        return false;
    }
    addOp({(int16_t)x, (int16_t)y, w, h, swap16(color), swap16(background), size, columns, bits});
    return true;
}

bool jwplcFrameLock(uint32_t timeoutMs)
{
    // Una página completa retiene el candado unos 40 ms: un dibujo del loop() espera su turno en vez de perderse.
    if (timeoutMs != 0 && timeoutMs < 200)
    {
        timeoutMs = 200;
    }
    const TickType_t ticks = timeoutMs == 0xFFFFFFFFUL ? portMAX_DELAY : pdMS_TO_TICKS(timeoutMs);
    return xSemaphoreTake(g_lock, ticks) == pdTRUE;
}

void jwplcFrameUnlock()
{
    const bool wake = g_dirty || g_opCount;
    xSemaphoreGive(g_lock);
    if (wake)
    {
        xTaskNotifyGive(g_task);
    }
}

void jwplcFrameStats(JWPLC_FrameStats *out, bool reset)
{
    if (out != nullptr)
    {
        *out = g_stats;
    }
    if (reset)
    {
        g_stats.rects = 0;
        g_stats.pixels = 0;
        g_stats.drawn = 0;
        g_stats.maxBusUs = 0;
        g_stats.maxCopyUs = 0;
    }
}

uint32_t jwplcFrameHash(uint32_t *different, uint32_t timeoutMs)
{
    const uint32_t t0 = millis();
    while (jwplcFrameOn)
    {
        xSemaphoreTake(g_lock, portMAX_DELAY);
        if (!g_opCount && !g_dirty && !g_sending)
        {
            uint32_t hash = 2166136261UL;
            uint32_t wrong = 0;
            const uint32_t n = (uint32_t)g_w * (uint32_t)g_h;
            for (uint32_t i = 0; i < n; i++)
            {
                hash = (hash ^ g_frame[i]) * 16777619UL;
                wrong += g_frame[i] != g_shown[i];
            }
            xSemaphoreGive(g_lock);
            if (different != nullptr)
            {
                *different = wrong;
            }
            return hash == 0 ? 1 : hash;
        }
        xSemaphoreGive(g_lock);
        if ((uint32_t)(millis() - t0) >= timeoutMs)
        {
            break;
        }
        delay(1);
    }
    return 0;
}

bool jwplcFrameStart(uint16_t width, uint16_t height)
{
    if (jwplcFrameOn)
    {
        return true;
    }
    if (width == 0 || height == 0 || height > MAX_ROWS || width > MAX_WIDTH)
    {
        return false;
    }
    const uint32_t bytes = (uint32_t)width * (uint32_t)height * 2;
    g_frame = (uint16_t *)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM);
    g_shown = (uint16_t *)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM);
    g_bounce = (uint16_t *)heap_caps_malloc(BOUNCE_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    g_lock = xSemaphoreCreateMutex();
    g_w = width;
    g_h = height;
    if (g_frame == nullptr || g_shown == nullptr || g_bounce == nullptr || g_lock == nullptr ||
        xTaskCreatePinnedToCore(frameTask, "jwplcTFT", 3072, nullptr, JWPLC_TFT_FRAME_PRIO, &g_task,
                                JWPLC_TFT_FRAME_CORE) != pdPASS)
    {
        heap_caps_free(g_frame);
        heap_caps_free(g_shown);
        heap_caps_free(g_bounce);
        if (g_lock != nullptr)
        {
            vSemaphoreDelete(g_lock);
        }
        g_frame = g_shown = g_bounce = nullptr;
        g_lock = nullptr;
        return false;
    }
    esp_register_shutdown_handler(flushBeforeRestart);
    jwplcFrameOn = true;
    return true;
}

#endif // JWPLC_TFT_HAS_FRAME
