/*
  Prueba_V3_Entradas_PWM (banco, JWPLC Basic v3)

  Mide hasta que frecuencia se reconoce una senal en I0_0. No mueve ninguna salida.
  Aplicar en I0_0 una onda cuadrada de 24 V (0 V al comun de las entradas), empezar en 10 Hz
  y subir. Cada segundo imprime los pulsos contados: el limite es la ultima frecuencia en la
  que Hz coincide con el generador.

  Serie (115200): 0 = sin filtro (asi arranca), 5 = filtro de fabrica de 5 ms.

  Columnas: Hz = flancos de subida por segundo; alto/bajo = pulso mas corto y mas largo que
  vio loop(), en microsegundos; vuelta = la vuelta mas larga de loop().
*/

static uint32_t g_subidas = 0;
static uint32_t g_cambioUs = 0;
static uint32_t g_altoMin, g_altoMax, g_bajoMin, g_bajoMax, g_vueltaMax;
static uint32_t g_ventanaUs = 0;
static uint32_t g_previoUs = 0;
static bool g_antes = false;

static void reiniciar()
{
    g_subidas = 0;
    g_altoMin = g_bajoMin = UINT32_MAX;
    g_altoMax = g_bajoMax = g_vueltaMax = 0;
}

void setup()
{
    Serial.begin(115200);
    JWPLC_IO.setInputFilter(0);
    reiniciar();
    g_ventanaUs = g_cambioUs = g_previoUs = micros();
}

void loop()
{
    const uint32_t ahora = micros();
    if (ahora - g_previoUs > g_vueltaMax) g_vueltaMax = ahora - g_previoUs;
    g_previoUs = ahora;

    const bool nivel = JWPLC_IO.input(0);
    if (nivel != g_antes)
    {
        const uint32_t ancho = ahora - g_cambioUs;
        g_cambioUs = ahora;
        g_antes = nivel;
        if (nivel)
        {
            g_subidas++;
            if (ancho < g_bajoMin) g_bajoMin = ancho;
            if (ancho > g_bajoMax) g_bajoMax = ancho;
        }
        else
        {
            if (ancho < g_altoMin) g_altoMin = ancho;
            if (ancho > g_altoMax) g_altoMax = ancho;
        }
    }

    if (Serial.available() > 0)
    {
        const char c = Serial.read();
        if (c == '0') JWPLC_IO.setInputFilter(0);
        if (c == '5') JWPLC_IO.setInputFilter(5);
    }

    if (ahora - g_ventanaUs >= 1000000UL)
    {
        const float hz = g_subidas * 1000000.0f / (ahora - g_ventanaUs);
        Serial.printf("PWM | filtro=%u ms | Hz=%.1f | alto=%lu..%lu us | bajo=%lu..%lu us | vuelta=%lu us | entradas=%02X\n",
                      JWPLC_IO.inputFilter(), hz,
                      (unsigned long)(g_altoMax ? g_altoMin : 0), (unsigned long)g_altoMax,
                      (unsigned long)(g_bajoMax ? g_bajoMin : 0), (unsigned long)g_bajoMax,
                      (unsigned long)g_vueltaMax, JWPLC_IO.inputs());
        g_ventanaUs = ahora;
        reiniciar();
    }
}
