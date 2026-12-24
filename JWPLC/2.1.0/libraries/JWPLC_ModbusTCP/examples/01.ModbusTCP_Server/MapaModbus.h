// Mapa Modbus del programa: cada línea es "dirección, variable".
// La dirección es el offset desde 0; a la derecha, la numeración clásica
// que muestran SCADA y JW Modbus Tool. Un arreglo ocupa una dirección por
// elemento, empezando en la indicada.

#pragma once

const uint8_t UNIT_ID = 1;
const uint16_t PUERTO = 502;

bool configurarModbus()
{
    bool ok = true;

    // Coils (FC01/05/15): el SCADA las lee y escribe.
    ok &= JWPLC_ModbusTCP.coil(0, ordenes);            // 00001-00008

    // Discrete Inputs (FC02): solo lectura.
    ok &= JWPLC_ModbusTCP.discrete(0, entradas);       // 10001-10008

    // Input Registers (FC04): solo lectura.
    ok &= JWPLC_ModbusTCP.input(0, segundos);          // 30001
    ok &= JWPLC_ModbusTCP.input(1, entradasByte);      // 30002
    ok &= JWPLC_ModbusTCP.input(2, salidasByte);       // 30003
    ok &= JWPLC_ModbusTCP.input(3, atendidas);         // 30004

    // Holding Registers (FC03/06/16): el SCADA los lee y escribe.
    ok &= JWPLC_ModbusTCP.holding(0, libres);          // 40001-40008

    return ok && JWPLC_ModbusTCP.beginServer(UNIT_ID, PUERTO);
}
