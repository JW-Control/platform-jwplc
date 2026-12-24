// JWPLC_SysConfig: configuración de sistema del JWPLC Basic guardada en la NVS del ESP32 (espacio "jwcfg").
//
// - Red TCP (DHCP o IP/máscara/puerta/DNS) y Modbus RTU (baudios, formato, ID) editados en la placa **mandan sobre
//   los del proyecto** hasta elegir «Usar la del proyecto» (useProjectNet/useProjectRtu).
// - PIN de administrador (4 a 6 dígitos, de fábrica "0000"), guardado como SHA-256 con sal.
// - La MAC del W5500 es la de Ethernet que Espressif asigna a cada ESP32: única y de sólo lectura.
// - Nunca usa la FRAM: la FRAM queda entera para el programa del usuario.
//
// La usan el HAL de OpenPLC (aplica la configuración al arrancar) y JWPLC_Recovery. Formato y claves: jwcfg_core.h.
#pragma once

#include <Arduino.h>

#include "jwcfg_core.h"

#define JWPLC_SYSCONFIG_VERSION_MAJOR 0
#define JWPLC_SYSCONFIG_VERSION_MINOR 2

// Pedido «Programas» del programa a JWPLC_Recovery (NVS "jwrec", clave "abrir"): la recuperación lo lee al arrancar,
// lo borra y abre el historial de la microSD.
#define JWPLC_SYSCONFIG_REC_NAMESPACE "jwrec"
#define JWPLC_SYSCONFIG_REC_OPEN_KEY "abrir"
#define JWPLC_SYSCONFIG_REC_OPEN_PROGRAMS 1

class JWPLC_SysConfigClass
{
public:
    // Lee "jwcfg" (una vez; reload() vuelve a leer). Sin NVS deja los valores por defecto.
    bool begin();
    void reload();

    // Origen de cada sección: true = la de la placa (jwcfg), false = la del proyecto.
    bool netFromBoard() const;
    bool rtuFromBoard() const;

    const jwcfg::NetConfig &net() const;
    const jwcfg::RtuConfig &rtu() const;

    // Guardar pone el origen en "placa". Devuelven false si el valor no valida (lastError()) o falla la NVS.
    bool saveNet(const jwcfg::NetConfig &net);
    bool saveRtu(const jwcfg::RtuConfig &rtu);
    bool useProjectNet();
    bool useProjectRtu();
    const char *lastError() const;

    // PIN de administrador.
    bool checkPin(const char *pin) const;
    bool setPin(const char *pin);
    bool pinIsDefault() const;
    bool resetPin();

    // MAC del W5500 (esp_read_mac(ESP_MAC_ETH)) y la MAC base del eFuse.
    void ethernetMac(uint8_t out[6]) const;
    void baseMac(uint8_t out[6]) const;

    // Rama «Programas»: deja el pedido y reinicia en JWPLC_Recovery (partición factory). Si pudo, no vuelve; false si la
    // placa no tiene recuperación (otra tabla de particiones) o falla la NVS (lastError()). Las salidas quedan apagadas:
    // el core pone EN_IO en 0 y los bancos del TCA6424A en 0 en cada arranque.
    bool rebootToPrograms();
    // Para JWPLC_Recovery: true si el programa pidió abrir «Programas». Borra el pedido.
    bool takeProgramsRequest();

    // Configuración del UART (SERIAL_8N1…) para un índice de formato.
    static uint32_t serialConfig(uint8_t format);
    static const char *formatName(uint8_t format);

private:
    jwcfg::State _state = jwcfg::defaultState();
    bool _loaded = false;
    const char *_error = nullptr;
};

extern JWPLC_SysConfigClass JWPLC_SysConfig;
