/*
  01.HTTP_Aviso_Webhook

  Qué hace:
  - Cuando se dispara el térmico del motor (I0.1 se abre), apaga el motor
    Q0.0 y manda un aviso por HTTP POST con JSON a un webhook: Node-RED
    (nodo "http in"), n8n, Make o un servidor propio.
  - Avisa también cuando la falla se normaliza, y reintenta cada 10 s si el
    servidor no respondió.
  - El loop nunca espera a la red: JWPLC_HTTP manda la petición desde una
    tarea aparte y done() avisa cuando llegó la respuesta.

  Antes de subir:
  - Poner en WEBHOOK la dirección del webhook (http:// en la red local o
    https:// en Internet).

  Qué conectar:
  - Cable Ethernet a la red del servidor (DHCP).
  - I0.0 marcha; I0.1 contacto NC del térmico; Q0.0 contactor del motor.

  Qué mirar:
  - Monitor serie a 115200: "Aviso enviado: HTTP 200".
  - En Node-RED: un flujo "http in" (POST /alarma) → "debug" → "http response".
  - En JWPLC Sim el servidor puede estar en la PC: http://192.168.250.1:1880/alarma

  Para WiFi: agregar #include <JWPLC_WiFi.h>, conectar la red y llamar
  JWPLC_Red.useAuto(): el resto del sketch no cambia.
*/

#include <JWPLC_HTTP.h>

const char WEBHOOK[] = "http://192.168.250.1:1880/alarma";

bool fallaAntes = false;
bool avisoPendiente = false;
uint32_t ultimoIntento = 0;

void setup()
{
    Serial.begin(115200);
    Serial.println("JWPLC Basic - 01.HTTP_Aviso_Webhook");
    JWPLC_Red.useEthernet();
}

void loop()
{
    const bool falla = !digitalRead(I0_1);
    digitalWrite(Q0_0, digitalRead(I0_0) && !falla);

    if (falla != fallaAntes)
    {
        fallaAntes = falla;
        avisoPendiente = true;
        ultimoIntento = 0;
    }

    // Manda el aviso (o lo reintenta cada 10 s hasta que el servidor responda).
    if (avisoPendiente && !JWPLC_HTTP.busy() && (ultimoIntento == 0 || millis() - ultimoIntento >= 10000))
    {
        ultimoIntento = millis();
        String json = "{\"equipo\":\"motor1\",\"falla\":";
        json += falla ? "true" : "false";
        json += ",\"texto\":\"";
        json += falla ? "Térmico disparado" : "Térmico normal";
        json += "\"}";
        JWPLC_HTTP.post(WEBHOOK, json);
    }

    if (JWPLC_HTTP.done())
    {
        if (JWPLC_HTTP.ok())
        {
            avisoPendiente = false;
            Serial.print("Aviso enviado: HTTP ");
            Serial.println(JWPLC_HTTP.code());
        }
        else
        {
            Serial.print("No se pudo avisar (");
            Serial.print(JWPLC_HTTP.errorString());
            Serial.println("), reintento en 10 s");
        }
    }
}
