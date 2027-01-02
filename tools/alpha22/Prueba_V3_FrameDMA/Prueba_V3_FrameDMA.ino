/*
  Prueba_V3_FrameDMA (banco, JWPLC Basic v3)

  Prueba el búfer de pantalla en PSRAM con envío por DMA (b7c8f20):
  1. Imagen: recorre IDLE -> USER p0 -> USER p1 -> CONFIG -> IDLE cada 3 s
     (o a mano por serie). Mirar la TFT: colores, filas corridas, basura.
  2. FRAM: escribe y relee 256 bytes en 0x7000 cada 20 ms mientras cambia la
     pantalla. Cuenta errores y el peor tiempo de una operación FRAM.
  3. Cada 5 s imprime jwplcFrameStats() y el peor hueco de loop().

  Serie (115200): a = automático on/off, i = IDLE, u = USER, 0/1 = página,
  c = CONFIG, r = reiniciar contadores.
*/
#include <JWPLC_TFT_Frame.h>
#include <esp_heap_caps.h>

enum FieldId : uint8_t { F_IN = 1, F_CNT, F_TIME, F_ERR };

static uint32_t g_vuelta = 0, g_framErr = 0, g_framOps = 0, g_framMaxUs = 0, g_loopMaxUs = 0;

static const JWPLC_UIField FIELDS[] = {
    JWPLC_UIValueField(F_IN, 20, 45, "Entradas", "", JWPLC_UIValueFormat(3, 0, false, false), 0),
    JWPLC_UIValueField(F_CNT, 20, 110, "Vuelta", "", JWPLC_UIValueFormat(6, 0, false, false), 0),
    JWPLC_UIValueField(F_TIME, 20, 45, "Hora", "", JWPLC_UIDateTimeFormat(JWPLC_UI_DATETIME_HH_MM_SS), 1),
    JWPLC_UIValueField(F_ERR, 20, 110, "Err FRAM", "", JWPLC_UIValueFormat(6, 0, false, false), 1)};

static bool g_auto = true;
static uint8_t g_paso = 0;
// Hueco máximo por paso. El de USER p0 incluye enterUserUI(), que dibuja la página dentro del loop() que lo llama.
static uint32_t g_huecoPaso[4] = {0};

static void irA(uint8_t paso)
{
    g_paso = paso;
    switch (paso)
    {
    case 0: JWPLC_Display.goIdle(); Serial.println("-> IDLE"); break;
    case 1: JWPLC_Display.setUserPage(0); JWPLC_Display.enterUserUI(); Serial.println("-> USER p0"); break;
    case 2: JWPLC_Display.setUserPage(1); Serial.println("-> USER p1"); break;
    case 3: JWPLC_Display.enterSystem(); Serial.println("-> CONFIG"); break;
    }
}

static void pruebaFram()
{
    static uint8_t semilla = 0;
    uint8_t esc[256], lei[256];
    semilla++;
    for (int i = 0; i < 256; i++) esc[i] = (uint8_t)(i * 7 + semilla);
    uint32_t t0 = micros();
    JWPLC_FRAM.writeEnable(true);
    bool okW = JWPLC_FRAM.write(0x7000, esc, sizeof(esc));
    bool okR = JWPLC_FRAM.read(0x7000, lei, sizeof(lei));
    uint32_t dt = micros() - t0;
    if (dt > g_framMaxUs) g_framMaxUs = dt;
    g_framOps++;
    if (!okW || !okR || memcmp(esc, lei, sizeof(esc)) != 0) g_framErr++;
}

static void reporte()
{
    Serial.printf("HUECO us | IDLE=%lu USER_p0=%lu USER_p1=%lu CONFIG=%lu\n", (unsigned long)g_huecoPaso[0],
                  (unsigned long)g_huecoPaso[1], (unsigned long)g_huecoPaso[2], (unsigned long)g_huecoPaso[3]);
    JWPLC_FrameStats s;
    jwplcFrameStats(&s, true);
    Serial.printf("FRAME | dma=%d rects=%lu drawn=%lu pixels=%lu dmaErrors=%lu underflows=%lu maxBusUs=%lu maxCopyUs=%lu\n",
                  s.dma, (unsigned long)s.rects, (unsigned long)s.drawn, (unsigned long)s.pixels,
                  (unsigned long)s.dmaErrors, (unsigned long)s.underflows, (unsigned long)s.maxBusUs, (unsigned long)s.maxCopyUs);
    Serial.printf("FRAM  | ops=%lu err=%lu max(256B esc+lect)=%luus | loop hueco max=%luus | heap int=%u psram=%u\n",
                  (unsigned long)g_framOps, (unsigned long)g_framErr, (unsigned long)g_framMaxUs,
                  (unsigned long)g_loopMaxUs, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)ESP.getFreePsram());
    g_framMaxUs = 0;
    g_loopMaxUs = 0;
}

void setup()
{
    Serial.begin(115200);
    delay(1500);
    JWPLC_Display.setIdleWakeMode(IDLE_WAKE_DISABLED);
    JWPLC_Display.setIdleReturnMode(IDLE_RETURN_DISABLED);
    JWPLC_Display.setUserRefreshMode(USER_REFRESH_ON_DEMAND);
    if (!JWPLC_Display.setFields(FIELDS, sizeof(FIELDS) / sizeof(FIELDS[0])))
        Serial.println("ERROR: setFields");
    Serial.printf("Prueba_V3_FrameDMA | PSRAM=%u B libre\n", (unsigned)ESP.getFreePsram());
    Serial.println("a=auto i=IDLE u=USER 0/1=pagina c=CONFIG r=reiniciar");
}

void loop()
{
    static uint32_t ultLoop = micros(), ultPaso = 0, ultFram = 0, ultRep = 0, ultVal = 0;
    uint32_t ahora = micros();
    uint32_t hueco = ahora - ultLoop;
    ultLoop = ahora;
    if (hueco > g_loopMaxUs) g_loopMaxUs = hueco;
    if (hueco > g_huecoPaso[g_paso]) g_huecoPaso[g_paso] = hueco;

    if (Serial.available())
    {
        char c = Serial.read();
        if (c == 'a') { g_auto = !g_auto; Serial.printf("auto=%d\n", g_auto); }
        else if (c == 'i') irA(0);
        else if (c == 'u') irA(1);
        else if (c == '0') { JWPLC_Display.setUserPage(0); Serial.println("p0"); }
        else if (c == '1') { JWPLC_Display.setUserPage(1); Serial.println("p1"); }
        else if (c == 'c') irA(3);
        else if (c == 'r') { g_framErr = 0; g_framOps = 0; memset(g_huecoPaso, 0, sizeof(g_huecoPaso)); Serial.println("contadores en 0"); }
    }

    uint32_t ms = millis();
    if (g_auto && ms - ultPaso >= 3000) { ultPaso = ms; irA((g_paso + 1) % 4); }
    if (ms - ultFram >= 20) { ultFram = ms; pruebaFram(); }
    if (ms - ultVal >= 250)
    {
        ultVal = ms;
        g_vuelta++;
        JWPLC_Display.setValue(F_IN, digitalReadBlock(I0_X));
        JWPLC_Display.setValue(F_CNT, g_vuelta);
        JWPLC_Display.setValue(F_ERR, g_framErr);
    }
    if (ms - ultRep >= 5000) { ultRep = ms; reporte(); }
}
