/*
  Prueba_V3_I2C (banco, JWPLC Basic v3 Top+Bottom)

  Comprueba el bus I2C (TCA6424A, DS3232 y ADS1115) a la velocidad del core. No mueve ninguna salida, no usa WiFi ni
  escribe en el RTC. Para comparar, compilar otra vez con -DJWPLC_I2C_HZ=100000.

  Cada segundo imprime (115200):
    IO   listo, falla y entradas I0_0..I0_7 en hexadecimal
    RTC  lecturas, fallidas en el bus, tiempo de una lectura, si la hora es valida (sin pila no lo es) y segundos que avanzo
         frente a los que pasaron
    BUS  veces que cada chip no contesto a su direccion: TCA6424A 0x22, ADS1115 0x48 y DS3232 0x68
    TCA  tiempo de leer las 8 entradas (un banco) del TCA6424A, incluida la espera si otra tarea usa el bus
    AI   minimo y maximo de cada canal desde el arranque, en milivoltios, y falla
*/

#include "jwplc_i2c_bridge.h"
extern "C"
{
#include "peripheral-tca6424a.h"
}

static uint32_t g_ops = 0, g_err = 0, g_minUs = UINT32_MAX, g_maxUs = 0, g_sumaUs = 0;
static uint32_t g_rtcInicio = 0, g_msInicio = 0, g_rtcAhora = 0, g_ioFallas = 0;
static uint32_t g_sondeos = 0, g_mudo[3] = {0};
static const uint8_t DIRECCIONES[3] = {0x22, 0x48, 0x68};
static uint32_t g_tcaOps = 0, g_tcaErr = 0, g_tcaMin = UINT32_MAX, g_tcaMax = 0, g_tcaSuma = 0;
static bool g_horaValida = false;
static float g_aiMin[4], g_aiMax[4];

static void leerRTC()
{
    JWPLC_RTC.clearError();
    const uint32_t t0 = micros();
    const JW_RTC::DateTime dt = JWPLC_RTC.now();
    const uint32_t us = micros() - t0;
    const bool ok = JWPLC_RTC.lastError() == JW_RTC::Error::Ok;
    // Segundos del mes: basta para ver si el reloj avanza, aunque la hora no este puesta.
    const uint32_t t = ((uint32_t)dt.day * 24 + dt.hour) * 3600UL + (uint32_t)dt.minute * 60 + dt.second + 1;
    g_horaValida = dt.valid;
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

static void leerTCA()
{
    uint8_t banco = 0;
    const uint32_t t0 = micros();
    const bool ok = TCA6424A_readBank(TCA6424A_DEFAULT_ADDRESS, 0, &banco);
    const uint32_t us = micros() - t0;
    g_tcaOps++;
    g_tcaSuma += us;
    if (us < g_tcaMin) g_tcaMin = us;
    if (us > g_tcaMax) g_tcaMax = us;
    if (!ok) g_tcaErr++;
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
        leerTCA();
        g_sondeos++;
        for (uint8_t n = 0; n < 3; n++)
        {
            if (jwplcI2C_probe(DIRECCIONES[n]) != 0) g_mudo[n]++;
        }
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
        Serial.printf("RTC | ops=%lu err=%lu us min/prom/max=%lu/%lu/%lu | hora valida=%d avanzo=%lu s de %lu s\n", (unsigned long)g_ops,
                      (unsigned long)g_err, (unsigned long)g_minUs, (unsigned long)(g_sumaUs / g_ops),
                      (unsigned long)g_maxUs, g_horaValida ? 1 : 0, (unsigned long)(g_rtcAhora - g_rtcInicio),
                      (unsigned long)((ms - g_msInicio) / 1000));
        Serial.printf("TCA | ops=%lu err=%lu us min/prom/max=%lu/%lu/%lu\n", (unsigned long)g_tcaOps, (unsigned long)g_tcaErr,
                      (unsigned long)g_tcaMin, (unsigned long)(g_tcaSuma / g_tcaOps), (unsigned long)g_tcaMax);
        Serial.printf("BUS | sondeos=%lu sin respuesta: TCA=%lu ADS=%lu RTC=%lu\n", (unsigned long)g_sondeos,
                      (unsigned long)g_mudo[0], (unsigned long)g_mudo[1], (unsigned long)g_mudo[2]);
        for (uint8_t n = 0; n < 4; n++)
        {
            Serial.printf("AI%u | min=%.1f max=%.1f mV falla=%u\n", n, g_aiMin[n], g_aiMax[n], JWPLC_AI.fault(AI0_X[n]));
        }
    }
}
