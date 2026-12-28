#include <stdlib.h>
#include <string.h>

extern "C"
{
#include "openplc.h"
}

#include "Arduino.h"
#include "vpp_config.h"
#include <JWPLC_ModbusRTU.h>

// HMI de la pantalla integrada (Alpha14 v1, gate A15 F0).
// OpenPLC Editor escribe jwplc_hmi.h junto a este archivo en cada compilación
// (capacidad hmiDisplay del manifest):
//   - JWPLC_HMI_ENABLED 0 si el proyecto no tiene hmi/JWPLC_HMI_Generated.h;
//   - JWPLC_HMI_ENABLED 1 con el header del HMI Designer y
//     jwplcHMIBindingsSnapshot() (copia PLC -> HMI de hmi/bindings.json).
// Un editor sin soporte HMI no escribe jwplc_hmi.h: la placa queda sólo con la
// IDLE, como antes. El HAL nunca dibuja en la TFT: sólo setters de JWPLC_Display.
#if __has_include("jwplc_hmi.h")
#include "jwplc_hmi.h"
#endif
#ifndef JWPLC_HMI_ENABLED
#define JWPLC_HMI_ENABLED 0
#endif

// =====================================================
// A21 F0: validación del programa nuevo (rollback)
// =====================================================
// Con la tabla jwplc_app_recovery_4mb, JWPLC_Recovery (partición factory) escribe
// el programa en app0 por Ethernet y lo deja como siguiente arranque: el
// bootloader lo arranca en ESP_OTA_IMG_PENDING_VERIFY. Si el programa se cae
// (pánico, watchdog, reset) antes de validarse, el bootloader vuelve a la
// recuperación en el siguiente arranque.
//
// verifyRollbackLater() = true le quita al core la validación inmediata de
// initArduino() (esp32-hal-misc.c, símbolo débil); el HAL valida cuando el loop
// del PLC lleva JWPLC_APP_VALIDATE_AFTER_MS desde el arranque, en RUN o en STOP.
// Un programa subido por USB no queda pendiente (boot_app0.bin = estado
// UNDEFINED, que el bootloader toma como válido) y aquí no pasa nada.
// Con la tabla jwplc_max_app_4mb (menú PartitionScheme = maxapp) no se compila.
#if defined(ARDUINO_PARTITION_jwplc_app_recovery_4mb) && __has_include(<esp_ota_ops.h>)
#include <esp_ota_ops.h>
#define JWPLC_APP_ROLLBACK 1

static constexpr uint32_t JWPLC_APP_VALIDATE_AFTER_MS = 5000UL;
static bool jwplcAppValidated = false;

extern "C" bool verifyRollbackLater()
{
    return true;
}

static void jwplcAppValidateTick()
{
    if (jwplcAppValidated || millis() < JWPLC_APP_VALIDATE_AFTER_MS)
    {
        return;
    }
    jwplcAppValidated = true;

    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (running != NULL &&
        esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY)
    {
        esp_ota_mark_app_valid_cancel_rollback();
    }
}
#else
#define JWPLC_APP_ROLLBACK 0
static inline void jwplcAppValidateTick()
{
}
#endif

// A21 F1: la red con la que corre el programa queda en NVS ("jwnet") para que JWPLC_Recovery aparezca en la
// misma IP y MAC. Se escribe una vez por arranque, en tiempo ocioso, y solo si cambió. Preferences va sin
// __has_include: es del core ESP32 y así arduino-cli la descubre.
#if JWPLC_APP_ROLLBACK && defined(MBTCP_ETHERNET) && __has_include(<JWPLC_Ethernet.h>)
#include <JWPLC_Ethernet.h>
#include <Preferences.h>

static bool jwplcNetSaved = false;

static void jwplcNetSaveTick()
{
    if (jwplcNetSaved || !JWPLC_Ethernet.isReady())
    {
        return;
    }
    jwplcNetSaved = true;

    uint8_t cfg[1 + 4 * 4 + 6];
    cfg[0] = JWPLC_Ethernet.mode() == JWPLC_ETH_MODE_DHCP ? 0 : 1;
    const IPAddress addrs[4] = {JWPLC_Ethernet.localIP(), JWPLC_Ethernet.subnetMask(), JWPLC_Ethernet.gatewayIP(),
                                JWPLC_Ethernet.dnsServerIP()};
    for (int i = 0; i < 4; i++)
    {
        for (int b = 0; b < 4; b++)
        {
            cfg[1 + i * 4 + b] = addrs[i][b];
        }
    }
    memcpy(&cfg[17], JWPLC_Ethernet.mac(), 6);

    Preferences nvs;
    if (!nvs.begin("jwnet", false))
    {
        return;
    }
    uint8_t old[sizeof(cfg)];
    if (nvs.getBytesLength("cfg") != sizeof(cfg) || nvs.getBytes("cfg", old, sizeof(old)) != sizeof(old) ||
        memcmp(old, cfg, sizeof(cfg)) != 0)
    {
        nvs.putBytes("cfg", cfg, sizeof(cfg)); // copia completa, para comparar
        nvs.putUChar("mode", cfg[0]);
        nvs.putBytes("ip", &cfg[1], 4);
        nvs.putBytes("mask", &cfg[5], 4);
        nvs.putBytes("gw", &cfg[9], 4);
        nvs.putBytes("dns", &cfg[13], 4);
        nvs.putBytes("mac", &cfg[17], 6);
    }
    nvs.end();
}
#else
static inline void jwplcNetSaveTick()
{
}
#endif

// A21 C1: configuración de sistema editada en la placa (NVS "jwcfg", librería JWPLC_SysConfig).
// El firmware de OpenPLC llama a estos ganchos (símbolos débiles en Baremetal) justo antes de levantar el W5500 y el
// Modbus RTU, con los valores que compiló el proyecto. Si en la placa se eligió su propia configuración, la reemplaza;
// con «Usar la del proyecto» no se toca nada. La MAC del W5500 es la de Ethernet que Espressif grabó en cada ESP32
// (esp_read_mac(ESP_MAC_ETH)), salvo que el proyecto fije una: antes todas las placas salían con DE:AD:BE:EF:00:01.
// Sin __has_include, igual que JWPLC_ModbusRTU: así arduino-cli descubre la librería.
#include <JWPLC_SysConfig.h>
#include <JWPLC_Ethernet.h> // A21 C5: CFG_LEER informa la red en uso
// A21 C2: pantalla de sistema (ESC + OK 3 s): estado, red, Modbus RTU y programas de la microSD.
#include <JWPLC_SysScreen.h>
#if __has_include("program_md5.h")
#include "program_md5.h"
#endif

#ifndef JWPLC_ETH_MAC_FROM_EFUSE
#define JWPLC_ETH_MAC_FROM_EFUSE 1
#endif

extern "C" void hardwareNetConfig(bool macFromProject, uint8_t mac[6], bool *dhcp, uint8_t ip[4], uint8_t dns[4],
                                  uint8_t gateway[4], uint8_t subnet[4])
{
#if JWPLC_ETH_MAC_FROM_EFUSE
    if (!macFromProject)
    {
        JWPLC_SysConfig.ethernetMac(mac);
    }
#else
    (void)macFromProject;
    (void)mac;
#endif
    JWPLC_SysConfig.begin();
    if (!JWPLC_SysConfig.netFromBoard())
    {
        return;
    }
    const jwcfg::NetConfig &net = JWPLC_SysConfig.net();
    *dhcp = net.dhcp;
    if (!net.dhcp)
    {
        memcpy(ip, net.ip, 4);
        memcpy(subnet, net.mask, 4);
        memcpy(gateway, net.gw, 4);
        memcpy(dns, net.dns, 4);
    }
}

// Modbus RTU en marcha (para la pantalla de sistema y CFG_LEER). Sin RTU en el RS-485 queda en cero.
static bool jwplcRtuActive = false;
static uint32_t jwplcRtuBaud = 0;
static uint8_t jwplcRtuFormat = 0;
static uint8_t jwplcRtuSlave = 0;

static void jwplcNoteRtu(uint32_t baud, uint8_t format, uint8_t slaveId, bool fromBoard)
{
    jwplcRtuActive = true;
    jwplcRtuBaud = baud;
    jwplcRtuFormat = format;
    jwplcRtuSlave = slaveId;
    JWPLC_SysScreen.noteRtu(baud, format, slaveId, fromBoard);
}

extern "C" void hardwareSerialConfig(uint32_t *baud, uint32_t *config, uint8_t *slaveId)
{
    JWPLC_SysConfig.begin();
    if (!JWPLC_SysConfig.rtuFromBoard())
    {
        jwplcNoteRtu(*baud, 0, *slaveId, false); // el del proyecto: siempre 8N1
        return;
    }
    const jwcfg::RtuConfig &rtu = JWPLC_SysConfig.rtu();
    *baud = rtu.baud;
    *config = JWPLC_SysConfigClass::serialConfig(rtu.format);
    *slaveId = rtu.slaveId;
    jwplcNoteRtu(rtu.baud, rtu.format, rtu.slaveId, true);
}

// A21 C5: el editor lee la configuración de la placa y puede volver a la del proyecto, por Modbus TCP, con dos
// funciones de la extensión JWPLC (fuera del rango del editor de upstream, 0x41-0x50). Baremetal/modbus_pdu.cpp
// las ofrece a hardwareModbusExtension() antes de contestar ILLEGAL_FUNCTION. Formato en
// docs/v2.1.0-alpha.21/A21_CONFIG_PLACA_PLAN_20261208.md §12.
static constexpr uint8_t JWPLC_FC_CFG_READ = 0x70;
static constexpr uint8_t JWPLC_FC_CFG_USE_PROJECT = 0x71;
static constexpr uint8_t JWPLC_CFG_PROTO = 1;
static constexpr uint8_t JWPLC_CFG_ST_OK = 0;
static constexpr uint8_t JWPLC_CFG_ST_FORMAT = 5;
static constexpr uint8_t JWPLC_CFG_ST_ERROR = 8;
static constexpr uint8_t JWPLC_CFG_ST_PIN = 14;
static constexpr uint8_t JWPLC_CFG_ST_LOCKED = 15;
static constexpr uint8_t JWPLC_CFG_MAX_FAILS = 5;
static constexpr uint32_t JWPLC_CFG_LOCK_MS = 60000UL;
static constexpr uint32_t JWPLC_CFG_RESTART_MS = 500UL;

static uint8_t jwplcCfgFails = 0;
static uint32_t jwplcCfgLockAt = 0;
static volatile bool jwplcCfgRestart = false;
static uint32_t jwplcCfgRestartAt = 0;

static void jwplcPut32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void jwplcPutIp(uint8_t *p, const IPAddress &a)
{
    for (uint8_t i = 0; i < 4; ++i)
        p[i] = a[i];
}

// Respuesta (después de [unidad]): fc, estado, versión, banderas, IP, máscara, puerta, DNS (la red en uso), baudios
// (4), formato, ID del esclavo, MAC Ethernet (6). Banderas: b0 red de la placa, b1 RTU de la placa, b2 PIN cambiado,
// b3 DHCP, b4 RTU en uso, b5 red lista.
static uint16_t jwplcCfgRead(uint8_t *f)
{
    JWPLC_SysConfig.begin();
    const bool ready = JWPLC_Ethernet.isReady();
    uint8_t flags = 0;
    if (JWPLC_SysConfig.netFromBoard())
        flags |= 0x01;
    if (JWPLC_SysConfig.rtuFromBoard())
        flags |= 0x02;
    if (!JWPLC_SysConfig.pinIsDefault())
        flags |= 0x04;
    if (JWPLC_Ethernet.mode() == JWPLC_ETH_MODE_DHCP)
        flags |= 0x08;
    if (jwplcRtuActive)
        flags |= 0x10;
    if (ready)
        flags |= 0x20;
    f[1] = JWPLC_FC_CFG_READ;
    f[2] = JWPLC_CFG_ST_OK;
    f[3] = JWPLC_CFG_PROTO;
    f[4] = flags;
    const IPAddress zero(0, 0, 0, 0);
    jwplcPutIp(f + 5, ready ? JWPLC_Ethernet.localIP() : zero);
    jwplcPutIp(f + 9, ready ? JWPLC_Ethernet.subnetMask() : zero);
    jwplcPutIp(f + 13, ready ? JWPLC_Ethernet.gatewayIP() : zero);
    jwplcPutIp(f + 17, ready ? JWPLC_Ethernet.dnsServerIP() : zero);
    jwplcPut32(f + 21, jwplcRtuBaud);
    f[25] = jwplcRtuFormat;
    f[26] = jwplcRtuSlave;
    JWPLC_SysConfig.ethernetMac(f + 27);
    return 33;
}

// Petición: fc, qué (b0 red, b1 RTU), n, n dígitos del PIN (n = 0 con el PIN de fábrica). Respuesta: fc, estado,
// segundos de bloqueo (2). Con OK el PLC reinicia en 0,5 s, cuando la respuesta ya salió.
static uint16_t jwplcCfgUseProject(uint8_t *f, uint16_t len)
{
    const uint32_t now = millis();
    // Primero se lee la petición: la respuesta se escribe en el mismo buffer.
    const uint8_t what = len >= 3 ? f[2] : 0;
    const uint8_t n = len >= 4 ? f[3] : 0xFF;
    const bool wellFormed = (what & 0x03) != 0 && (what & ~0x03) == 0 && n <= 6 && len == (uint16_t)(4 + n);
    char pin[7] = {0};
    if (wellFormed)
        memcpy(pin, f + 4, n);
    f[1] = JWPLC_FC_CFG_USE_PROJECT;
    f[3] = 0;
    f[4] = 0;
    if (jwplcCfgFails >= JWPLC_CFG_MAX_FAILS)
    {
        const uint32_t elapsed = now - jwplcCfgLockAt;
        if (elapsed < JWPLC_CFG_LOCK_MS)
        {
            const uint16_t secs = (uint16_t)((JWPLC_CFG_LOCK_MS - elapsed + 999UL) / 1000UL);
            f[2] = JWPLC_CFG_ST_LOCKED;
            f[3] = (uint8_t)(secs >> 8);
            f[4] = (uint8_t)secs;
            return 5;
        }
        jwplcCfgFails = 0;
    }
    if (!wellFormed)
    {
        f[2] = JWPLC_CFG_ST_FORMAT;
        return 5;
    }
    JWPLC_SysConfig.begin();
    if (!JWPLC_SysConfig.pinIsDefault() && !JWPLC_SysConfig.checkPin(pin))
    {
        if (++jwplcCfgFails >= JWPLC_CFG_MAX_FAILS)
            jwplcCfgLockAt = now;
        f[2] = jwplcCfgFails >= JWPLC_CFG_MAX_FAILS ? JWPLC_CFG_ST_LOCKED : JWPLC_CFG_ST_PIN;
        if (f[2] == JWPLC_CFG_ST_LOCKED)
        {
            const uint16_t secs = (uint16_t)(JWPLC_CFG_LOCK_MS / 1000UL);
            f[3] = (uint8_t)(secs >> 8);
            f[4] = (uint8_t)secs;
        }
        return 5;
    }
    jwplcCfgFails = 0;
    bool ok = true;
    if (what & 0x01)
        ok = JWPLC_SysConfig.useProjectNet() && ok;
    if (what & 0x02)
        ok = JWPLC_SysConfig.useProjectRtu() && ok;
    f[2] = ok ? JWPLC_CFG_ST_OK : JWPLC_CFG_ST_ERROR;
    if (ok)
    {
        jwplcCfgRestartAt = now;
        jwplcCfgRestart = true;
    }
    return 5;
}

extern "C" bool hardwareModbusExtension(uint8_t *frame, uint16_t *len, uint16_t cap)
{
    if (cap < 40)
        return false;
    if (frame[1] == JWPLC_FC_CFG_READ)
    {
        *len = jwplcCfgRead(frame);
        return true;
    }
    if (frame[1] == JWPLC_FC_CFG_USE_PROJECT)
    {
        *len = jwplcCfgUseProject(frame, *len);
        return true;
    }
    return false;
}

static void jwplcCfgRestartTick()
{
    if (jwplcCfgRestart && millis() - jwplcCfgRestartAt >= JWPLC_CFG_RESTART_MS)
    {
        jwplcCfgRestart = false;
        ESP.restart();
    }
}

// A21 F3: el editor pide subir por red con el FC 0x4C de upstream (clave mágica, Baremetal/modbus_debug.cpp). El JWPLC
// no tiene un bootloader de firmware residente: lo que hace las veces es JWPLC_Recovery en la partición factory. Aquí
// solo se arma; hardwareService() reinicia en la recuperación cuando la respuesta ya salió por TCP.
#if JWPLC_APP_ROLLBACK
static constexpr uint32_t JWPLC_RECOVERY_REBOOT_DELAY_MS = 300UL;
static volatile bool jwplcRecoveryArmed = false;
static uint32_t jwplcRecoveryArmedAt = 0;

extern "C" void hardwareRebootToBootloader(void)
{
    if (esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL) == NULL)
    {
        return; // sin recuperación instalada: seguir corriendo
    }
    jwplcRecoveryArmedAt = millis();
    jwplcRecoveryArmed = true;
}

static void jwplcRecoveryRebootTick()
{
    if (!jwplcRecoveryArmed || millis() - jwplcRecoveryArmedAt < JWPLC_RECOVERY_REBOOT_DELAY_MS)
    {
        return;
    }
    jwplcRecoveryArmed = false;
    const esp_partition_t *factory =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
    if (factory != NULL && esp_ota_set_boot_partition(factory) == ESP_OK)
    {
        esp_restart();
    }
}
#else
static inline void jwplcRecoveryRebootTick()
{
}
#endif

