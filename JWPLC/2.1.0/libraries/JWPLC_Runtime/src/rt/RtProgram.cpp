#include "RtProgram.h"

#include <string.h>
#include <stdlib.h>
#if defined(JWPLC_BASIC_V3)
#include <esp_heap_caps.h>
#endif

namespace jwrt
{

// Formas de onda de la ayuda: 16 pasos, '_' = 0 y '-' = 1.
static const TypeInfo TYPES[] = {
    // type, cat, símbolo, nombre, descripción, pins, min, nombres de pin,
    // p1, p2, retentivo, ayuda (2 líneas), ondas
    {BT_AND, CAT_LOGIC, "&", "AND", "Y: todas en 1", 4, 2, {nullptr, nullptr, nullptr, nullptr},
     PK_NONE, nullptr, PK_NONE, nullptr, false,
     "Q es 1 solo si todas", "las entradas son 1.",
     "__------____----", "____------__--__", "____----____--__", "I1", "I2"},
    {BT_OR, CAT_LOGIC, ">=1", "OR", "O: alguna en 1", 4, 2, {nullptr, nullptr, nullptr, nullptr},
     PK_NONE, nullptr, PK_NONE, nullptr, false,
     "Q es 1 si al menos una", "entrada es 1.",
     "__------____----", "____------__--__", "__--------__----", "I1", "I2"},
    {BT_NAND, CAT_LOGIC, "&", "NAND", "Y negada", 4, 2, {nullptr, nullptr, nullptr, nullptr},
     PK_NONE, nullptr, PK_NONE, nullptr, false,
     "Q es 0 solo si todas", "las entradas son 1.",
     "__------____----", "____------__--__", "----____----__--", "I1", "I2"},
    {BT_NOR, CAT_LOGIC, ">=1", "NOR", "O negada", 4, 2, {nullptr, nullptr, nullptr, nullptr},
     PK_NONE, nullptr, PK_NONE, nullptr, false,
     "Q es 1 solo si todas", "las entradas son 0.",
     "__------____----", "____------__--__", "--________--____", "I1", "I2"},
    {BT_XOR, CAT_LOGIC, "=1", "XOR", "O exclusiva", 2, 2, {nullptr, nullptr, nullptr, nullptr},
     PK_NONE, nullptr, PK_NONE, nullptr, false,
     "Q es 1 si las dos", "entradas son distintas.",
     "__------____----", "____------__--__", "__--____--____--", "I1", "I2"},
    {BT_NOT, CAT_LOGIC, "1", "NOT", "Inversor", 1, 1, {nullptr, nullptr, nullptr, nullptr},
     PK_NONE, nullptr, PK_NONE, nullptr, false,
     "Q es lo contrario", "de la entrada.",
     "__----____----__", nullptr, "--____----____--", "In", nullptr},
    {BT_EDGE_UP, CAT_LOGIC, "/", "FLANCO+", "Pulso al subir", 1, 1, {nullptr, nullptr, nullptr, nullptr},
     PK_NONE, nullptr, PK_NONE, nullptr, false,
     "Q es 1 durante un scan", "cuando la entrada sube.",
     "__----____----__", nullptr, "__-_______-_____", "In", nullptr},
    {BT_EDGE_DN, CAT_LOGIC, "\\", "FLANCO-", "Pulso al bajar", 1, 1, {nullptr, nullptr, nullptr, nullptr},
     PK_NONE, nullptr, PK_NONE, nullptr, false,
     "Q es 1 durante un scan", "cuando la entrada baja.",
     "__----____----__", nullptr, "______-_______-_", "In", nullptr},
    {BT_SR, CAT_LOGIC, "SR", "SR", "Rele autoenclavador", 2, 2, {"S", "R", nullptr, nullptr},
     PK_NONE, nullptr, PK_NONE, nullptr, true,
     "S enciende y R apaga Q.", "R tiene prioridad.",
     "__-_________-___", "_______-________", "__-----_____----", "S", "R"},
    {BT_IMP, CAT_LOGIC, "IMP", "IMPULSO", "Rele de impulsos", 3, 3, {"Trg", "S", "R"},
     PK_NONE, nullptr, PK_NONE, nullptr, true,
     "Cada pulso en Trg cambia", "Q. S enciende, R apaga.",
     "__-_____-_____-_", nullptr, "__------______--", "Trg", nullptr},
    {BT_TON, CAT_TIME, "TON", "TON", "Retardo conexion", 1, 1, {"Trg", nullptr, nullptr, nullptr},
     PK_TIME, "T", PK_NONE, nullptr, false,
     "Q sube T despues de que", "Trg sube; baja con Trg.",
     "__--------___-__", nullptr, "_____-----______", "Trg", nullptr},
    {BT_TOF, CAT_TIME, "TOF", "TOF", "Retardo desconex.", 2, 2, {"Trg", "R", nullptr, nullptr},
     PK_TIME, "T", PK_NONE, nullptr, false,
     "Q sigue a Trg y baja T", "despues de que Trg cae.",
     "__---_______----", nullptr, "__-------___----", "Trg", nullptr},
    {BT_TP, CAT_TIME, "TP", "TP", "Impulso de tiempo T", 2, 2, {"Trg", "R", nullptr, nullptr},
     PK_TIME, "T", PK_NONE, nullptr, false,
     "Al subir Trg, Q da un", "impulso de duracion T.",
     "__-_______------", nullptr, "__----____----__", "Trg", nullptr},
    {BT_TONR, CAT_TIME, "TONR", "TONR", "Retardo con memoria", 2, 2, {"Trg", "R", nullptr, nullptr},
     PK_TIME, "T", PK_NONE, nullptr, true,
     "Suma el tiempo con Trg", "en 1; R lo pone en cero.",
     "__---___--______", "_____________-__", "_________----___", "Trg", "R"},
    {BT_GEN, CAT_TIME, "GEN", "GEN", "Gen. de impulsos", 1, 1, {"En", nullptr, nullptr, nullptr},
     PK_TIME, "TH", PK_TIME, "TL", false,
     "Con En en 1, Q oscila:", "TH en 1 y TL en 0.",
     "__------------__", nullptr, "__--__--__--____", "En", nullptr},
    {BT_CTUD, CAT_COUNT, "CTUD", "CONTADOR", "Contador +/-", 3, 3, {"R", "Cnt", "Dir"},
     PK_COUNT, "On", PK_NONE, nullptr, true,
     "Cuenta los flancos de Cnt", "(Dir=1 resta). Q: cuenta>=On.",
     "_-_-_-_-_-______", "_____________-__", "_____--------___", "Cnt", "R"},
    {BT_WEEK, CAT_CLOCK, "WEEK", "SEMANAL", "Temporizador semanal", 0, 0, {nullptr, nullptr, nullptr, nullptr},
     PK_CLOCK, "On", PK_CLOCK, "Off", false,
     "Q es 1 entre On y Off", "los dias marcados (RTC).",
     nullptr, nullptr, "____------______", nullptr, nullptr},
    {BT_ALARM, CAT_SYSTEM, "!", "AVISO", "Texto de aviso", 1, 1, {"En", nullptr, nullptr, nullptr},
     PK_NONE, nullptr, PK_NONE, nullptr, false,
     "Con En en 1 muestra el", "texto y lo registra.",
     "__------______--", nullptr, "__------______--", "En", nullptr},
};

static const uint8_t TYPE_COUNT = sizeof(TYPES) / sizeof(TYPES[0]);

const TypeInfo *typeInfo(uint8_t type)
{
    for (uint8_t i = 0; i < TYPE_COUNT; i++)
    {
        if (TYPES[i].type == type)
        {
            return &TYPES[i];
        }
    }
    return nullptr;
}

uint8_t typesInCategory(uint8_t category, uint8_t out[], uint8_t max)
{
    uint8_t n = 0;
    for (uint8_t i = 0; i < TYPE_COUNT && n < max; i++)
    {
        if (TYPES[i].category == category)
        {
            out[n++] = TYPES[i].type;
        }
    }
    return n;
}

const char *categoryName(uint8_t category)
{
    static const char *const NAMES[CAT_COUNT_ALL] = {
        "LOGICA", "TIEMPO", "CONTADOR", "RELOJ", "SISTEMA", "ANALOG."};
    return category < CAT_COUNT_ALL ? NAMES[category] : "?";
}

void sourceName(uint16_t src, char out[], size_t size)
{
    if (src == SRC_OPEN)
    {
        snprintf(out, size, "x");
    }
    else if (src == SRC_HI)
    {
        snprintf(out, size, "hi");
    }
    else if (src == SRC_LO)
    {
        snprintf(out, size, "lo");
    }
    else if (src >= SRC_I && src < SRC_I + NUM_I)
    {
        snprintf(out, size, "I%u", (unsigned)(src - SRC_I + 1));
    }
    else if (src >= SRC_Q && src < SRC_Q + NUM_Q)
    {
        snprintf(out, size, "Q%u", (unsigned)(src - SRC_Q + 1));
    }
    else if (src >= SRC_M && src < SRC_M + NUM_M)
    {
        snprintf(out, size, "M%u", (unsigned)(src - SRC_M + 1));
    }
    else if (srcIsRemote(src))
    {
        snprintf(out, size, "%u.I%u", (unsigned)(srcModule(src) + 1), (unsigned)((src - SRC_XI) % X_IO + 1));
    }
    else if (srcIsBlock(src))
    {
        snprintf(out, size, "B%02u", (unsigned)(srcBlock(src) + 1));
    }
    else
    {
        snprintf(out, size, "?");
    }
}

uint32_t timeMs(int32_t value, uint8_t base)
{
    if (value < 0)
    {
        value = 0;
    }
    const uint32_t hi = (uint32_t)value / 100;
    const uint32_t lo = (uint32_t)value % 100;
    switch (base)
    {
    case 1: // m: MM:SS
        return (hi * 60UL + lo) * 1000UL;
    case 2: // h: HH:MM
        return (hi * 60UL + lo) * 60000UL;
    default: // s: SS:cc
        return hi * 1000UL + lo * 10UL;
    }
}

void formatTime(int32_t value, uint8_t base, char out[], size_t size)
{
    if (value < 0)
    {
        value = 0;
    }
    static const char UNITS[3] = {'s', 'm', 'h'};
    snprintf(out, size, "%02ld:%02ld%c", (long)(value / 100), (long)(value % 100),
             UNITS[base < 3 ? base : 0]);
}

void formatClock(int32_t minutes, char out[], size_t size)
{
    if (minutes < 0)
    {
        minutes = 0;
    }
    snprintf(out, size, "%02ld:%02ld", (long)(minutes / 60) % 24, (long)(minutes % 60));
}

void clearProgram(Program &p, const char name[])
{
    memset(&p, 0, sizeof(p));
    strncpy(p.name, name, NAME_LEN - 1);
}

void initBlock(Block &b, uint8_t type)
{
    memset(&b, 0, sizeof(b));
    b.type = type;
    const TypeInfo *ti = typeInfo(type);
    if (!ti)
    {
        return;
    }
    for (uint8_t i = 0; i < MAX_PINS; i++)
    {
        b.in[i] = SRC_OPEN;
    }
    switch (type)
    {
    case BT_TON:
    case BT_TOF:
    case BT_TP:
    case BT_TONR:
        b.p1 = 300; // 03:00s
        b.flags |= BF_PARAM;
        break;
    case BT_GEN:
        b.p1 = 50; // 00:50s
        b.p2 = 50;
        b.flags |= BF_PARAM;
        break;
    case BT_CTUD:
        b.p1 = 10;
        b.flags |= BF_PARAM;
        break;
    case BT_WEEK:
        b.aux = 0x1F;   // lunes a viernes
        b.p1 = 7 * 60;  // 07:00
        b.p2 = 18 * 60; // 18:00
        b.flags |= BF_PARAM;
        break;
    case BT_ALARM:
        b.aux = (uint8_t)(SEV_WARN << 4);
        break;
    default:
        break;
    }
}

uint16_t addBlock(Program &p, uint8_t type)
{
    if (p.count >= MAX_BLOCKS || !typeInfo(type))
    {
        return NO_BLOCK;
    }
    const uint16_t idx = p.count++;
    initBlock(p.blocks[idx], type);
    return idx;
}

static uint16_t remapSource(uint16_t s, uint16_t removed)
{
    if (!srcIsBlock(s))
    {
        return s;
    }
    const uint16_t b = srcBlock(s);
    if (b == removed)
    {
        return SRC_OPEN;
    }
    return b > removed ? (uint16_t)(s - 1) : s;
}

bool deleteBlock(Program &p, uint16_t idx)
{
    if (idx >= p.count)
    {
        return false;
    }
    for (uint16_t i = idx; i + 1 < p.count; i++)
    {
        p.blocks[i] = p.blocks[i + 1];
    }
    p.count--;
    memset(&p.blocks[p.count], 0, sizeof(Block));
    for (uint16_t i = 0; i < p.count; i++)
    {
        for (uint8_t k = 0; k < MAX_PINS; k++)
        {
            p.blocks[i].in[k] = remapSource(p.blocks[i].in[k], idx);
        }
    }
    for (uint8_t i = 0; i < NUM_Q; i++)
    {
        p.q[i] = remapSource(p.q[i], idx);
    }
    for (uint8_t i = 0; i < NUM_M; i++)
    {
        p.m[i] = remapSource(p.m[i], idx);
    }
    for (uint8_t x = 0; x < NUM_X; x++)
    {
        for (uint8_t i = 0; i < X_IO; i++)
        {
            p.xq[x][i] = remapSource(p.xq[x][i], idx);
        }
    }
    return true;
}

void setOutSource(Program &p, uint8_t o, uint16_t src)
{
    if (o < NUM_Q)
    {
        p.q[o] = src;
    }
    else if (o < NUM_OUT)
    {
        p.xq[(o - NUM_Q) / X_IO][(o - NUM_Q) % X_IO] = src;
    }
}

void setOutNeg(Program &p, uint8_t o, bool neg)
{
    uint8_t *bits = o < NUM_Q ? &p.qNeg : &p.xqNeg[(o - NUM_Q) / X_IO];
    const uint8_t bit = (uint8_t)(1u << (o < NUM_Q ? o : (o - NUM_Q) % X_IO));
    *bits = neg ? (uint8_t)(*bits | bit) : (uint8_t)(*bits & ~bit);
}

void outName(uint8_t o, char out[], size_t size)
{
    if (o < NUM_Q)
    {
        snprintf(out, size, "Q%u", (unsigned)(o + 1));
    }
    else
    {
        snprintf(out, size, "%u.Q%u", (unsigned)((o - NUM_Q) / X_IO + 1), (unsigned)((o - NUM_Q) % X_IO + 1));
    }
}

// «Intermitente»: solo salidas y dos TON; cabe en una pantalla del editor
// y se ve funcionar sin tocar entradas (no hace falta simularlas). El lazo se
// cierra con la marca M1 (valor del ciclo anterior), no con un cable de
// bloque a bloque: así el mapa queda en dos columnas.
static void demoIntermitente(Program &p)
{
    clearProgram(p, "Intermitente");
    // B01 TON: entrada = M1 negada. Con M1 en 0 cuenta 1 s y se activa.
    uint16_t b = addBlock(p, BT_TON);
    p.blocks[b].in[0] = SRC_M + 0;
    p.blocks[b].neg = 0x01;
    p.blocks[b].p1 = 100;
    p.blocks[b].flags |= BF_PARAM;
    // B02 TON: 1 s después de B01 se activa y, por M1, apaga a B01; los dos
    // vuelven a 0 y el ciclo empieza de nuevo (1 s encendida, 1 s apagada).
    b = addBlock(p, BT_TON);
    p.blocks[b].in[0] = SRC_B + 0;
    p.blocks[b].p1 = 100;
    p.blocks[b].flags |= BF_PARAM;
    p.m[0] = SRC_B + 1;
    // Q1 sigue a B01 y Q2 es su contrario: se alternan.
    p.q[0] = SRC_B + 0;
    p.q[1] = SRC_B + 0;
    p.qNeg = 0x02;
}

// «Escalonado»: una entrada y dos TON. Con I1 en 1, Q1 y Q2 se encienden
// en cascada a 1 y 2 s; al soltar I1 se apagan. Cabe en una pantalla.
static void demoEscalonado(Program &p)
{
    clearProgram(p, "Escalonado");
    static const uint16_t TIEMPOS[2] = {100, 200}; // centésimas: 1 y 2 s
    for (uint8_t i = 0; i < 2; i++)
    {
        uint16_t b = addBlock(p, BT_TON);
        p.blocks[b].in[0] = SRC_I + 0;
        p.blocks[b].p1 = TIEMPOS[i];
        p.blocks[b].flags |= BF_PARAM;
        p.q[i] = (uint16_t)(SRC_B + b);
    }
}

void demoProgram(Program &p, uint8_t which)
{
    if (which == DEMO_ESCALONADO)
    {
        demoEscalonado(p);
        return;
    }
    if (which == DEMO_INTERMITENTE)
    {
        demoIntermitente(p);
        return;
    }
    // «Demo feria»: una máquina en tres pasos, pensada para explicarla en vivo.
    clearProgram(p, "Demo feria");
    // B01 marcha/parada del motor: SR con S = I1 (marcha) y R = I2 (parada) -> Q1.
    uint16_t b = addBlock(p, BT_SR);
    p.blocks[b].in[0] = SRC_I + 0;
    p.blocks[b].in[1] = SRC_I + 1;
    p.q[0] = SRC_B + 0;
    // B02 bomba: arranca 3 s después del motor (TON) -> Q2. Tiempo en Parámetros.
    b = addBlock(p, BT_TON);
    p.blocks[b].in[0] = SRC_B + 0;
    p.blocks[b].p1 = 300;
    p.blocks[b].flags |= BF_PARAM;
    p.q[1] = SRC_B + 1;
    // B03 contador de piezas: Cnt = I3, R = I4; Q3 al llegar a 5. Conserva la cuenta al apagar.
    b = addBlock(p, BT_CTUD);
    p.blocks[b].in[0] = SRC_I + 3;
    p.blocks[b].in[1] = SRC_I + 2;
    p.blocks[b].in[2] = SRC_LO;
    p.blocks[b].p1 = 5;
    p.blocks[b].flags |= BF_RETAIN | BF_PARAM;
    p.q[2] = SRC_B + 2;
    // B04 aviso "Lote completo" cuando el contador llega.
    b = addBlock(p, BT_ALARM);
    p.blocks[b].in[0] = SRC_B + 2;
    p.blocks[b].aux = (uint8_t)((SEV_WARN << 4) | 0);
    strncpy(p.texts[0], "Lote completo", TEXT_LEN - 1);
}

uint32_t crc32(const uint8_t *data, size_t len, uint32_t crc)
{
    crc = ~crc;
    for (size_t i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (uint8_t k = 0; k < 8; k++)
        {
            crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1UL)));
        }
    }
    return ~crc;
}

