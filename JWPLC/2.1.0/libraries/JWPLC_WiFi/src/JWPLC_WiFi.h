// JWPLC_WiFi: WiFi del JWPLC Basic con la misma forma de uso que JWPLC_Ethernet.
//
//   #include <JWPLC_WiFi.h>
//   void setup() { JWPLC_WiFi.connect("MiRed", "MiClave"); }
//   void loop()  { if (JWPLC_WiFi.isReady()) { ... } }
//
// - connect() no bloquea: la conexión, la IP y las reconexiones corren en segundo
//   plano (tarea propia en el núcleo 0). El loop() del sketch nunca espera a la red.
// - Si la red se cae o el router se reinicia, vuelve a conectar solo.
// - statusString() dice por qué no conecta: clave incorrecta, red no encontrada, etc.
// - Junto con JWPLC_Red, el mismo sketch puede salir por cable o por WiFi.
// - startAccessPoint() abre la red propia del PLC y qrText() da su QR para el HMI Designer.
//
// JWPLC Sim todavía no simula la radio: un sketch con esta librería compila solo para la placa.
#pragma once

#include <Arduino.h>
#include <IPAddress.h>

// Estado de la conexión (state()).
const uint8_t WIFI_STATE_OFF = 0;            // sin connect() o tras disconnect()
const uint8_t WIFI_STATE_CONNECTING = 1;     // buscando la red o esperando IP
const uint8_t WIFI_STATE_READY = 2;          // conectado y con IP
const uint8_t WIFI_STATE_WRONG_PASSWORD = 3; // la red rechazó la clave
const uint8_t WIFI_STATE_NO_NETWORK = 4;     // no se encuentra la red (nombre o alcance)
const uint8_t WIFI_STATE_LOST = 5;           // estaba conectado y se perdió; reintentando

class JWPLC_WiFiClass
{
public:
    // Conecta a la red (DHCP salvo que se llame antes a setStaticIP()). Devuelve false si el
    // nombre está vacío o es demasiado largo (máx. 32) o la clave tiene más de 63 caracteres.

    /// Conecta a la red WiFi (DHCP salvo setStaticIP antes). false si el nombre está vacío o pasa de 32, o la clave de 63.
    bool connect(const char *network, const char *password = "");
    /// Conecta a la red WiFi (DHCP salvo setStaticIP antes). false si el nombre está vacío o pasa de 32, o la clave de 63.
    bool connect(const String &network, const String &password);
    /// Se desconecta de la red WiFi y deja de reintentar.
    void disconnect();

    /// Dirección: DHCP (por defecto) o fija. Se aplica en la próxima conexión.
    void useDHCP();
    /// Dirección fija: ip, puerta de enlace, máscara y DNS. Se aplica en la próxima conexión.
    void setStaticIP(IPAddress ip, IPAddress gateway, IPAddress subnet, IPAddress dns);
    /// Nombre del equipo en la red (por defecto "jwplc-" + 4 hex de la MAC).
    void setHostname(const char *name);

    /// true si está conectado y con IP.
    bool isReady();
    /// Estado: WIFI_STATE_OFF, _CONNECTING, _READY, _WRONG_PASSWORD, _NO_NETWORK o _LOST.
    uint8_t state();
    /// Estado en texto, para mostrarlo en pantalla o en Serial.
    const char *statusString();
    /// Nombre de la red pedida en connect().
    const char *network();

    /// IP del PLC en la red WiFi.
    IPAddress localIP();
    /// Puerta de enlace de la red WiFi.
    IPAddress gatewayIP();
    /// Máscara de subred de la red WiFi.
    IPAddress subnetMask();
    /// Servidor DNS de la red WiFi.
    IPAddress dnsServerIP();
    /// MAC del WiFi en texto, p. ej. "24:0A:C4:12:34:56".
    String macAddress();

    // Señal: RSSI en dBm (0 sin conexión) y porcentaje aproximado 0-100.

    /// Señal en dBm (0 sin conexión).
    int32_t rssi();
    /// Señal aproximada de 0 a 100 %.
    uint8_t signalPercent();

    /// Cuántas veces se volvió a conectar desde el primer connect().
    uint32_t reconnects();

    /// Imprime el estado completo del WiFi: printStatus(Serial).
    void printStatus(Stream &out);

    // Punto de acceso propio (red del PLC, p. ej. portal de descarga o configuración desde el
    // celular). Puede estar a la vez que connect(). IP del PLC en su red: 192.168.4.1.
    // Devuelve false si el nombre está vacío o pasa de 32 caracteres, o si la clave no está vacía
    // y no tiene entre 8 y 63 caracteres (WPA2). Clave vacía = red abierta.

    /// Crea la red propia del PLC (IP 192.168.4.1). Clave vacía = abierta; si no, de 8 a 63 caracteres.
    bool startAccessPoint(const char *network, const char *password = "");
    /// Crea la red propia del PLC (IP 192.168.4.1). Clave vacía = abierta; si no, de 8 a 63 caracteres.
    bool startAccessPoint(const String &network, const String &password);
    /// Apaga la red propia del PLC.
    void stopAccessPoint();
    /// true si la red propia del PLC está activa.
    bool accessPointReady();
    /// Nombre de la red propia del PLC.
    const char *accessPointNetwork();
    /// IP del PLC en su red propia (192.168.4.1).
    IPAddress accessPointIP();
    /// Cuántos equipos están conectados a la red propia del PLC.
    uint8_t accessPointClients();

    /// Texto para el QR «unirse a la red» del punto de acceso, en el mismo formato que el preset
    /// WIFI del HMI Designer: WIFI:T:WPA;S:<red>;P:<clave>;; (o T:nopass). Vacío sin punto de acceso.
    /// Para un QR VARIABLE del Designer: JWPLC_WiFi.qrText().toCharArray(qrTexto, sizeof(qrTexto));
    String qrText();

    // Interno (tarea y eventos).

    /// Uso interno de la librería: no llamar desde el sketch.
    void serviceInternal();
    /// Uso interno de la librería: no llamar desde el sketch.
    void onEventInternal(int32_t event, uint8_t reason);

private:
    void startTaskIfNeeded();
    void beginAttempt();

    char network_[33] = "";
    char password_[64] = "";
    char hostname_[33] = "";
    bool wanted_ = false;
    bool staticIp_ = false;
    IPAddress ip_, gateway_, subnet_, dns_;
    volatile uint8_t state_ = WIFI_STATE_OFF;
    volatile bool hadIp_ = false;
    volatile uint32_t lastAttemptMs_ = 0;
    volatile uint32_t reconnects_ = 0;
    volatile bool restart_ = false;
    bool eventsHooked_ = false;
    char apNetwork_[33] = "";
    char apPassword_[64] = "";
    volatile bool apOn_ = false;
    void *task_ = nullptr;
};

extern JWPLC_WiFiClass JWPLC_WiFi;