#if JWPLC_HMI_ENABLED
static void jwplcHMIBegin()
{
    jwplcHMISetup();
    // Arranca en la IDLE; cualquier tecla entra a la HMI y ESC vuelve
    // (por defecto la IDLE no despierta con teclas).
    JWPLC_Display.setIdleWakeMode(JWPLC_DisplayClass::IDLE_WAKE_ANY_BUTTON);
}

// En el scan sólo se copian los enlaces (variables HMI <-> PLC). jwplcUIUpdate()
// (setters + formateo de VALUE) lo llama la tarea del Display en cada refresco
// de USER (USER_REFRESH_PERIODIC) con el bus TFT tomado, y no lo llama en la
// IDLE. Llamarlo también desde el scan costaba ~167 µs por scan aun en la IDLE
// (F0d-2, VPP alpha.31) y entraba a JWPLC_UI desde dos tareas a la vez.
static void jwplcHMIUpdate()
{
    jwplcHMIBindingsSnapshot();
}
#endif

// Diagnóstico de tiempos (Alpha14 F0d): pantalla "Pantalla HMI" del dispositivo,
// casilla "Medir tiempos de scan" -> VPP_HMI_DIAGNOSTICS_TIMING en vpp_config.h.
// Cada segundo publica en 8 palabras %MW (UINT, saturadas a 65535) a partir de
// VPP_HMI_DIAGNOSTICS_TIMING_BASE_MW (por defecto %MW10):
//   +0 HMI prom. us   +1 HMI máx. us   +2 HMI máx. us desde el arranque
//   +3 scan prom. us  +4 scan máx. us  (updateInputBuffers -> fin de updateOutputBuffers)
//   +5 periodo prom. us  +6 periodo máx. us (entre inicios de scan)  +7 scans en el segundo
// "HMI" es jwplcHMIUpdate(): la copia de enlaces del scan (desde alpha.32 sin jwplcUIUpdate).
// Se lee con el debugger (variables AT %MW10..17) o por Modbus (holding 42..49
// con base 10). Sin la casilla no se compila nada de esto.
#if defined(VPP_HMI_DIAGNOSTICS_TIMING) && VPP_HMI_DIAGNOSTICS_TIMING
#define JWPLC_HMI_TIMING 1
#ifndef VPP_HMI_DIAGNOSTICS_TIMING_BASE_MW
#define VPP_HMI_DIAGNOSTICS_TIMING_BASE_MW 10
#endif
static_assert(VPP_HMI_DIAGNOSTICS_TIMING_BASE_MW >= 0 && VPP_HMI_DIAGNOSTICS_TIMING_BASE_MW + 7 < MAX_MEMORY_WORD,
              "Diagnóstico HMI: el primer %MW de resultados debe dejar 8 palabras dentro de %MW0..%MW19");

static struct
{
    uint32_t windowStartUs;
    uint32_t scanStartUs;
    uint32_t lastScanStartUs;
    uint32_t scans;
    uint32_t periods;
    uint64_t hmiSumUs;
    uint64_t scanSumUs;
    uint64_t periodSumUs;
    uint32_t hmiMaxUs;
    uint32_t scanMaxUs;
    uint32_t periodMaxUs;
    uint32_t hmiMaxEverUs;
} jwplcHmiTiming = {};

static void jwplcHmiTimingPublish(uint8_t offset, uint64_t value)
{
    const uint8_t index = VPP_HMI_DIAGNOSTICS_TIMING_BASE_MW + offset;
    if (int_memory[index] != NULL)
        *int_memory[index] = (IEC_UINT)(value > 65535U ? 65535U : value);
}

static void jwplcHmiTimingScanStart()
{
    const uint32_t now = micros();
    if (jwplcHmiTiming.lastScanStartUs != 0)
    {
        const uint32_t period = now - jwplcHmiTiming.lastScanStartUs;
        jwplcHmiTiming.periodSumUs += period;
        jwplcHmiTiming.periods++;
        if (period > jwplcHmiTiming.periodMaxUs)
            jwplcHmiTiming.periodMaxUs = period;
    }
    else
    {
        jwplcHmiTiming.windowStartUs = now;
    }
    jwplcHmiTiming.lastScanStartUs = now;
    jwplcHmiTiming.scanStartUs = now;
}

static void jwplcHmiTimingScanEnd(uint32_t hmiUs)
{
    const uint32_t now = micros();
    const uint32_t scanUs = now - jwplcHmiTiming.scanStartUs;
    jwplcHmiTiming.scans++;
    jwplcHmiTiming.hmiSumUs += hmiUs;
    jwplcHmiTiming.scanSumUs += scanUs;
    if (hmiUs > jwplcHmiTiming.hmiMaxUs)
        jwplcHmiTiming.hmiMaxUs = hmiUs;
    if (hmiUs > jwplcHmiTiming.hmiMaxEverUs)
        jwplcHmiTiming.hmiMaxEverUs = hmiUs;
    if (scanUs > jwplcHmiTiming.scanMaxUs)
        jwplcHmiTiming.scanMaxUs = scanUs;

    if ((uint32_t)(now - jwplcHmiTiming.windowStartUs) < 1000000UL)
        return;

    const uint32_t scans = jwplcHmiTiming.scans;
    const uint32_t periods = jwplcHmiTiming.periods;
    jwplcHmiTimingPublish(0, jwplcHmiTiming.hmiSumUs / scans);
    jwplcHmiTimingPublish(1, jwplcHmiTiming.hmiMaxUs);
    jwplcHmiTimingPublish(2, jwplcHmiTiming.hmiMaxEverUs);
    jwplcHmiTimingPublish(3, jwplcHmiTiming.scanSumUs / scans);
    jwplcHmiTimingPublish(4, jwplcHmiTiming.scanMaxUs);
    jwplcHmiTimingPublish(5, periods ? jwplcHmiTiming.periodSumUs / periods : 0);
    jwplcHmiTimingPublish(6, jwplcHmiTiming.periodMaxUs);
    jwplcHmiTimingPublish(7, scans);

    const uint32_t hmiMaxEverUs = jwplcHmiTiming.hmiMaxEverUs;
    const uint32_t lastScanStartUs = jwplcHmiTiming.lastScanStartUs;
    jwplcHmiTiming = {};
    jwplcHmiTiming.hmiMaxEverUs = hmiMaxEverUs;
    jwplcHmiTiming.lastScanStartUs = lastScanStartUs;
    jwplcHmiTiming.windowStartUs = now;
}
#else
#define JWPLC_HMI_TIMING 0
#endif

// El Master usa motor(ASYNC) y la API unificada read...()/write...(), que
// llegan con el package Alpha12 (jwplc_modbus_motor.h).
#ifndef JWPLC_MODBUS_MOTOR_H
#error "JWPLC Backplane: requiere el package jwplc:esp32 2.1.0-alpha.12 o superior. Actualizar desde el Board Manager."
#endif

// Probe Alpha7.18: mide la cadencia del Backplane por Serial0.
// Alpha12: desactivado por defecto en produccion. Solo para banco de pruebas:
// definir JWPLC_ALPHA7_RTU_TIMING_DIAGNOSTICS=1 y mantener el Modbus RTU
// local/debugger de Serial0 apagado.
#ifndef JWPLC_ALPHA7_RTU_TIMING_DIAGNOSTICS
#define JWPLC_ALPHA7_RTU_TIMING_DIAGNOSTICS 0
#endif

// JWPLC Basic v2.x usa pines virtuales uint16_t:
// I0_0 = 0x2207, Q0_0 = 0x2208, etc.
// No usar uint8_t porque truncaria los pines.
//
// Para el VPP de JWPLC Basic el mapa físico es fijo:
//   I0_0..I0_7 -> entradas digitales
//   Q0_0..Q0_7 -> salidas digitales
//
// No depender de ../examples/Baremetal/defines.h porque OpenPLC 4.2.7
// no genera ese archivo dentro del flujo VPP.
uint16_t pinMask_DIN[] = {
    I0_0, I0_1, I0_2, I0_3,
    I0_4, I0_5, I0_6, I0_7
};

uint16_t pinMask_AIN[] = {
    0xFFFF
};

uint16_t pinMask_DOUT[] = {
    Q0_0, Q0_1, Q0_2, Q0_3,
    Q0_4, Q0_5, Q0_6, Q0_7
};

uint16_t pinMask_AOUT[] = {
    0xFFFF
};

static constexpr int JWPLC_NUM_DISCRETE_INPUT =
    sizeof(pinMask_DIN) / sizeof(pinMask_DIN[0]);

static constexpr int JWPLC_NUM_DISCRETE_OUTPUT =
    sizeof(pinMask_DOUT) / sizeof(pinMask_DOUT[0]);

static constexpr uint8_t JWPLC_REMOTE_CHANNELS = 8;
static constexpr uint8_t JWPLC_MODBUS_MASTER_LOCAL_ID = 247;
static constexpr uint32_t JWPLC_MODBUS_TIMEOUT_MS = 250UL;
static constexpr uint16_t JWPLC_MODBUS_FRAME_GAP_MS = 2;

// Slot 1 es el controlador fijo; los slots 2..8 alojan modulos Remote I/O.
static constexpr uint8_t JWPLC_REMOTE_MAX_SLOTS = 7;

// Fallos consecutivos (timeout/CRC/excepcion) antes de declarar un slot
// fuera de linea. Mientras no se alcance, las entradas conservan el ultimo
// valor valido; al alcanzarse pasan a 0 (estado seguro) y el slot solo se
// sondea con FC02 hasta que vuelva a responder.
static constexpr uint8_t JWPLC_REMOTE_OFFLINE_FAILURES = 3;

// Intervalo minimo entre sondeos a slots fuera de linea (uno por intervalo).
// Cada sondeo fallido cuesta un timeout completo; limitarlo acota el tiempo
// maximo entre escrituras FC15 a los modulos sanos, que deben mantenerse por
// debajo del failsafe de salidas del esclavo (JWPLC_RemoteIO_Slave_RTU:
// OUTPUT_FAILSAFE_MS = 1000). Peor caso: ciclo de slots en linea + 1 timeout.
static constexpr uint32_t JWPLC_REMOTE_OFFLINE_PROBE_INTERVAL_MS = 1000UL;

// Entradas remotas forzadas por el debugger -> pantalla IDLE del modulo.
// Se escriben con FC06 en el Holding Register 0 del esclavo (byte alto =
// mascara, byte bajo = valores) solo cuando cambian, mas un refresco mientras
// haya forzados (por si el modulo se reinicio). Un modulo sin ese registro
// (firmware anterior) responde excepcion: no cuenta como fallo de
// comunicacion y se reintenta como maximo una vez por intervalo.
static constexpr uint16_t JWPLC_REMOTE_HR_INPUT_FORCE = 0;
static constexpr uint32_t JWPLC_REMOTE_INPUT_FORCE_REFRESH_MS = 1000UL;

// ---------------------------------------------------------------------------
// Configuracion del bus RS-485 del Backplane (Serial2).
//
// La fuente de verdad es la seccion "RS-485 Backplane" de la pantalla
// JWPLC Backplane (persistencia `backplane_rtu`), que el Editor exporta a
// vpp_config.h como valores semanticos:
//   VPP_BACKPLANE_RTU_BAUD_RATE      "115200"
//   VPP_BACKPLANE_RTU_SERIAL_FORMAT  "8N1"
// Si el proyecto no los define (proyectos Alpha9 o campos nunca editados)
// se usa el perfil historico 115200 / 8N1. Un valor desconocido detiene la
// compilacion: nunca se cae silenciosamente a otro perfil de bus.
// ---------------------------------------------------------------------------
static constexpr bool jwplcTextEquals(const char *a, const char *b)
{
    return (*a == *b) && (*a == '\0' || jwplcTextEquals(a + 1, b + 1));
}

static constexpr uint32_t jwplcBackplaneBaud(const char *text)
{
    return jwplcTextEquals(text, "9600")     ? 9600UL
           : jwplcTextEquals(text, "19200")  ? 19200UL
           : jwplcTextEquals(text, "38400")  ? 38400UL
           : jwplcTextEquals(text, "57600")  ? 57600UL
           : jwplcTextEquals(text, "115200") ? 115200UL
                                             : 0UL;
}

static constexpr uint32_t jwplcBackplaneBaud(long value)
{
    return (value == 9600L || value == 19200L || value == 38400L ||
            value == 57600L || value == 115200L)
               ? (uint32_t)value
               : 0UL;
}

static constexpr uint32_t jwplcBackplaneSerialConfig(const char *text)
{
    return jwplcTextEquals(text, "8N1")   ? (uint32_t)SERIAL_8N1
           : jwplcTextEquals(text, "8E1") ? (uint32_t)SERIAL_8E1
           : jwplcTextEquals(text, "8O1") ? (uint32_t)SERIAL_8O1
           : jwplcTextEquals(text, "8N2") ? (uint32_t)SERIAL_8N2
                                          : 0UL;
}

#if defined(VPP_BACKPLANE_RTU_BAUD_RATE)
static constexpr uint32_t JWPLC_MODBUS_BAUD = jwplcBackplaneBaud(VPP_BACKPLANE_RTU_BAUD_RATE);
#else
static constexpr uint32_t JWPLC_MODBUS_BAUD = 115200UL;
#endif

#if defined(VPP_BACKPLANE_RTU_SERIAL_FORMAT)
static constexpr uint32_t JWPLC_MODBUS_CONFIG = jwplcBackplaneSerialConfig(VPP_BACKPLANE_RTU_SERIAL_FORMAT);
#else
static constexpr uint32_t JWPLC_MODBUS_CONFIG = (uint32_t)SERIAL_8N1;
#endif

static_assert(JWPLC_MODBUS_BAUD != 0UL,
              "JWPLC Backplane: baudrate RS-485 no soportado (9600/19200/38400/57600/115200)");
static_assert(JWPLC_MODBUS_CONFIG != 0UL,
              "JWPLC Backplane: formato serie RS-485 no soportado (8N1/8E1/8O1/8N2)");

// El RS-485 del Backplane (Serial2) es exclusivo del Master RTU. Un servidor
// Modbus RTU del proyecto (Servers) en Serial2 reabriria el mismo UART con su
// propio baudrate y consumiria las respuestas de los modulos: todos quedarian
// fuera de linea y sus salidas en fail-safe. El editor lo rechaza antes de
// compilar (exclusiveSerialPort del modulo); esto cubre editores que no lo
// validan. MBSERIAL y MBSERIAL_IFACE_IS_SERIAL2 llegan de defines.h (openplc.h).
// El debugger va por USB (Serial0).
#if defined(VPP_MODULE_CONFIG_ENTRIES_COUNT) && (VPP_MODULE_CONFIG_ENTRIES_COUNT > 0) && defined(MBSERIAL) &&     defined(MBSERIAL_IFACE_IS_SERIAL2)
#error "JWPLC Backplane: el servidor Modbus RTU (Servers) no puede usar RS-485 (Serial2) con modulos en el Backplane; usar USB (Serial)"
#endif

struct JWPLCIecBitAddress
{
    bool valid;
    uint16_t byteIndex;
    uint8_t bitIndex;
};

struct JWPLCVppIoEntry
{
    uint8_t slot;
    const char *channelName;
    const char *iecAddress;
};

struct JWPLCVppModuleConfigEntry
{
    uint8_t slot;
    const uint8_t *bytes;
    size_t byteCount;
};

#if defined(VPP_IO_MAPPING_ENTRIES_COUNT) && (VPP_IO_MAPPING_ENTRIES_COUNT > 0)
#define JWPLC_VPP_IO_ENTRY(i)                                                            \
    {                                                                                    \
        (uint8_t)VPP_IO_MAPPING_ENTRIES_##i##_SLOT,                                      \
        VPP_IO_MAPPING_ENTRIES_##i##_CHANNELNAME,                                        \
        VPP_IO_MAPPING_ENTRIES_##i##_IECADDRESS                                          \
    },

static const JWPLCVppIoEntry jwplcVppIoEntries[] = {
    VPP_IO_MAPPING_ENTRIES_FOREACH(JWPLC_VPP_IO_ENTRY)
};

#undef JWPLC_VPP_IO_ENTRY
#endif

#if defined(VPP_MODULE_CONFIG_ENTRIES_COUNT) && (VPP_MODULE_CONFIG_ENTRIES_COUNT > 0)
#define JWPLC_DECLARE_MODULE_CONFIG_BYTES(i)                                             \
    static const uint8_t jwplcModuleConfigBytes_##i[] =                                  \
        VPP_MODULE_CONFIG_ENTRIES_##i##_BYTES;

VPP_MODULE_CONFIG_ENTRIES_FOREACH(JWPLC_DECLARE_MODULE_CONFIG_BYTES)

#undef JWPLC_DECLARE_MODULE_CONFIG_BYTES

