/*
  Red10_Esclavo - esclavo único para la red de 10 JWPLC Basic v3 (JW Control, 02/01/2027).
  El mismo programa va en las 9 placas: el número de la placa lo graba CARGAR.bat en la flash (0xEF0000) y el modo
  (Modbus RTU o JW-Bus) y la velocidad los ordena el maestro por el RS-485. Ver red10_comun.h.
  No mueve salidas ni usa la red. Cada cambio de caso es un reinicio provocado por este programa.
*/
#define JWB_TRAMA 1
#define JWBUS_MODE 1 // CHAIN
#define TEST_PROTOCOL 1
#define TEST_PROFILE 1
#define JWB_NUM_SLOTS 16
#define JWB_QUIET 1
#define JWB_DEV_SERIE 1
#define MY_DEVICE miEquipo
#define NUM_DEVICES numEquipos
#include <stdint.h>
static uint8_t miEquipo = 0xFF, numEquipos = 9;
#include "jwbus_test_common.h"
#include <JWPLC_RS485.h>
#include <JWPLC_ModbusRTU.h>
#include <esp_flash.h>
#include <esp_mac.h>
#include <jwplc_usb_guard.h>
static constexpr bool FALLAS_AQUI = false;
#define JWB_FALLA_CADA 0
#define JWB_FALLA_TIPO 1
#include "jwbus_slave_isr.h"
#include "red10_comun.h"

static constexpr uint32_t DIR_NUMERO = 0xEF0000; // último bloque de app0: fuera del programa

struct Estado
{
    uint32_t magia;
    uint8_t lanzar; // 1 = el próximo arranque entra al caso
    red10::Orden orden;
    unsigned ultimoCaso;
    red10::Conteo conteo;
    uint16_t crc;
};
RTC_NOINIT_ATTR static Estado rtc;
static constexpr uint32_t MAGIA = 0x52313045;
static void guardar() { rtc.magia = MAGIA; rtc.crc = red10::crc16(&rtc, offsetof(Estado, crc)); }
static bool valido() { return rtc.magia == MAGIA && rtc.crc == red10::crc16(&rtc, offsetof(Estado, crc)); }

struct Puerto
{
    void enviar(const char *s, size_t n) { JWPLC_RS485.write((const uint8_t *)s, n); }
};
static Puerto puerto;
static char mac[13];
static red10::EsclavoOrdenes<Puerto> *ordenes = nullptr;
static uint16_t serie = 0;
static bool enCaso = false, falla = false;
static uint32_t finMs = 0;

static uint8_t rtuBits[NUM_SLOTS];
static uint16_t rtuRegs[NUM_SLOTS * SLOT_REGS];

static uint16_t leerNumero()
{
    uint8_t b[8];
    if (esp_flash_read(nullptr, b, DIR_NUMERO, sizeof(b)) != ESP_OK) return 0;
    if (memcmp(b, "R10N", 4) != 0 || b[4] != (uint8_t)~b[5]) return 0;
    return b[4];
}

static bool abrirRtu(uint8_t equipo, uint32_t baud)
{
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
    {
        rtuBits[s] = initialPattern(s, 0);
        for (uint8_t ch = 0; ch < SLOT_REGS; ch++)
            rtuRegs[s * SLOT_REGS + ch] = (uint16_t)((initialPattern(s, 2 * ch) << 8) | initialPattern(s, 2 * ch + 1));
    }
    JWPLC_ModbusRTU.setCoils(rtuBits, NUM_SLOTS * 8);
    JWPLC_ModbusRTU.setDiscreteInputs(rtuBits, NUM_SLOTS * 8);
    JWPLC_ModbusRTU.setHoldingRegisters(rtuRegs, NUM_SLOTS * SLOT_REGS);
    JWPLC_ModbusRTU.setInputRegisters(rtuRegs, NUM_SLOTS * SLOT_REGS);
    JWPLC_ModbusRTU.motor(ASYNC);
    JWPLC_ModbusRTU.setFrameGapUs(100);
    JWPLC_ModbusRTU.setQueuedTxEnabled(true);
    JWPLC_ModbusRTU.setBulkRxEnabled(true);
    JWPLC_ModbusRTU.setEarlyServerDispatchEnabled(true);
    if (!JWPLC_ModbusRTU.begin(equipo + 1, baud, TEST_SERIAL_CONFIG)) return false;
    JWPLC_RS485.serial().setRxFIFOFull(8); // FIFO esclavo 8 (Alpha14)
    return true;
}

