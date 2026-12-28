/*
  04.ModbusTCP_Server_Mapa

  El JWPLC Basic como Server Modbus TCP usando VARIABLES VINCULADAS: el mapa
  Modbus se declara una sola vez en la pestaña MapaModbus.h (dirección y
  variable) y desde ahí el programa solo usa sus variables normales. La
  librería copia los valores hacia y desde el SCADA al terminar cada loop().

  El ejemplo simula un tanque: la bomba (Q0_0) llena mientras el nivel está
  por debajo del setpoint que manda el SCADA. El mapa completo, con la
  numeración clásica que muestran SCADA y JW Modbus Tool, está en MapaModbus.h.

  Por qué no hace falta lockData():
  - El Server corre en su propia tarea (motor ASYNC, por defecto) y atiende
    con sus propias copias de las tablas.
  - Las copias se ponen al día en el borde de loop(): un float o un uint32_t
    nunca llega al SCADA a medias.
  - Si el SCADA y loop() escriben el mismo registro en la misma vuelta, gana
    el SCADA (solo en los registros que el SCADA escribió).

  Cómo probarlo con JW Modbus Tool:
  - Conexión TCP, IP del PLC (la imprime el Monitor serie), puerto 502,
    Unit ID 1. En JWPLC Sim: 127.0.0.1, puerto 1502.
  - FC03 lee los Holding, FC16 escribe el setpoint (float en 2 registros,
    orden ABCD), FC05 arranca/para el proceso, FC04 lee nivel y contadores.

  Importante:
  - Ethernet lo levanta y mantiene el JWPLC: no llamar Ethernet.begin().
  - loop() no necesita task() ni lockData().
*/

#include <JWPLC_ModbusTCP.h>

// Variables del proceso: el programa las usa como cualquier variable.
bool habilitado = false;   // el SCADA arranca o para el proceso
bool bomba = false;        // estado de la bomba (Q0_0)
bool nivelAlto = false;    // alarma de nivel alto
float nivel = 0.0f;        // nivel del tanque en % (simulado)
float setpoint = 60.0f;    // % al que llenar (lo cambia el SCADA)
uint16_t modo = 1;         // 0 = manual, 1 = automático
uint32_t arranques = 0;    // veces que arrancó la bomba
int16_t temperaturas[4] = {215, 218, 220, 219}; // °C x10, un arreglo entero

#include "MapaModbus.h"

uint32_t ultimoCalculoMs = 0;
uint32_t ultimoMonitorMs = 0;
bool anunciado = false;

void setup()
{
    Serial.begin(115200);
    digitalWriteBlock(Q0_X, 0x00);

    if (configurarModbus())
        Serial.println("Modbus TCP: esperando Ethernet / puerto 502...");
    else
        Serial.println("Modbus TCP: revisa MapaModbus.h (dirección o variable no válida)");
}

void loop()
{
    const uint32_t ahora = millis();

    // Proceso simulado cada 100 ms.
    if (ahora - ultimoCalculoMs >= 100UL)
    {
        ultimoCalculoMs = ahora;

        const bool antes = bomba;
        if (!habilitado)
            bomba = false;
        else if (modo == 1)
            bomba = nivel < setpoint;

        if (bomba && !antes)
            arranques++;

        nivel += bomba ? 0.5f : -0.2f;
        if (nivel < 0.0f) nivel = 0.0f;
        if (nivel > 100.0f) nivel = 100.0f;
        nivelAlto = nivel >= 90.0f;

        for (uint8_t i = 0; i < 4; i++)
            temperaturas[i] = (int16_t)(215 + i + (ahora / 1000UL) % 5);

        digitalWrite(Q0_0, bomba ? HIGH : LOW);
    }

    if (!anunciado && JWPLC_ModbusTCP.serverReady())
    {
        anunciado = true;
        Serial.print("Modbus TCP READY | IP: ");
        Serial.print(JWPLC_Ethernet.localIP());
        Serial.println(" | port 502 | Unit ID 1");
    }

    if (ahora - ultimoMonitorMs >= 2000UL)
    {
        ultimoMonitorMs = ahora;
        Serial.print("Habilitado=");
        Serial.print(habilitado ? "SI" : "NO");
        Serial.print(" Bomba=");
        Serial.print(bomba ? "ON" : "OFF");
        Serial.print(" Nivel=");
        Serial.print(nivel, 1);
        Serial.print("% SP=");
        Serial.print(setpoint, 1);
        Serial.print("% Arranques=");
        Serial.println(arranques);
    }
}