void *bigAlloc(size_t bytes)
{
#if defined(JWPLC_BASIC_V3)
    void *m = heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (m != nullptr)
    {
        return m;
    }
#endif
    return calloc(1, bytes);
}

// ---------------------------------------------------------------- orden
// Recorrido en profundidad sin recursión: con 800 bloques en cadena, la recursión no cabe en la pila de la tarea.
// La ruta pendiente se guarda al final de order[]; listos + pendientes nunca pasa de count.
// state: 0 = sin visitar, 1.. = en curso (próxima entrada + 1), 0xFF = listo.
uint16_t evalOrder(const Program &p, uint16_t order[], uint8_t state[])
{
    const uint16_t n = p.count;
    uint16_t done = 0;
    uint16_t top = n;
    memset(state, 0, n);
    for (uint16_t root = 0; root < n; root++)
    {
        if (state[root] != 0)
        {
            continue;
        }
        order[--top] = root;
        state[root] = 1;
        while (top < n)
        {
            const uint16_t b = order[top];
            if (state[b] > MAX_PINS)
            {
                state[b] = 0xFF;
                top++;
                order[done++] = b;
                continue;
            }
            const uint16_t s = p.blocks[b].in[state[b]++ - 1];
            if (srcIsBlock(s) && srcBlock(s) < n && state[srcBlock(s)] == 0)
            {
                state[srcBlock(s)] = 1;
                order[--top] = srcBlock(s);
            }
        }
    }
    return done;
}

