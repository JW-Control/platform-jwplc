/*
  Prueba_DataLog_Auto (banco, v2 y v3)

  Deja correr el registro automático 60 s, uno por segundo, y luego lee el archivo para comprobar que no falte ninguno.
  No mueve salidas ni lee entradas. Solo usa /p_auto.csv, que borra al empezar.

  Líneas (115200):
    AUTO | INICIO | microSD y si arrancó
    AUTO | FIN | líneas de datos | saltos (más de 0,1 s fuera de lugar) | perdidos | fallas | paro máximo de loop() en us, en qué ms y la primera vuelta
  La primera vuelta va aparte: entre setup() y loop() el core dibuja la primera pantalla y eso no es un paro.
  Lo esperado: 59 a 61 líneas, 0 saltos, 0 perdidos y 0 fallas. Sin pila en el reloj la fecha dice SIN HORA.
*/
JWPLCDataLog registro;
int vueltasMil = 0;
float senal = 0;

static uint32_t g_inicio = 0, g_antes = 0, g_max = 0, g_maxMs = 0, g_primera = 0, g_vueltas = 0;
static uint8_t g_paso = 0;

static void revisar()
{
    const uint32_t perdidos = registro.lostRecords(), fallas = registro.failedCommits();
    uint32_t lineas = 0, saltos = 0;
    long previo = -1;
    JWPLCFile f = JWPLC_SD.open("/p_auto.csv", FILE_READ);
    while (f && f.available())
    {
        const String l = f.readStringUntil('\n');
        const int c = l.indexOf(',');
        unsigned h = 0, m = 0, s = 0, ms = 0;
        if (c < 0 || sscanf(l.c_str() + c + 1, "%u:%u:%u.%u", &h, &m, &s, &ms) < 3) // cabecera
        {
            Serial.printf("AUTO | %s\n", l.c_str());
            continue;
        }
        const long marca = ((h * 60L + m) * 60L + s) * 1000L + ms;
        if (lineas < 2) Serial.printf("AUTO | %s\n", l.c_str());
        if (previo >= 0 && labs(marca - previo - 1000) > 100)
        {
            saltos++;
            Serial.printf("AUTO | SALTO | %s\n", l.c_str());
        }
        previo = marca;
        lineas++;
    }
    f.close();
    Serial.printf("AUTO | FIN | lineas=%lu saltos=%lu perdidos=%lu fallas=%lu | paro max=%lu us en %lu ms | primera=%lu us\n",
                  (unsigned long)lineas,
                  (unsigned long)saltos, (unsigned long)perdidos, (unsigned long)fallas, (unsigned long)g_max,
                  (unsigned long)g_maxMs, (unsigned long)g_primera);
}

void setup()
{
    Serial.begin(115200);
    delay(3000);
    JWPLC_SD.remove("/p_auto.csv");
    bool ok = registro.begin(JWPLC_SD, "/p_auto.csv");
    registro.addColumn("Miles", vueltasMil);
    registro.addColumn("Senal", senal, 1);
    ok = ok && registro.start(1000);
    Serial.printf("AUTO | INICIO | microSD=%d registro=%d %s\n", JWPLC_SD.isReady(), ok, registro.lastErrorString());
    g_paso = ok ? 0 : 9;
    g_inicio = millis();
    g_antes = micros();
}

void loop()
{
    const uint32_t us = micros();
    if (g_vueltas == 0) g_primera = us - g_antes;
    else if (us - g_antes > g_max && g_paso == 0)
    {
        g_max = us - g_antes;
        g_maxMs = millis() - g_inicio;
    }
    g_antes = us;
    if (++g_vueltas % 1000 == 0) vueltasMil++;
    senal = (millis() / 100 % 100) / 10.0f;

    if (g_paso == 0 && millis() - g_inicio >= 60000)
    {
        registro.stop();
        g_paso = 1;
        g_inicio = millis();
    }
    else if (g_paso == 1 && millis() - g_inicio >= 2000) // tiempo para que termine de grabar
    {
        g_paso = 9;
        revisar();
    }
}
