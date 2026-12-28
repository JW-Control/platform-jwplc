/*
  01.ModbusTCP_Server

  El JWPLC Basic como Server Modbus TCP: publica sus entradas y deja que un
  SCADA, una HMI o JW Modbus Tool maneje sus salidas por Ethernet.

  Mapa (dirección de la API = offset desde 0; entre paréntesis, la
  numeración clásica que muestran SCADA y JW Modbus Tool):

    Coils             0..7  (00001..00008)  órdenes para Q0_0..Q0_7
    Discrete Inputs   0..7  (10001..10008)  estado de I0_0..I0_7
    Input Registers   0     (30001)         segundos desde el arranque
                      1     (30002)         entradas I0_0..I0_7 en un número (bit 0 = I0_0)
                      2     (30003)         salidas Q0_0..Q0_7 en un número (bit 0 = Q0_0)
                      3     (30004)         peticiones atendidas (cuenta de 0 a 65535)
    Holding Registers 0..7  (40001..40008)  libres: la PC escribe y el PLC los usa
                                            (aquí solo se avisan por el Monitor serie)

  Seguridad: si nadie consulta al PLC durante SIN_COMUNICACION_MS, las
  salidas se apagan (no se quedan con la última orden de un SCADA caído).
  Vuelven a seguir a las Coils en cuanto llega otra petición.

  Cómo probarlo con JW Modbus Tool (Lecturas o Escaneo):
  - Conexión TCP, IP del PLC (la imprime el Monitor serie), puerto 502,
    Unit ID 1. En JWPLC Sim: 127.0.0.1, puerto 1502.
  - FC02 lee las entradas, FC01/FC05/FC15 leen y mueven las salidas,
    FC04 lee el estado, FC03/FC06/FC16 leen y escriben los registros libres.

  El mapa se declara una sola vez en la pestaña MapaModbus.h (dirección y
  variable); desde ahí el programa solo usa sus variables. La librería las
  copia hacia y desde el SCADA al terminar cada loop().

  Importante:
  - Ethernet lo levanta y mantiene el JWPLC: no llamar Ethernet.begin().
  - El Server corre en su propia tarea: loop() no necesita task() ni lockData().
*/

#include <JWPLC_ModbusTCP.h>

const uint32_t SIN_COMUNICACION_MS = 5000; // 0 = las salidas nunca se apagan solas

// Variables que ve el SCADA (el mapa está en MapaModbus.h).
bool ordenes[8] = {false};    // Coils: órdenes para Q0_0..Q0_7
bool entradas[8] = {false};   // Discrete Inputs: estado de I0_0..I0_7
uint16_t segundos = 0;        // segundos desde el arranque
uint16_t entradasByte = 0;    // I0_0..I0_7 en un número (bit 0 = I0_0)
uint16_t salidasByte = 0;     // Q0_0..Q0_7 en un número (bit 0 = Q0_0)
uint16_t atendidas = 0;       // peticiones atendidas (cuenta de 0 a 65535)
uint16_t libres[8] = {0};     // Holding libres: la PC escribe y el PLC los usa

#include "MapaModbus.h"

uint16_t libresAntes[8] = {0};
uint32_t peticionesAntes = 0;
uint32_t ultimaPeticionMs = 0;
bool comunicando = false;
bool anunciado = false;
uint32_t ultimoMonitorMs = 0;

void imprimirHex(uint8_t valor)
{
    Serial.print("0x");
    if (valor < 0x10)
        Serial.print('0');
    Serial.print(valor, HEX);
}

void setup()
{
    Serial.begin(115200);

    // Salidas apagadas hasta que la PC ordene otra cosa.
    digitalWriteBlock(Q0_X, 0x00);

    if (configurarModbus())
        Serial.println("Modbus TCP: esperando Ethernet / puerto 502...");
    else
        Serial.println("Modbus TCP: no se pudo configurar el Server");
}

void loop()
{
    const uint32_t ahora = millis();

    // 1. ¿Llegó alguna petición? Sirve para vigilar la comunicación.
    const uint32_t peticiones = JWPLC_ModbusTCP.stats().requestsOk;
    if (peticiones != peticionesAntes)
    {
        peticionesAntes = peticiones;
        ultimaPeticionMs = ahora;
        if (!comunicando)
            Serial.println("Comunicación: un Client consulta al PLC");
        comunicando = true;
    }
    else if (comunicando && SIN_COMUNICACION_MS > 0 &&
             ahora - ultimaPeticionMs >= SIN_COMUNICACION_MS)
    {
        comunicando = false;
        Serial.println("Comunicación perdida: salidas apagadas por seguridad");
    }

    // 2. Salidas: siguen a las Coils solo mientras hay comunicación.
    uint8_t ordenesByte = 0;
    for (uint8_t i = 0; i < 8; i++)
        if (ordenes[i])
            ordenesByte |= (uint8_t)(1U << i);
    digitalWriteBlock(Q0_X, comunicando ? ordenesByte : 0x00);

    // 3. Datos que lee la PC.
    const uint8_t in = digitalReadBlock(I0_X);
    const uint8_t out = digitalReadBlock(Q0_X);
    for (uint8_t i = 0; i < 8; i++)
        entradas[i] = (in >> i) & 1U;
    segundos = (uint16_t)(ahora / 1000UL);
    entradasByte = in;
    salidasByte = out;
    atendidas = (uint16_t)peticiones;

    // 4. Avisar cuando la PC escribe un registro libre.
    for (uint8_t i = 0; i < 8; i++)
    {
        if (libres[i] != libresAntes[i])
        {
            libresAntes[i] = libres[i];
            Serial.print("La PC escribió HR");
            Serial.print(i);
            Serial.print(" (4000");
            Serial.print(i + 1);
            Serial.print(") = ");
            Serial.println(libres[i]);
        }
    }

    if (!anunciado && JWPLC_ModbusTCP.serverReady())
    {
        anunciado = true;
        Serial.print("Modbus TCP READY | IP: ");
        Serial.print(JWPLC_Ethernet.localIP());
        Serial.println(" | port 502 | Unit ID 1");
    }

    // 5. Resumen cada 5 s en el Monitor serie (115200).
    if (ahora - ultimoMonitorMs >= 5000UL)
    {
        ultimoMonitorMs = ahora;
        Serial.print("IN=");
        imprimirHex(in);
        Serial.print(" OUT=");
        imprimirHex(out);
        Serial.print(" Coils=");
        imprimirHex(ordenesByte);
        Serial.print(" HR0=");
        Serial.print(libres[0]);
        Serial.print(" | Comunicación: ");
        Serial.print(comunicando ? "SI" : "NO");
        Serial.print(" | OK/EX: ");
        Serial.print(peticiones);
        Serial.print('/');
        Serial.println(JWPLC_ModbusTCP.stats().exceptionsSent);
    }
}