// ---------------------------------------------------------------- imagen
// Enteros en grupos de 7 bits (el bit 7 dice que sigue otro byte). Las cantidades van escritas, así una versión con más
// salidas, marcas o textos sigue leyendo las imágenes anteriores.
namespace
{
const uint8_t IF_AUX = 0x10; // en los 4 bits altos de flags: qué campos siguen
const uint8_t IF_P1 = 0x20;
const uint8_t IF_P2 = 0x40;

struct Writer
{
    uint8_t *out;
    size_t size;
    size_t n = 0;
    bool ok = true;

    void byte(uint8_t v)
    {
        if (out == nullptr) // solo contar
        {
            n++;
        }
        else if (n < size)
        {
            out[n++] = v;
        }
        else
        {
            ok = false;
        }
    }
    void num(uint32_t v)
    {
        while (v >= 0x80)
        {
            byte((uint8_t)(v | 0x80));
            v >>= 7;
        }
        byte((uint8_t)v);
    }
    void text(const char t[], size_t max)
    {
        const size_t len = strnlen(t, max - 1);
        num((uint32_t)len);
        for (size_t i = 0; i < len; i++)
        {
            byte((uint8_t)t[i]);
        }
    }
    void out1(uint16_t src, bool neg) { num(((uint32_t)src << 1) | (neg ? 1 : 0)); }
};

struct Reader
{
    const uint8_t *in;
    size_t size;
    size_t n = 0;
    bool ok = true;

