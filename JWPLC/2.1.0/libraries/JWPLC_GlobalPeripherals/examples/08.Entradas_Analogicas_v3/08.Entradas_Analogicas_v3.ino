/*
  08.Entradas_Analogicas_v3

  Entradas analógicas aisladas de la JWPLC Basic v3 (AI0_0..AI0_3, borne AI de la Bottom).
  Cada entrada mide 0 a 12,3 V, o 0/4 a 20 mA con un shunt externo entre el borne y GND24V
  (500 ohm por defecto; con 250 ohm el core usa más ganancia y no se pierde resolución).

  El core lee las cuatro entradas solo, en segundo plano (cada una cada 20 ms), y las filtra.
  En este ejemplo:
  - AI0_0: tensión 0-10 V, mostrada en V.
  - AI0_1: transmisor de presión 4-20 mA de 0 a 10 bar con shunt de 500 ohm.
  - AI0_2 y AI0_3: tensión, con su valor en escala S7 (27648 = 10 V).

  Monitor serie a 115200: una línea por segundo.
  En la JWPLC Basic v2 las entradas analógicas son otras (I_VP / I_VN): este ejemplo solo avisa.
*/

#if defined(JWPLC_BASIC_V3)

const char *nombreFalla(uint8_t falla)
{
    if (falla == AI_SIN_MODULO)
        return "sin modulo";
    if (falla == AI_LAZO_ABIERTO)
        return "lazo abierto";
    if (falla == AI_SOBRERANGO)
        return "sobrerango";
    return "ok";
}

void setup()
{
    Serial.begin(115200);

    // AI0_1: transmisor 4-20 mA de 0 a 10 bar.
    JWPLC_AI.modo(AI0_1, AI_4_20MA);
    JWPLC_AI.shunt(AI0_1, 500);
    JWPLC_AI.escala(AI0_1, 0.0, 10.0);
    JWPLC_AI.filtro(AI0_1, AI_FILTRO_MEDIO);
}

void loop()
{
    static uint32_t ultimo = 0;
    if (millis() - ultimo < 1000)
        return;
    ultimo = millis();

    Serial.printf("AI0_0 %.3f V | AI0_1 %.2f mA = %.2f bar (%s) | AI0_2 %ld | AI0_3 %ld\n",
                  JWPLC_AI.voltios(AI0_0),
                  JWPLC_AI.miliamperios(AI0_1),
                  JWPLC_AI.valor(AI0_1),
                  nombreFalla(JWPLC_AI.falla(AI0_1)),
                  JWPLC_AI.leer(AI0_2),
                  JWPLC_AI.leer(AI0_3));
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