#define JWPLC_VPP_MODULE_CONFIG_ENTRY(i)                                                 \
    {                                                                                    \
        (uint8_t)VPP_MODULE_CONFIG_ENTRIES_##i##_SLOT,                                   \
        jwplcModuleConfigBytes_##i,                                                       \
        sizeof(jwplcModuleConfigBytes_##i)                                               \
    },

static const JWPLCVppModuleConfigEntry jwplcVppModuleConfigEntries[] = {
    VPP_MODULE_CONFIG_ENTRIES_FOREACH(JWPLC_VPP_MODULE_CONFIG_ENTRY)
};

#undef JWPLC_VPP_MODULE_CONFIG_ENTRY
#endif

// A21 S1: id del módulo de cada slot (slot 1 primero). El editor escribe 0 en los slots vacíos.
#if defined(VPP_MODULE_CONFIGURATION_SLOTS_COUNT) && (VPP_MODULE_CONFIGURATION_SLOTS_COUNT > 0)
static const char *const jwplcSlotModuleIds[] = VPP_MODULE_CONFIGURATION_SLOTS;
#endif

// Id del módulo del slot (1..N), o NULL si está vacío o el editor no informa los ids.
static const char *jwplcSlotModuleId(uint8_t slot)
{
#if defined(VPP_MODULE_CONFIGURATION_SLOTS_COUNT) && (VPP_MODULE_CONFIGURATION_SLOTS_COUNT > 0)
    if (slot >= 1 && slot <= sizeof(jwplcSlotModuleIds) / sizeof(jwplcSlotModuleIds[0]))
    {
        return jwplcSlotModuleIds[slot - 1];
    }
#else
    (void)slot;
#endif
    return NULL;
}

// Estado por modulo Remote I/O. El Master atiende los slots en round-robin:
// un ciclo completo FC15 -> FC01 -> FC02 por slot en linea, o solo un
// sondeo FC02 por slot fuera de linea, y pasa al siguiente.
struct JWPLCRemoteSlot
{
    uint8_t slot;
    uint8_t slaveId;
    JWPLCIecBitAddress inputMap[JWPLC_REMOTE_CHANNELS];
    JWPLCIecBitAddress outputMap[JWPLC_REMOTE_CHANNELS];

    // Buffer de recepcion FC02. Solo se aplica a %IX si FC02 tuvo exito.
    uint8_t inputBits;

    // Snapshot exacto entregado a FC15.
    // Debe mantenerse separado del valor IEC actual porque el Ladder puede
    // cambiar mientras la transaccion Modbus sigue en vuelo.
    uint8_t outputBits;

    // Feedback real de las coils del Slave leido por FC01.
    // No modifica %QX ni cambia la semantica del comando IEC.
    uint8_t feedbackBits;
    uint8_t feedbackMismatchBits;
    bool feedbackValid;
    uint32_t feedbackMismatchCount;

    bool online;
    uint8_t consecutiveFailures;
    // A21 S3: error de la última transacción fallida y duración del último ciclo del slot.
    uint8_t lastError;
    uint32_t lastCycleUs;

    // Entradas del modulo forzadas por el debugger, para su pantalla IDLE.
    // appliedInputs: ultimo valor que el HAL escribio en los %IX del modulo.
    // inputForceOverlay: mascara << 8 | valores, calculado tras el programa.
    // sentInputForceOverlay: ultimo valor confirmado por el modulo (HR 0).
    uint8_t appliedInputs;
    uint16_t inputForceOverlay;
    uint16_t pendingInputForceOverlay;
    uint16_t sentInputForceOverlay;
    bool inputForceOverlaySent;
    bool inputForceWriteAttempted;
    uint32_t lastInputForceWriteMs;
};

static JWPLCRemoteSlot jwplcRemoteSlots[JWPLC_REMOTE_MAX_SLOTS] = {};
static uint8_t jwplcRemoteSlotCount = 0;
static uint8_t jwplcRemoteCurrent = 0;
static bool jwplcRemoteEnabled = false;

#if JWPLC_ALPHA7_RTU_TIMING_DIAGNOSTICS
struct JWPLCRtuTimingStat
{
    uint32_t lastUs = 0;
    uint32_t maxUs = 0;
    uint64_t totalUs = 0;
    uint32_t count = 0;
};

static JWPLCRtuTimingStat jwplcTimingScanPeriod;
static JWPLCRtuTimingStat jwplcTimingServiceGap;
static JWPLCRtuTimingStat jwplcTimingFc01Rtt;
static JWPLCRtuTimingStat jwplcTimingFc02Rtt;
static JWPLCRtuTimingStat jwplcTimingFc02PollPeriod;
static JWPLCRtuTimingStat jwplcTimingInputToOutputUpdate;
static JWPLCRtuTimingStat jwplcTimingInputToRemoteQ;
static JWPLCRtuTimingStat jwplcTimingRemoteQToFc15;
static JWPLCRtuTimingStat jwplcTimingFc15Rtt;
static JWPLCRtuTimingStat jwplcTimingFc15Cycle;

static uint32_t jwplcTimingLastScanUs = 0;
static uint32_t jwplcTimingLastServiceUs = 0;
static uint32_t jwplcTimingFc01StartUs = 0;
static uint32_t jwplcTimingFc02StartUs = 0;
static uint32_t jwplcTimingLastFc02StartUs = 0;
static uint32_t jwplcTimingFc15StartUs = 0;
static uint32_t jwplcTimingLastFc15StartUs = 0;
static uint32_t jwplcTimingInputChangeUs = 0;
static uint32_t jwplcTimingRemoteQChangeUs = 0;
static uint32_t jwplcTimingLastPrintMs = 0;

static bool jwplcTimingInputInitialized = false;
static bool jwplcTimingRemoteQInitialized = false;
static bool jwplcTimingPendingInputToOutputUpdate = false;
static bool jwplcTimingPendingInputToRemoteQ = false;
static bool jwplcTimingPendingRemoteQToFc15 = false;
static uint8_t jwplcTimingLastInputBits = 0;
static uint8_t jwplcTimingLastRemoteQBits = 0;

static uint32_t jwplcTimingInputChanges = 0;
static uint32_t jwplcTimingRemoteQChanges = 0;
static uint32_t jwplcTimingFc01Ok = 0;
static uint32_t jwplcTimingFc01Fail = 0;
static uint32_t jwplcTimingFc02Ok = 0;
static uint32_t jwplcTimingFc02Fail = 0;
static uint32_t jwplcTimingFc15Ok = 0;
static uint32_t jwplcTimingFc15Fail = 0;

static inline void jwplcTimingRecord(JWPLCRtuTimingStat &stat, uint32_t valueUs)
{
    stat.lastUs = valueUs;
    if (valueUs > stat.maxUs)
    {
        stat.maxUs = valueUs;
    }
    stat.totalUs += valueUs;
    ++stat.count;
}

static inline uint32_t jwplcTimingAverage(const JWPLCRtuTimingStat &stat)
{
    return stat.count == 0 ? 0U : (uint32_t)(stat.totalUs / stat.count);
}

static void jwplcTimingInit()
{
    // Durante este probe el Modbus RTU local/debugger de Serial0 debe estar OFF.
    // El Backplane sigue exclusivamente sobre Serial2.
    Serial.begin(115200);
    delay(20);
    Serial.println();
    Serial.println("[RTU-TIMING] alpha18 idle-service diagnostics enabled; keep local Modbus RTU/Serial0 OFF");
}

static void jwplcTimingOnScanStart()
{
    const uint32_t nowUs = micros();
    if (jwplcTimingLastScanUs != 0)
    {
        jwplcTimingRecord(jwplcTimingScanPeriod, nowUs - jwplcTimingLastScanUs);
    }
    jwplcTimingLastScanUs = nowUs;
}

static void jwplcTimingOnService()
{
    const uint32_t nowUs = micros();
    if (jwplcTimingLastServiceUs != 0)
    {
        jwplcTimingRecord(jwplcTimingServiceGap, nowUs - jwplcTimingLastServiceUs);
    }
    jwplcTimingLastServiceUs = nowUs;
}

static void jwplcTimingObserveRemoteInputs(uint8_t bits)
{
    if (!jwplcTimingInputInitialized)
    {
        jwplcTimingLastInputBits = bits;
        jwplcTimingInputInitialized = true;
        return;
    }

    if (bits == jwplcTimingLastInputBits)
    {
        return;
    }

    jwplcTimingLastInputBits = bits;
    jwplcTimingInputChangeUs = micros();
    jwplcTimingPendingInputToOutputUpdate = true;
    jwplcTimingPendingInputToRemoteQ = true;
    ++jwplcTimingInputChanges;
}

static void jwplcTimingOnOutputUpdate()
{
    if (!jwplcTimingPendingInputToOutputUpdate)
    {
        return;
    }

    jwplcTimingRecord(
        jwplcTimingInputToOutputUpdate,
        micros() - jwplcTimingInputChangeUs);
    jwplcTimingPendingInputToOutputUpdate = false;
}

static void jwplcTimingObserveRemoteOutputs(uint8_t bits)
{
    if (!jwplcTimingRemoteQInitialized)
    {
        jwplcTimingLastRemoteQBits = bits;
        jwplcTimingRemoteQInitialized = true;
        return;
    }

    if (bits == jwplcTimingLastRemoteQBits)
    {
        return;
    }

    const uint32_t nowUs = micros();
    jwplcTimingLastRemoteQBits = bits;
    jwplcTimingRemoteQChangeUs = nowUs;
    jwplcTimingPendingRemoteQToFc15 = true;
    ++jwplcTimingRemoteQChanges;

    if (jwplcTimingPendingInputToRemoteQ)
    {
        jwplcTimingRecord(jwplcTimingInputToRemoteQ, nowUs - jwplcTimingInputChangeUs);
        jwplcTimingPendingInputToRemoteQ = false;
    }
}

static void jwplcTimingOnFc15Accepted()
{
    const uint32_t nowUs = micros();
    if (jwplcTimingLastFc15StartUs != 0)
    {
        jwplcTimingRecord(jwplcTimingFc15Cycle, nowUs - jwplcTimingLastFc15StartUs);
    }
    jwplcTimingLastFc15StartUs = nowUs;
    jwplcTimingFc15StartUs = nowUs;

    if (jwplcTimingPendingRemoteQToFc15)
    {
        jwplcTimingRecord(jwplcTimingRemoteQToFc15, nowUs - jwplcTimingRemoteQChangeUs);
        jwplcTimingPendingRemoteQToFc15 = false;
    }
}

static void jwplcTimingOnFc15Done(bool success)
{
    if (jwplcTimingFc15StartUs != 0)
    {
        jwplcTimingRecord(jwplcTimingFc15Rtt, micros() - jwplcTimingFc15StartUs);
        jwplcTimingFc15StartUs = 0;
    }

    if (success) ++jwplcTimingFc15Ok;
    else ++jwplcTimingFc15Fail;
}

static void jwplcTimingOnFc01Accepted()
{
    jwplcTimingFc01StartUs = micros();
}

static void jwplcTimingOnFc01Done(bool success)
{
    if (jwplcTimingFc01StartUs != 0)
    {
        jwplcTimingRecord(
            jwplcTimingFc01Rtt,
            micros() - jwplcTimingFc01StartUs);

        jwplcTimingFc01StartUs = 0;
    }

    if (success) ++jwplcTimingFc01Ok;
    else ++jwplcTimingFc01Fail;
}

static void jwplcTimingOnFc02Accepted()
{
    const uint32_t nowUs = micros();
    if (jwplcTimingLastFc02StartUs != 0)
    {
        jwplcTimingRecord(jwplcTimingFc02PollPeriod, nowUs - jwplcTimingLastFc02StartUs);
    }
    jwplcTimingLastFc02StartUs = nowUs;
    jwplcTimingFc02StartUs = nowUs;
}

static void jwplcTimingOnFc02Done(bool success)
{
    if (jwplcTimingFc02StartUs != 0)
    {
        jwplcTimingRecord(jwplcTimingFc02Rtt, micros() - jwplcTimingFc02StartUs);
        jwplcTimingFc02StartUs = 0;
    }

    if (success) ++jwplcTimingFc02Ok;
    else ++jwplcTimingFc02Fail;
}

static void jwplcTimingMaybePrint()
{
    const uint32_t nowMs = millis();
    if ((uint32_t)(nowMs - jwplcTimingLastPrintMs) < 2000U)
    {
        return;
    }
    jwplcTimingLastPrintMs = nowMs;

    Serial.printf(
        "[RTU-TIMING] scan_us=%lu/%lu/%lu(n=%lu) service_gap_us=%lu/%lu/%lu(n=%lu) fc02_poll_us=%lu/%lu/%lu(n=%lu)\r\n",
        (unsigned long)jwplcTimingScanPeriod.lastUs,
        (unsigned long)jwplcTimingAverage(jwplcTimingScanPeriod),
        (unsigned long)jwplcTimingScanPeriod.maxUs,
        (unsigned long)jwplcTimingScanPeriod.count,
        (unsigned long)jwplcTimingServiceGap.lastUs,
        (unsigned long)jwplcTimingAverage(jwplcTimingServiceGap),
        (unsigned long)jwplcTimingServiceGap.maxUs,
        (unsigned long)jwplcTimingServiceGap.count,
        (unsigned long)jwplcTimingFc02PollPeriod.lastUs,
        (unsigned long)jwplcTimingAverage(jwplcTimingFc02PollPeriod),
        (unsigned long)jwplcTimingFc02PollPeriod.maxUs,
        (unsigned long)jwplcTimingFc02PollPeriod.count);

    Serial.printf(
        "[RTU-TIMING] fc02_rtt_us=%lu/%lu/%lu in2out_us=%lu/%lu/%lu in2q_us=%lu/%lu/%lu q2fc15_us=%lu/%lu/%lu fc15_rtt_us=%lu/%lu/%lu fc15_cycle_us=%lu/%lu/%lu changes_in=%lu changes_q=%lu ok/fail_fc02=%lu/%lu ok/fail_fc15=%lu/%lu\r\n",
        (unsigned long)jwplcTimingFc02Rtt.lastUs,
        (unsigned long)jwplcTimingAverage(jwplcTimingFc02Rtt),
        (unsigned long)jwplcTimingFc02Rtt.maxUs,
        (unsigned long)jwplcTimingInputToOutputUpdate.lastUs,
        (unsigned long)jwplcTimingAverage(jwplcTimingInputToOutputUpdate),
        (unsigned long)jwplcTimingInputToOutputUpdate.maxUs,
        (unsigned long)jwplcTimingInputToRemoteQ.lastUs,
        (unsigned long)jwplcTimingAverage(jwplcTimingInputToRemoteQ),
        (unsigned long)jwplcTimingInputToRemoteQ.maxUs,
        (unsigned long)jwplcTimingRemoteQToFc15.lastUs,
        (unsigned long)jwplcTimingAverage(jwplcTimingRemoteQToFc15),
        (unsigned long)jwplcTimingRemoteQToFc15.maxUs,
        (unsigned long)jwplcTimingFc15Rtt.lastUs,
        (unsigned long)jwplcTimingAverage(jwplcTimingFc15Rtt),
        (unsigned long)jwplcTimingFc15Rtt.maxUs,
        (unsigned long)jwplcTimingFc15Cycle.lastUs,
        (unsigned long)jwplcTimingAverage(jwplcTimingFc15Cycle),
        (unsigned long)jwplcTimingFc15Cycle.maxUs,
        (unsigned long)jwplcTimingInputChanges,
        (unsigned long)jwplcTimingRemoteQChanges,
        (unsigned long)jwplcTimingFc02Ok,
        (unsigned long)jwplcTimingFc02Fail,
        (unsigned long)jwplcTimingFc15Ok,
        (unsigned long)jwplcTimingFc15Fail);

    Serial.printf(
        "[RTU-FEEDBACK] fc01_rtt_us=%lu/%lu/%lu ok/fail=%lu/%lu slots=%u\r\n",
        (unsigned long)jwplcTimingFc01Rtt.lastUs,
        (unsigned long)jwplcTimingAverage(jwplcTimingFc01Rtt),
        (unsigned long)jwplcTimingFc01Rtt.maxUs,
        (unsigned long)jwplcTimingFc01Ok,
        (unsigned long)jwplcTimingFc01Fail,
        (unsigned int)jwplcRemoteSlotCount);

    for (uint8_t i = 0; i < jwplcRemoteSlotCount; ++i)
    {
        const JWPLCRemoteSlot &remote = jwplcRemoteSlots[i];
        Serial.printf(
            "[RTU-SLOT] slot=%u id=%u online=%u fails=%u valid=%u requested=0x%02X feedback=0x%02X mismatch=0x%02X mismatch_count=%lu\r\n",
            (unsigned int)remote.slot,
            (unsigned int)remote.slaveId,
            remote.online ? 1U : 0U,
            (unsigned int)remote.consecutiveFailures,
            remote.feedbackValid ? 1U : 0U,
            (unsigned int)remote.outputBits,
            (unsigned int)remote.feedbackBits,
            (unsigned int)remote.feedbackMismatchBits,
            (unsigned long)remote.feedbackMismatchCount);
    }
}
#else
static inline void jwplcTimingInit() {}
static inline void jwplcTimingOnScanStart() {}
static inline void jwplcTimingOnService() {}
static inline void jwplcTimingObserveRemoteInputs(uint8_t) {}
static inline void jwplcTimingOnOutputUpdate() {}
static inline void jwplcTimingObserveRemoteOutputs(uint8_t) {}
static inline void jwplcTimingOnFc15Accepted() {}
static inline void jwplcTimingOnFc15Done(bool) {}
static inline void jwplcTimingOnFc01Accepted() {}
static inline void jwplcTimingOnFc01Done(bool) {}
static inline void jwplcTimingOnFc02Accepted() {}
static inline void jwplcTimingOnFc02Done(bool) {}
static inline void jwplcTimingMaybePrint() {}
#endif

static inline bool jwplcValidPin(uint16_t pin)
{
    // OpenPLC suele usar -1 o 99 en otros targets para pines no usados.
    // En uint16_t, -1 se convierte en 0xFFFF.
    return pin != 0xFFFF && pin != 99;
}

static bool jwplcParseIecBitAddress(
    const char *address,
    char direction,
    uint16_t &byteIndex,
    uint8_t &bitIndex)
{
    if (address == NULL ||
        address[0] != '%' ||
        address[1] != direction ||
        address[2] != 'X')
    {
        return false;
    }

    char *end = NULL;
    const unsigned long parsedByte = strtoul(address + 3, &end, 10);

    if (end == address + 3 || end == NULL || *end != '.' || parsedByte > 0xFFFFUL)
    {
        return false;
    }

    char *bitEnd = NULL;
    const unsigned long parsedBit = strtoul(end + 1, &bitEnd, 10);

    if (bitEnd == end + 1 || bitEnd == NULL || *bitEnd != '\0' || parsedBit > 7UL)
    {
        return false;
    }

    byteIndex = (uint16_t)parsedByte;
    bitIndex = (uint8_t)parsedBit;
    return true;
}

static int8_t jwplcParseRemoteChannelIndex(const char *channelName, char direction)
{
    if (channelName == NULL || channelName[0] != direction)
    {
        return -1;
    }

    const char *separator = strrchr(channelName, '_');
    if (separator == NULL || separator[1] == '\0')
    {
        return -1;
    }

    char *end = NULL;
    const unsigned long index = strtoul(separator + 1, &end, 10);

    if (end == separator + 1 || end == NULL || *end != '\0' || index >= JWPLC_REMOTE_CHANNELS)
    {
        return -1;
    }

    return (int8_t)index;
}

static bool jwplcBuildRemoteMappingForSlot(JWPLCRemoteSlot &remote)
{
#if defined(VPP_IO_MAPPING_ENTRIES_COUNT) && (VPP_IO_MAPPING_ENTRIES_COUNT > 0)
    memset(remote.inputMap, 0, sizeof(remote.inputMap));
    memset(remote.outputMap, 0, sizeof(remote.outputMap));

    uint8_t inputCount = 0;
    uint8_t outputCount = 0;

    for (size_t i = 0; i < sizeof(jwplcVppIoEntries) / sizeof(jwplcVppIoEntries[0]); ++i)
    {
        const JWPLCVppIoEntry &entry = jwplcVppIoEntries[i];
        if (entry.slot != remote.slot)
        {
            continue;
        }

        const int8_t inputIndex = jwplcParseRemoteChannelIndex(entry.channelName, 'I');
        if (inputIndex >= 0)
        {
            uint16_t byteIndex = 0;
            uint8_t bitIndex = 0;
            if (jwplcParseIecBitAddress(entry.iecAddress, 'I', byteIndex, bitIndex))
            {
                JWPLCIecBitAddress &mapping = remote.inputMap[(uint8_t)inputIndex];
                if (!mapping.valid)
                {
                    ++inputCount;
                }
                mapping.valid = true;
                mapping.byteIndex = byteIndex;
                mapping.bitIndex = bitIndex;
            }
            continue;
        }

        const int8_t outputIndex = jwplcParseRemoteChannelIndex(entry.channelName, 'Q');
        if (outputIndex >= 0)
        {
            uint16_t byteIndex = 0;
            uint8_t bitIndex = 0;
            if (jwplcParseIecBitAddress(entry.iecAddress, 'Q', byteIndex, bitIndex))
            {
                JWPLCIecBitAddress &mapping = remote.outputMap[(uint8_t)outputIndex];
                if (!mapping.valid)
                {
                    ++outputCount;
                }
                mapping.valid = true;
                mapping.byteIndex = byteIndex;
                mapping.bitIndex = bitIndex;
            }
        }
    }

    return inputCount == JWPLC_REMOTE_CHANNELS &&
           outputCount == JWPLC_REMOTE_CHANNELS;
#else
    (void)remote;
    return false;
#endif
}

static bool jwplcSlaveIdInUse(uint8_t slaveId)
{
    for (uint8_t i = 0; i < jwplcRemoteSlotCount; ++i)
    {
        if (jwplcRemoteSlots[i].slaveId == slaveId)
        {
            return true;
        }
    }
    return false;
}

// Carga todos los slots Remote I/O validos del Backplane, en orden de slot.
// Un slot se descarta si:
//   - su Slave ID esta fuera de 1..247 o repite el de un slot anterior;
//   - el allocator no dejo sus 8 DI + 8 DO resolubles a %IX/%QX.
// El Editor valida ambos casos antes de compilar; esta es la defensa final.
static bool jwplcLoadRemoteSlots()
{
    jwplcRemoteSlotCount = 0;

#if defined(VPP_MODULE_CONFIG_ENTRIES_COUNT) && (VPP_MODULE_CONFIG_ENTRIES_COUNT > 0)
    for (size_t i = 0;
         i < sizeof(jwplcVppModuleConfigEntries) / sizeof(jwplcVppModuleConfigEntries[0]) &&
         jwplcRemoteSlotCount < JWPLC_REMOTE_MAX_SLOTS;
         ++i)
    {
        const JWPLCVppModuleConfigEntry &entry = jwplcVppModuleConfigEntries[i];
        if (entry.byteCount < 1)
        {
            continue;
        }

        // A21 S1: los bytes de otro tipo de módulo (p. ej. modbus-rtu-*) no son un Remote I/O.
        const char *moduleId = jwplcSlotModuleId(entry.slot);
        if (moduleId != NULL && strcmp(moduleId, "jwplc-basic-remote-io") != 0)
        {
            continue;
        }

        const uint8_t slaveId = entry.bytes[0];
        if (slaveId == 0 || slaveId > 247 || jwplcSlaveIdInUse(slaveId))
        {
            continue;
        }

        JWPLCRemoteSlot &remote = jwplcRemoteSlots[jwplcRemoteSlotCount];
        memset(&remote, 0, sizeof(remote));
        remote.slot = entry.slot;
        remote.slaveId = slaveId;

        if (!jwplcBuildRemoteMappingForSlot(remote))
        {
            continue;
        }

        // Arranque optimista: el primer ciclo escribe salidas y lee entradas.
        // Si el modulo no responde, pasa a fuera de linea tras
        // JWPLC_REMOTE_OFFLINE_FAILURES intentos.
        remote.online = true;
        ++jwplcRemoteSlotCount;
    }
#endif

    return jwplcRemoteSlotCount > 0;
}

// ---------------------------------------------------------------------------
// A21 S1-S2: equipos Modbus RTU de otra marca en el Backplane (módulos modbus-rtu-*).
//
// Un slot = un bloque: una función sobre un rango de registros o bits de un
// equipo, repetida cada `periodMs`. Bytes de configuración (pantallas
// screens/modbus-rtu-*.json): 0 Slave ID, 1 función, 2-3 dirección inicial
// (big endian), 4 cantidad, 5-6 período en ms (big endian), 7 opción:
//   lectura:   0 mantener / 1 poner en 0 al perder comunicación;
//   escritura: 0 al cambiar y cada período / 1 cada período.
//
// Comparten el bus con el Remote I/O: jwplcServiceRemoteRtu() intercala como
// máximo una transacción genérica vencida al empezar cada slot Remote I/O.
// FC06/FC05 escriben un punto por pedido: el ciclo del bloque recorre sus
// puntos en transacciones seguidas sobre una foto de %QW/%QX tomada al empezar.
// COM_OK (%IX) vale 1 mientras el equipo responde y cae tras
// JWPLC_REMOTE_OFFLINE_FAILURES fallos seguidos; fuera de línea se reintenta
// como mucho una vez por JWPLC_REMOTE_OFFLINE_PROBE_INTERVAL_MS.
// ---------------------------------------------------------------------------
enum JWPLCGenericKind : uint8_t
{
    JWPLC_GENERIC_READ_REGISTERS = 0,
    JWPLC_GENERIC_WRITE_REGISTERS,
    JWPLC_GENERIC_READ_BITS,
    JWPLC_GENERIC_WRITE_COILS
};

static constexpr uint8_t JWPLC_GENERIC_MAX_BLOCKS = JWPLC_REMOTE_MAX_SLOTS;
static constexpr uint8_t JWPLC_GENERIC_MAX_POINTS = 8;
static constexpr uint8_t JWPLC_GENERIC_CONFIG_BYTES = 8;
static constexpr uint16_t JWPLC_GENERIC_MIN_PERIOD_MS = 50;

struct JWPLCGenericBlock
{
    uint8_t slot;
    uint8_t kind;
    uint8_t slaveId;
    uint8_t function;
    uint16_t startAddress;
    uint8_t count;
    uint8_t option;
    uint16_t periodMs;

    // REGn -> índice en int_input/int_output; BITn -> %IX/%QX. -1 / !valid = sin dirección.
    int16_t wordIndex[JWPLC_GENERIC_MAX_POINTS];
    JWPLCIecBitAddress bitMap[JWPLC_GENERIC_MAX_POINTS];
    JWPLCIecBitAddress comOk;

    // Lectura: destino de la transacción en vuelo; se aplica solo si tuvo éxito.
    // Escritura: foto de %QW/%QX del ciclo en curso.
    uint16_t registers[JWPLC_GENERIC_MAX_POINTS];
    uint8_t bits;

    // Escritura: último valor confirmado por el equipo (para «al cambiar»).
    uint16_t sentRegisters[JWPLC_GENERIC_MAX_POINTS];
    uint8_t sentBits;
    bool sentValid;

    // Ciclo en curso y punto siguiente (FC06/FC05).
    bool cycleActive;
    uint8_t cursor;

    bool online;
    bool started;
    uint8_t consecutiveFailures;
    uint32_t lastStartMs;
    uint8_t lastError;
    uint32_t okCount;
    uint32_t failCount;
    // A21 S3: tiempo de bus del ciclo en curso y del último (suma de sus transacciones).
    uint32_t cycleBusyUs;
    uint32_t lastCycleUs;
};

static JWPLCGenericBlock jwplcGenericBlocks[JWPLC_GENERIC_MAX_BLOCKS] = {};
static uint8_t jwplcGenericCount = 0;
static uint8_t jwplcGenericNext = 0;
static uint8_t jwplcGenericCurrent = 0;
static bool jwplcGenericBusy = false;
static uint32_t jwplcGenericTxStartUs = 0;

static inline bool jwplcGenericIsWrite(uint8_t kind)
{
    return kind == JWPLC_GENERIC_WRITE_REGISTERS || kind == JWPLC_GENERIC_WRITE_COILS;
}

static inline bool jwplcGenericIsBits(uint8_t kind)
{
    return kind == JWPLC_GENERIC_READ_BITS || kind == JWPLC_GENERIC_WRITE_COILS;
}

// FC06/FC05: un punto por pedido.
static inline bool jwplcGenericSinglePoint(const JWPLCGenericBlock &block)
{
    return block.function == 6 || block.function == 5;
}

static bool jwplcGenericKindFromModule(const char *moduleId, uint8_t &kind)
{
    if (moduleId == NULL)
    {
        return false;
    }
    if (strcmp(moduleId, "modbus-rtu-leer-registros") == 0)
    {
        kind = JWPLC_GENERIC_READ_REGISTERS;
        return true;
    }
    if (strcmp(moduleId, "modbus-rtu-escribir-registros") == 0)
    {
        kind = JWPLC_GENERIC_WRITE_REGISTERS;
        return true;
    }
    if (strcmp(moduleId, "modbus-rtu-leer-bits") == 0)
    {
        kind = JWPLC_GENERIC_READ_BITS;
        return true;
    }
    if (strcmp(moduleId, "modbus-rtu-escribir-bobinas") == 0)
    {
        kind = JWPLC_GENERIC_WRITE_COILS;
        return true;
    }
    return false;
}

static bool jwplcGenericFunctionValid(uint8_t kind, uint8_t function)
{
    switch (kind)
    {
    case JWPLC_GENERIC_READ_REGISTERS:
        return function == 3 || function == 4;
    case JWPLC_GENERIC_WRITE_REGISTERS:
        return function == 16 || function == 6;
    case JWPLC_GENERIC_READ_BITS:
        return function == 2 || function == 1;
    case JWPLC_GENERIC_WRITE_COILS:
        return function == 15 || function == 5;
    default:
        return false;
    }
}

static bool jwplcParseIecWordAddress(const char *address, char direction, uint16_t &index)
{
    if (address == NULL || address[0] != '%' || address[1] != direction || address[2] != 'W')
    {
        return false;
    }

    char *end = NULL;
    const unsigned long parsed = strtoul(address + 3, &end, 10);
    if (end == address + 3 || end == NULL || *end != '\0' || parsed > 0x7FFFUL)
    {
        return false;
    }

    index = (uint16_t)parsed;
    return true;
}

// Índice n de un canal "<prefix>n" (REG0..REG7, BIT0..BIT7), o -1.
static int8_t jwplcParseGenericChannelIndex(const char *channelName, const char *prefix)
{
    const size_t prefixLength = strlen(prefix);
    if (channelName == NULL || strncmp(channelName, prefix, prefixLength) != 0)
    {
        return -1;
    }

    const char *digits = channelName + prefixLength;
    char *end = NULL;
    const unsigned long index = strtoul(digits, &end, 10);
    if (end == digits || end == NULL || *end != '\0' || index >= JWPLC_GENERIC_MAX_POINTS)
    {
        return -1;
    }
    return (int8_t)index;
}

// Cantidad de %IW (false) o %QW (true) que declaró el editor.
static int jwplcGenericWordLimit(bool output)
{
    if (output)
    {
#if defined(MAX_ANALOG_OUTPUT)
        return MAX_ANALOG_OUTPUT;
#else
        return 0;
#endif
    }
#if defined(MAX_ANALOG_INPUT)
    return MAX_ANALOG_INPUT;
#else
    return 0;
#endif
}

// Bytes de %IX (false) o %QX (true) que declaró el editor.
static int jwplcGenericBitByteLimit(bool output)
{
    if (output)
    {
#if defined(MAX_DIGITAL_OUTPUT)
        return MAX_DIGITAL_OUTPUT / 8;
#else
        return 0;
#endif
    }
#if defined(MAX_DIGITAL_INPUT)
    return MAX_DIGITAL_INPUT / 8;
#else
    return 0;
#endif
}

// Resuelve los canales del bloque desde el mapa de E/S del editor: REGn -> %IW/%QW,
// BITn -> %IX/%QX y COM_OK -> %IX. Solo vale si cada uno de los `count` puntos
// tiene dirección y hay COM_OK.
static bool jwplcBuildGenericMapping(JWPLCGenericBlock &block)
{
    for (uint8_t i = 0; i < JWPLC_GENERIC_MAX_POINTS; ++i)
    {
        block.wordIndex[i] = -1;
    }
    memset(block.bitMap, 0, sizeof(block.bitMap));
    memset(&block.comOk, 0, sizeof(block.comOk));

#if defined(VPP_IO_MAPPING_ENTRIES_COUNT) && (VPP_IO_MAPPING_ENTRIES_COUNT > 0)
    const bool output = jwplcGenericIsWrite(block.kind);
    const bool bits = jwplcGenericIsBits(block.kind);
    const char direction = output ? 'Q' : 'I';
    uint8_t mapped = 0;

    for (size_t i = 0; i < sizeof(jwplcVppIoEntries) / sizeof(jwplcVppIoEntries[0]); ++i)
    {
        const JWPLCVppIoEntry &entry = jwplcVppIoEntries[i];
        if (entry.slot != block.slot)
        {
            continue;
        }

        uint16_t byteIndex = 0;
        uint8_t bitIndex = 0;

        if (entry.channelName != NULL && strcmp(entry.channelName, "COM_OK") == 0)
        {
            if (jwplcParseIecBitAddress(entry.iecAddress, 'I', byteIndex, bitIndex) &&
                byteIndex < jwplcGenericBitByteLimit(false))
            {
                block.comOk.valid = true;
                block.comOk.byteIndex = byteIndex;
                block.comOk.bitIndex = bitIndex;
            }
            continue;
        }

        const int8_t point = jwplcParseGenericChannelIndex(entry.channelName, bits ? "BIT" : "REG");
        if (point < 0 || point >= block.count)
        {
            continue;
        }

        if (bits)
        {
            if (!jwplcParseIecBitAddress(entry.iecAddress, direction, byteIndex, bitIndex) ||
                byteIndex >= jwplcGenericBitByteLimit(output))
            {
                continue;
            }
            if (!block.bitMap[point].valid)
            {
                ++mapped;
            }
            block.bitMap[point].valid = true;
            block.bitMap[point].byteIndex = byteIndex;
            block.bitMap[point].bitIndex = bitIndex;
        }
        else
        {
            uint16_t wordIndex = 0;
            if (!jwplcParseIecWordAddress(entry.iecAddress, direction, wordIndex) ||
                (int)wordIndex >= jwplcGenericWordLimit(output))
            {
                continue;
            }
            if (block.wordIndex[point] < 0)
            {
                ++mapped;
            }
            block.wordIndex[point] = (int16_t)wordIndex;
        }
    }

    return mapped == block.count && block.comOk.valid;
#else
    return false;
#endif
}

static void jwplcGenericSetComOk(const JWPLCGenericBlock &block, bool value)
{
    const JWPLCIecBitAddress &bit = block.comOk;
    if (bit.valid && bool_input[bit.byteIndex][bit.bitIndex] != NULL)
    {
        *bool_input[bit.byteIndex][bit.bitIndex] = value;
    }
}

static void jwplcGenericApplyRegisters(const JWPLCGenericBlock &block, bool zero)
{
#if defined(MAX_ANALOG_INPUT) && (MAX_ANALOG_INPUT > 0)
    for (uint8_t i = 0; i < block.count; ++i)
    {
        const int16_t index = block.wordIndex[i];
        if (index < 0 || index >= MAX_ANALOG_INPUT || int_input[index] == NULL)
        {
            continue;
        }
        *int_input[index] = zero ? 0 : block.registers[i];
    }
#else
    (void)block;
    (void)zero;
#endif
}

static void jwplcGenericApplyBits(const JWPLCGenericBlock &block, uint8_t bits)
{
    for (uint8_t i = 0; i < block.count; ++i)
    {
        const JWPLCIecBitAddress &mapping = block.bitMap[i];
        if (!mapping.valid || bool_input[mapping.byteIndex][mapping.bitIndex] == NULL)
        {
            continue;
        }
        *bool_input[mapping.byteIndex][mapping.bitIndex] = (bits & (uint8_t)(1U << i)) != 0;
    }
}

static uint16_t jwplcGenericOutputWord(int16_t index)
{
#if defined(MAX_ANALOG_OUTPUT) && (MAX_ANALOG_OUTPUT > 0)
    if (index >= 0 && index < MAX_ANALOG_OUTPUT && int_output[index] != NULL)
    {
        return *int_output[index];
    }
#else
    (void)index;
#endif
    return 0;
}

static uint8_t jwplcGenericOutputBits(const JWPLCGenericBlock &block)
{
    uint8_t packed = 0;
    for (uint8_t i = 0; i < block.count; ++i)
    {
        const JWPLCIecBitAddress &mapping = block.bitMap[i];
        if (mapping.valid && bool_output[mapping.byteIndex][mapping.bitIndex] != NULL &&
            *bool_output[mapping.byteIndex][mapping.bitIndex])
        {
            packed |= (uint8_t)(1U << i);
        }
    }
    return packed;
}

// Foto de %QW/%QX al empezar un ciclo de escritura.
static void jwplcGenericSnapshotOutputs(JWPLCGenericBlock &block)
{
    if (block.kind == JWPLC_GENERIC_WRITE_REGISTERS)
    {
        for (uint8_t i = 0; i < block.count; ++i)
        {
            block.registers[i] = jwplcGenericOutputWord(block.wordIndex[i]);
        }
    }
    else if (block.kind == JWPLC_GENERIC_WRITE_COILS)
    {
        block.bits = jwplcGenericOutputBits(block);
    }
}

// El programa cambió alguna salida del bloque desde la última escritura confirmada.
static bool jwplcGenericOutputsChanged(const JWPLCGenericBlock &block)
{
    if (block.kind == JWPLC_GENERIC_WRITE_REGISTERS)
    {
        for (uint8_t i = 0; i < block.count; ++i)
        {
            if (jwplcGenericOutputWord(block.wordIndex[i]) != block.sentRegisters[i])
            {
                return true;
            }
        }
        return false;
    }
    if (block.kind == JWPLC_GENERIC_WRITE_COILS)
    {
        return jwplcGenericOutputBits(block) != block.sentBits;
    }
    return false;
}

// Carga los bloques válidos, en orden de slot. Se descarta un bloque con
// función o rango inválidos, sin dirección para sus canales, o cuyo Slave ID
// ya usa un Remote I/O (D9: el editor no lo detecta; su COM_OK queda en 0).
// Llamar después de jwplcLoadRemoteSlots().
static bool jwplcLoadGenericBlocks()
{
    jwplcGenericCount = 0;

#if defined(VPP_MODULE_CONFIG_ENTRIES_COUNT) && (VPP_MODULE_CONFIG_ENTRIES_COUNT > 0)
    for (size_t i = 0;
         i < sizeof(jwplcVppModuleConfigEntries) / sizeof(jwplcVppModuleConfigEntries[0]) &&
         jwplcGenericCount < JWPLC_GENERIC_MAX_BLOCKS;
         ++i)
    {
        const JWPLCVppModuleConfigEntry &entry = jwplcVppModuleConfigEntries[i];
        uint8_t kind = 0;
        if (!jwplcGenericKindFromModule(jwplcSlotModuleId(entry.slot), kind) ||
            entry.byteCount < JWPLC_GENERIC_CONFIG_BYTES)
        {
            continue;
        }

        const uint8_t *bytes = entry.bytes;
        JWPLCGenericBlock &block = jwplcGenericBlocks[jwplcGenericCount];
        memset(&block, 0, sizeof(block));
        block.slot = entry.slot;
        block.kind = kind;
        block.slaveId = bytes[0];
        block.function = bytes[1];
        block.startAddress = (uint16_t)(((uint16_t)bytes[2] << 8) | bytes[3]);
        block.count = bytes[4];
        block.periodMs = (uint16_t)(((uint16_t)bytes[5] << 8) | bytes[6]);
        block.option = bytes[7];

        if (block.slaveId == 0 || block.slaveId > 247 || jwplcSlaveIdInUse(block.slaveId) ||
            !jwplcGenericFunctionValid(kind, block.function) ||
            block.count == 0 || block.count > JWPLC_GENERIC_MAX_POINTS ||
            (uint32_t)block.startAddress + block.count > 65536UL ||
            block.periodMs < JWPLC_GENERIC_MIN_PERIOD_MS)
        {
            continue;
        }

        if (!jwplcBuildGenericMapping(block))
        {
            continue;
        }

        jwplcGenericSetComOk(block, false);
        ++jwplcGenericCount;
    }
#endif

    return jwplcGenericCount > 0;
}

// Fuera de línea se sondea como mucho una vez por JWPLC_REMOTE_OFFLINE_PROBE_INTERVAL_MS.
static uint32_t jwplcGenericPeriodMs(const JWPLCGenericBlock &block)
{
    uint32_t periodMs = block.periodMs;
    if (!block.online && periodMs < JWPLC_REMOTE_OFFLINE_PROBE_INTERVAL_MS)
    {
        periodMs = JWPLC_REMOTE_OFFLINE_PROBE_INTERVAL_MS;
    }
    return periodMs;
}

static bool jwplcGenericDue(const JWPLCGenericBlock &block, uint32_t nowMs)
{
    if (!block.started || block.cycleActive)
    {
        return true;
    }

    const uint32_t periodMs = jwplcGenericPeriodMs(block);
    if ((uint32_t)(nowMs - block.lastStartMs) >= periodMs)
    {
        return true;
    }

    // «Al cambiar»: solo con el equipo en línea, así un equipo caído no se reintenta en cada scan.
    return jwplcGenericIsWrite(block.kind) && block.option == 0 && block.online &&
           block.sentValid && jwplcGenericOutputsChanged(block);
}

static bool jwplcGenericRequest(JWPLCGenericBlock &block)
{
    const uint8_t point = block.cursor;

    switch (block.kind)
    {
    case JWPLC_GENERIC_READ_REGISTERS:
        return (block.function == 4)
                   ? JWPLC_ModbusRTU.readInputRegisters(block.slaveId, block.startAddress, block.count,
                                                        block.registers, JWPLC_MODBUS_TIMEOUT_MS)
                   : JWPLC_ModbusRTU.readHoldingRegisters(block.slaveId, block.startAddress, block.count,
                                                          block.registers, JWPLC_MODBUS_TIMEOUT_MS);

    case JWPLC_GENERIC_WRITE_REGISTERS:
        return (block.function == 6)
                   ? JWPLC_ModbusRTU.writeSingleRegister(block.slaveId, (uint16_t)(block.startAddress + point),
                                                         block.registers[point], JWPLC_MODBUS_TIMEOUT_MS)
                   : JWPLC_ModbusRTU.writeMultipleRegisters(block.slaveId, block.startAddress, block.count,
                                                            block.registers, JWPLC_MODBUS_TIMEOUT_MS);

    case JWPLC_GENERIC_READ_BITS:
        block.bits = 0;
        return (block.function == 1)
                   ? JWPLC_ModbusRTU.readCoils(block.slaveId, block.startAddress, block.count, &block.bits,
                                               JWPLC_MODBUS_TIMEOUT_MS)
                   : JWPLC_ModbusRTU.readDiscreteInputs(block.slaveId, block.startAddress, block.count,
                                                        &block.bits, JWPLC_MODBUS_TIMEOUT_MS);

    case JWPLC_GENERIC_WRITE_COILS:
        return (block.function == 5)
                   ? JWPLC_ModbusRTU.writeSingleCoil(block.slaveId, (uint16_t)(block.startAddress + point),
                                                     (block.bits & (uint8_t)(1U << point)) != 0,
                                                     JWPLC_MODBUS_TIMEOUT_MS)
                   : JWPLC_ModbusRTU.writeMultipleCoils(block.slaveId, block.startAddress, block.count,
                                                        &block.bits, JWPLC_MODBUS_TIMEOUT_MS);

    default:
        return false;
    }
}

// Inicia la transacción del siguiente bloque vencido (round-robin). Devuelve
// true si el motor la aceptó; el resultado lo procesa jwplcGenericFinish().
static bool jwplcGenericStartNext()
{
    const uint32_t nowMs = millis();

    for (uint8_t step = 0; step < jwplcGenericCount; ++step)
    {
        const uint8_t index = (uint8_t)((jwplcGenericNext + step) % jwplcGenericCount);
        JWPLCGenericBlock &block = jwplcGenericBlocks[index];
        if (!jwplcGenericDue(block, nowMs))
        {
            continue;
        }

        if (!block.cycleActive)
        {
            jwplcGenericSnapshotOutputs(block);
            // A21 S3: un inicio por período cumplido cuenta desde el vencimiento, no desde la hora real
            // (esperar el turno del Remote I/O no acumula atraso); uno «al cambiar» o muy atrasado, desde ahora.
            const uint32_t periodMs = jwplcGenericPeriodMs(block);
            const uint32_t sinceMs = (uint32_t)(nowMs - block.lastStartMs);
            if (block.started && sinceMs >= periodMs && sinceMs < 2U * periodMs)
            {
                block.lastStartMs += periodMs;
            }
            else
            {
                block.lastStartMs = nowMs;
            }
            block.cursor = 0;
            block.cycleActive = true;
            block.started = true;
            block.cycleBusyUs = 0;
        }

        // Motor ocupado: el ciclo sigue pendiente y se reintenta en el próximo servicio.
        if (!jwplcGenericRequest(block))
        {
            return false;
        }

        jwplcGenericCurrent = index;
        jwplcGenericNext = (uint8_t)((index + 1) % jwplcGenericCount);
        jwplcGenericBusy = true;
        jwplcGenericTxStartUs = micros();
        return true;
    }

    return false;
}

static void jwplcGenericFinish()
{
    JWPLCGenericBlock &block = jwplcGenericBlocks[jwplcGenericCurrent];
    const bool succeeded = JWPLC_ModbusRTU.masterSucceeded();
    block.lastError = (uint8_t)JWPLC_ModbusRTU.masterResult();
    JWPLC_ModbusRTU.clearMasterResult();
    jwplcGenericBusy = false;
    block.cycleBusyUs += (uint32_t)(micros() - jwplcGenericTxStartUs);

    if (succeeded)
    {
        ++block.okCount;
        block.consecutiveFailures = 0;
        block.online = true;
        jwplcGenericSetComOk(block, true);

        switch (block.kind)
        {
        case JWPLC_GENERIC_READ_REGISTERS:
            jwplcGenericApplyRegisters(block, false);
            break;
        case JWPLC_GENERIC_READ_BITS:
            jwplcGenericApplyBits(block, block.bits);
            break;
        default:
            // Escritura: FC06/FC05 siguen con el punto siguiente del mismo ciclo.
            if (jwplcGenericSinglePoint(block) && block.cursor + 1 < block.count)
            {
                ++block.cursor;
                return;
            }
            memcpy(block.sentRegisters, block.registers, sizeof(block.sentRegisters));
            block.sentBits = block.bits;
            block.sentValid = true;
            break;
        }

        block.cycleActive = false;
        block.lastCycleUs = block.cycleBusyUs;
        return;
    }

    // Un fallo corta el ciclo: el siguiente arranca con una foto nueva.
    block.cycleActive = false;
    block.lastCycleUs = block.cycleBusyUs;
    ++block.failCount;
    if (block.consecutiveFailures < 0xFF)
    {
        ++block.consecutiveFailures;
    }

    if (block.online && block.consecutiveFailures >= JWPLC_REMOTE_OFFLINE_FAILURES)
    {
        block.online = false;
        block.sentValid = false;
        jwplcGenericSetComOk(block, false);
        if (block.option == 1 && block.kind == JWPLC_GENERIC_READ_REGISTERS)
        {
            jwplcGenericApplyRegisters(block, true);
        }
        else if (block.option == 1 && block.kind == JWPLC_GENERIC_READ_BITS)
        {
            jwplcGenericApplyBits(block, 0);
        }
    }
}

static void jwplcApplyRemoteInputs(JWPLCRemoteSlot &remote, uint8_t bits)
{
    remote.appliedInputs = bits;

    for (uint8_t i = 0; i < JWPLC_REMOTE_CHANNELS; ++i)
    {
        const JWPLCIecBitAddress &mapping = remote.inputMap[i];
        if (!mapping.valid || bool_input[mapping.byteIndex][mapping.bitIndex] == NULL)
        {
            continue;
        }

        *bool_input[mapping.byteIndex][mapping.bitIndex] =
            (bits & (uint8_t)(1U << i)) != 0;
    }
}

static uint8_t jwplcPackRemoteOutputs(const JWPLCRemoteSlot &remote)
{
    uint8_t packed = 0;

    for (uint8_t i = 0; i < JWPLC_REMOTE_CHANNELS; ++i)
    {
        const JWPLCIecBitAddress &mapping = remote.outputMap[i];
        if (!mapping.valid || bool_output[mapping.byteIndex][mapping.bitIndex] == NULL)
        {
            continue;
        }

        if (*bool_output[mapping.byteIndex][mapping.bitIndex])
        {
            packed |= (uint8_t)(1U << i);
        }
    }

    return packed;
}

static void jwplcUpdateRemoteFeedback(JWPLCRemoteSlot &remote, bool valid)
{
    remote.feedbackValid = valid;

    if (!valid)
    {
        // Si FC01 fallo, el ultimo bitmap no debe presentarse como una
        // comparacion nueva y valida.
        remote.feedbackMismatchBits = 0;
        return;
    }

    // Comparar contra el snapshot que realmente fue enviado mediante FC15.
    // No leer bool_output nuevamente: puede corresponder ya al siguiente scan.
    remote.feedbackMismatchBits =
        (uint8_t)(remote.feedbackBits ^ remote.outputBits);

    if (remote.feedbackMismatchBits != 0)
    {
        ++remote.feedbackMismatchCount;
    }
}

// Registra el resultado de una transaccion del slot actual.
static void jwplcRecordRemoteResult(JWPLCRemoteSlot &remote, bool success)
{
    if (success)
    {
        remote.consecutiveFailures = 0;
        remote.online = true;
        return;
    }

    if (remote.consecutiveFailures < 0xFF)
    {
        ++remote.consecutiveFailures;
    }

    if (remote.online && remote.consecutiveFailures >= JWPLC_REMOTE_OFFLINE_FAILURES)
    {
        // Perdida de comunicacion: las entradas remotas pasan a estado
        // seguro (0) para que el programa no actue sobre valores congelados.
        remote.online = false;
        remote.feedbackValid = false;
        remote.feedbackMismatchBits = 0;
        jwplcApplyRemoteInputs(remote, 0);
        // Al volver, el modulo arranca sin marca: reenviar el estado actual.
        remote.inputForceOverlaySent = false;
    }
}

// Escritura FC06 de las entradas forzadas pendiente para este slot.
static bool jwplcRemoteInputForceWriteDue(const JWPLCRemoteSlot &remote)
{
    if (!remote.online)
        return false;

    const uint32_t elapsedMs = (uint32_t)(millis() - remote.lastInputForceWriteMs);

    if (!remote.inputForceOverlaySent)
    {
        // Primer envio, o el modulo no lo confirmo (p. ej. firmware anterior).
        return !remote.inputForceWriteAttempted ||
               elapsedMs >= JWPLC_REMOTE_INPUT_FORCE_REFRESH_MS;
    }

    if (remote.sentInputForceOverlay != remote.inputForceOverlay)
        return true;

    return remote.inputForceOverlay != 0 &&
           elapsedMs >= JWPLC_REMOTE_INPUT_FORCE_REFRESH_MS;
}

enum JWPLCRemoteRtuPhase : uint8_t
{
    JWPLC_REMOTE_WRITE_START = 0,
    JWPLC_REMOTE_WRITE_WAIT,
    JWPLC_REMOTE_FEEDBACK_START,
    JWPLC_REMOTE_FEEDBACK_WAIT,
    JWPLC_REMOTE_READ_START,
    JWPLC_REMOTE_READ_WAIT,
    // FC06 de entradas forzadas, solo cuando hace falta (ver HR 0).
    JWPLC_REMOTE_FORCE_START,
    JWPLC_REMOTE_FORCE_WAIT,
    // Todos los slots fuera de linea y aun no toca sondear: bus en reposo.
    JWPLC_REMOTE_IDLE
};

static JWPLCRemoteRtuPhase jwplcRemotePhase = JWPLC_REMOTE_WRITE_START;

static uint32_t jwplcLastOfflineProbeMs = 0;
static bool jwplcOfflineProbeStarted = false;

// A21 S1: el Remote I/O está al comienzo de un slot (o en reposo); ahí cabe una
// transacción genérica. jwplcGenericTurnUsed evita encadenar varias seguidas
// mientras haya slots Remote I/O esperando el bus.
static bool jwplcRemoteAtSlotStart = true;
static bool jwplcGenericTurnUsed = false;
// A21 U2: lo mismo para el pedido de un Remote Device RTU (maestro del firmware).
static bool jwplcExtTurnUsed = false;
// A21 U3: lo mismo para el pedido de un bloque JW_MB_READ / JW_MB_WRITE.
static bool jwplcJobTurnUsed = false;
// A21 S3: ciclo del slot Remote I/O en curso, para medir su duración.
static bool jwplcRemoteCycleOpen = false;
static uint32_t jwplcRemoteCycleStartUs = 0;

static void jwplcRemoteTransactionStarted()
{
    if (jwplcRemoteAtSlotStart)
    {
        jwplcRemoteCycleStartUs = micros();
        jwplcRemoteCycleOpen = true;
    }
    jwplcRemoteAtSlotStart = false;
    jwplcGenericTurnUsed = false;
    jwplcExtTurnUsed = false;
    jwplcJobTurnUsed = false;
}

// Pasa al siguiente slot en round-robin. Los slots en linea reciben su ciclo
// completo; un slot fuera de linea solo recibe un sondeo FC02 y como maximo
// uno por JWPLC_REMOTE_OFFLINE_PROBE_INTERVAL_MS en todo el bus, para que los
// modulos desconectados no retrasen las escrituras a los modulos sanos.
static void jwplcAdvanceRemoteSlot()
{
    if (jwplcRemoteCycleOpen)
    {
        jwplcRemoteSlots[jwplcRemoteCurrent].lastCycleUs = (uint32_t)(micros() - jwplcRemoteCycleStartUs);
        jwplcRemoteCycleOpen = false;
    }
    jwplcRemoteAtSlotStart = true;
    const uint32_t nowMs = millis();
    const bool probeDue =
        !jwplcOfflineProbeStarted ||
        (uint32_t)(nowMs - jwplcLastOfflineProbeMs) >= JWPLC_REMOTE_OFFLINE_PROBE_INTERVAL_MS;

    for (uint8_t step = 1; step <= jwplcRemoteSlotCount; ++step)
    {
        const uint8_t index = (uint8_t)((jwplcRemoteCurrent + step) % jwplcRemoteSlotCount);
        if (jwplcRemoteSlots[index].online)
        {
            jwplcRemoteCurrent = index;
            jwplcRemotePhase = JWPLC_REMOTE_WRITE_START;
            return;
        }

        if (probeDue)
        {
            jwplcRemoteCurrent = index;
            jwplcRemotePhase = JWPLC_REMOTE_READ_START;
            jwplcLastOfflineProbeMs = nowMs;
            jwplcOfflineProbeStarted = true;
            return;
        }
    }

    jwplcRemotePhase = JWPLC_REMOTE_IDLE;
}

// ---------------------------------------------------------------------------
// A21 U2: Remote Devices RTU (maestro Modbus del firmware) en el RS-485.
//
// El maestro del firmware (modbus_master.cpp) elige, parte y valida cada
// pedido y lo pasa al HAL por los ganchos hardwareMbRtu* (MB_MASTER_RTU_EXTERNAL).
// El HAL lo envía por JWPLC_ModbusRTU en su turno del bus, como un bloque
// genérico: un solo maestro en Serial2 junto al Remote I/O y los módulos.
// Velocidad y formato: los del Backplane si tiene módulos (deben coincidir con
// los del dispositivo); si no, los del dispositivo.
// ---------------------------------------------------------------------------
#if __has_include("modbus_master_types.h")
#include "modbus_master_types.h"
#define JWPLC_EXT_RTU 1
#else
#define JWPLC_EXT_RTU 0
#endif

#if JWPLC_EXT_RTU
static constexpr uint16_t JWPLC_EXT_MAX_REGS = 125;
static constexpr uint16_t JWPLC_EXT_MAX_BITS = 2000;
static constexpr uint8_t JWPLC_EXT_MAX_DEVICES = 16;
// Código de error propio (fuera de JWPLCModbusRTUError): formato del dispositivo
// distinto del Backplane. El indicador BUS lo muestra como «SER».
static constexpr uint8_t JWPLC_EXT_ERROR_LINE = 0xFE;

enum JWPLCExtState : uint8_t
{
    JWPLC_EXT_IDLE = 0,
    JWPLC_EXT_QUEUED,
    JWPLC_EXT_BUSY,
    JWPLC_EXT_DONE
};

struct JWPLCExtDevice
{
    uint8_t unit;
    bool online;
    uint8_t consecutiveFailures;
    uint8_t lastError;
    uint32_t lastUs;
};

static bool jwplcExtServed = false;
static bool jwplcExtLineMismatch = false;
static uint8_t jwplcExtState = JWPLC_EXT_IDLE;
static bool jwplcExtCancelled = false;
static bool jwplcExtOk = false;
static bool jwplcExtPreferFirst = false;
static uint8_t jwplcExtUnit = 0;
static uint8_t jwplcExtFc = 0;
static uint16_t jwplcExtAddress = 0;
static uint16_t jwplcExtQuantity = 0;
static uint16_t jwplcExtValue = 0;
static uint32_t jwplcExtTimeoutMs = 0;
static uint32_t jwplcExtTxStartUs = 0;
static uint16_t jwplcExtRegs[JWPLC_EXT_MAX_REGS] = {};
static uint8_t jwplcExtBits[(JWPLC_EXT_MAX_BITS + 7) / 8] = {};
static JWPLCExtDevice jwplcExtDevices[JWPLC_EXT_MAX_DEVICES] = {};
static uint8_t jwplcExtDeviceCount = 0;

static uint16_t jwplcExtGet16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static void jwplcExtPut16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFF);
}

