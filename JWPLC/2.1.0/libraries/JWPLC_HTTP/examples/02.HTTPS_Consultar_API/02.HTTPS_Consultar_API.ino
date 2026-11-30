/*
  02.HTTPS_Consultar_API

  Qué hace:
  - Cada 10 minutos consulta por HTTPS una API del clima (Open-Meteo, sin
    clave) y toma la temperatura y la lluvia actuales de Lima con
    jsonNumber().
  - Si llueve, no riega: Q0.0 (electroválvula del riego) solo se enciende
    con el pulsador I0.0 cuando la lluvia es 0 mm.

  Qué conectar:
  - Cable Ethernet a un router con Internet (DHCP).
  - I0.0 pulsador de riego; Q0.0 electroválvula.

  Qué mirar:
  - Monitor serie a 115200: "Lima: 21.4 °C, lluvia 0.0 mm".
  - En JWPLC Sim sale a Internet por la PC (el cifrado lo hace la PC).

  Nota: HTTPS verifica el certificado con las raíces de Let's Encrypt. Si
  la API usa otra autoridad, se ve "CERTIFICADO NO VALIDO": pegar la CA con
  JWPLC_HTTP.setCACert(CA).
*/

#include <JWPLC_HTTP.h>

const char API[] = "https://api.open-meteo.com/v1/forecast?latitude=-12.05&longitude=-77.04&current=temperature_2m,rain";
const uint32_t CADA_MS = 600000UL;

float temperatura = 0;
float lluvia = 0;
bool hayDatos = false;
uint32_t ultimaConsulta = 0;
bool primera = true;

void setup()
{
    Serial.begin(115200);
    Serial.println("JWPLC Basic - 02.HTTPS_Consultar_API");
    JWPLC_Red.useEthernet();
}

void loop()
{
    if (JWPLC_Red.isReady() && !JWPLC_HTTP.busy() && (primera || millis() - ultimaConsulta >= CADA_MS))
    {
        primera = false;
        ultimaConsulta = millis();
        JWPLC_HTTP.get(API);
    }

    if (JWPLC_HTTP.done())
    {
        if (JWPLC_HTTP.ok())
        {
            // La respuesta trae "current_units":{...} y "current":{"temperature_2m":21.4,"rain":0.0}:
            // con "current." se toma el valor y no la unidad.
            temperatura = JWPLC_HTTP.jsonNumber("current.temperature_2m");
            lluvia = JWPLC_HTTP.jsonNumber("current.rain");
            hayDatos = true;
            Serial.print("Lima: ");
            Serial.print(temperatura, 1);
            Serial.print(" °C, lluvia ");
            Serial.print(lluvia, 1);
            Serial.println(" mm");
        }
        else
        {
            Serial.print("Consulta fallida: ");
            Serial.println(JWPLC_HTTP.errorString());
            ultimaConsulta = millis() - CADA_MS + 30000; // reintento en 30 s
        }
    }

    // Sin datos todavía, se permite regar a mano.
    const bool llueve = hayDatos && lluvia > 0.0;
    digitalWrite(Q0_0, digitalRead(I0_0) && !llueve);
}
