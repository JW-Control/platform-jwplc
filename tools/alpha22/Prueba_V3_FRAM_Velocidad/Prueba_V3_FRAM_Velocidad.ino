/*
  Prueba_V3_FRAM_Velocidad (banco, JWPLC Basic v3)

  Busca a qué velocidad trabaja la FRAM (FM25V02A, máximo 40 MHz según su ficha) sin un solo byte malo: 10, 20, 26,7 y
  40 MHz. Separa los errores de lectura de los de escritura, porque a 40 MHz lo que suele fallar primero es leer.
  La pantalla sigue dibujando durante la prueba y usa los mismos cables.

  No usa WiFi, red ni microSD y no mueve salidas: sirve en cualquiera de las dos placas.
  Escribe solo en 0x6000-0x7FFF. Antes copia los 32 KB a la RAM y al final los devuelve a 10 MHz. Si se corta la energía
  a la mitad, esa zona queda con datos de la prueba. Dura cerca de un minuto.

  Líneas (115200):
    COPIA | OK o FALLA             la lectura inicial a 10 MHz salió igual dos veces
    LEE   | MHz | bytes | malos    escrito a 10 MHz, leído a la velocidad de la prueba
    ESC   | MHz | bytes | malos    escrito a la velocidad de la prueba, leído a 10 MHz
    TIEMPO| MHz | bytes | leer us | escribir us    promedio de 200 veces, con la espera del candado incluida
    AFUERA| bytes cambiados fuera de la zona de prueba (0 = ninguna dirección se torció)
    FIN   | OK o FALLA             los 32 KB quedaron como estaban
*/
#include <JWPLC_GlobalPeripherals.h>
#include <jwplc_spi_bus.h>

#ifndef RONDAS
#define RONDAS 40
#endif

static constexpr uint32_t TAMANO = 32768;
static constexpr uint32_t ZONA = 0x6000;
static constexpr uint32_t LARGO = 0x2000;
static constexpr uint32_t PARTE = 256;
static constexpr uint32_t BASE_HZ = 10000000UL;

static const uint32_t VELOCIDADES[] = {10000000UL, 20000000UL, 26700000UL, 40000000UL};

static uint8_t *g_copia = nullptr;
static uint8_t g_dato[PARTE], g_leido[PARTE];

static bool tomar(uint32_t ms, void *) { return jwplcPanelSPI_acquire(ms); }
static void soltar(void *) { jwplcPanelSPI_release(); }

static void preparar(JW_FRAM &f)
{
    f.setBusLockCallbacks(tomar, soltar, nullptr, 1000);
    f.begin(TAMANO);
}

static bool grabar(JW_FRAM &f, uint32_t dir, const uint8_t *d, size_t n)
{
    return f.writeEnable(true) && f.write(dir, d, n);
}

// Patrones que exigen al cable: todo cambia de golpe, bit por medio, la dirección y al azar.
static void llenar(uint32_t dir, uint32_t ronda)
{
    for (uint32_t i = 0; i < PARTE; i++)
    {
        switch (ronda & 3)
        {
        case 0: g_dato[i] = (i & 1) ? 0xFF : 0x00; break;
        case 1: g_dato[i] = (i & 1) ? 0xAA : 0x55; break;
        case 2: g_dato[i] = (uint8_t)((dir + i) ^ (dir >> 8) ^ ronda); break;
        default: g_dato[i] = (uint8_t)esp_random(); break;
        }
    }
}

static uint32_t distintos(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint32_t malos = 0;
    for (size_t i = 0; i < n; i++) malos += a[i] != b[i];
    return malos;
}

static uint32_t pasada(JW_FRAM &escribe, JW_FRAM &lee)
{
    uint32_t malos = 0;
    for (uint32_t r = 0; r < RONDAS; r++)
    {
        for (uint32_t dir = ZONA; dir < ZONA + LARGO; dir += PARTE)
        {
            llenar(dir, r);
            memset(g_leido, 0x5A, PARTE);
            if (!grabar(escribe, dir, g_dato, PARTE) || !lee.read(dir, g_leido, PARTE)) malos += PARTE;
            else malos += distintos(g_dato, g_leido, PARTE);
        }
        delay(1);
    }
    return malos;
}

static void tiempos(JW_FRAM &f, float mhz, size_t n)
{
    uint32_t leer = 0, escribir = 0;
    llenar(ZONA, 3);
    for (int i = 0; i < 200; i++)
    {
        uint32_t t = micros();
        grabar(f, ZONA, g_dato, n);
        escribir += micros() - t;
        t = micros();
        f.read(ZONA, g_leido, n);
        leer += micros() - t;
        if ((i % 20) == 0) delay(1);
    }
    Serial.printf("TIEMPO| %.1f | %u | %.1f | %.1f\n", mhz, (unsigned)n, leer / 200.0f, escribir / 200.0f);
}

void setup()
{
    Serial.begin(115200);
    delay(3000);
    Serial.println("Prueba_V3_FRAM_Velocidad");

    JW_FRAM base(JWPLC_FRAM_CS, &JWPLC_SPI_PANEL, BASE_HZ);
    preparar(base);

    g_copia = (uint8_t *)malloc(TAMANO);
    bool ok = g_copia != nullptr && base.read(0, g_copia, TAMANO);
    for (uint32_t d = 0; ok && d < TAMANO; d += PARTE)
        ok = base.read(d, g_leido, PARTE) && distintos(g_leido, g_copia + d, PARTE) == 0;
    Serial.printf("COPIA | %s\n", ok ? "OK" : "FALLA");
    if (!ok) return; // sin copia buena no se escribe nada

    for (uint32_t hz : VELOCIDADES)
    {
        JW_FRAM prueba(JWPLC_FRAM_CS, &JWPLC_SPI_PANEL, hz);
        preparar(prueba);
        const float mhz = hz / 1e6f;
        const unsigned total = RONDAS * LARGO;
        Serial.printf("LEE   | %.1f | %u | %lu\n", mhz, total, (unsigned long)pasada(base, prueba));
        Serial.printf("ESC   | %.1f | %u | %lu\n", mhz, total, (unsigned long)pasada(prueba, base));
        tiempos(prueba, mhz, 4);
        tiempos(prueba, mhz, 32);
        tiempos(prueba, mhz, 256);
    }

    uint32_t afuera = 0;
    for (uint32_t d = 0; d < TAMANO; d += PARTE)
    {
        base.read(d, g_leido, PARTE);
        const uint32_t malos = distintos(g_leido, g_copia + d, PARTE);
        if (malos == 0) continue;
        if (d < ZONA) afuera += malos;
        grabar(base, d, g_copia + d, PARTE);
    }
    Serial.printf("AFUERA| %lu\n", (unsigned long)afuera);

    ok = true;
    for (uint32_t d = 0; d < TAMANO; d += PARTE)
        ok = base.read(d, g_leido, PARTE) && distintos(g_leido, g_copia + d, PARTE) == 0 && ok;
    Serial.printf("FIN   | %s\n", ok ? "OK" : "FALLA");
}

void loop()
{
    delay(100);
}