static JWPLCExtDevice *jwplcExtDevice(uint8_t unit)
{
    for (uint8_t i = 0; i < jwplcExtDeviceCount; ++i)
    {
        if (jwplcExtDevices[i].unit == unit)
        {
            return &jwplcExtDevices[i];
        }
    }
    if (jwplcExtDeviceCount >= JWPLC_EXT_MAX_DEVICES)
    {
        return NULL;
    }
    JWPLCExtDevice &device = jwplcExtDevices[jwplcExtDeviceCount++];
    device = {};
    device.unit = unit;
    return &device;
}

// Formato del bus de un Remote Device en la constante SERIAL_* del core; 0 si no hay.
static uint32_t jwplcExtSerialConfig(const mb_master_bus_t &bus)
{
    const bool two = bus.stop_bits == 2;
    if (bus.data_bits == 8)
    {
        switch (bus.parity)
        {
        case MB_PARITY_N: return two ? (uint32_t)SERIAL_8N2 : (uint32_t)SERIAL_8N1;
        case MB_PARITY_E: return two ? (uint32_t)SERIAL_8E2 : (uint32_t)SERIAL_8E1;
        case MB_PARITY_O: return two ? (uint32_t)SERIAL_8O2 : (uint32_t)SERIAL_8O1;
        default: return 0;
        }
    }
    if (bus.data_bits == 7)
    {
        switch (bus.parity)
        {
        case MB_PARITY_N: return two ? (uint32_t)SERIAL_7N2 : (uint32_t)SERIAL_7N1;
        case MB_PARITY_E: return two ? (uint32_t)SERIAL_7E2 : (uint32_t)SERIAL_7E1;
        case MB_PARITY_O: return two ? (uint32_t)SERIAL_7O2 : (uint32_t)SERIAL_7O1;
        default: return 0;
        }
    }
    return 0;
}

