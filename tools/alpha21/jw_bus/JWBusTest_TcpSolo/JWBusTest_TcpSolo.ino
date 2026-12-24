// JWC14-B (b3): piso de Modbus TCP de la placa con el paquete alpha.20, sin bus ni runtime.
// Mismo servidor que jwbus_full_runtime.h: unidad 1, puerto 502, 1000 holding registers = 0x1000 + i.
#include <JWPLC_ModbusTCP.h>
static uint16_t holding[1000];
static bool announced = false;
static uint32_t lastPrint = 0;
void setup()
{
    Serial.begin(115200);
    for (uint16_t i = 0; i < 1000; i++) holding[i] = (uint16_t)(0x1000U + i);
    JWPLC_ModbusTCP.setHoldingRegisters(holding, 1000);
    const bool ok = JWPLC_ModbusTCP.beginServer(1, 502);
    Serial.printf("TCP_SOLO | beginServer=%s\n", ok ? "SI" : "NO");
}
void loop()
{
    if (!announced && JWPLC_ModbusTCP.serverReady())
    {
        announced = true;
        Serial.print("JWB_FULL listo IP=");
        Serial.println(JWPLC_Ethernet.localIP());
    }
    if (millis() - lastPrint >= 10000)
    {
        lastPrint = millis();
        const JWPLCModbusTCPStats &t = JWPLC_ModbusTCP.stats();
        Serial.printf("TCP_SOLO | ok=%lu\n", (unsigned long)t.requestsOk);
    }
}
