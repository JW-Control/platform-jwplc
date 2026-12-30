/*
  Prueba_Buzzer_CPU (v3): cuánto CPU se lleva JWPLC_Buzzer con 4 notas a la vez.

  Una tarea de prioridad 1 en el núcleo 0 y loop() en el núcleo 1 cuentan vueltas en ventanas de 1 s. Se comparan
  silencio, arpegio y mezcla. También se mide el paro máximo de loop() y se lee el PWM del brillo de la pantalla
  para ver si el buzzer lo cambia (frecuencia y duty; el parpadeo a la vista hay que mirarlo aparte).

  Suena muy bajo (volumen 1 de 255). No necesita botonera, red ni WiFi. Dura ~50 s. Fin: «BUZZER | FIN».
*/
#ifndef VOLUMEN
#define VOLUMEN 1
#endif

static const uint8_t PIN_BRILLO = 45; // TFT-PWM de la v3
static const uint8_t VENTANAS = 6;
struct Caso { const char *nombre; bool suena; JWPLC_BuzzerMode modo; };
static const Caso CASOS[] = {{"SILENCIO", false, JWPLC_BUZZER_ARPEGGIO},
                             {"ARPEGIO", true, JWPLC_BUZZER_ARPEGGIO},
                             {"SILENCIO", false, JWPLC_BUZZER_ARPEGGIO},
                             {"MEZCLA", true, JWPLC_BUZZER_MIX},
                             {"SILENCIO", false, JWPLC_BUZZER_ARPEGGIO}};

static volatile bool g_medir = false;
static volatile uint32_t g_n0 = 0;      // vueltas de la última ventana del núcleo 0
static volatile uint32_t g_ventana0 = 0;

static uint32_t contar(uint32_t ms, uint32_t &maxUs)
{
    uint32_t n = 0;
    const uint32_t ini = micros();
    uint32_t prev = ini, ahora = ini;
    while (ahora - ini < ms * 1000UL)
    {
        ahora = micros();
        if (ahora - prev > maxUs) maxUs = ahora - prev;
        prev = ahora;
        n++;
    }
    return n;
}

static void tarea0(void *)
{
    for (;;)
    {
        if (!g_medir) { vTaskDelay(1); continue; }
        uint32_t m = 0;
        g_n0 = contar(900, m);
        g_ventana0 = g_ventana0 + 1;
        vTaskDelay(pdMS_TO_TICKS(20)); // deja correr a la tarea ociosa
    }
}

void setup()
{
    Serial.begin(115200);
    delay(1500);
    JWPLC_Buzzer.setVolume(VOLUMEN);
    xTaskCreatePinnedToCore(tarea0, "cuenta0", 4096, nullptr, 1, nullptr, 0);
    Serial.println("BUZZER | INICIO");
}

void loop()
{
    static bool fin = false;
    if (fin) { delay(1000); return; }
    double base0 = 0, base1 = 0;
    for (const Caso &c : CASOS)
    {
        JWPLC_Buzzer.stop();
        delay(200);
        if (c.suena)
        {
            JWPLC_Buzzer.setMode(c.modo);
            JWPLC_Buzzer.chord(20000, 262, 330, 392, 523);
            delay(200);
        }
        double s0 = 0, s1 = 0;
        uint32_t maxUs = 0, k0 = 0, vista = g_ventana0;
        g_medir = true;
        for (uint8_t i = 0; i < VENTANAS; i++)
        {
            s1 += contar(900, maxUs);
            delay(100);
            if (g_ventana0 != vista) { vista = g_ventana0; if (i) { s0 += g_n0; k0++; } }
        }
        const bool sonaba = JWPLC_Buzzer.isBusy();
        g_medir = false;
        const double m0 = k0 ? s0 / k0 : 0, m1 = s1 / VENTANAS;
        if (base0 == 0) { base0 = m0; base1 = m1; }
        Serial.printf("BUZZER | %-8s | suena=%d | nucleo0=%.0f (%.2f %%) | nucleo1=%.0f (%.2f %%) | max loop=%lu us | brillo f=%lu duty=%lu\n",
                      c.nombre, sonaba, m0, base0 > 0 ? 100.0 * (1.0 - m0 / base0) : 0.0, m1,
                      base1 > 0 ? 100.0 * (1.0 - m1 / base1) : 0.0, (unsigned long)maxUs,
                      (unsigned long)ledcReadFreq(PIN_BRILLO), (unsigned long)ledcRead(PIN_BRILLO));
        delay(1000);
    }
    JWPLC_Buzzer.stop();
    Serial.println("BUZZER | FIN");
    fin = true;
}