// Inicia el pedido en espera. Devuelve true si el motor lo aceptó.
static bool jwplcExtStart()
{
    bool accepted = false;
    switch (jwplcExtFc)
    {
    case 1:
        memset(jwplcExtBits, 0, sizeof(jwplcExtBits));
        accepted = JWPLC_ModbusRTU.readCoils(jwplcExtUnit, jwplcExtAddress, jwplcExtQuantity, jwplcExtBits,
                                             jwplcExtTimeoutMs);
        break;
    case 2:
        memset(jwplcExtBits, 0, sizeof(jwplcExtBits));
        accepted = JWPLC_ModbusRTU.readDiscreteInputs(jwplcExtUnit, jwplcExtAddress, jwplcExtQuantity,
                                                      jwplcExtBits, jwplcExtTimeoutMs);
        break;
    case 3:
        accepted = JWPLC_ModbusRTU.readHoldingRegisters(jwplcExtUnit, jwplcExtAddress, jwplcExtQuantity,
                                                        jwplcExtRegs, jwplcExtTimeoutMs);
        break;
    case 4:
        accepted = JWPLC_ModbusRTU.readInputRegisters(jwplcExtUnit, jwplcExtAddress, jwplcExtQuantity,
                                                      jwplcExtRegs, jwplcExtTimeoutMs);
        break;
    case 5:
        accepted = JWPLC_ModbusRTU.writeSingleCoil(jwplcExtUnit, jwplcExtAddress, jwplcExtValue == 0xFF00,
                                                   jwplcExtTimeoutMs);
        break;
    case 6:
        accepted = JWPLC_ModbusRTU.writeSingleRegister(jwplcExtUnit, jwplcExtAddress, jwplcExtValue,
                                                       jwplcExtTimeoutMs);
        break;
    case 15:
        accepted = JWPLC_ModbusRTU.writeMultipleCoils(jwplcExtUnit, jwplcExtAddress, jwplcExtQuantity,
                                                      jwplcExtBits, jwplcExtTimeoutMs);
        break;
    case 16:
        accepted = JWPLC_ModbusRTU.writeMultipleRegisters(jwplcExtUnit, jwplcExtAddress, jwplcExtQuantity,
                                                          jwplcExtRegs, jwplcExtTimeoutMs);
        break;
    default:
        break;
    }
    if (!accepted)
    {
        return false;
    }
    jwplcExtState = JWPLC_EXT_BUSY;
    jwplcExtTxStartUs = micros();
    return true;
}