    uint8_t byte()
    {
        if (n < size)
        {
            return in[n++];
        }
        ok = false;
        return 0;
    }
    uint32_t num()
    {
        uint32_t v = 0;
        for (uint8_t shift = 0; shift < 35 && ok; shift += 7)
        {
            const uint8_t b = byte();
            v |= (uint32_t)(b & 0x7F) << shift;
            if (!(b & 0x80))
            {
                return v;
            }
        }
        ok = false;
        return 0;
    }
    void text(char t[], size_t max)
    {
        const uint32_t len = num();
        for (uint32_t i = 0; i < len && ok; i++)
        {
            const char c = (char)byte();
            if (i < max - 1)
            {
                t[i] = c;
            }
        }
    }
};
} // namespace

size_t encodeProgram(const Program &p, uint8_t out[], size_t size)
{
    Writer w{out, size};
    w.text(p.name, NAME_LEN);
    w.num(NUM_OUT);
    for (uint8_t o = 0; o < NUM_OUT; o++)
    {
        w.out1(outSource(p, o), outNeg(p, o));
    }
    w.num(NUM_M);
    for (uint8_t i = 0; i < NUM_M; i++)
    {
        w.out1(p.m[i], (p.mNeg >> i) & 1);
    }
    w.num(NUM_TEXTS);
    for (uint8_t i = 0; i < NUM_TEXTS; i++)
    {
        w.text(p.texts[i], TEXT_LEN);
    }
    w.num(p.count);
    for (uint16_t b = 0; b < p.count && w.ok; b++)
    {
        const Block &k = p.blocks[b];
        uint8_t pins = (uint8_t)(k.neg << 4);
        for (uint8_t i = 0; i < MAX_PINS; i++)
        {
            pins |= (uint8_t)((k.in[i] != SRC_OPEN) << i);
        }
        w.byte(k.type);
        w.byte((uint8_t)((k.flags & 0x0F) | (k.aux ? IF_AUX : 0) | (k.p1 ? IF_P1 : 0) | (k.p2 ? IF_P2 : 0)));
        w.byte(pins);
        for (uint8_t i = 0; i < MAX_PINS; i++)
        {
            if (k.in[i] != SRC_OPEN)
            {
                w.num(k.in[i]);
            }
        }
        if (k.aux)
        {
            w.byte(k.aux);
        }
        if (k.p1)
        {
            w.num((uint32_t)k.p1);
        }
        if (k.p2)
        {
            w.num((uint32_t)k.p2);
        }
    }
    return w.ok ? w.n : 0;
}

