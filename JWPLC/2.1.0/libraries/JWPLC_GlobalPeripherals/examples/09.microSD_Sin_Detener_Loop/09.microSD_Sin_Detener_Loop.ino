/*
  09.microSD_Sin_Detener_Loop

  Lee y guarda archivos completos en la microSD mientras loop() sigue trabajando.

  Opción avanzada. Para guardar bastan open(), print() y close(), que ya no detienen loop(). Leer con
  open() sí espera a la tarjeta: con archivos grandes, JWPLCFileJob deja el pedido y done() avisa.

  Este ejemplo:
  1. al arrancar pide leer /receta.txt; si no existe, la crea;
  2. con I0_0 guarda una receta nueva;
  3. Q0_0 parpadea todo el tiempo, también mientras lee o guarda.

  Qué mirar: el Monitor serie (115200) y el parpadeo parejo de Q0_0.
*/

JWPLCFileJob leerReceta;
JWPLCFileJob guardarReceta;

int tiempoLavado = 30;
bool entradaAnterior = false;
unsigned long ultimoParpadeo = 0;

void pedirGuardar()
{
    String texto = "lavado=" + String(tiempoLavado) + "\n";
    if (!guardarReceta.write(JWPLC_SD, "/receta.txt", texto))
    {
        Serial.print("No se pudo pedir: ");
        Serial.println(guardarReceta.errorString());
    }
}

void setup()
{
    Serial.begin(115200);
    pinMode(I0_0, INPUT);
    pinMode(Q0_0, OUTPUT);

    if (!leerReceta.read(JWPLC_SD, "/receta.txt"))
    {
        Serial.print("microSD: ");
        Serial.println(leerReceta.errorString());
    }
}

void loop()
{
    if (millis() - ultimoParpadeo >= 250)
    {
        ultimoParpadeo = millis();
        digitalWrite(Q0_0, !digitalRead(Q0_0));
    }

    if (leerReceta.done())
    {
        if (leerReceta.ok())
        {
            Serial.print("Receta leida: ");
            Serial.print(leerReceta.text());
        }
        else
        {
            Serial.println("No hay receta: se crea una");
            pedirGuardar();
        }
    }

    bool entrada = digitalRead(I0_0);
    if (entrada && !entradaAnterior && !guardarReceta.busy())
    {
        tiempoLavado += 5;
        pedirGuardar();
    }
    entradaAnterior = entrada;

    if (guardarReceta.done())
    {
        if (guardarReceta.ok())
        {
            Serial.print("Receta guardada: lavado=");
            Serial.println(tiempoLavado);
        }
        else
        {
            Serial.print("No se guardo: ");
            Serial.println(guardarReceta.errorString());
        }
    }
}
