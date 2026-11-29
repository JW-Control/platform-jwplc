/*
  01.MDNS_Nombre_En_La_Red

  Qué hace:
  - Da al equipo el nombre "planta1" en la red: el panel web se abre con
    http://planta1.local desde la PC o el celular, aunque el router le
    cambie la IP.
  - Publica en el panel el contador de piezas del sensor I0.0.

  Qué conectar:
  - Cable Ethernet al router (DHCP). La PC o el celular en la misma red.
  - I0.0 sensor de piezas.

  Qué mirar:
  - Monitor serie a 115200: "Panel web: http://planta1.local" y el código de
    primer ingreso la primera vez.
  - En el navegador: http://planta1.local
  - Cada 30 s cuántas veces lo buscaron por nombre ("mDNS: 3 consultas").
  - Si hay dos equipos en la misma red, cada uno necesita un NOMBRE distinto.
*/

#include <JWPLC_MDNS.h>
#include <JWPLC_Web.h>

const char NOMBRE[] = "planta1";

long piezas = 0;
bool sensorAntes = false;
uint32_t ultimoAviso = 0;

void setup()
{
    Serial.begin(115200);
    Serial.println("JWPLC Basic - 01.MDNS_Nombre_En_La_Red");

    JWPLC_Web.begin("Planta 1");
    JWPLC_Web.publish("piezas", piezas).label("Piezas").unit("u");
    JWPLC_MDNS.begin(NOMBRE);
}

void loop()
{
    const bool sensor = digitalRead(I0_0);
    if (sensor && !sensorAntes)
        piezas++;
    sensorAntes = sensor;

    if (millis() - ultimoAviso >= 30000)
    {
        ultimoAviso = millis();
        Serial.print("mDNS: ");
        Serial.print(JWPLC_MDNS.answerCount());
        Serial.println(" consultas");
    }

    // Avisa una vez cuando la red tiene IP.
    static bool avisado = false;
    if (!avisado && JWPLC_Web.url().length() > 0)
    {
        avisado = true;
        Serial.print("Panel web: http://");
        Serial.println(JWPLC_MDNS.hostname());
        Serial.print("(también por IP: ");
        Serial.print(JWPLC_Web.url());
        Serial.println(")");
        if (!JWPLC_Web.hasUsers())
        {
            Serial.print("Codigo de primer ingreso: ");
            Serial.println(JWPLC_Web.pairingCode());
        }
    }
}