// Resultado del pedido en vuelo: estado del equipo y, si se canceló, se descarta.
static void jwplcExtFinish()
{
    const bool succeeded = JWPLC_ModbusRTU.masterSucceeded();
    const uint8_t error = (uint8_t)JWPLC_ModbusRTU.masterResult();
    JWPLC_ModbusRTU.clearMasterResult();

    JWPLCExtDevice *device = jwplcExtDevice(jwplcExtUnit);
    if (device != NULL)
    {
        device->lastUs = (uint32_t)(micros() - jwplcExtTxStartUs);
        device->lastError = error;
        if (succeeded)
        {
            device->online = true;
            device->consecutiveFailures = 0;
        }
        else
        {
            if (device->consecutiveFailures < 0xFF)
            {
                ++device->consecutiveFailures;
            }
            if (device->consecutiveFailures >= JWPLC_REMOTE_OFFLINE_FAILURES)
            {
                device->online = false;
            }
        }
    }

    if (jwplcExtCancelled)
    {
        jwplcExtCancelled = false;
        jwplcExtState = JWPLC_EXT_IDLE;
        return;
    }
    jwplcExtOk = succeeded;
    jwplcExtState = JWPLC_EXT_DONE;
}

static inline bool jwplcExtDeviceOffline(const JWPLCExtDevice &device)
{
    return !device.online && device.consecutiveFailures >= JWPLC_REMOTE_OFFLINE_FAILURES;
}
#endif

// ---------------------------------------------------------------------------
// A21 U3: pedidos de los bloques JW_MB_READ / JW_MB_WRITE (librería JW_Modbus).
//
// El bloque deja su pedido en una cola; el bus lo envía en su turno, como un
// bloque genérico, y el bloque recoge el resultado en un scan siguiente.
// Datos en palabras: registros tal cual; bits empaquetados (bit i en la
// palabra i/16, bit i%16), que en el ESP32 (little-endian) es el mismo orden
// de bytes de la trama. Estados: 0 OK, 1..12 JWPLCModbusRTUError, 128+ propios.
// ---------------------------------------------------------------------------
static constexpr uint8_t JWPLC_JOB_SLOTS = 8;
static constexpr uint16_t JWPLC_JOB_MAX_WORDS = 125;
static constexpr uint32_t JWPLC_JOB_EXPIRE_MS = 10000UL;
static constexpr uint16_t JWPLC_JOB_STATUS_PARAM = 128;
static constexpr uint16_t JWPLC_JOB_STATUS_NO_BUS = 129;
static constexpr uint16_t JWPLC_JOB_STATUS_LOST = 132;

enum JWPLCJobState : uint8_t
{
    JWPLC_JOB_FREE = 0,
    JWPLC_JOB_QUEUED,
    JWPLC_JOB_BUSY,
    JWPLC_JOB_DONE
};

struct JWPLCJob
{
    uint8_t state;
    uint8_t unit;
    uint8_t fc;
    uint8_t status;
    uint16_t generation;
    uint16_t address;
    uint16_t quantity;
    uint16_t timeoutMs;
    uint32_t doneMs;
    uint16_t data[JWPLC_JOB_MAX_WORDS];
};

static JWPLCJob jwplcJobs[JWPLC_JOB_SLOTS] = {};
static uint16_t jwplcJobGeneration = 0;
static uint8_t jwplcJobNext = 0;       // próximo a enviar (FIFO por turnos)
static int8_t jwplcJobInFlight = -1;  // pedido en el bus
static bool jwplcJobPreferFirst = false;

static inline uint16_t jwplcJobId(uint8_t index)
{
    return (uint16_t)((jwplcJobs[index].generation << 3) | index);
}

static JWPLCJob *jwplcJobFind(uint16_t id)
{
    const uint8_t index = (uint8_t)(id & 0x07);
    JWPLCJob &job = jwplcJobs[index];
    if (id == 0 || job.state == JWPLC_JOB_FREE || jwplcJobId(index) != id)
    {
        return NULL;
    }
    return &job;
}

static bool jwplcJobQuantityValid(uint8_t fc, uint16_t quantity)
{
    switch (fc)
    {
    case 1:
    case 2: return quantity >= 1 && quantity <= 2000;
    case 3:
    case 4: return quantity >= 1 && quantity <= 125;
    case 5:
    case 6: return quantity == 1;
    case 15: return quantity >= 1 && quantity <= 1968;
    case 16: return quantity >= 1 && quantity <= 123;
    default: return false;
    }
}

static bool jwplcJobPending()
{
    for (uint8_t i = 0; i < JWPLC_JOB_SLOTS; ++i)
    {
        if (jwplcJobs[i].state == JWPLC_JOB_QUEUED)
        {
            return true;
        }
    }
    return false;
}

// Inicia el siguiente pedido en cola, en orden circular. true si el motor lo aceptó.
static bool jwplcJobStart()
{
    for (uint8_t step = 0; step < JWPLC_JOB_SLOTS; ++step)
    {
        const uint8_t index = (uint8_t)((jwplcJobNext + step) % JWPLC_JOB_SLOTS);
        JWPLCJob &job = jwplcJobs[index];
        if (job.state != JWPLC_JOB_QUEUED)
        {
            continue;
        }

        uint8_t *bits = reinterpret_cast<uint8_t *>(job.data);
        bool accepted = false;
        switch (job.fc)
        {
        case 1:
            memset(job.data, 0, sizeof(job.data));
            accepted = JWPLC_ModbusRTU.readCoils(job.unit, job.address, job.quantity, bits, job.timeoutMs);
            break;
        case 2:
            memset(job.data, 0, sizeof(job.data));
            accepted = JWPLC_ModbusRTU.readDiscreteInputs(job.unit, job.address, job.quantity, bits, job.timeoutMs);
            break;
        case 3:
            accepted = JWPLC_ModbusRTU.readHoldingRegisters(job.unit, job.address, job.quantity, job.data,
                                                            job.timeoutMs);
            break;
        case 4:
            accepted = JWPLC_ModbusRTU.readInputRegisters(job.unit, job.address, job.quantity, job.data,
                                                          job.timeoutMs);
            break;
        case 5:
            accepted = JWPLC_ModbusRTU.writeSingleCoil(job.unit, job.address, (job.data[0] & 1U) != 0,
                                                       job.timeoutMs);
            break;
        case 6:
            accepted = JWPLC_ModbusRTU.writeSingleRegister(job.unit, job.address, job.data[0], job.timeoutMs);
            break;
        case 15:
            accepted = JWPLC_ModbusRTU.writeMultipleCoils(job.unit, job.address, job.quantity, bits, job.timeoutMs);
            break;
        case 16:
            accepted = JWPLC_ModbusRTU.writeMultipleRegisters(job.unit, job.address, job.quantity, job.data,
                                                              job.timeoutMs);
            break;
        default:
            break;
        }
        if (!accepted)
        {
            return false;
        }
        job.state = JWPLC_JOB_BUSY;
        jwplcJobInFlight = (int8_t)index;
        jwplcJobNext = (uint8_t)((index + 1) % JWPLC_JOB_SLOTS);
        return true;
    }
    return false;
}

static void jwplcJobFinish()
{
    const bool succeeded = JWPLC_ModbusRTU.masterSucceeded();
    const uint8_t error = (uint8_t)JWPLC_ModbusRTU.masterResult();
    JWPLC_ModbusRTU.clearMasterResult();

    JWPLCJob &job = jwplcJobs[jwplcJobInFlight];
    jwplcJobInFlight = -1;
    job.status = succeeded ? (uint8_t)JWPLC_MODBUS_OK
                           : (error != JWPLC_MODBUS_OK ? error : (uint8_t)JWPLC_MODBUS_TIMEOUT);
    job.state = JWPLC_JOB_DONE;
    job.doneMs = millis();
    // Bits de relleno de la última palabra en 0.
    if (succeeded && (job.fc == 1 || job.fc == 2) && (job.quantity % 16) != 0)
    {
        job.data[job.quantity / 16] &= (uint16_t)((1U << (job.quantity % 16)) - 1U);
    }
}

// Libera los resultados que ningún bloque recogió (instancia que ya no se ejecuta).
static void jwplcJobExpire()
{
    const uint32_t nowMs = millis();
    for (uint8_t i = 0; i < JWPLC_JOB_SLOTS; ++i)
    {
        JWPLCJob &job = jwplcJobs[i];
        if (job.state == JWPLC_JOB_DONE && (uint32_t)(nowMs - job.doneMs) >= JWPLC_JOB_EXPIRE_MS)
        {
            job.state = JWPLC_JOB_FREE;
        }
    }
}

