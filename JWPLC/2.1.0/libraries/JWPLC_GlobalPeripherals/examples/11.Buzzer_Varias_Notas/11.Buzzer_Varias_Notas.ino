/*
  11.Buzzer_Varias_Notas

  Varias notas a la vez en el buzzer integrado (hasta 4 voces), sin delay()
  ni service(): todo es no bloqueante, como en 07.Buzzer_Basic.

  Un buzzer genera una sola onda. Hay dos formas de oír varias notas:
  - JWPLC_BUZZER_ARPEGGIO (por defecto): la salida rota entre las notas cada
    20 ms. Suena a consola de 8 bits y no gasta CPU.
  - JWPLC_BUZZER_MIX: mezcla real. Suma las ondas y las saca como PWM rápido;
    la bobina del buzzer lo filtra y las notas suenan juntas.

  Canción: «Daisy Bell» (Harry Dacre, 1892, dominio público) a 4 voces:
  melodía, bajo y dos notas de acompañamiento de vals.

  Botonera:
  - OK:    tocar la canción (4 voces) en bucle.
  - UP:    acorde de Do mayor (Do-Mi-Sol) durante 1 s.
  - DOWN:  cambiar de modo (arpegio / mezcla).
  - ESC:   detener.
  - LEFT / RIGHT: bajar / subir volumen (0..255).
*/

static const JWPLC_BuzzerNote DAISY_MELODIA[] = {
    {784, 990}, {659, 990}, {523, 990}, {392, 990}, {440, 330}, {494, 330}, {523, 330}, {440, 660}, {523, 330}, {392, 1980}, {587, 990}, {784, 990}, {659, 990}, {523, 990}, {440, 330}, {494, 330}, {523, 330}, {587, 660}, {659, 330}, {587, 1980}};

static const JWPLC_BuzzerNote DAISY_BAJO[] = {
    {131, 330}, {0, 660}, {131, 330}, {0, 660}, {131, 330}, {0, 660}, {131, 330}, {0, 660}, {175, 330}, {0, 660}, {175, 330}, {0, 660}, {131, 330}, {0, 660}, {131, 330}, {0, 660}, {196, 330}, {0, 660}, {196, 330}, {0, 660}, {131, 330}, {0, 660}, {131, 330}, {0, 660}, {175, 330}, {0, 660}, {196, 330}, {0, 660}, {196, 330}, {0, 660}, {196, 330}, {0, 660}};

static const JWPLC_BuzzerNote DAISY_ACORDE1[] = {
    {0, 330}, {330, 330}, {330, 330}, {0, 330}, {330, 330}, {330, 330}, {0, 330}, {330, 330}, {330, 330}, {0, 330}, {330, 330}, {330, 330}, {0, 330}, {349, 330}, {349, 330}, {0, 330}, {349, 330}, {349, 330}, {0, 330}, {330, 330}, {330, 330}, {0, 330}, {330, 330}, {330, 330}, {0, 330}, {294, 330}, {294, 330}, {0, 330}, {294, 330}, {294, 330}, {0, 330}, {330, 330}, {330, 330}, {0, 330}, {330, 330}, {330, 330}, {0, 330}, {349, 330}, {349, 330}, {0, 330}, {294, 330}, {294, 330}, {0, 330}, {294, 330}, {294, 330}, {0, 330}, {294, 330}, {294, 330}};

static const JWPLC_BuzzerNote DAISY_ACORDE2[] = {
    {0, 330}, {392, 330}, {392, 330}, {0, 330}, {392, 330}, {392, 330}, {0, 330}, {392, 330}, {392, 330}, {0, 330}, {392, 330}, {392, 330}, {0, 330}, {440, 330}, {440, 330}, {0, 330}, {440, 330}, {440, 330}, {0, 330}, {392, 330}, {392, 330}, {0, 330}, {392, 330}, {392, 330}, {0, 330}, {392, 330}, {392, 330}, {0, 330}, {392, 330}, {392, 330}, {0, 330}, {392, 330}, {392, 330}, {0, 330}, {392, 330}, {392, 330}, {0, 330}, {440, 330}, {440, 330}, {0, 330}, {392, 330}, {392, 330}, {0, 330}, {392, 330}, {392, 330}, {0, 330}, {392, 330}, {392, 330}};

void mostrarModo()
{
    Serial.printf("Modo: %s\n", JWPLC_Buzzer.mode() == JWPLC_BUZZER_MIX ? "mezcla" : "arpegio");
}

void setup()
{
    Serial.begin(115200);
    JWPLC_Buzzer.setVolume(32);
    JWPLC_Buzzer.setMode(JWPLC_BUZZER_ARPEGGIO);
    JWPLC_Buttons.clearPendingInput();
    Serial.println("JWPLC Basic - Buzzer a varias voces");
    mostrarModo();
}

void loop()
{
    if (JWPLC_Buttons.pressed(BTN_OK))
    {
        JWPLC_Buzzer.play(DAISY_MELODIA, DAISY_BAJO, DAISY_ACORDE1, DAISY_ACORDE2, true);
        Serial.println("Cancion: Daisy Bell");
    }

    if (JWPLC_Buttons.pressed(BTN_UP))
        JWPLC_Buzzer.chord(1000, 523, 659, 784); // Do5, Mi5, Sol5

    if (JWPLC_Buttons.pressed(BTN_DOWN))
    {
        const bool mezcla = JWPLC_Buzzer.mode() == JWPLC_BUZZER_MIX;
        JWPLC_Buzzer.setMode(mezcla ? JWPLC_BUZZER_ARPEGGIO : JWPLC_BUZZER_MIX);
        mostrarModo();
    }

    if (JWPLC_Buttons.pressed(BTN_ESC))
        JWPLC_Buzzer.stop();

    int delta = 0;
    if (JWPLC_Buttons.pressed(BTN_LEFT))
        delta -= 16;
    if (JWPLC_Buttons.pressed(BTN_RIGHT))
        delta += 16;
    if (delta != 0)
    {
        const int v = (int)JWPLC_Buzzer.volume() + delta;
        JWPLC_Buzzer.setVolume((uint8_t)constrain(v, 0, 255));
        Serial.printf("Volumen: %u\n", JWPLC_Buzzer.volume());
    }
}