static void entrarAlCaso()
{
    const red10::Orden &o = rtc.orden;
    enCaso = true;
    finMs = millis() + o.seg * 1000UL + red10::MARGEN_ESCLAVO_MS;
    miEquipo = red10::equipoDe((uint16_t)o.participan, red10::posicion(serie));
    numEquipos = red10::contar((uint16_t)o.participan);
    fijarBaud(o.baud);
    Serial.printf("CASO %u | %s a %lu bps | %u equipos | %s\n", o.id, o.proto == red10::RTU ? "Modbus RTU" : "JW-Bus",
                  (unsigned long)o.baud, numEquipos, miEquipo == 0xFF ? "esta placa solo escucha" : "esta placa participa");
    if (miEquipo == 0xFF || numEquipos == 0)
    {
        falla = true;
        JWPLC_RS485.begin(red10::BAUD_ORDENES, SERIAL_8N1); // solo para dejar TX en reposo: no transmite
        return;
    }
    if (o.proto == red10::RTU)
    {
        if (!abrirRtu(miEquipo, o.baud)) { falla = true; Serial.println("No abrio Modbus RTU"); }
        return;
    }
    if (!jwisr::begin(o.baud)) { falla = true; Serial.println("No abrio JW-Bus"); return; }
    jwisr::setDevice(miEquipo);
}

static void terminarCaso()
{
    if (rtc.orden.proto == red10::JWB && !falla)
        rtc.conteo = {jwisr::rxOut, jwisr::txFrames, jwisr::crcErrors, jwisr::rxOverflows};
    else
        rtc.conteo = {0, 0, 0, 0};
    rtc.ultimoCaso = rtc.orden.id;
    rtc.lanzar = 0;
    guardar();
    Serial.println("Fin del caso: vuelvo a esperar ordenes (reinicio provocado)");
    Serial.flush();
    esp_restart();
}

void setup()
{
    Serial.begin(115200);
    if (jwplcUsbProtected()) jwplcUsbUnlock(86400000UL); // con PIN propio, el USB queda visible durante la prueba
    serie = leerNumero();
    uint8_t m[6];
    esp_read_mac(m, ESP_MAC_WIFI_STA);
    snprintf(mac, sizeof(mac), "%02x%02x%02x%02x%02x%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    if (!valido())
    {
        memset(&rtc, 0, sizeof(rtc));
        guardar();
    }
    if (rtc.lanzar && serie)
    {
        rtc.lanzar = 0; // si algo reinicia la placa a mitad del caso, vuelve a esperar órdenes
        guardar();
        entrarAlCaso();
        return;
    }
    JWPLC_RS485.begin(red10::BAUD_ORDENES, SERIAL_8N1);
    ordenes = new red10::EsclavoOrdenes<Puerto>(puerto, serie, mac);
    ordenes->ultimoCaso = rtc.ultimoCaso;
    ordenes->conteo = rtc.conteo;
    ordenes->reinicio = (unsigned)esp_reset_reason();
}

static void avisar()
{
    static uint32_t t = 0;
    if (millis() - t < 3000) return;
    t = millis();
    if (!serie) Serial.println("ESTA PLACA NO TIENE NUMERO: cargarla otra vez con CARGAR.bat");
    else
        Serial.printf("ESCLAVO %04u | MAC %s | esperando al maestro | consultas recibidas: %lu\n", serie, mac,
                      (unsigned long)ordenes->consultas);
}

void loop()
{
    if (enCaso)
    {
        if ((int32_t)(millis() - finMs) >= 0) terminarCaso();
        if (!falla && rtc.orden.proto == red10::RTU) JWPLC_ModbusRTU.task();
        else delay(1);
        return;
    }
    avisar();
    if (!serie) { delay(10); return; }
    uint8_t b[64];
    const size_t n = JWPLC_RS485.readAvailable(b, sizeof(b));
    for (size_t i = 0; i < n; i++) ordenes->recibir((char)b[i], millis());
    if (ordenes->paso(millis()))
    {
        rtc.orden = ordenes->orden;
        rtc.lanzar = 1;
        guardar();
        esp_restart();
    }
}
