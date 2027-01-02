// Herramienta de JW Control: deja la calibración de fábrica de las entradas analógicas de una JWPLC Basic v3.
//
// 1. Subir este programa y calibrar cada entrada en CONFIG (ESC + OK 3 s) › AJUSTES DEL PLC › ENTRADAS ANALOGICAS › CALIBRAR. GUARDAR.
// 2. Abrir el monitor serie a 115200 y escribir FABRICA. Los puntos pasan a ser los de fábrica y se imprimen para archivarlos.
// 3. Escribir VER para volver a imprimirlos. Al subir el programa del cliente no se borran.

static String linea;

static void imprimir()
{
    static const char *const TIPO[] = {"V", "mA"};
    for (uint8_t c = 0; c < 4; ++c)
        for (uint8_t k = 0; k < 2; ++k)
        {
            JWPLC_AICalTable t;
            jwplcAnalogCalGet(c, k, &t);
            if (t.mask == 0)
                continue;
            Serial.printf("AI0.%u;%s;%s;shunt=%u", c, TIPO[k], jwplcAnalogCalIsFactory(c, k) ? "fabrica" : "sin fijar",
                          t.shunt);
            for (uint8_t i = 0; i < JWPLC_AI_CAL_POINTS; ++i)
                if (t.mask & (1u << i))
                    Serial.printf(";%.3f=%ld", t.real[i] / 1000.0, (long)t.raw[i]);
            Serial.println();
        }
    Serial.println("FIN");
}

void setup()
{
    Serial.begin(115200);
    Serial.println("Calibracion de fabrica. Comandos: VER, FABRICA");
}

void loop()
{
    while (Serial.available() > 0)
    {
        const char c = (char)Serial.read();
        if (c != '\n' && c != '\r')
        {
            if (linea.length() < 16)
                linea += c;
            continue;
        }
        if (linea == "FABRICA")
            Serial.println(jwplcAnalogCalSetFactory() ? "GUARDADA" : "ERROR: calibre y guarde en CONFIG primero");
        if (linea == "FABRICA" || linea == "VER")
            imprimir();
        linea = "";
    }
    delay(5);
}
