/*
  Prueba_V3_Pines (banco, JWPLC Basic v3, A22-15)

  Comprueba en la placa que cada periférico del package sigue funcionando con los pines internos cerrados al sketch, y que un
  pin interno pedido desde el sketch se ignora con aviso. No mueve ninguna salida y no usa WiFi. La FRAM se reescribe con los
  mismos datos y en la microSD solo toca /prueba_pines.txt.

  A los 6 s hace la revisión sola. Después acepta por el monitor serie (115200) una letra y Enter:
    R  repetir la revisión
    B  buzzer: acorde de medio segundo
    P  usar los GPIO 45 (luz de la pantalla) y 36 (FRAM) desde el sketch y revisar otra vez

  Líneas:
    INICIO | motivo del último arranque (1 = encendido, 3 = programa, 4 = caída, 11 = USB)
    PINES  | una por periférico: OK, FALLA o SIN (no está montado, sin tarjeta o sin cable)
    BOTON  | cada tecla pulsada
    FIN    | cantidad de fallas, memoria interna libre y pila que le quedó a loop() en el peor momento
  Con un sketch normal no debe salir ningún «[JWPLC] ... ignorado» antes de pedir P.
*/
#include <JWPLC_ModbusRTU.h>

static const char *const TECLAS[] = {"IZQUIERDA", "ARRIBA", "DERECHA", "ESC", "OK", "ABAJO"};
static uint8_t g_fallas = 0;
static uint16_t g_rtu[2];

static void linea(const char *nombre, bool ok, const String &detalle)
{
    if (!ok) g_fallas++;
    Serial.printf("PINES  | %-9s %s | %s\n", nombre, ok ? "OK" : "FALLA", detalle.c_str());
}

static void sin(const char *nombre, const char *motivo)
{
    Serial.printf("PINES  | %-9s SIN | %s\n", nombre, motivo);
}

static void revisarFRAM()
{
    uint8_t a[64], b[64];
    bool ok = JWPLC_FRAM.read(0x1000, a, sizeof(a));
    ok = ok && JWPLC_FRAM.writeEnable(true) && JWPLC_FRAM.write(0x1000, a, sizeof(a));
    ok = ok && JWPLC_FRAM.read(0x1000, b, sizeof(b)) && memcmp(a, b, sizeof(a)) == 0;
    uint8_t fabricante = 0;
    uint16_t producto = 0;
    const bool id = JWPLC_FRAM.getDeviceID(&fabricante, &producto);
    linea("FRAM", ok && id, "id=" + String(fabricante, HEX) + "/" + String(producto, HEX) + " tam=" + String(JWPLC_FRAM.size()));
}

static void revisarReloj()
{
    JWPLC_RTC.clearError();
    const uint8_t s0 = JWPLC_RTC.now().second;
    delay(2100);
    const uint8_t s1 = JWPLC_RTC.now().second;
    const uint8_t avance = (uint8_t)((s1 + 60 - s0) % 60);
    linea("RELOJ", JWPLC_RTC.isPresent() && JWPLC_RTC.lastError() == JW_RTC::Error::Ok && avance >= 2 && avance <= 3,
          "avanzo " + String(avance) + " s en 2,1 s");
}

static void revisarSD()
{
    if (!JWPLC_SD.isReady()) return sin("MICROSD", "sin tarjeta montada");
    const String texto = "pines " + String(micros());
    JWPLCFileJob guardar, leer;
    guardar.write(JWPLC_SD, "/prueba_pines.txt", texto);
    uint32_t t = millis();
    while (guardar.busy() && millis() - t < 3000) delay(1);
    const bool escrito = guardar.ok();
    leer.read(JWPLC_SD, "/prueba_pines.txt");
    t = millis();
    while (leer.busy() && millis() - t < 3000) delay(1);
    linea("MICROSD", escrito && leer.ok() && texto == leer.text(), "guardar y leer " + String(texto.length()) + " B");
}