static void jwplcBusLoadSample();

static void jwplcServiceRemoteRtu()
{
    if (!jwplcRemoteEnabled)
    {
        return;
    }

    JWPLC_ModbusRTU.task();
    jwplcTimingOnService();
    jwplcBusLoadSample();

    // A21 S1: bloque genérico en vuelo, o turno para iniciar uno.
    if (jwplcGenericBusy)
    {
        if (JWPLC_ModbusRTU.masterDone())
        {
            jwplcGenericFinish();
        }
        return;
    }
#if JWPLC_EXT_RTU
    // A21 U2: pedido de un Remote Device en vuelo.
    if (jwplcExtState == JWPLC_EXT_BUSY)
    {
        if (JWPLC_ModbusRTU.masterDone())
        {
            jwplcExtFinish();
        }
        return;
    }
#endif
    // A21 U3: pedido de un bloque JW_MB_* en vuelo.
    if (jwplcJobInFlight >= 0)
    {
        if (JWPLC_ModbusRTU.masterDone())
        {
            jwplcJobFinish();
        }
        return;
    }
    jwplcJobExpire();
    // En reposo (sin Remote I/O) genéricos, Remote Devices y bloques JW_MB_* se alternan el primer intento.
    const bool jobTurn = jwplcRemoteAtSlotStart && (!jwplcJobTurnUsed || jwplcRemotePhase == JWPLC_REMOTE_IDLE) &&
                         jwplcJobPending();
    if (jobTurn && jwplcJobPreferFirst && jwplcJobStart())
    {
        jwplcJobTurnUsed = true;
        jwplcJobPreferFirst = false;
        return;
    }
#if JWPLC_EXT_RTU
    const bool extTurn = jwplcExtState == JWPLC_EXT_QUEUED && jwplcRemoteAtSlotStart &&
                         (!jwplcExtTurnUsed || jwplcRemotePhase == JWPLC_REMOTE_IDLE);
    if (extTurn && jwplcExtPreferFirst && jwplcExtStart())
    {
        jwplcExtTurnUsed = true;
        jwplcExtPreferFirst = false;
        jwplcJobPreferFirst = true;
        return;
    }
#endif
    if (jwplcGenericCount > 0 && jwplcRemoteAtSlotStart &&
        (!jwplcGenericTurnUsed || jwplcRemotePhase == JWPLC_REMOTE_IDLE) &&
        jwplcGenericStartNext())
    {
        jwplcGenericTurnUsed = true;
#if JWPLC_EXT_RTU
        jwplcExtPreferFirst = true;
#endif
        jwplcJobPreferFirst = true;
        return;
    }
#if JWPLC_EXT_RTU
    if (extTurn && jwplcExtStart())
    {
        jwplcExtTurnUsed = true;
        jwplcExtPreferFirst = false;
        jwplcJobPreferFirst = true;
        return;
    }
#endif
    if (jobTurn && jwplcJobStart())
    {
        jwplcJobTurnUsed = true;
        jwplcJobPreferFirst = false;
#if JWPLC_EXT_RTU
        jwplcExtPreferFirst = true;
#endif
        return;
    }

    JWPLCRemoteSlot &remote = jwplcRemoteSlots[jwplcRemoteCurrent];
    // El probe de timing solo sigue al primer slot para conservar sus metricas.
    const bool timingSlot = (jwplcRemoteCurrent == 0);

    switch (jwplcRemotePhase)
    {
    case JWPLC_REMOTE_WRITE_START:
        remote.outputBits = jwplcPackRemoteOutputs(remote);
        if (JWPLC_ModbusRTU.writeMultipleCoils(
                remote.slaveId,
                0,
                JWPLC_REMOTE_CHANNELS,
                &remote.outputBits,
                JWPLC_MODBUS_TIMEOUT_MS))
        {
            if (timingSlot) jwplcTimingOnFc15Accepted();
            jwplcRemoteTransactionStarted();
            jwplcRemotePhase = JWPLC_REMOTE_WRITE_WAIT;
        }
        break;

    case JWPLC_REMOTE_WRITE_WAIT:
        if (JWPLC_ModbusRTU.masterDone())
        {
            const bool fc15Succeeded = JWPLC_ModbusRTU.masterSucceeded();
            if (timingSlot) jwplcTimingOnFc15Done(fc15Succeeded);
            remote.lastError = (uint8_t)JWPLC_ModbusRTU.masterResult();
            JWPLC_ModbusRTU.clearMasterResult();
            jwplcRecordRemoteResult(remote, fc15Succeeded);

            // Un fallo corta el ciclo de este slot: no encadenar timeouts
            // FC01/FC02 contra un modulo que no responde.
            if (fc15Succeeded)
            {
                jwplcRemotePhase = JWPLC_REMOTE_FEEDBACK_START;
            }
            else
            {
                jwplcAdvanceRemoteSlot();
            }
        }
        break;

    case JWPLC_REMOTE_FEEDBACK_START:
        // Cada FC01 debe volver a validar su propia muestra.
        // No conservar como valido un feedback de un ciclo anterior mientras
        // la nueva lectura esta pendiente o no pudo iniciarse.
        remote.feedbackValid = false;
        remote.feedbackMismatchBits = 0;
        remote.feedbackBits = 0;

        if (JWPLC_ModbusRTU.readCoils(
                remote.slaveId,
                0,
                JWPLC_REMOTE_CHANNELS,
                &remote.feedbackBits,
                JWPLC_MODBUS_TIMEOUT_MS))
        {
            if (timingSlot) jwplcTimingOnFc01Accepted();
            jwplcRemotePhase = JWPLC_REMOTE_FEEDBACK_WAIT;
        }
        break;

    case JWPLC_REMOTE_FEEDBACK_WAIT:
        if (JWPLC_ModbusRTU.masterDone())
        {
            const bool fc01Succeeded = JWPLC_ModbusRTU.masterSucceeded();
            if (timingSlot) jwplcTimingOnFc01Done(fc01Succeeded);
            remote.lastError = (uint8_t)JWPLC_ModbusRTU.masterResult();
            JWPLC_ModbusRTU.clearMasterResult();
            jwplcUpdateRemoteFeedback(remote, fc01Succeeded);
            jwplcRecordRemoteResult(remote, fc01Succeeded);

            if (fc01Succeeded)
            {
                jwplcRemotePhase = JWPLC_REMOTE_READ_START;
            }
            else
            {
                jwplcAdvanceRemoteSlot();
            }
        }
        break;

    case JWPLC_REMOTE_READ_START:
        remote.inputBits = 0;
        if (JWPLC_ModbusRTU.readDiscreteInputs(
                remote.slaveId,
                0,
                JWPLC_REMOTE_CHANNELS,
                &remote.inputBits,
                JWPLC_MODBUS_TIMEOUT_MS))
        {
            if (timingSlot) jwplcTimingOnFc02Accepted();
            jwplcRemoteTransactionStarted();
            jwplcRemotePhase = JWPLC_REMOTE_READ_WAIT;
        }
        break;

    case JWPLC_REMOTE_READ_WAIT:
        if (JWPLC_ModbusRTU.masterDone())
        {
            const bool fc02Succeeded = JWPLC_ModbusRTU.masterSucceeded();
            if (timingSlot) jwplcTimingOnFc02Done(fc02Succeeded);
            remote.lastError = (uint8_t)JWPLC_ModbusRTU.masterResult();
            JWPLC_ModbusRTU.clearMasterResult();
            jwplcRecordRemoteResult(remote, fc02Succeeded);

            if (fc02Succeeded)
            {
                if (timingSlot) jwplcTimingObserveRemoteInputs(remote.inputBits);
                jwplcApplyRemoteInputs(remote, remote.inputBits);
            }

            if (fc02Succeeded && jwplcRemoteInputForceWriteDue(remote))
            {
                jwplcRemotePhase = JWPLC_REMOTE_FORCE_START;
            }
            else
            {
                jwplcAdvanceRemoteSlot();
            }
        }
        break;

    case JWPLC_REMOTE_FORCE_START:
        remote.pendingInputForceOverlay = remote.inputForceOverlay;
        if (JWPLC_ModbusRTU.writeSingleRegister(
                remote.slaveId,
                JWPLC_REMOTE_HR_INPUT_FORCE,
                remote.pendingInputForceOverlay,
                JWPLC_MODBUS_TIMEOUT_MS))
        {
            remote.inputForceWriteAttempted = true;
            remote.lastInputForceWriteMs = millis();
            jwplcRemotePhase = JWPLC_REMOTE_FORCE_WAIT;
        }
        break;

    case JWPLC_REMOTE_FORCE_WAIT:
        if (JWPLC_ModbusRTU.masterDone())
        {
            // Solo afecta a la pantalla del modulo: un fallo no cuenta para
            // fuera de linea (un firmware anterior responde excepcion).
            if (JWPLC_ModbusRTU.masterSucceeded())
            {
                remote.sentInputForceOverlay = remote.pendingInputForceOverlay;
                remote.inputForceOverlaySent = true;
            }
            JWPLC_ModbusRTU.clearMasterResult();
            jwplcAdvanceRemoteSlot();
        }
        break;

    case JWPLC_REMOTE_IDLE:
        jwplcAdvanceRemoteSlot();
        break;

    default:
        jwplcRemotePhase = JWPLC_REMOTE_WRITE_START;
        break;
    }
}

// ---------------------------------------------------------------------------
// A21 S3: estado del bus para la IDLE (indicador BUS) y la pantalla de sistema.
//
// Carga: fracción del tiempo con una transacción en vuelo, en ventanas de 2 s.
// Ronda: tiempo de bus que piden todos los equipos una vez (suma del último
// ciclo de cada slot Remote I/O y de cada bloque genérico); un período más
// corto que la ronda no se puede cumplir.
// ---------------------------------------------------------------------------
static constexpr uint32_t JWPLC_BUS_LOAD_WINDOW_US = 2000000UL;
static bool jwplcBusLoadStarted = false;
static bool jwplcBusLoadWasBusy = false;
static uint32_t jwplcBusLoadLastUs = 0;
static uint32_t jwplcBusLoadWindowStartUs = 0;
static uint32_t jwplcBusLoadBusyUs = 0;
static uint8_t jwplcBusLoadPercent = 0;

static void jwplcBusLoadSample()
{
    const uint32_t nowUs = micros();
    if (!jwplcBusLoadStarted)
    {
        jwplcBusLoadStarted = true;
        jwplcBusLoadLastUs = nowUs;
        jwplcBusLoadWindowStartUs = nowUs;
        jwplcBusLoadWasBusy = JWPLC_ModbusRTU.masterBusy();
        return;
    }

    if (jwplcBusLoadWasBusy)
    {
        jwplcBusLoadBusyUs += (uint32_t)(nowUs - jwplcBusLoadLastUs);
    }
    jwplcBusLoadLastUs = nowUs;
    jwplcBusLoadWasBusy = JWPLC_ModbusRTU.masterBusy();

    const uint32_t windowUs = (uint32_t)(nowUs - jwplcBusLoadWindowStartUs);
    if (windowUs >= JWPLC_BUS_LOAD_WINDOW_US)
    {
        const uint32_t percent = (uint32_t)(((uint64_t)jwplcBusLoadBusyUs * 100U) / windowUs);
        jwplcBusLoadPercent = (uint8_t)(percent > 100U ? 100U : percent);
        jwplcBusLoadBusyUs = 0;
        jwplcBusLoadWindowStartUs = nowUs;
    }
}

struct JWPLCBusSummary
{
    uint8_t total;
    uint8_t offline;
    uint8_t offlineSlot;
    uint8_t offlineUnit;
    uint8_t offlineError;
    uint32_t roundUs;
};

// Un bloque genérico cuenta como fuera de línea tras los fallos seguidos que
// lo sacan de línea; antes de la primera respuesta todavía no.
static inline bool jwplcGenericOffline(const JWPLCGenericBlock &block)
{
    return !block.online && block.consecutiveFailures >= JWPLC_REMOTE_OFFLINE_FAILURES;
}

static JWPLCBusSummary jwplcBusSummary()
{
    JWPLCBusSummary summary = {};

    for (uint8_t i = 0; i < jwplcRemoteSlotCount; ++i)
    {
        const JWPLCRemoteSlot &remote = jwplcRemoteSlots[i];
        ++summary.total;
        summary.roundUs += remote.lastCycleUs;
        if (!remote.online && summary.offline++ == 0)
        {
            summary.offlineSlot = remote.slot;
            summary.offlineUnit = remote.slaveId;
            summary.offlineError = remote.lastError;
        }
    }

    for (uint8_t i = 0; i < jwplcGenericCount; ++i)
    {
        const JWPLCGenericBlock &block = jwplcGenericBlocks[i];
        ++summary.total;
        summary.roundUs += block.lastCycleUs;
        if (jwplcGenericOffline(block) && summary.offline++ == 0)
        {
            summary.offlineSlot = block.slot;
            summary.offlineUnit = block.slaveId;
            summary.offlineError = block.lastError;
        }
    }

#if JWPLC_EXT_RTU
    // Remote Devices RTU: cuentan como equipos; en la línea «Bus» un caído figura con su Slave ID («ID3»).
    for (uint8_t i = 0; i < jwplcExtDeviceCount; ++i)
    {
        const JWPLCExtDevice &device = jwplcExtDevices[i];
        ++summary.total;
        summary.roundUs += device.lastUs;
        if (jwplcExtDeviceOffline(device) && summary.offline++ == 0)
        {
            summary.offlineSlot = 0;
            summary.offlineUnit = device.unit;
            summary.offlineError = device.lastError;
        }
    }
    if (jwplcExtLineMismatch)
    {
        ++summary.total;
        if (summary.offline++ == 0)
        {
            // Slot 0 e ID 0: la línea «Bus» lo muestra como «SER».
            summary.offlineSlot = 0;
            summary.offlineUnit = 0;
            summary.offlineError = JWPLC_EXT_ERROR_LINE;
        }
    }
#endif

    if (summary.offline > 0 && summary.offlineError == JWPLC_MODBUS_OK)
    {
        summary.offlineError = JWPLC_MODBUS_TIMEOUT;
    }
    return summary;
}

// Lo consulta JWPLC_Display (símbolo débil) para el indicador BUS: con algún
// equipo fuera de línea, rojo fijo con el error de ese equipo; con todos en
// línea, OK aunque falle una transacción suelta.
extern "C" bool jwplcBusAggregateError(uint8_t *error)
{
    if (!jwplcRemoteEnabled || error == NULL)
    {
        return false;
    }

    const JWPLCBusSummary summary = jwplcBusSummary();
    *error = summary.offline > 0 ? summary.offlineError : (uint8_t)JWPLC_MODBUS_OK;
    return true;
}

static void jwplcBusNoteSysScreen()
{
    static uint32_t lastNoteMs = 0;
    const uint32_t nowMs = millis();
    if ((uint32_t)(nowMs - lastNoteMs) < 500UL)
    {
        return;
    }
    lastNoteMs = nowMs;

    const JWPLCBusSummary summary = jwplcBusSummary();
    const uint32_t roundMs = (summary.roundUs + 500UL) / 1000UL;
    JWPLC_SysScreen.noteBus(
        (uint8_t)(summary.total - summary.offline),
        summary.total,
        summary.offlineSlot,
        summary.offlineUnit,
        jwplcBusLoadPercent,
        (uint16_t)(roundMs > 0xFFFFUL ? 0xFFFFUL : roundMs));
}

// Alpha7.18: atiende el Backplane durante el tiempo ocioso del scan.
// Es cooperativo, single-thread y no bloqueante. Los hooks existentes en
// updateInputBuffers/updateOutputBuffers se conservan como puntos de respaldo.
static constexpr uint32_t JWPLC_REMOTE_IDLE_SERVICE_PERIOD_US = 1000UL;

void hardwareService()
{
    jwplcAppValidateTick();
    jwplcNetSaveTick();
    jwplcRecoveryRebootTick();
    jwplcCfgRestartTick();
    JWPLC_SysScreen.notePlcRunning(runtime_get_plc_state() == PLC_STATE_RUNNING);
    JWPLC_SysScreen.service();

    if (!jwplcRemoteEnabled)
    {
        return;
    }
    jwplcBusNoteSysScreen();

    static uint32_t lastIdleServiceUs = 0;
    const uint32_t nowUs = micros();
    if (lastIdleServiceUs != 0 &&
        (uint32_t)(nowUs - lastIdleServiceUs) < JWPLC_REMOTE_IDLE_SERVICE_PERIOD_US)
    {
        return;
    }

    lastIdleServiceUs = nowUs;
    jwplcServiceRemoteRtu();
}

// Maestro RTU del bus en Serial2 (motor ASYNC). Lo usan el Backplane al iniciar y,
// sin módulos, el primer Remote Device RTU al pasar a RUN.
static bool jwplcBeginBusMaster(uint32_t baud, uint32_t config, bool hasRemoteSlots)
{
    if (!JWPLC_ModbusRTU.begin(JWPLC_MODBUS_MASTER_LOCAL_ID, baud, config))
    {
        return false;
    }
    // Alpha12: read...()/write...() bloquean o no segun el motor. El scan
    // PLC nunca debe esperar al bus, asi que ASYNC se fija explicitamente
    // aunque ya sea el default del package.
    if (!JWPLC_ModbusRTU.motor(ASYNC))
    {
        JWPLC_ModbusRTU.end();
        return false;
    }

    JWPLC_ModbusRTU.setFrameGapMs(JWPLC_MODBUS_FRAME_GAP_MS);

    jwplcRemoteCurrent = 0;
    // Sin Remote I/O el ciclo queda en reposo: nunca un FC15 al Slave ID 0 (broadcast).
    jwplcRemotePhase = hasRemoteSlots ? JWPLC_REMOTE_WRITE_START : JWPLC_REMOTE_IDLE;
    jwplcRemoteAtSlotStart = true;
    jwplcRemoteEnabled = true;
    return true;
}

