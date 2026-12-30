/*
  Prueba_V3_FRAM_Lectura (banco, JWPLC Basic v2 y v3)

  Comprueba la lectura en bloque de la FRAM con tamaños y posiciones incomodas, y mide cuanto tarda. Usa JWPLC_FRAM tal
  como la usa un sketch, a su velocidad de fabrica. La pantalla sigue dibujando en el mismo bus.

  No usa WiFi, red ni microSD y no mueve salidas. Escribe solo en los ultimos 4 KB; antes los copia y al final los
  devuelve. Si se corta la energia a la mitad, esa zona queda con datos de la prueba. Dura unos segundos.

  Lineas (115200):
    COPIA   | OK o FALLA
    BLOQUE  | bytes | casos | malos | pisados     cada caso cambia la direccion y el inicio del arreglo (0 a 3 bytes corrido)
    TIEMPO  | bytes | leer us | escribir us       promedio de 50 veces, con la espera del bus incluida
    FIN     | OK o FALLA                          la zona quedo como estaba y no hubo malos ni pisados
  malos: bytes distintos a lo leido de uno en uno. pisados: bytes escritos antes o despues de lo pedido.
*/
static const size_t LARGO = 4096;
static const size_t TAMANOS[] = {1, 2, 3, 4, 5, 7, 31, 32, 33, 63, 64, 65, 127, 128, 129, 255, 257, 1000, 4096};
static uint8_t *g_copia, *g_dato, *g_uno, *g_sucio;
static uint32_t g_zona = 0;

static bool grabar(uint32_t dir, const uint8_t *d, size_t n)
{
    return JWPLC_FRAM.writeEnable(true) && JWPLC_FRAM.write(dir, d, n);
}

void setup()
{
    Serial.begin(115200);
    delay(3000);
    g_copia = (uint8_t *)malloc(LARGO);
    g_dato = (uint8_t *)malloc(LARGO);
    g_uno = (uint8_t *)malloc(LARGO);
    g_sucio = (uint8_t *)malloc(LARGO + 16);
    const uint32_t total = JWPLC_FRAM.size();
    bool ok = g_copia && g_dato && g_uno && g_sucio && total >= LARGO;
    g_zona = total - LARGO;
    for (size_t i = 0; ok && i < LARGO; i++) g_copia[i] = JWPLC_FRAM.read8(g_zona + i);
    ok = ok && JWPLC_FRAM.read(g_zona, g_dato, LARGO) && memcmp(g_copia, g_dato, LARGO) == 0;
    Serial.printf("COPIA   | %s | FRAM %lu bytes\n", ok ? "OK" : "FALLA", (unsigned long)total);
    if (!ok) return; // sin copia buena no se escribe nada

    for (size_t i = 0; i < LARGO; i++) g_dato[i] = (uint8_t)esp_random();
    ok = grabar(g_zona, g_dato, LARGO);
    for (size_t i = 0; i < LARGO; i++) g_uno[i] = JWPLC_FRAM.read8(g_zona + i);
    ok = ok && memcmp(g_uno, g_dato, LARGO) == 0;

    uint32_t todos = 0;
    for (size_t n : TAMANOS)
    {
        uint32_t casos = 0, malos = 0, pisados = 0;
        for (uint8_t corrido = 0; corrido < 4; corrido++)
            for (uint8_t v = 0; v < 25; v++)
            {
                const size_t desde = LARGO > n ? (v * 163u + corrido) % (LARGO - n + 1) : 0;
                uint8_t *a = g_sucio + 4 + corrido;
                memset(g_sucio, 0xC3, LARGO + 16);
                casos++;
                if (!JWPLC_FRAM.read(g_zona + desde, a, n))
                {
                    malos += n;
                    continue;
                }
                for (size_t i = 0; i < n; i++) malos += a[i] != g_uno[desde + i];
                for (uint8_t *p = g_sucio; p < a; p++) pisados += *p != 0xC3;
                for (uint8_t *p = a + n; p < g_sucio + LARGO + 16; p++) pisados += *p != 0xC3;
            }
        todos += malos + pisados;
        Serial.printf("BLOQUE  | %u | %lu | %lu | %lu\n", (unsigned)n, (unsigned long)casos, (unsigned long)malos,
                      (unsigned long)pisados);
        delay(2);
    }

    static const size_t MEDIR[] = {4, 32, 256, 4096};
    for (size_t n : MEDIR)
    {
        uint32_t leer = 0, escribir = 0;
        for (int i = 0; i < 50; i++)
        {
            uint32_t t = micros();
            grabar(g_zona, g_dato, n);
            escribir += micros() - t;
            t = micros();
            JWPLC_FRAM.read(g_zona, g_sucio, n);
            leer += micros() - t;
            if ((i % 10) == 0) delay(1);
        }
        Serial.printf("TIEMPO  | %u | %.1f | %.1f\n", (unsigned)n, leer / 50.0f, escribir / 50.0f);
    }

    grabar(g_zona, g_copia, LARGO);
    for (size_t i = 0; i < LARGO; i++) ok = ok && JWPLC_FRAM.read8(g_zona + i) == g_copia[i];
    JWPLC_FRAM.writeEnable(false);
    Serial.printf("FIN     | %s\n", ok && todos == 0 ? "OK" : "FALLA");
}

void loop() { delay(100); }
