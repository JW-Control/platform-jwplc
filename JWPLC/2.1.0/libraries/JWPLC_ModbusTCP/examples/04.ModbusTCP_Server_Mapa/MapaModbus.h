// Mapa Modbus del programa: cada línea es "dirección, variable".
// La dirección es el offset desde 0; a la derecha, la numeración clásica.
// Un float o un uint32_t ocupa 2 registros seguidos; un arreglo, uno por
// elemento (o dos si son float/uint32_t). Las direcciones no deben pisarse.

#pragma once

bool configurarModbus()
{
    bool ok = true;

    // Coils (FC01/05/15): el SCADA las lee y escribe.
    ok &= JWPLC_ModbusTCP.coil(0, habilitado);          // 00001

    // Discrete Inputs (FC02): solo lectura para el SCADA.
    ok &= JWPLC_ModbusTCP.discrete(0, bomba);           // 10001
    ok &= JWPLC_ModbusTCP.discrete(1, nivelAlto);       // 10002

    // Holding Registers (FC03/06/16): el SCADA los lee y escribe.
    ok &= JWPLC_ModbusTCP.holding(0, setpoint);         // 40001-40002 (float)
    ok &= JWPLC_ModbusTCP.holding(2, modo);             // 40003

    // Input Registers (FC04): solo lectura para el SCADA.
    ok &= JWPLC_ModbusTCP.input(0, nivel);              // 30001-30002 (float)
    ok &= JWPLC_ModbusTCP.input(2, arranques);          // 30003-30004 (uint32_t)
    ok &= JWPLC_ModbusTCP.input(4, temperaturas);       // 30005-30008 (arreglo)

    // Orden de las palabras de 32 bits: ABCD (por defecto) o CDAB, según el SCADA.
    JWPLC_ModbusTCP.wordOrder(ABCD);

    // ASYNC (por defecto): el Server corre en su tarea y responde aunque
    // loop() tarde. SYNC: se atiende antes y después de cada loop().
    JWPLC_ModbusTCP.motor(ASYNC);

    return ok && JWPLC_ModbusTCP.beginServer(1, 502);
}
