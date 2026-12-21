#ifndef JWPLC_ETHERNET_H
#define JWPLC_ETHERNET_H

#include <Arduino.h>
#include <IPAddress.h>
#include "JWPLC_W5x00_Ethernet.h"

#include "jwplc_hardware_config.h"
#include "jwplc_spi_bus.h"

#ifndef JWPLC_ETH_RESET_PIN
#define JWPLC_ETH_RESET_PIN 255
#endif

#ifndef JWPLC_ETH_DHCP_TIMEOUT_MS
#define JWPLC_ETH_DHCP_TIMEOUT_MS 5000UL
#endif

#ifndef JWPLC_ETH_RESPONSE_TIMEOUT_MS
#define JWPLC_ETH_RESPONSE_TIMEOUT_MS 1000UL
#endif

#ifndef JWPLC_ETH_RETRANSMISSION_COUNT
#define JWPLC_ETH_RETRANSMISSION_COUNT 3
#endif

#ifndef JWPLC_ETH_AUTO_RETRY_MS
#define JWPLC_ETH_AUTO_RETRY_MS 5000UL
#endif

// Refresh L2 best-effort.
//
// Mantiene fresca la presencia de la MAC del JWPLC en la
// infraestructura Ethernet durante periodos prolongados sin
// tráfico saliente.
//
// 0 desactiva completamente el mecanismo.
#ifndef JWPLC_ETH_L2_REFRESH_PERIOD_MS
#define JWPLC_ETH_L2_REFRESH_PERIOD_MS 120000UL
#endif

#ifndef JWPLC_ETH_L2_REFRESH_UDP_PORT
#define JWPLC_ETH_L2_REFRESH_UDP_PORT 9U
#endif

enum JWPLCEthernetError : uint8_t
{
    JWPLC_ETH_OK = 0,
    JWPLC_ETH_DISABLED,
    JWPLC_ETH_SPI_NOT_READY,
    JWPLC_ETH_NO_HARDWARE,
    JWPLC_ETH_LINK_OFF,
    JWPLC_ETH_DHCP_FAILED,
    JWPLC_ETH_INVALID_IP,
    JWPLC_ETH_BUS_LOCK_TIMEOUT,
    JWPLC_ETH_UNKNOWN_ERROR
};

enum JWPLCEthernetMode : uint8_t
{
    JWPLC_ETH_MODE_DHCP = 0,
    JWPLC_ETH_MODE_STATIC
};

enum JWPLCEthernetRuntimeState : uint8_t
{
    JWPLC_ETH_STATE_NOT_STARTED = 0,
    JWPLC_ETH_STATE_PROBING,
    JWPLC_ETH_STATE_PHY_READY,
    JWPLC_ETH_STATE_LINK_OFF,
    JWPLC_ETH_STATE_DHCP_PENDING,
    JWPLC_ETH_STATE_READY,
    JWPLC_ETH_STATE_ERROR
};

class JWPLC_EthernetClass
{
public:
    JWPLC_EthernetClass();

    // Configuración base del hardware.

    /// Uso interno: pines del W5500 (CS y reset). El JWPLC Basic ya trae los correctos.
    void configure(
        uint8_t csPin = JWPLC_ETH_CS,
        uint8_t resetPin = JWPLC_ETH_RESET_PIN);

    /// Uso interno: pin de reset del W5500.
    void setResetPin(uint8_t resetPin);
    /// Avanzado: usa esta MAC (6 bytes) en lugar de la propia del equipo.
    void setMac(const uint8_t mac[6]);
    /// Avanzado: vuelve a la MAC propia del equipo.
    void useDefaultMac();

    /// Pide la IP al router (DHCP). Es lo que se usa por defecto.
    void useDHCP();
    /// IP fija: IP del equipo, DNS, puerta de enlace y máscara, p. ej. IPAddress(192, 168, 1, 50).
    void setStaticIP(
        IPAddress localIP,
        IPAddress dnsIP,
        IPAddress gatewayIP,
        IPAddress subnetMask);

    /// Avanzado: tiempos de espera del DHCP y de respuesta del W5500 (ms).
    void setTimeouts(uint32_t dhcpTimeoutMs, uint32_t responseTimeoutMs);
    /// Avanzado: reintentos del W5500 antes de dar un envío por perdido.
    void setRetransmissionCount(uint8_t count);

    /// Avanzado: probe físico rápido: prepara SPI/W5500 y consulta hardware/link
    /// sin solicitar DHCP ni configurar una IP útil.
    bool probeHardware();

