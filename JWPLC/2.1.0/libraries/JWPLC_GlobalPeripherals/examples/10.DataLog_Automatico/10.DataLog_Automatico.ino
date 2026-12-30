/*
  10.DataLog_Automatico

  Registro automático en la microSD: se configura una vez en setup() y guarda solo, una línea por segundo,
  con fecha y hora. loop() no llama a nada para registrar ni espera a la tarjeta.

  Qué mirar: el archivo /proceso.csv de la microSD, que se abre en Excel:

    Fecha,Hora,Temp,Ciclos,Bomba
    2026-12-30,10:15:00,24.5,12,1
    2026-12-30,10:15:01,24.6,12,1

  Con I0_0 se detiene el registro y con I0_1 sigue.
  Si el reloj no tiene hora, la fecha dice SIN HORA y la hora es el tiempo desde el encendido.
*/

JWPLCDataLog registro;

// Las variables que se registran tienen que ser globales.
float temperatura = 24.0;
int ciclos = 0;

unsigned long ultimoCiclo = 0;

void setup()
{
    Serial.begin(115200);
    pinMode(I0_0, INPUT);
    pinMode(I0_1, INPUT);
    pinMode(Q0_0, OUTPUT);

    if (!registro.begin(JWPLC_SD, "/proceso.csv"))
    {
        Serial.print("microSD: ");
        Serial.println(registro.lastErrorString());
        return;
    }

    registro.addColumn("Temp", temperatura, 1); // 1 decimal
    registro.addColumn("Ciclos", ciclos);
    registro.addPin("Bomba", Q0_0);
    registro.start(1000); // un registro cada 1000 ms

    Serial.println("Registrando en /proceso.csv");
}

void loop()
{
    // Proceso simulado: la bomba cambia cada 2,5 s y la temperatura sube cuando está encendida.
    if (millis() - ultimoCiclo >= 2500)
    {
        ultimoCiclo = millis();
        ciclos++;
        digitalWrite(Q0_0, !digitalRead(Q0_0));
        temperatura += digitalRead(Q0_0) ? 0.5 : -0.3;
    }

    if (digitalRead(I0_0) && registro.isRunning())
    {
        registro.stop();
        Serial.print("Registro detenido. Perdidos: ");
        Serial.println(registro.lostRecords());
    }
    if (digitalRead(I0_1) && !registro.isRunning())
    {
        if (registro.start(1000))
        {
            Serial.println("Registro en marcha");
        }
    }
}