#if JWPLC_EXT_RTU
// Ganchos del maestro del firmware (modbus_master_rtu.h, MB_MASTER_RTU_EXTERNAL).
extern "C" bool hardwareMbRtuBegin(const mb_master_bus_t *bus)
{
    if (bus == NULL || jwplcExtServed ||
        static_cast<const void *>(bus->uart) != static_cast<const void *>(&Serial2))
    {
        return false;
    }

    const uint32_t config = jwplcExtSerialConfig(*bus);
    if (jwplcRemoteEnabled)
    {
        // Un solo formato en el bus: el del Backplane.
        if (bus->baud != JWPLC_MODBUS_BAUD || config != JWPLC_MODBUS_CONFIG)
        {
            jwplcExtLineMismatch = true;
            return false;
        }
    }
    else if (bus->baud == 0 || config == 0 || !jwplcBeginBusMaster(bus->baud, config, false))
    {
        return false;
    }

    jwplcExtServed = true;
    return true;
}

extern "C" bool hardwareMbRtuSubmit(uint8_t unit, const uint8_t *pdu, uint16_t len, uint32_t timeoutMs)
{
    if (!jwplcExtServed || jwplcExtState != JWPLC_EXT_IDLE || pdu == NULL || len < 5)
    {
        return false;
    }

    const uint8_t fc = pdu[0];
    const uint16_t address = jwplcExtGet16(&pdu[1]);
    const uint16_t field = jwplcExtGet16(&pdu[3]);
    bool valid = false;
    switch (fc)
    {
    case 1:
    case 2:
        valid = field >= 1 && field <= JWPLC_EXT_MAX_BITS;
        break;
    case 3:
    case 4:
        valid = field >= 1 && field <= JWPLC_EXT_MAX_REGS;
        break;
    case 5:
    case 6:
        valid = true;
        break;
    case 15:
        valid = field >= 1 && field <= 1968 && len >= 6 && pdu[5] == (uint8_t)((field + 7) / 8) &&
                len >= (uint16_t)(6 + pdu[5]);
        if (valid)
        {
            memcpy(jwplcExtBits, &pdu[6], pdu[5]);
        }
        break;
    case 16:
        valid = field >= 1 && field <= 123 && len >= 6 && pdu[5] == (uint8_t)(2 * field) &&
                len >= (uint16_t)(6 + pdu[5]);
        for (uint16_t i = 0; valid && i < field; ++i)
        {
            jwplcExtRegs[i] = jwplcExtGet16(&pdu[6 + 2 * i]);
        }
        break;
    default:
        break;
    }

    jwplcExtUnit = unit;
    jwplcExtFc = fc;
    jwplcExtAddress = address;
    jwplcExtQuantity = (fc == 5 || fc == 6) ? 1 : field;
    jwplcExtValue = field;
    jwplcExtTimeoutMs = timeoutMs > 0 ? timeoutMs : JWPLC_MODBUS_TIMEOUT_MS;
    jwplcExtCancelled = false;
    jwplcExtOk = false;
    // Un pedido que el motor no puede enviar falla en el próximo resultado.
    jwplcExtState = (valid && unit >= 1 && unit <= 247) ? JWPLC_EXT_QUEUED : JWPLC_EXT_DONE;
    return true;
}

extern "C" int16_t hardwareMbRtuResult(uint8_t *pdu, uint16_t cap)
{
    if (jwplcExtState != JWPLC_EXT_DONE)
    {
        return jwplcExtState == JWPLC_EXT_IDLE ? -1 : 0;
    }
    jwplcExtState = JWPLC_EXT_IDLE;
    if (!jwplcExtOk || pdu == NULL || cap < 5)
    {
        return -1;
    }

    pdu[0] = jwplcExtFc;
    switch (jwplcExtFc)
    {
    case 1:
    case 2:
    {
        const uint16_t bytes = (uint16_t)((jwplcExtQuantity + 7) / 8);
        if (cap < (uint16_t)(2 + bytes))
        {
            return -1;
        }
        pdu[1] = (uint8_t)bytes;
        memcpy(&pdu[2], jwplcExtBits, bytes);
        // Bits de relleno del último byte en 0, como en la trama.
        if ((jwplcExtQuantity % 8) != 0)
        {
            pdu[1 + bytes] &= (uint8_t)((1U << (jwplcExtQuantity % 8)) - 1U);
        }
        return (int16_t)(2 + bytes);
    }
    case 3:
    case 4:
    {
        const uint16_t bytes = (uint16_t)(2 * jwplcExtQuantity);
        if (cap < (uint16_t)(2 + bytes))
        {
            return -1;
        }
        pdu[1] = (uint8_t)bytes;
        for (uint16_t i = 0; i < jwplcExtQuantity; ++i)
        {
            jwplcExtPut16(&pdu[2 + 2 * i], jwplcExtRegs[i]);
        }
        return (int16_t)(2 + bytes);
    }
    case 5:
    case 6:
        jwplcExtPut16(&pdu[1], jwplcExtAddress);
        jwplcExtPut16(&pdu[3], jwplcExtValue);
        return 5;
    case 15:
    case 16:
        jwplcExtPut16(&pdu[1], jwplcExtAddress);
        jwplcExtPut16(&pdu[3], jwplcExtQuantity);
        return 5;
    default:
        return -1;
    }
}

extern "C" void hardwareMbRtuCancel(void)
{
    if (jwplcExtState == JWPLC_EXT_BUSY)
    {
        jwplcExtCancelled = true;
        return;
    }
    jwplcExtState = JWPLC_EXT_IDLE;
}
#endif

// A21 U3: API de los bloques JW_MB_READ / JW_MB_WRITE. El código {external} de
// la librería JW_Modbus se emite dentro de namespace strucpp y las declara ahí.
static uint16_t jwplcJobWords(uint8_t fc, uint16_t quantity)
{
    switch (fc)
    {
    case 1:
    case 2:
    case 15: return (uint16_t)((quantity + 15) / 16);
    case 3:
    case 4:
    case 16: return quantity;
    case 5:
    case 6: return 1;
    default: return 0;
    }
}

namespace strucpp
{
// Encola un pedido. Devuelve su id (distinto de 0) o 0 con *status:
// 0 = cola llena (reintentar en otro scan), 128 = parámetros inválidos, 129 = RS-485 no disponible.
uint16_t jwplc_mb_job_submit(uint8_t unit, uint8_t fc, uint16_t address, uint16_t quantity, const uint16_t *data,
                             uint16_t timeoutMs, uint16_t *status)
{
    uint16_t ignored = 0;
    uint16_t &result = status != NULL ? *status : ignored;
    result = 0;
    const bool write = fc == 5 || fc == 6 || fc == 15 || fc == 16;
    if (unit < 1 || unit > 247 || !jwplcJobQuantityValid(fc, quantity) || (write && data == NULL))
    {
        result = JWPLC_JOB_STATUS_PARAM;
        return 0;
    }
    if (!jwplcRemoteEnabled)
    {
#if defined(MBSERIAL) && defined(MBSERIAL_IFACE_IS_SERIAL2)
        // El servidor Modbus RTU del proyecto ocupa Serial2.
        result = JWPLC_JOB_STATUS_NO_BUS;
        return 0;
#else
        // Sin módulos ni Remote Devices el bus aún no está abierto: se abre con el formato del Backplane.
        if (!jwplcBeginBusMaster(JWPLC_MODBUS_BAUD, JWPLC_MODBUS_CONFIG, false))
        {
            result = JWPLC_JOB_STATUS_NO_BUS;
            return 0;
        }
#endif
    }

    for (uint8_t i = 0; i < JWPLC_JOB_SLOTS; ++i)
    {
        JWPLCJob &job = jwplcJobs[i];
        if (job.state != JWPLC_JOB_FREE)
        {
            continue;
        }
        jwplcJobGeneration = (uint16_t)((jwplcJobGeneration + 1) & 0x1FFF);
        if (jwplcJobGeneration == 0)
        {
            jwplcJobGeneration = 1;
        }
        job.generation = jwplcJobGeneration;
        job.unit = unit;
        job.fc = fc;
        job.address = address;
        job.quantity = quantity;
        job.timeoutMs = (uint16_t)(timeoutMs > 0 ? timeoutMs : JWPLC_MODBUS_TIMEOUT_MS);
        job.status = JWPLC_MODBUS_OK;
        if (write)
        {
            memcpy(job.data, data, (size_t)jwplcJobWords(fc, quantity) * sizeof(uint16_t));
        }
        job.state = JWPLC_JOB_QUEUED;
        return jwplcJobId(i);
    }
    return 0;
}

// Estado del pedido: 0 en curso; 1 terminado (*status y, en lecturas, data); 2 id desconocido (*status = 132).
// Al devolver 1 o 2 el pedido queda libre.
uint8_t jwplc_mb_job_poll(uint16_t id, uint16_t *data, uint16_t cap, uint16_t *status)
{
    uint16_t ignored = 0;
    uint16_t &result = status != NULL ? *status : ignored;
    JWPLCJob *job = jwplcJobFind(id);
    if (job == NULL)
    {
        result = JWPLC_JOB_STATUS_LOST;
        return 2;
    }
    if (job->state != JWPLC_JOB_DONE)
    {
        return 0;
    }
    result = job->status;
    if (job->status == JWPLC_MODBUS_OK && job->fc <= 4 && data != NULL)
    {
        const uint16_t words = jwplcJobWords(job->fc, job->quantity);
        memcpy(data, job->data, (size_t)(words < cap ? words : cap) * sizeof(uint16_t));
    }
    job->state = JWPLC_JOB_FREE;
    return 1;
}
}  // namespace strucpp

void hardwareInit()
{
#if JWPLC_HMI_ENABLED
    jwplcHMIBegin();
#endif
#if defined(PROGRAM_MD5)
    {
        char prog[24];
        snprintf(prog, sizeof(prog), "OpenPLC md5 %.8s", PROGRAM_MD5);
        JWPLC_SysScreen.noteProgram(prog);
    }
#endif
    JWPLC_SysScreen.begin();
    jwplcTimingInit();
    // JWPLC Basic v2.x:
    // La inicializacion de E/S industriales ya la realiza el core jwcontrol
    // mediante initPeripherals(), antes de que se ejecute setup().
    //
    // No tocar EN_IO aqui.
    // No repetir pinMode() aqui.
    // No reinicializar TCA6424A aqui.

    // Alpha12: solo se habilita el Master RTU si el VPP genero al menos un
    // slot Remote I/O valido (Slave ID unico y 8 DI + 8 DO resolubles).
    // A21 S1: o al menos un bloque Modbus RTU generico valido.
    // El Backplane sigue siendo la fuente de verdad; sin slots remotos
    // Serial2 queda libre y el JWPLC se comporta como un controlador local.
    // A21 U2: sin módulos, un Remote Device RTU lo inicia al pasar a RUN
    // (hardwareMbRtuBegin) con el formato del dispositivo.
    const bool hasRemoteSlots = jwplcLoadRemoteSlots();
    const bool hasGenericBlocks = jwplcLoadGenericBlocks();
    if ((hasRemoteSlots || hasGenericBlocks) &&
        jwplcBeginBusMaster(JWPLC_MODBUS_BAUD, JWPLC_MODBUS_CONFIG, hasRemoteSlots))
    {
#if JWPLC_ALPHA7_RTU_TIMING_DIAGNOSTICS
        Serial.printf(
            "[RTU-FEEDBACK] Backplane master enabled: slots=%u baud=%lu; %%QX remains command state\r\n",
            (unsigned int)jwplcRemoteSlotCount,
            (unsigned long)JWPLC_MODBUS_BAUD);
#endif
    }
}

// =====================================================
// Entradas locales forzadas -> pantalla IDLE
// =====================================================
// Un forzado del debugger vive en la variable IEC: la lectura física no
// cambia y la IDLE no lo mostraría. El runtime re-impone el valor forzado
// sobre el valor crudo justo después de updateInputBuffers()
// (runtime_apply_located_forces), así que en updateOutputBuffers() el valor
// crudo de cada entrada ya es el que ve el programa.
//
// Detección exacta si el runtime del editor exporta
// runtime_located_bool_is_forced(). Si no, se marca forzada la entrada cuyo
// valor crudo difiere de la lectura física; un forzado al mismo valor que la
// entrada física no se distingue (la IDLE muestra igual el valor correcto).
// Ambos símbolos son weak: con un package o un editor anteriores, el HAL
// compila igual y la IDLE queda como antes.
extern "C" uint8_t runtime_located_bool_is_forced(const void *raw) __attribute__((weak));
extern "C" void jwplcDisplaySetInputForceOverlay(uint8_t forcedMask, uint8_t forcedValues) __attribute__((weak));

// Lectura física de I0_0..I0_7 del último updateInputBuffers() (bit i = I0_i).
static uint8_t jwplcLocalInputsPhysical = 0;

// raw: almacenamiento de la entrada (ya con el forzado re-impuesto).
// written: último valor que el HAL escribió en ella.
static bool jwplcInputIsForced(const IEC_BOOL *raw, bool written)
{
    return runtime_located_bool_is_forced
               ? runtime_located_bool_is_forced(raw) != 0
               : (*raw != 0) != written;
}

static void jwplcPublishForcedInputs()
{
    // Entradas locales -> IDLE de este equipo.
    if (jwplcDisplaySetInputForceOverlay)
    {
        uint8_t forcedMask = 0;
        uint8_t forcedValues = 0;

        // pinMask_DIN es fijo (I0_0..I0_7), así que %IX0.i es el bit i de la IDLE.
        for (int i = 0; i < JWPLC_NUM_DISCRETE_INPUT && i < 8; i++)
        {
            IEC_BOOL *raw = bool_input[0][i];
            if (raw == NULL || !jwplcValidPin(pinMask_DIN[i]))
                continue;

            const uint8_t bit = (uint8_t)(1U << i);
            if (jwplcInputIsForced(raw, (jwplcLocalInputsPhysical & bit) != 0))
            {
                forcedMask |= bit;
                if (*raw)
                    forcedValues |= bit;
            }
        }

        // Barata si no cambió: solo marca el display cuando el overlay varía.
        jwplcDisplaySetInputForceOverlay(forcedMask, forcedValues);
    }

    // Entradas de cada módulo Remote I/O -> IDLE del módulo, vía FC06 HR 0
    // (jwplcServiceRemoteRtu lo envía solo cuando cambia).
    for (uint8_t s = 0; s < jwplcRemoteSlotCount; ++s)
    {
        JWPLCRemoteSlot &remote = jwplcRemoteSlots[s];
        uint8_t forcedMask = 0;
        uint8_t forcedValues = 0;

        for (uint8_t i = 0; i < JWPLC_REMOTE_CHANNELS; ++i)
        {
            const JWPLCIecBitAddress &mapping = remote.inputMap[i];
            if (!mapping.valid)
                continue;

            IEC_BOOL *raw = bool_input[mapping.byteIndex][mapping.bitIndex];
            if (raw == NULL)
                continue;

            const uint8_t bit = (uint8_t)(1U << i);
            if (jwplcInputIsForced(raw, (remote.appliedInputs & bit) != 0))
            {
                forcedMask |= bit;
                if (*raw)
                    forcedValues |= bit;
            }
        }

        remote.inputForceOverlay = (uint16_t)(((uint16_t)forcedMask << 8) | forcedValues);
    }
}

void updateInputBuffers()
{
#if JWPLC_HMI_TIMING
    jwplcHmiTimingScanStart();
#endif
    jwplcTimingOnScanStart();
    uint8_t physical = 0;
    for (int i = 0; i < JWPLC_NUM_DISCRETE_INPUT; i++)
    {
        uint16_t pin = pinMask_DIN[i];

        if (bool_input[i / 8][i % 8] != NULL && jwplcValidPin(pin))
        {
            const int value = digitalRead(pin);
            *bool_input[i / 8][i % 8] = value;
            if (value && i < 8)
                physical |= (uint8_t)(1U << i);
        }
    }
    jwplcLocalInputsPhysical = physical;

    jwplcServiceRemoteRtu();
}

void updateOutputBuffers()
{
    jwplcTimingOnOutputUpdate();
    if (jwplcRemoteEnabled)
    {
        jwplcTimingObserveRemoteOutputs(jwplcPackRemoteOutputs(jwplcRemoteSlots[0]));
    }
    for (int i = 0; i < JWPLC_NUM_DISCRETE_OUTPUT; i++)
    {
        uint16_t pin = pinMask_DOUT[i];

        if (bool_output[i / 8][i % 8] != NULL && jwplcValidPin(pin))
        {
            digitalWrite(pin, *bool_output[i / 8][i % 8]);
        }
    }

    uint32_t hmiUs = 0;
#if JWPLC_HMI_ENABLED
    // Después de escribir las salidas: el HMI ve lo mismo que sale al relé.
#if JWPLC_HMI_TIMING
    const uint32_t hmiStartUs = micros();
    jwplcHMIUpdate();
    hmiUs = micros() - hmiStartUs;
#else
    jwplcHMIUpdate();
#endif
#endif
    (void)hmiUs;

    jwplcPublishForcedInputs();

    jwplcServiceRemoteRtu();
    jwplcTimingMaybePrint();
    // Respaldo de hardwareService(): con un scan que no deja tiempo ocioso
    // el loop no pasa por allí.
    jwplcAppValidateTick();

#if JWPLC_HMI_TIMING
    jwplcHmiTimingScanEnd(hmiUs);
#endif
}
