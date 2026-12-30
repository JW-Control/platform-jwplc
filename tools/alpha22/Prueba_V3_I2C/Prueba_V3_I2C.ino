/*
  Prueba_V3_I2C (banco, JWPLC Basic v3 Top+Bottom)

  Comprueba el bus I2C (TCA6424A, DS3232 y ADS1115) a la velocidad del core. No mueve ninguna salida, no usa WiFi ni
  escribe en el RTC. Para comparar, compilar otra vez con -DJWPLC_I2C_HZ=100000.

  Cada segundo imprime (115200):
    IO   listo, falla y entradas I0_0..I0_7 en hexadecimal
    RTC  lecturas, fallidas, tiempo de una lectura y segundos que avanzo frente a los que pasaron
    AI   minimo y maximo de cada canal desde el arranque, en milivoltios, y falla
*/

static uint32_t g_ops = 0, g_err = 0, g_minUs = UINT32_MAX, g_maxUs = 0, g_sumaUs = 0;
static uint32_t g_rtcInicio = 0, g_msInicio = 0, g_rtcAhora = 0, g_ioFallas = 0;
static float g_aiMin[4], g_aiMax[4];

static void leerRTC()
{
    uint32_t t = 0;
    const uint32_t t0 = micros();
    const bool ok = JWPLC_RTC.readUnix(t);
    const uint32_t us = micros() - t0;
    g_ops++;
    g_sumaUs += us;
    if (us < g_minUs) g_minUs = us;
    if (us > g_maxUs) g_maxUs = us;
    if (!ok)
    {
        g_err++;
        return;
    }
    if (g_rtcInicio == 0)
    {
        g_rtcInicio = t;
        g_msInicio = millis();
    }
    g_rtcAhora = t;
}

void setup()
{
    Serial.begin(115200);
    delay(1500);
    Serial.printf("Prueba_V3_I2C | I2C=%lu Hz | IO listo=%d falla=%u | RTC=%s | ADS1115=%s\n", (unsigned long)JWPLC_I2C_HZ,
                  JWPLC_IO.ready() ? 1 : 0, JWPLC_IO.fault(), JWPLC_RTC.isPresent() ? "si" : "no",
                  JWPLC_AI.present() ? "si" : "no");
    for (uint8_t n = 0; n < 4; n++)
    {
        g_aiMin[n] = 1e9f;
        g_aiMax[n] = -1e9f;
    }
}

void loop()
{
    static uint32_t ultRtc = 0, ultRep = 0;
    const uint32_t ms = millis();

    if (ms - ultRtc >= 50)
    {
        ultRtc = ms;
        leerRTC();
        if (!JWPLC_IO.ready() || JWPLC_IO.fault() != 0) g_ioFallas++;
        for (uint8_t n = 0; n < 4; n++)
        {
            const float mv = JWPLC_AI.volts(AI0_X[n]) * 1000.0f;
            if (mv < g_aiMin[n]) g_aiMin[n] = mv;
            if (mv > g_aiMax[n]) g_aiMax[n] = mv;
        }
    }

    if (ms - ultRep >= 1000)
    {
        ultRep = ms;
        Serial.printf("IO  | listo=%d falla=%u revisiones con falla=%lu entradas=%02X\n", JWPLC_IO.ready() ? 1 : 0,
                      JWPLC_IO.fault(), (unsigned long)g_ioFallas, JWPLC_IO.inputs());
        Serial.printf("RTC | ops=%lu err=%lu us min/prom/max=%lu/%lu/%lu | avanzo=%lu s de %lu s\n", (unsigned long)g_ops,
                      (unsigned long)g_err, (unsigned long)g_minUs, (unsigned long)(g_sumaUs / g_ops),
                      (unsigned long)g_maxUs, (unsigned long)(g_rtcAhora - g_rtcInicio),
                      (unsigned long)((ms - g_msInicio) / 1000));
        for (uint8_t n = 0; n < 4; n++)
        {
            Serial.printf("AI%u | min=%.1f max=%.1f mV falla=%u\n", n, g_aiMin[n], g_aiMax[n], JWPLC_AI.fault(AI0_X[n]));
        }
    }
}