    // Servicio cooperativo usado por el autoload del runtime.
    // Cada llamada realiza sólo un paso corto y retorna. En modo DHCP incluye
    // adquisición inicial y mantenimiento renew/rebind cooperativo del lease.

    /// Uso interno: el core lo llama solo para mantener la red.
    void service();

    // Inicialización completa síncrona. Se conserva por compatibilidad.

    /// Avanzado: arranque síncrono (se conserva por compatibilidad): con el core no hace falta llamarlo.
    bool begin();
    /// Avanzado: arranque síncrono (se conserva por compatibilidad): con el core no hace falta llamarlo.
    bool begin(const uint8_t mac[6]);
    /// Avanzado: arranque síncrono (se conserva por compatibilidad): con el core no hace falta llamarlo.
    bool begin(
        IPAddress localIP,
        IPAddress dnsIP,
        IPAddress gatewayIP,
        IPAddress subnetMask);

    // Mantenimiento DHCP síncrono legado. Se conserva por compatibilidad para
    // llamadas explícitas del usuario; el autoload service() usa maintainAsync().

    /// Avanzado: mantenimiento DHCP síncrono (compatibilidad): con el core no hace falta.
    int maintain();

    // Estado general.

    /// true si el Ethernet está habilitado.
    bool isEnabled() const;
    /// Avanzado: true si ya se intentó arrancar la red.
    bool isBeginAttempted() const;
    /// true cuando la red está lista: cable conectado e IP asignada.
    bool isReady() const;
    /// Avanzado: true mientras se configura la red (por ejemplo esperando DHCP).
    bool isBusy() const;
    /// true si el chip W5500 responde.
    bool hardwarePresent();
    /// true si el cable de red está conectado (hay enlace).
    bool linkUp();

    /// Avanzado: estado del chip de red (EthernetW5500, EthernetNoHardware…).
    EthernetHardwareStatus hardwareStatus();
    /// Estado del enlace: LinkON, LinkOFF o Unknown.
    EthernetLinkStatus linkStatus();

    /// IP del equipo.
    IPAddress localIP();
    /// Máscara de red.
    IPAddress subnetMask();
    /// Puerta de enlace (router).
    IPAddress gatewayIP();
    /// Servidor DNS.
    IPAddress dnsServerIP();

    /// Avanzado: modo de IP: DHCP o fija.
    JWPLCEthernetMode mode() const;
    /// Avanzado: estado interno del arranque de la red.
    JWPLCEthernetRuntimeState runtimeState() const;
    /// Último error de la red.
    JWPLCEthernetError lastError() const;
    /// Último error de la red en texto.
    const char *lastErrorString() const;
    /// Estado de la red en texto, para Serial o la pantalla.
    const char *statusString();
    /// Avanzado: código corto de diagnóstico de la red (el que se ve en la pantalla de estado).
    const char *diagnosticCode() const;

    /// MAC del equipo (6 bytes).
    const uint8_t *mac() const;
    /// Avanzado: pin CS del W5500.
    uint8_t csPin() const;
    /// Avanzado: pin de reset del W5500.
    uint8_t resetPin() const;

    /// Imprime el estado de la red, p. ej. JWPLC_Ethernet.printStatus(Serial).
    void printStatus(Stream &out);

private:
    uint8_t _csPin;
    uint8_t _resetPin;
    uint8_t _mac[6];

    JWPLCEthernetMode _mode;
    IPAddress _localIP;
    IPAddress _dnsIP;
    IPAddress _gatewayIP;
    IPAddress _subnetMask;

    uint32_t _dhcpTimeoutMs;
    uint32_t _responseTimeoutMs;
    uint8_t _retransmissionCount;

    bool _beginAttempted;
    bool _ready;
    JWPLCEthernetRuntimeState _runtimeState;
    JWPLCEthernetError _lastError;
    uint32_t _lastAutoAttemptMs;
    uint32_t _lastL2RefreshMs;

    void generateDefaultMac();
    void resetHardwareIfNeeded();
    bool prepareSPI();
    bool acquireBus(uint32_t timeoutMs);
    void releaseBus();
    void setError(JWPLCEthernetError error);
    void clearError();
    void setRuntimeState(JWPLCEthernetRuntimeState state);
    bool finishNetworkConfiguration();

    // Debe llamarse únicamente con ownership del mutex SPI.
    // Es best-effort: un fallo no invalida el estado READY.
    bool serviceL2RefreshLocked(uint32_t now);
};

extern JWPLC_EthernetClass JWPLC_Ethernet;

#endif // JWPLC_ETHERNET_H
