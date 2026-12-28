/*
  08.Entradas_Analogicas_v3

  Entradas analógicas aisladas de la JWPLC Basic v3 (AI0_0..AI0_3, en la Bottom).
  Cada entrada mide 0 a 12,3 V, o 4 a 20 mA con un shunt externo de 500 ohm entre el borne y GND24V.

  El core lee las cuatro entradas solo, en segundo plano, y entrega el promedio de cada una cada 100 ms:
  - analogRead(AI0_x)            -> escala tipo S7-1200: 0 = 0 V, 27648 = 10 V (= 20 mA con 500 ohm).
  - analogReadMilliVolts(AI0_x)  -> tensión del borne en mV.

  Monitor serie a 115200: una línea por segundo con las cuatro entradas.
  En la JWPLC Basic v2 las entradas analógicas son otras (I_VP / I_VN): este ejemplo solo avisa.
*/

#if defined(JWPLC_BASIC_V3)

// Corriente con el shunt de 500 ohm: I [mA] = V [mV] / 500 ohm.
float miliamperios(uint16_t entrada)
{
    return analogReadMilliVolts(entrada) / 500.0f;
}

void setup()
{
    Serial.begin(115200);
}

void loop()
{
    static uint32_t ultimo = 0;
    if (millis() - ultimo < 1000)
        return;
    ultimo = millis();

    for (uint8_t i = 0; i < AI0_COUNT; ++i)
    {
        const uint16_t entrada = AI0_X[i];
        Serial.printf("AI0_%u: %5u  %6.3f V  %6.2f mA   ",
                      i,
                      analogRead(entrada),
                      analogReadMilliVolts(entrada) / 1000.0f,
                      miliamperios(entrada));
    }
    Serial.println();
}

#else

void setup()
{
    Serial.begin(115200);
}

void loop()
{
    Serial.println("Este ejemplo es para la JWPLC Basic v3 (entradas AI0_0..AI0_3).");
    delay(2000);
}

#endif
