/*
  Prueba_RTU_Delay (banco, v2 y v3)

  El esclavo Modbus RTU tiene que responder mientras loop() está dentro de un delay(1000). El sketch no llama a
  JWPLC_ModbusRTU.task(). No mueve salidas. Maestro: pc/maestro_rtu.py con un adaptador USB-RS485 en la bornera RS-485.

  ID 2, 115200 8N1. HR0 = vueltas de loop(), HR1 = segundos desde el arranque.
*/

static uint16_t holding[2] = {0, 0};

void setup()
{
    Serial.begin(115200);
    JWPLC_ModbusRTU.slave.setHoldingRegisters(holding, 2);
    if (!JWPLC_ModbusRTU.begin(2, 115200, SERIAL_8N1))
    {
        Serial.printf("RTU | no arranco: %s\n", JWPLC_ModbusRTU.lastErrorString());
    }
}

void loop()
{
    holding[0]++;
    holding[1] = (uint16_t)(millis() / 1000);
    delay(1000);

    const JWPLCModbusRTUStats s = JWPLC_ModbusRTU.stats();
    Serial.printf("RTU | vueltas=%u rx=%lu tx=%lu crc=%lu\n", holding[0], (unsigned long)s.rxFrames, (unsigned long)s.txFrames,
                  (unsigned long)s.crcErrors);
}
