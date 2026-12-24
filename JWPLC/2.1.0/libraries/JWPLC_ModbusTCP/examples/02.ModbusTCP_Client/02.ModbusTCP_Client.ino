/*
  02.ModbusTCP_Client

  El JWPLC Basic como Client Modbus TCP, en el modo más simple: motor(SYNC).
  Cada segundo lee dos Holding Registers (FC03) de un Server remoto y la
  función retorna con la respuesta ya en el arreglo.

  Parámetros de ejemplo:
  - Server IP: 192.168.0.100, puerto 502, Unit ID 1
  - Holding Registers: dirección 0, cantidad 2
  - Lectura cada 1000 ms, plazo por petición 1000 ms

  Motor, igual que en JWPLC_ModbusRTU:
  - SYNC (este ejemplo): readHoldingRegisters() espera la respuesta y
    retorna true si llegó bien. loop() queda detenido mientras tanto (como
    mucho el plazo de la petición).
  - ASYNC (por defecto): la misma función solo inicia la petición; el
    resultado se mira después con done()/succeeded(). Ver el ejemplo 03.

  Para probarlo:
  - Otro JWPLC con 01.ModbusTCP_Server (HR0..HR1 = 40001..40002), o el
    Simulador de JW Modbus Tool por TCP con SERVER_IP = IP de la PC.
  - En JWPLC Sim: jwsim-net con --host 192.168.0.100=127.0.0.1 lleva la
    conexión al Server que corre en la PC.

  Importante:
  - Ethernet lo levanta y mantiene el JWPLC: no llamar Ethernet.begin().
  - La conexión TCP se abre sola y se reutiliza; ante un corte, la
    siguiente petición reconecta sin volver a llamar begin().
*/

#include <JWPLC_ModbusTCP.h>

IPAddress SERVER_IP(192, 168, 0, 100);
const uint16_t SERVER_PORT = 502;
const uint8_t UNIT_ID = 1;

const uint32_t PERIODO_MS = 1000;
const uint32_t PLAZO_MS = 1000;

uint16_t registros[2] = {0};
uint32_t ultimaLecturaMs = 0;

void setup()
{
    Serial.begin(115200);

    JWPLC_ModbusTCPClient.motor(SYNC);
    if (!JWPLC_ModbusTCPClient.begin(SERVER_IP, UNIT_ID, SERVER_PORT))
    {
        Serial.print("Modbus TCP Client: configuración inválida: ");
        Serial.println(JWPLC_ModbusTCPClient.resultString());
        return;
    }

    Serial.print("Modbus TCP Client | Server: ");
    Serial.print(SERVER_IP);
    Serial.print(':');
    Serial.print(SERVER_PORT);
    Serial.print(" | Unit ID ");
    Serial.println(UNIT_ID);
}

void loop()
{
    const uint32_t ahora = millis();
    if (ahora - ultimaLecturaMs < PERIODO_MS)
        return;
    ultimaLecturaMs = ahora;

    // FC03: dirección 0 (40001), 2 registros.
    if (JWPLC_ModbusTCPClient.readHoldingRegisters(0, 2, registros, PLAZO_MS))
    {
        Serial.print("FC03 OK | HR[0]=");
        Serial.print(registros[0]);
        Serial.print(" | HR[1]=");
        Serial.println(registros[1]);
    }
    else
    {
        Serial.print("FC03 ERROR | ");
        Serial.print(JWPLC_ModbusTCPClient.resultString());
        if (JWPLC_ModbusTCPClient.result() == JWPLC_MODBUS_TCP_CLIENT_EXCEPTION)
        {
            Serial.print(" | excepción 0x");
            Serial.print(JWPLC_ModbusTCPClient.exceptionCode(), HEX);
        }
        Serial.println();
    }
}
