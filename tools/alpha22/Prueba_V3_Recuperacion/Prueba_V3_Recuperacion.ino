/*
  Prueba_V3_Recuperacion (banco, JWPLC Basic v3 sin botonera)

  Hace por el puerto serie lo que en CONFIG pide botones, para las pruebas R1-R5
  de docs/v2.1.0-alpha.22/A22_4 y A22_7:
    r          reinicia en la recuperación (= CONFIG > AJUSTES DEL PLC > RESTAURAR FIRMWARE)
    p<dígitos> fija un PIN propio (4 a 6 dígitos). Con PIN propio la web no pide OK en el equipo.
    f          vuelve al PIN de fábrica (0000)
    ?          estado

  Versión visible: compilar con -DPRUEBA_VERSION=2 (o 3...) para distinguir el programa cargado.
  En la pantalla USER se ve «Version N» y un contador.
  -DPRUEBA_REINICIA=1: el programa se reinicia a los 2 s de arrancar (R4: debe volver a la recuperación).
*/
#include <JWPLC_SysConfig.h>

#ifndef PRUEBA_VERSION
#define PRUEBA_VERSION 1
#endif
#ifndef PRUEBA_REINICIA
#define PRUEBA_REINICIA 0
#endif

enum FieldId : uint8_t { F_VER = 1, F_CNT };

static const JWPLC_UIField FIELDS[] = {
    JWPLC_UIValueField(F_VER, 20, 45, "Version", "", JWPLC_UIValueFormat(3, 0, false, false), 0),
    JWPLC_UIValueField(F_CNT, 20, 110, "Segundos", "", JWPLC_UIValueFormat(6, 0, false, false), 0)};

static char g_cmd[16];
static uint8_t g_len = 0;

static void estado()
{
    Serial.printf("PRUEBA | version=%d reinicia=%d | PIN de fabrica=%s | t=%lus\n", PRUEBA_VERSION, PRUEBA_REINICIA,
                  JWPLC_SysConfig.pinIsDefault() ? "si" : "no", (unsigned long)(millis() / 1000));
}

static void orden(const char *c)
{
    if (c[0] == 'r')
    {
        Serial.println("Reiniciando en la recuperacion...");
        Serial.flush();
        delay(100);
        if (!JWPLC_SysConfig.rebootToPrograms())
            Serial.printf("ERROR: %s\n", JWPLC_SysConfig.lastError());
    }
    else if (c[0] == 'p')
        Serial.println(JWPLC_SysConfig.setPin(c + 1) ? "PIN guardado" : "PIN rechazado (4 a 6 digitos)");
    else if (c[0] == 'f')
        Serial.println(JWPLC_SysConfig.resetPin() ? "PIN de fabrica" : "ERROR al restaurar el PIN");
    else if (c[0] == '?')
        estado();
}

void setup()
{
    Serial.begin(115200);
    delay(1500);
    JWPLC_SysConfig.begin();
    JWPLC_Display.setIdleWakeMode(IDLE_WAKE_DISABLED);
    JWPLC_Display.setIdleReturnMode(IDLE_RETURN_DISABLED);
    JWPLC_Display.setFields(FIELDS, sizeof(FIELDS) / sizeof(FIELDS[0]));
    JWPLC_Display.setUserPage(0);
    JWPLC_Display.enterUserUI();
    JWPLC_Display.setValue(F_VER, PRUEBA_VERSION);
    Serial.println("Prueba_V3_Recuperacion | r=recuperacion p<pin>=PIN propio f=PIN de fabrica ?=estado");
    estado();
}

void loop()
{
    while (Serial.available())
    {
        char ch = Serial.read();
        if (ch == '\n' || ch == '\r')
        {
            if (g_len)
            {
                g_cmd[g_len] = '\0';
                orden(g_cmd);
                g_len = 0;
            }
        }
        else if (g_len < sizeof(g_cmd) - 1)
            g_cmd[g_len++] = ch;
    }

    static uint32_t ultimo = 0;
    if (millis() - ultimo >= 1000)
    {
        ultimo = millis();
        JWPLC_Display.setValue(F_CNT, millis() / 1000);
    }

#if PRUEBA_REINICIA
    if (millis() > 2000)
    {
        Serial.println("PRUEBA_REINICIA: reinicio a proposito");
        Serial.flush();
        ESP.restart();
    }
#endif
}
