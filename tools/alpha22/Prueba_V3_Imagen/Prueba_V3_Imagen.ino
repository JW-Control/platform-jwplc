// Prueba_V3_Imagen: comprueba por el monitor serie que la pantalla del v3 queda bien dibujada. Dura unos 25 s, sin WiFi.
//
// 20 rondas. En cada una cambian 12 campos trece veces seguidas y se saca una huella de la imagen; luego se va a otra página, se
// vuelve (la página se dibuja completa) y se saca otra. Las dos deben ser iguales entre sí e iguales a la del simulador.
//
//   IMAGEN | ronda=1 | cambios=xxxxxxxx | completa=xxxxxxxx | simulador=xxxxxxxx | sinEnviar=0 | OK
//   IMAGEN | FIN | bien=20/20 | dmaErr=0
//
// Compara el búfer de dibujo y la copia de lo enviado. Lo que muestra el vidrio no se puede leer: eso se mira.
#include <JWPLC_Display.h>
#include <JWPLC_TFT_Frame.h>

#if !defined(JWPLC_TFT_HAS_FRAME)
#error "Prueba solo para el JWPLC Basic v3"
#endif

static const uint8_t RONDAS = 20;
// Huellas sacadas del simulador con este mismo sketch. Si cambia el dibujo a propósito, se vuelven a sacar.
static const uint32_t ESPERADA[RONDAS] = {
    0x28613D5B, 0x85BF8E5A, 0xDBBEEE0A, 0x1CFC320C, 0x57A32E18,
    0xE2303C38, 0xB3CE77DF, 0x8D3A6477, 0xAEDE7995, 0x4D704A15,
    0x3B145E20, 0x0AC36136, 0x763FF8DC, 0xAAD50A85, 0x8475923E,
    0x0C9845F2, 0x6A4584FE, 0x46B1C88B, 0xD37F56BB, 0x5519C1B4,
};

static JWPLC_UIField g_campos[13];
static uint32_t g_semilla = 7;
static uint8_t g_ronda = 0;
static uint8_t g_bien = 0;

static uint32_t azar(uint32_t n)
{
    g_semilla = g_semilla * 1664525UL + 1013904223UL;
    return (g_semilla >> 8) % n;
}

static void cambiar()
{
    static const char *const TEXTOS[] = {"", "A", "ABC", "ABD", "hola g", "12345678", "\xF1u", "gyp"};
    static const float ESCALA[] = {1, 10, 100, 1000, 10000};
    for (uint8_t i = 0; i < 12; i++)
    {
        if (azar(3) == 0)
        {
            continue;
        }
        if (i % 4 == 3)
        {
            JWPLC_Display.setBool(i + 1, azar(2));
        }
        else if (i % 4 == 2)
        {
            JWPLC_Display.setText(i + 1, TEXTOS[azar(8)]);
        }
        else
        {
            const float v = ((float)azar(2000) - 700) / 1000.0f;
            JWPLC_Display.setValue(i + 1, v * ESCALA[azar(5)]);
        }
    }
}

void setup()
{
    Serial.begin(115200);
    JWPLC_Display.setIdleWakeMode(IDLE_WAKE_DISABLED);
    JWPLC_Display.setIdleReturnMode(IDLE_RETURN_DISABLED);
    JWPLC_Display.setUserRefreshMode(USER_REFRESH_ON_DEMAND);
    for (uint8_t i = 0; i < 12; i++)
    {
        const int16_t x = (i % 2) * 160 + 2;
        const int16_t y = 5 + (i / 2) * 38;
        if (i % 4 == 3)
        {
            g_campos[i] = JWPLC_UIBoolField(i + 1, x, y, "B", JWPLC_UIBoolText("SI", "APAGADO"), 0);
        }
        else if (i % 4 == 2)
        {
            g_campos[i] = JWPLC_UITextField(i + 1, x, y, "T", 8, 0);
        }
        else
        {
            g_campos[i] = JWPLC_UIValueField(i + 1, x, y, "V", "C", JWPLC_UIValueFormat(7, 1, false, false), 0);
        }
        g_campos[i].style.valueAlign = i < 4 ? JWPLC_UI_ALIGN_LEFT : i < 8 ? JWPLC_UI_ALIGN_CENTER : JWPLC_UI_ALIGN_RIGHT;
    }
    g_campos[12] = JWPLC_UIValueField(20, 5, 5, "X", "", JWPLC_UIValueFormat(6, 1, false, false), 1);
    JWPLC_Display.setFields(g_campos, 13);
    JWPLC_Display.enterUserUI();
    delay(3000); // da tiempo a abrir el monitor
}

void loop()
{
    if (g_ronda >= RONDAS)
    {
        delay(100);
        return;
    }
    for (uint8_t i = 0; i < 13; i++)
    {
        cambiar();
        delay(40);
    }
    delay(150);
    uint32_t faltan1 = 0;
    uint32_t faltan2 = 0;
    const uint32_t cambios = jwplcFrameHash(&faltan1, 500);
    JWPLC_Display.setUserPage(1);
    delay(150);
    JWPLC_Display.setUserPage(0);
    delay(200);
    const uint32_t completa = jwplcFrameHash(&faltan2, 500);
    const uint32_t esperada = ESPERADA[g_ronda];
    const bool bien = cambios != 0 && cambios == completa && cambios == esperada && faltan1 + faltan2 == 0;
    g_bien += bien;
    g_ronda++;
    Serial.printf("IMAGEN | ronda=%u | cambios=%08lX | completa=%08lX | simulador=%08lX | sinEnviar=%lu | %s\n", g_ronda,
                  (unsigned long)cambios, (unsigned long)completa, (unsigned long)esperada,
                  (unsigned long)(faltan1 + faltan2), bien ? "OK" : "FALLA");
    if (g_ronda == RONDAS)
    {
        JWPLC_FrameStats s;
        jwplcFrameStats(&s, false);
        Serial.printf("IMAGEN | FIN | bien=%u/%u | dmaErr=%lu\n", g_bien, RONDAS, (unsigned long)s.dmaErrors);
    }
}
