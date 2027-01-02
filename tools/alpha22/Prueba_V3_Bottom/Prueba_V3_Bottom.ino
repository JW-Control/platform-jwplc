/*
  Prueba_V3_Bottom (banco, JWPLC Basic v3 Top+Bottom)

  Revisa una Bottom recien soldada: las 8 entradas digitales y las analogicas. No mueve ninguna salida, no usa WiFi, red
  ni microSD y no escribe nada en la placa.

  Para las analogicas la placa no debe estar grabada con 0 AI (tools/fabrica/Identidad_V3); sin identidad mide las 4.

  Uso: sin nada conectado, esperar 5 s; despues aplicar 24 V a las entradas de una en una y tension de 0 a 10 V a las AI.

  Lineas (115200):
    INICIO | expansor de E/S, ADS1115 y cantidad de AI de la variante
    REPOSO | entradas encendidas sin nada conectado, a los 5 s (debe ser ninguna)
    DI     | cada cambio: entrada, ON u OFF y cuantas estan encendidas a la vez
    VISTAS | entradas que ya encendieron y apagaron, y las que faltan (cada 5 s)
    AI     | por canal: promedio, minimo y maximo del ultimo segundo en voltios, y falla
    CRUDO  | por canal: voltios sin la calibracion (tope 12,288) y variacion pico a pico en mV, ultimos 640 ms
    CAL    | al arrancar: puntos guardados por el usuario y de fabrica en tension y en corriente (0 = sin calibrar)
*/
static uint8_t g_antes = 0, g_on = 0, g_off = 0;
static float g_suma[4], g_min[4], g_max[4];
static uint32_t g_n = 0;

static void vaciar()
{
    g_n = 0;
    for (uint8_t c = 0; c < 4; c++)
    {
        g_suma[c] = 0;
        g_min[c] = 1e9f;
        g_max[c] = -1e9f;
    }
}

static String lista(uint8_t bits)
{
    String s;
    for (uint8_t i = 0; i < 8; i++)
        if (bits & (1 << i)) s += String(s.length() ? " " : "") + "I0_" + String(i);
    return s.length() ? s : String("ninguna");
}

static uint8_t leerDI()
{
    uint8_t v = 0;
    for (uint8_t i = 0; i < 8; i++)
        if (digitalRead(I0_X[i])) v |= 1 << i;
    return v;
}

static unsigned puntos(uint8_t c, uint8_t tipo, bool fabrica)
{
    JWPLC_AICalTable t;
    return jwplcAnalogCalGetStored(c, tipo, fabrica, &t) ? jwplcAnalogCalCount(&t) : 0;
}

void setup()
{
    Serial.begin(115200);
    delay(3000);
    Serial.printf("INICIO | E/S listo=%d falla=%u | ADS1115=%s | AI=%u\n", JWPLC_IO.ready() ? 1 : 0, JWPLC_IO.fault(),
                  JWPLC_AI.present() ? "si" : "no", (unsigned)JWPLC_Identity.analogInputs());
    for (uint8_t c = 0; c < 4; c++)
        Serial.printf("CAL    | AI0_%u | tension: usuario=%u fabrica=%u | corriente: usuario=%u fabrica=%u\n", c,
                      puntos(c, JWPLC_AI_CAL_V, false), puntos(c, JWPLC_AI_CAL_V, true), puntos(c, JWPLC_AI_CAL_MA, false),
                      puntos(c, JWPLC_AI_CAL_MA, true));
    vaciar();
    g_antes = leerDI();
}

void loop()
{
    static uint32_t ultMuestra = 0, ultAI = 0, ultVistas = 0;
    static bool reposo = false;
    const uint32_t ms = millis();

    const uint8_t ahora = leerDI();
    const uint8_t cambio = ahora ^ g_antes;
    for (uint8_t i = 0; i < 8; i++)
    {
        if (!(cambio & (1 << i))) continue;
        const bool on = ahora & (1 << i);
        if (on) g_on |= 1 << i;
        else g_off |= 1 << i;
        Serial.printf("DI     | I0_%u %s | encendidas=%d\n", i, on ? "ON" : "OFF", __builtin_popcount(ahora));
    }
    g_antes = ahora;

    if (!reposo && ms >= 8000)
    {
        reposo = true;
        Serial.printf("REPOSO | encendidas: %s\n", lista(ahora).c_str());
    }
    if (ms - ultMuestra >= 20)
    {
        ultMuestra = ms;
        g_n++;
        for (uint8_t c = 0; c < 4; c++)
        {
            const float v = JWPLC_AI.volts(AI0_X[c]);
            g_suma[c] += v;
            if (v < g_min[c]) g_min[c] = v;
            if (v > g_max[c]) g_max[c] = v;
        }
    }
    if (ms - ultAI >= 1000 && g_n > 0)
    {
        ultAI = ms;
        for (uint8_t c = 0; c < 4; c++)
            Serial.printf("%s AI0_%u %.3f (%.3f a %.3f) f%u", c ? " |" : "AI     |", c, g_suma[c] / g_n, g_min[c], g_max[c],
                          JWPLC_AI.fault(AI0_X[c]));
        Serial.println();
        for (uint8_t c = 0; c < 4; c++)
        {
            int32_t uv = 0, pp = 0;
            const bool hay = jwplcAnalogCalSample(c, &uv, &pp);
            Serial.printf("%s AI0_%u ", c ? " |" : "CRUDO  |", c);
            if (hay) Serial.printf("%.4f V pp=%.2f mV", uv / 1e6f, pp / 1000.0f);
            else Serial.print("sin dato");
        }
        Serial.println();
        vaciar();
    }
    if (ms - ultVistas >= 5000)
    {
        ultVistas = ms;
        const uint8_t bien = g_on & g_off;
        Serial.printf("VISTAS | bien: %s | faltan: %s\n", lista(bien).c_str(), lista(~bien).c_str());
    }
    delay(1);
}
