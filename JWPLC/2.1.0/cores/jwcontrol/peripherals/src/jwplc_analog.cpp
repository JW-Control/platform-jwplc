// Driver del ADS1115 de la JWPLC Basic v3 (entradas analógicas aisladas). Ver jwplc_analog.h.
#include "jwplc_hardware_config.h"
#include "jwplc_analog.h"

#include <Arduino.h>

#if defined(JWPLC_HAS_ADS1115) && JWPLC_HAS_ADS1115

#include "jwplc_i2c_bridge.h"

// Arduino.h redirige analogRead()/analogReadMilliVolts() a los wrappers de abajo; aquí se llaman las del ESP32.
#undef analogRead
#undef analogReadMilliVolts

namespace
{
    constexpr uint8_t  ADS_ADDR        = 0x48;
    constexpr uint8_t  REG_CONVERSION  = 0x00;
    constexpr uint8_t  REG_CONFIG      = 0x01;
    // OS=1 (convertir), MUX=1xx (AINx contra GND), PGA=010 (±2,048 V), MODE=1 (una conversión),
    // DR=101 (250 SPS, 4 ms), comparador apagado (COMP_QUE=11).
    constexpr uint16_t CFG_BASE        = 0x8000u | (2u << 9) | (1u << 8) | (5u << 5) | 0x0003u;
    constexpr uint32_t CONV_MS         = 5;      // 4 ms de conversión + margen
    constexpr uint32_t WINDOW_MS       = 100;    // promedio publicado (nota 6 de la hoja AI_Cuad)
    constexpr uint32_t RETRY_MS        = 1000;   // sin Bottom: probar de nuevo cada segundo
    constexpr uint8_t  MAX_FAILS       = 5;      // fallas I2C seguidas antes de darlo por ausente

    bool     g_present = false;
    bool     g_converting = false;
    uint8_t  g_channel = 0;
    uint8_t  g_fails = 0;
    uint32_t g_convStartMs = 0;
    uint32_t g_lastProbeMs = 0;
    uint32_t g_windowStartMs = 0;
    bool     g_probed = false;

    int32_t  g_sum[JWPLC_AI_CHANNELS] = {};
    uint16_t g_count[JWPLC_AI_CHANNELS] = {};
    volatile int32_t g_mv[JWPLC_AI_CHANNELS] = {};
    volatile bool    g_valid[JWPLC_AI_CHANNELS] = {};

    bool startConversion(uint8_t ch)
    {
        const uint16_t cfg = CFG_BASE | (uint16_t)((4u + ch) << 12);
        const uint8_t data[2] = {(uint8_t)(cfg >> 8), (uint8_t)(cfg & 0xFF)};
        return jwplcI2C_writeRegs(ADS_ADDR, REG_CONFIG, 2, data) == 0;
    }

    bool readConversion(int16_t *raw)
    {
        uint8_t data[2] = {0, 0};
        if (jwplcI2C_readRegs(ADS_ADDR, REG_CONVERSION, 2, data) != 0)
            return false;
        *raw = (int16_t)(((uint16_t)data[0] << 8) | data[1]);
        return true;
    }

    // Tensión en el borne: ADC a ±2,048 V (62,5 µV/LSB) por el divisor 100k/20k (×6) = 375 µV/LSB = raw·3/8 mV.
    int32_t rawToMilliVolts(int32_t raw)
    {
        if (raw < 0)
            raw = 0;
        return (raw * 3) / 8;
    }

    void markAbsent()
    {
        g_present = false;
        g_converting = false;
        for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
        {
            g_valid[i] = false;
            g_sum[i] = 0;
            g_count[i] = 0;
        }
    }

    void publishWindow()
    {
        for (uint8_t i = 0; i < JWPLC_AI_CHANNELS; ++i)
        {
            if (g_count[i] == 0)
                continue;
            g_mv[i] = rawToMilliVolts(g_sum[i] / (int32_t)g_count[i]);
            g_valid[i] = true;
            g_sum[i] = 0;
            g_count[i] = 0;
        }
    }
}

extern "C" void jwplcAnalogTick(void)
{
    const uint32_t now = millis();

    if (!g_present)
    {
        if (g_probed && (uint32_t)(now - g_lastProbeMs) < RETRY_MS)
            return;
        g_probed = true;
        g_lastProbeMs = now;
        if (jwplcI2C_probe(ADS_ADDR) != 0)
            return;
        g_present = true;
        g_fails = 0;
        g_channel = 0;
        g_windowStartMs = now;
    }

    if (g_converting)
    {
        if ((uint32_t)(now - g_convStartMs) < CONV_MS)
            return;
        int16_t raw = 0;
        if (readConversion(&raw))
        {
            g_fails = 0;
            g_sum[g_channel] += raw;
            g_count[g_channel]++;
        }
        else if (++g_fails >= MAX_FAILS)
        {
            markAbsent();
            return;
        }
        g_converting = false;
        g_channel = (uint8_t)((g_channel + 1) % JWPLC_AI_CHANNELS);
    }

    if ((uint32_t)(now - g_windowStartMs) >= WINDOW_MS)
    {
        g_windowStartMs = now;
        publishWindow();
    }

    if (startConversion(g_channel))
    {
        g_converting = true;
        g_convStartMs = now;
    }
    else if (++g_fails >= MAX_FAILS)
    {
        markAbsent();
    }
}

extern "C" bool jwplcAnalogPresent(void)
{
    return g_present;
}

extern "C" bool jwplcAnalogValid(uint8_t channel)
{
    return channel < JWPLC_AI_CHANNELS && g_present && g_valid[channel];
}

extern "C" int32_t jwplcAnalogMilliVolts(uint8_t channel)
{
    return jwplcAnalogValid(channel) ? g_mv[channel] : 0;
}

extern "C" uint16_t jwplcAnalogS7(uint8_t channel)
{
    const int32_t s7 = (jwplcAnalogMilliVolts(channel) * 27648) / 10000;
    return (uint16_t)(s7 > 32767 ? 32767 : s7);
}

extern "C" uint16_t jwplc_analogRead(uint16_t pin)
{
    if (jwplc_isAnalogPinValue(pin))
        return jwplcAnalogS7((uint8_t)(pin & 0xFFu));
    return analogRead((uint8_t)pin);
}

extern "C" uint32_t jwplc_analogReadMilliVolts(uint16_t pin)
{
    if (jwplc_isAnalogPinValue(pin))
        return (uint32_t)jwplcAnalogMilliVolts((uint8_t)(pin & 0xFFu));
    return analogReadMilliVolts((uint8_t)pin);
}

#endif // JWPLC_HAS_ADS1115
