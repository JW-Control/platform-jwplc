/*
  03.ModbusTCP_Client_Espejo_IO

  Dos JWPLC Basic unidos por Ethernet: este PLC (Client) copia sus entradas a
  las salidas del otro y las entradas del otro a sus propias salidas.
  El otro JWPLC corre el ejemplo 01.ModbusTCP_Server.

  Cada ciclo hace tres peticiones, una detrás de otra:
    paso 1  FC02  lee Discrete Inputs 0..7 del Server  -> Q0_0..Q0_7 de este PLC
    paso 2  FC15  escribe Coils 0..7 del Server         <- I0_0..I0_7 de este PLC
    paso 3  FC04  lee Input Register 0 del Server       (segundos encendido)

  Si una petición falla (cable, IP, Server apagado) las salidas locales se
  apagan y el ciclo vuelve a empezar; la conexión se rehace sola.

  Antes de usar:
  - Poner en SERVER_IP la IP del JWPLC Server (la imprime su Monitor serie).

  Cómo probarlo sin el segundo PLC:
  - JW Modbus Tool > Simulador: dispositivo Unit ID 1 por TCP; en el PLC,
    SERVER_IP = IP de la PC (puerto 502).
  - JWPLC Sim: correr 01.ModbusTCP_Server con jwsim-net (queda en
    127.0.0.1:1502) y este ejemplo con --host 192.168.0.100=127.0.0.1.

  Importante:
  - Ethernet lo levanta y mantiene el JWPLC: no llamar Ethernet.begin().
  - Motor ASYNC (por defecto, igual que JWPLC_ModbusRTU): readDiscreteInputs(),
    writeMultipleCoils() y readInputRegisters() solo inician la petición y
    loop() sigue corriendo; JWPLC_ModbusTCPClient.task() va en cada vuelta.
    Para el modo simple que espera la respuesta, ver el ejemplo 02 (SYNC).
  - Una petición a la vez: se pide la siguiente cuando done() avisa que
    terminó la anterior y se libera con clearResult().
*/

#include <JWPLC_ModbusTCP.h>

IPAddress SERVER_IP(192, 168, 0, 100);
const uint16_t SERVER_PUERTO = 502;
const uint8_t UNIT_ID = 1;

const uint32_t PERIODO_MS = 200;  // un ciclo completo cada 200 ms
const uint32_t PLAZO_MS = 1000;   // tiempo máximo de espera por respuesta

// Datos que van y vienen (los bits se empacan de 8 en 8: bit 0 = primero).
uint8_t entradasRemotas[1] = {0};
uint8_t entradasLocales[1] = {0};
uint16_t segundosRemotos[1] = {0};

uint8_t paso = 1;
uint32_t proximoCicloMs = 0;
uint32_t ciclosOk = 0;
uint32_t fallas = 0;
uint32_t ultimoMonitorMs = 0;
bool enlazado = false;

void imprimirHex(uint8_t valor)
{
    Serial.print("0x");
    if (valor < 0x10)
        Serial.print('0');
    Serial.print(valor, HEX);
}

// Pide la petición del paso actual. Devuelve false si no pudo empezar.
bool pedirPaso()
{
    if (paso == 1)
        return JWPLC_ModbusTCPClient.readDiscreteInputs(0, 8, entradasRemotas, PLAZO_MS);

    if (paso == 2)
    {
        entradasLocales[0] = digitalReadBlock(I0_X);
        return JWPLC_ModbusTCPClient.writeMultipleCoils(0, 8, entradasLocales, PLAZO_MS);
    }

    return JWPLC_ModbusTCPClient.readInputRegisters(0, 1, segundosRemotos, PLAZO_MS);
}

void reportarFalla()
{
    fallas++;
    digitalWriteBlock(Q0_X, 0x00);

    Serial.print("Paso ");
    Serial.print(paso);
    Serial.print(" falló: ");
    Serial.print(JWPLC_ModbusTCPClient.resultString());
    if (JWPLC_ModbusTCPClient.result() == JWPLC_MODBUS_TCP_CLIENT_EXCEPTION)
    {
        Serial.print(" (excepción 0x");
        Serial.print(JWPLC_ModbusTCPClient.exceptionCode(), HEX);
        Serial.print(')');
    }
    Serial.println(" -> salidas apagadas");

    enlazado = false;
    paso = 1;
    proximoCicloMs = millis() + PLAZO_MS;
}

void setup()
{
    Serial.begin(115200);
    digitalWriteBlock(Q0_X, 0x00);

    if (!JWPLC_ModbusTCPClient.begin(SERVER_IP, UNIT_ID, SERVER_PUERTO))
    {
        Serial.print("Modbus TCP Client: configuración inválida: ");
        Serial.println(JWPLC_ModbusTCPClient.resultString());
        return;
    }

    Serial.print("Espejo de E/S con ");
    Serial.print(SERVER_IP);
    Serial.print(':');
    Serial.print(SERVER_PUERTO);
    Serial.print(" | Unit ID ");
    Serial.println(UNIT_ID);
}

void loop()
{
    JWPLC_ModbusTCPClient.task();
    const uint32_t ahora = millis();

    // 1. ¿Terminó la petición en curso?
    if (JWPLC_ModbusTCPClient.done())
    {
        if (!JWPLC_ModbusTCPClient.succeeded())
        {
            reportarFalla();
        }
        else
        {
            if (paso == 1)
                digitalWriteBlock(Q0_X, entradasRemotas[0]);

            if (paso < 3)
            {
                paso++;
            }
            else
            {
                paso = 1;
                ciclosOk++;
                proximoCicloMs = ahora + PERIODO_MS;
                if (!enlazado)
                    Serial.println("Enlace OK: E/S espejadas");
                enlazado = true;
            }
        }
        JWPLC_ModbusTCPClient.clearResult();
    }

    // 2. Pedir el siguiente paso (el paso 1 espera al próximo ciclo).
    if (!JWPLC_ModbusTCPClient.busy() && !JWPLC_ModbusTCPClient.done() &&
        (paso != 1 || (int32_t)(ahora - proximoCicloMs) >= 0))
    {
        if (!pedirPaso())
        {
            Serial.print("No se pudo pedir el paso ");
            Serial.print(paso);
            Serial.print(": ");
            Serial.println(JWPLC_ModbusTCPClient.resultString());
            paso = 1;
            proximoCicloMs = ahora + PLAZO_MS;
        }
    }

    // 3. Resumen cada 2 s en el Monitor serie (115200).
    if (ahora - ultimoMonitorMs >= 2000UL)
    {
        ultimoMonitorMs = ahora;
        Serial.print("Remoto IN=");
        imprimirHex(entradasRemotas[0]);
        Serial.print(" -> mis OUT=");
        imprimirHex(digitalReadBlock(Q0_X));
        Serial.print(" | mis IN=");
        imprimirHex(digitalReadBlock(I0_X));
        Serial.print(" -> sus Coils | Server encendido ");
        Serial.print(segundosRemotos[0]);
        Serial.print(" s | ciclos OK ");
        Serial.print(ciclosOk);
        Serial.print(" fallas ");
        Serial.println(fallas);
    }
}
