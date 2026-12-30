/*
  08.Entradas_Analogicas_v3

  Entradas analógicas aisladas de la JWPLC Basic v3 (AI0_0..AI0_3, borne AI de la Bottom).
  Cada entrada mide 0 a 12,3 V, o 0/4 a 20 mA con un shunt externo entre el borne y GND24V
  (500 ohm por defecto; también vale 250 ohm o el valor medido con el multímetro).
  AI0_0 es la primera entrada del borne. El equipo debe tener conectados los 24 V: solo con el USB, "sin modulo".

  El core lee las cuatro entradas solo, en segundo plano (cada una cada 20 ms), y las filtra.
  En este ejemplo:
  - AI0_0: tensión 0-10 V, mostrada en V.
  - AI0_1: transmisor de presión 4-20 mA de 0 a 10 bar con shunt de 500 ohm.
  - AI0_2 y AI0_3: tensión, con su valor en escala S7 (27648 = 10 V).

  Monitor serie a 115200: una línea por segundo.
  En la JWPLC Basic v2 las entradas analógicas son otras (I_VP / I_VN): este ejemplo solo avisa.
*/

#if defined(JWPLC_BASIC_V3)

String nombreFalla(uint8_t falla)
{
    if (falla == AI_NO_MODULE)
        return "sin modulo";
    if (falla == AI_OPEN_LOOP)
        return "lazo abierto";
    if (falla == AI_OVERRANGE)
        return "sobrerango";
    return "ok";
}

void setup()
{
    Serial.begin(115200);

    // AI0_1: transmisor 4-20 mA de 0 a 10 bar.
    JWPLC_AI.mode(AI0_1, AI_4_20MA);
    JWPLC_AI.shunt(AI0_1, AI_SHUNT_500); // o el valor medido, p. ej. 498.7
    JWPLC_AI.scale(AI0_1, 0.0, 10.0);
    JWPLC_AI.filter(AI0_1, AI_FILTER_MEDIUM);
}

void loop()
{
    static uint32_t ultimo = 0;
    if (millis() - ultimo < 1000)
        return;
    ultimo = millis();

    Serial.printf("AI0_0 %.3f V | AI0_1 %.2f mA = %.2f bar (%s) | AI0_2 %ld | AI0_3 %ld\n",
                  JWPLC_AI.volts(AI0_0),
                  JWPLC_AI.milliamps(AI0_1),
                  JWPLC_AI.value(AI0_1),
                  nombreFalla(JWPLC_AI.fault(AI0_1)).c_str(),
                  JWPLC_AI.read(AI0_2),
                  JWPLC_AI.read(AI0_3));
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