bool decodeProgram(const uint8_t data[], size_t len, Program &p)
{
    Reader r{data, len};
    memset(&p, 0, sizeof(p));
    r.text(p.name, NAME_LEN);
    uint32_t n = r.num();
    for (uint32_t o = 0; o < n && r.ok; o++)
    {
        const uint32_t v = r.num();
        if (o < NUM_OUT)
        {
            setOutSource(p, (uint8_t)o, (uint16_t)(v >> 1));
            setOutNeg(p, (uint8_t)o, v & 1);
        }
    }
    n = r.num();
    for (uint32_t i = 0; i < n && r.ok; i++)
    {
        const uint32_t v = r.num();
        if (i < NUM_M)
        {
            p.m[i] = (uint16_t)(v >> 1);
            p.mNeg |= (uint8_t)((v & 1) << i);
        }
    }
    n = r.num();
    char skip[TEXT_LEN];
    for (uint32_t i = 0; i < n && r.ok; i++)
    {
        r.text(i < NUM_TEXTS ? p.texts[i] : skip, TEXT_LEN);
    }
    n = r.num();
    if (!r.ok || n > MAX_BLOCKS)
    {
        return false;
    }
    p.count = (uint16_t)n;
    for (uint16_t b = 0; b < p.count && r.ok; b++)
    {
        Block &k = p.blocks[b];
        k.type = r.byte();
        const uint8_t f = r.byte();
        const uint8_t pins = r.byte();
        k.flags = f & 0x0F;
        k.neg = pins >> 4;
        for (uint8_t i = 0; i < MAX_PINS; i++)
        {
            k.in[i] = ((pins >> i) & 1) ? (uint16_t)r.num() : SRC_OPEN;
        }
        k.aux = (f & IF_AUX) ? r.byte() : 0;
        k.p1 = (f & IF_P1) ? (int32_t)r.num() : 0;
        k.p2 = (f & IF_P2) ? (int32_t)r.num() : 0;
    }
    return r.ok && r.n == len;
}