static void revisarRed()
{
    const bool chip = JWPLC_Ethernet.hardwarePresent();
    linea("W5500", chip, String("chip=") + (chip ? "si" : "no") + " cable=" + (JWPLC_Ethernet.linkUp() ? "si" : "no") +
                             " lista=" + (JWPLC_Ethernet.isReady() ? "si" : "no") + " ip=" + JWPLC_Ethernet.localIP().toString());
}

// Sin otro equipo en el bus: la petición debe salir y terminar por tiempo agotado, no por error del puerto.
static void revisarRS485()
{
    static bool listo = false;
    if (!listo) listo = JWPLC_ModbusRTU.begin(247, 115200, SERIAL_8N1);
    if (!listo) return linea("RS485", false, JWPLC_ModbusRTU.lastErrorString());
    const uint32_t antes = JWPLC_RS485.lastTxActivityMs();
    const bool pedido = JWPLC_ModbusRTU.master.readHoldingRegisters(2, 0, 2, g_rtu, 60);
    const uint32_t t = millis();
    while (!JWPLC_ModbusRTU.master.done() && millis() - t < 500)
    {
        JWPLC_ModbusRTU.task();
        delay(1);
    }
    const uint32_t ms = millis() - t;
    JWPLC_ModbusRTU.master.clearResult();
    linea("RS485", pedido && JWPLC_RS485.lastTxActivityMs() != antes && ms < 500,
          "rx=" + String(JWPLC_RS485.rxPin()) + " tx=" + String(JWPLC_RS485.txPin()) + " espera=" + String(ms) +
              " ms (no confirma la senal en el cable)");
}

static void revisar()
{
    g_fallas = 0;
    linea("E/S", JWPLC_IO.ready() && JWPLC_IO.fault() == 0, "entradas=" + String(JWPLC_IO.inputs(), BIN));
    if (JWPLC_Identity.analogInputs() == 0) sin("AI", "variante sin entradas analogicas");
    else
    {
        String s;
        bool ok = true;
        for (uint8_t c = 0; c < JWPLC_Identity.analogInputs(); c++)
        {
            s += String(c ? " " : "") + String(JWPLC_AI.volts(AI0_X[c]), 3);
            ok = ok && JWPLC_AI.fault(AI0_X[c]) == 0;
        }
        linea("AI", ok && JWPLC_AI.present(), s + " V");
    }
    revisarFRAM();
    revisarReloj();
    revisarSD();
    revisarRed();
    revisarRS485();
    linea("LUZ", ledcRead(45) > 0, "duty=" + String(ledcRead(45)) + " (mirar la pantalla)");
    linea("BOTONERA", JWPLC_Buttons.taskRunning(), "pulsar las 6 teclas");
    Serial.printf("FIN    | fallas=%u | memoria interna libre=%u | pila de loop() libre en el peor momento=%u B\n", g_fallas,
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
}

static void usarPines()
{
    const uint8_t pines[] = {45, 36};
    for (uint8_t i = 0; i < sizeof(pines); i++)
    {
        uint8_t p = pines[i];
        Serial.printf("P      | pinMode y digitalWrite en el GPIO%u, dos veces: debe salir un solo aviso\n", p);
        Serial.flush();
        for (uint8_t n = 0; n < 2; n++)
        {
            pinMode(p, OUTPUT);
            digitalWrite(p, LOW);
        }
        delay(50);
    }
    revisar();
}

void setup()
{
    Serial.begin(115200);
    JWPLC_Buzzer.setVolume(32);
    delay(6000);
    Serial.printf("INICIO | motivo=%d\n", (int)esp_reset_reason());
    revisar();
}

void loop()
{
    for (uint8_t i = 0; i < BTN_COUNT; i++)
        if (JWPLC_Buttons.pressed(i)) Serial.printf("BOTON  | %s\n", TECLAS[i]);
    while (Serial.available())
    {
        const char c = (char)toupper(Serial.read());
        if (c == 'R') revisar();
        else if (c == 'P') usarPines();
        else if (c == 'B') Serial.printf("BUZZER | %s\n", JWPLC_Buzzer.chord(500, 523, 659, 784) ? "sonando" : "FALLA");
    }
    delay(5);
}
