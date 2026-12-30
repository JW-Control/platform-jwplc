/*
  11.microSD_Formatear_v3 (JWPLC Basic v3)

  Formatea la microSD en FAT32 desde el propio equipo. Sirve para las tarjetas de 64 GB o más: vienen en exFAT,
  que el JWPLC no lee, y el Explorador de Windows normalmente no ofrece FAT32 para ese tamaño.

  FORMATEAR BORRA TODO LO QUE TIENE LA TARJETA. Por eso solo ocurre si mantienes OK presionado 3 segundos.

  loop() no se detiene mientras formatea: Q0_0 sigue parpadeando. Una tarjeta grande tarda más, porque hay que
  borrar sus tablas; no quites la tarjeta ni la energía hasta que termine.
*/

const unsigned long TIEMPO_CONFIRMAR = 3000;

unsigned long inicioOk = 0;
unsigned long inicioFormato = 0;
unsigned long ultimoParpadeo = 0;
bool pedido = false; // evita un segundo formato si no se suelta OK

void mostrarEstado()
{
    if (JWPLC_SD.isReady())
    {
        Serial.print("microSD lista: ");
        Serial.print((unsigned long)(JWPLC_SD.cardSize() / 1048576));
        Serial.println(" MB");
    }
    else if (JWPLC_SD.needsFormat())
    {
        Serial.println("La microSD no esta en FAT32: hay que formatearla");
    }
    else
    {
        Serial.print("microSD: ");
        Serial.println(JWPLC_SD.lastErrorString());
    }
}

void setup()
{
    Serial.begin(115200);
    pinMode(Q0_0, OUTPUT);
    mostrarEstado();
    Serial.println("Manten OK 3 segundos para BORRAR y formatear la microSD");
}

void loop()
{
    if (millis() - ultimoParpadeo >= 250)
    {
        ultimoParpadeo = millis();
        digitalWrite(Q0_0, !digitalRead(Q0_0));
    }

    if (!JWPLC_Buttons.isDown(BTN_OK))
    {
        inicioOk = millis();
        pedido = false;
    }
    else if (!pedido && millis() - inicioOk >= TIEMPO_CONFIRMAR)
    {
        pedido = true;
        inicioFormato = millis();
        if (JWPLC_SD.format())
        {
            Serial.println("Formateando...");
        }
        else
        {
            Serial.print("No se pudo empezar: ");
            Serial.println(JWPLC_SD.lastErrorString());
        }
    }

    if (JWPLC_SD.formatDone())
    {
        Serial.print(JWPLC_SD.formatOk() ? "Formato terminado en " : "El formato fallo a los ");
        Serial.print((millis() - inicioFormato) / 1000);
        Serial.println(" s");
        mostrarEstado();
    }
}