namespace
{
struct LegacyBlock
{
    uint8_t type, flags, in[4], neg, aux;
    int32_t p1, p2;
};
struct LegacyProgram
{
    char name[16];
    uint8_t count, reserved[3];
    uint8_t q[8], m[8], qNeg, mNeg, reserved2[2];
    LegacyBlock blocks[64];
    char texts[8][20];
    uint8_t xq[7][8], xqNeg[7], reserved3;
};
static_assert(sizeof(LegacyBlock) == 16, "bloque v2");
static_assert(offsetof(LegacyProgram, xq) == LEGACY_V1_SIZE, "imagen v1");
static_assert(sizeof(LegacyProgram) == LEGACY_V2_SIZE, "imagen v2");
} // namespace

bool decodeLegacyProgram(const uint8_t data[], size_t len, Program &p)
{
    if (len != LEGACY_V1_SIZE && len != LEGACY_V2_SIZE)
    {
        return false;
    }
    const LegacyProgram &o = *(const LegacyProgram *)data; // data viene alineado a 4 (bigAlloc)
    memset(&p, 0, sizeof(p));
    if (o.count > 64)
    {
        return false;
    }
    memcpy(p.name, o.name, sizeof(o.name));
    p.name[NAME_LEN - 1] = 0;
    p.count = o.count;
    for (uint8_t i = 0; i < 8; i++)
    {
        p.q[i] = o.q[i];
        p.m[i] = o.m[i];
    }
    p.qNeg = o.qNeg;
    p.mNeg = o.mNeg;
    for (uint8_t b = 0; b < o.count; b++)
    {
        const LegacyBlock &a = o.blocks[b];
        Block &k = p.blocks[b];
        k.type = a.type;
        k.flags = a.flags;
        k.neg = a.neg;
        k.aux = a.aux;
        k.p1 = a.p1;
        k.p2 = a.p2;
        for (uint8_t i = 0; i < 4; i++)
        {
            k.in[i] = a.in[i];
        }
    }
    memcpy(p.texts, o.texts, sizeof(o.texts));
    if (len == LEGACY_V2_SIZE)
    {
        for (uint8_t x = 0; x < 7; x++)
        {
            for (uint8_t i = 0; i < 8; i++)
            {
                p.xq[x][i] = o.xq[x][i];
            }
            p.xqNeg[x] = o.xqNeg[x];
        }
    }
    return true;
}

} // namespace jwrt
