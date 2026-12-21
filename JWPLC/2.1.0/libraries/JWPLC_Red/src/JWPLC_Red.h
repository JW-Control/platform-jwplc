// JWPLC_Red: cable o WiFi con el mismo código.
//
//   #include <JWPLC_Red.h>
//   #include <JWPLC_WiFi.h>        // solo si se usará WiFi
//
//   JWPLC_RedClient cliente;      // cliente TCP: sale por la red activa
//
//   void setup()
//   {
//       JWPLC_WiFi.connect("MiRed", "MiClave");
//       JWPLC_Red.useAuto();      // cable si está conectado; si no, WiFi
//   }
//
//   void loop()
//   {
//       if (JWPLC_Red.isReady() && cliente.connect("ejemplo.com", 80)) { ... }
//   }
//
// - Modos: useEthernet(), useWiFi() o useAuto() (por defecto: Ethernet, como hasta ahora).
// - JWPLC_RedClient es un Client de Arduino: sirve para cualquier protocolo sobre TCP (HTTP,
//   MQTT, JW Cloud) y se puede pasar a librerías que reciben un Client.
// - La red se elige al abrir cada conexión: si en modo automático se desenchufa el cable, la
//   próxima conexión sale por WiFi sin tocar el sketch.
// - WiFi es opcional: sin #include <JWPLC_WiFi.h> la librería solo usa el cable y no agrega la
//   pila WiFi al programa. Así también corre en JWPLC Sim, que hoy simula solo el W5500.
// - JWPLC_RedServer escucha un puerto por cable, por WiFi o por los dos (modo automático) y entrega
//   cada conexión nueva como JWPLC_RedClient. Lo usan JWPLC_Web y Modbus TCP esclavo.
// - Como EthernetClient y WiFiClient, el cliente no cierra la conexión al salir de su ámbito:
//   hay que llamar a stop().
// - JWPLC_RedUDP es un UDP de Arduino que sale por la red activa al hacer begin() (NTP, mensajes
//   UDP, descubrimiento). Usa un socket del W5500 mientras está abierto.
#pragma once

#include <Arduino.h>
#include <Client.h>
#include <IPAddress.h>
#include <JWPLC_Ethernet.h>
#include <Udp.h>

// Modo elegido (mode()).
const uint8_t RED_MODE_ETHERNET = 1;
const uint8_t RED_MODE_WIFI = 2;
const uint8_t RED_MODE_AUTO = 3;

// Red por la que sale ahora (active()).
const uint8_t RED_NONE = 0;
const uint8_t RED_ETHERNET = 1;
const uint8_t RED_WIFI = 2;

class JWPLC_RedClass
{
public:
    /// Las conexiones nuevas (HTTP, MQTT, Cloud…) salen por el cable de red (por defecto).
    void useEthernet();
    /// Las conexiones nuevas salen por WiFi (requiere #include <JWPLC_WiFi.h>).
    void useWiFi();
    /// Elige sola: cable si está conectado; si no, WiFi.
    void useAuto();
    /// Modo elegido: RED_MODE_ETHERNET, RED_MODE_WIFI o RED_MODE_AUTO.
    uint8_t mode();

    /// Red que se usaría para una conexión nueva ahora mismo (RED_NONE si ninguna está lista).
    uint8_t active();
    /// Nombre de la red activa: "Ethernet", "WiFi" o "Sin red".
    const char *activeName();
    /// true si hay alguna red lista para conectar.
    bool isReady();
    /// IP del equipo en la red activa.
    IPAddress localIP();

    /// true si el sketch incluye JWPLC_WiFi.h.
    bool wifiAvailable();
    /// true si el cable de red tiene IP.
    bool ethernetReady();
    /// true si el WiFi está conectado y tiene IP.
    bool wifiReady();

    /// Imprime el estado de las redes, p. ej. JWPLC_Red.printStatus(Serial).
    void printStatus(Stream &out);

private:
    volatile uint8_t mode_ = RED_MODE_ETHERNET;
};

extern JWPLC_RedClass JWPLC_Red;

// Cliente TCP que sale por la red activa al momento de connect(), o conexión aceptada por
// JWPLC_RedServer. Se puede copiar y devolver por valor, como EthernetClient.
class JWPLC_RedClient : public Client
{
public:
    JWPLC_RedClient();
    JWPLC_RedClient(const JWPLC_RedClient &other);
    JWPLC_RedClient &operator=(const JWPLC_RedClient &other);
    ~JWPLC_RedClient();

    /// Conecta por TCP (por IP o por nombre) usando la red activa de JWPLC_Red. Devuelve 1 si conectó.
    int connect(IPAddress ip, uint16_t port) override;
    /// Conecta por TCP (por IP o por nombre) usando la red activa de JWPLC_Red. Devuelve 1 si conectó.
    int connect(const char *host, uint16_t port) override;
    /// Envía bytes por la conexión.
    size_t write(uint8_t b) override;
    /// Envía bytes por la conexión.
    size_t write(const uint8_t *buf, size_t size) override;
    /// Bytes recibidos listos para leer.
    int available() override;
    /// Lee un byte (o un bloque en buf); -1 si no hay datos.
    int read() override;
    /// Lee un byte (o un bloque en buf); -1 si no hay datos.
    int read(uint8_t *buf, size_t size) override;
    /// Mira el siguiente byte sin sacarlo.
    int peek() override;
    /// Espera a que salga lo enviado.
    void flush() override;
    /// Cierra la conexión.
    void stop() override;
    /// 1 si la conexión sigue abierta.
    uint8_t connected() override;
    operator bool() override;
    using Print::write;

    /// Red por la que va la conexión actual (RED_NONE si no hay).
    uint8_t network();

    // Interno (JWPLC_RedServer).
    /// Uso interno de la librería: no llamar desde el sketch.
    void adoptEthernetInternal(const EthernetClient &c);
    /// Uso interno de la librería: no llamar desde el sketch.
    void adoptWiFiInternal(Client *c);

private:
    Client *current();
    void releaseWiFi();

    EthernetClient ethernet_;
    Client *wifi_ = nullptr; // WiFiClient propio (se crea con el enganche de JWPLC_WiFi)
    uint8_t network_ = RED_NONE;
};

// Servidor TCP en un puerto, por cable, WiFi o los dos según el modo de JWPLC_Red:
//   useEthernet() → solo cable · useWiFi() → solo WiFi (red del router o punto de acceso propio)
//   useAuto()     → los dos a la vez, con un socket escuchando en cada red.
//
//   JWPLC_RedServer servidor(80);
//   void setup() { servidor.begin(); }
//   void loop()
//   {
//       JWPLC_RedClient c = servidor.available();
//       if (c) { ... c.stop(); }
//   }
//
// available() nunca espera: entrega cada conexión nueva una sola vez (o un cliente vacío).
// Si el cable se desenchufa o la WiFi se cae, vuelve a escuchar sola cuando la red regresa.
class JWPLC_RedServer
{
public:
    explicit JWPLC_RedServer(uint16_t port = 80);
    ~JWPLC_RedServer();

    /// Empieza a escuchar en el puerto (por cable, WiFi o ambos según JWPLC_Red).
    void begin();
    /// Empieza a escuchar en el puerto (por cable, WiFi o ambos según JWPLC_Red).
    void begin(uint16_t port);
    /// Deja de escuchar.
    void end();

    /// Cliente que se conectó y tiene datos (vacío si no hay): if (JWPLC_RedClient c = servidor.available()) …
    JWPLC_RedClient available();

    /// Puerto en que escucha.
    uint16_t port();
    /// true si escucha por cable.
    bool listeningEthernet();
    /// true si escucha por WiFi.
    bool listeningWiFi();

private:
    bool wantEthernet();
    bool wantWiFi();
    void serviceListeners();
    bool acceptEthernet(JWPLC_RedClient &out);
    bool acceptWiFi(JWPLC_RedClient &out);

    uint16_t port_;
    bool started_ = false;
    EthernetServer *ethernet_ = nullptr;
    bool ethernetListening_ = false;
    void *wifi_ = nullptr; // WiFiServer (enganche de JWPLC_WiFi)
    bool wifiListening_ = false;
    bool preferWiFi_ = false; // alterna para atender las dos redes por igual
};

// UDP por la red activa al momento de begin(): EthernetUDP por cable o WiFiUDP por WiFi.
//
//   JWPLC_RedUDP udp;
//   udp.begin(0);                                  // puerto local libre (0 = cualquiera)
//   udp.beginPacket("pool.ntp.org", 123); udp.write(datos, 48); udp.endPacket();
//   if (udp.parsePacket() > 0) { udp.read(respuesta, 48); }
//   udp.stop();
//
// Si la red cambia (se desenchufa el cable en modo automático), hay que volver a llamar a begin().
class JWPLC_RedUDP : public UDP
{
public:
    JWPLC_RedUDP();
    ~JWPLC_RedUDP();

    /// Abre el puerto UDP local. Devuelve 1 si quedó abierto.
    uint8_t begin(uint16_t port) override;
    /// Cierra el puerto UDP.
    void stop() override;

    /// Empieza un paquete hacia ip (o nombre) y puerto.
    int beginPacket(IPAddress ip, uint16_t port) override;
    /// Empieza un paquete hacia ip (o nombre) y puerto.
    int beginPacket(const char *host, uint16_t port) override;
    /// Envía el paquete armado. Devuelve 1 si salió.
    int endPacket() override;
    /// Agrega bytes al paquete.
    size_t write(uint8_t b) override;
    /// Agrega bytes al paquete.
    size_t write(const uint8_t *buf, size_t size) override;
    using Print::write;

    /// Revisa si llegó un paquete: devuelve su tamaño (0 si no hay).
    int parsePacket() override;
    /// Bytes que quedan por leer del paquete.
    int available() override;
    /// Lee un byte (o un bloque en buf) del paquete.
    int read() override;
    /// Lee un byte (o un bloque en buf) del paquete.
    int read(unsigned char *buf, size_t len) override;
    /// Lee un byte (o un bloque en buf) del paquete.
    int read(char *buf, size_t len) override;
    /// Mira el siguiente byte sin sacarlo.
    int peek() override;
    /// Descarta lo que queda del paquete.
    void flush() override;

    /// IP de quien envió el paquete.
    IPAddress remoteIP() override;
    /// Puerto de quien envió el paquete.
    uint16_t remotePort() override;

    /// Red por la que quedó abierto (RED_NONE si no hay).
    uint8_t network();

private:
    JWPLC_RedUDP(const JWPLC_RedUDP &) = delete;
    JWPLC_RedUDP &operator=(const JWPLC_RedUDP &) = delete;
    UDP *current();

    EthernetUDP ethernet_;
    UDP *wifi_ = nullptr; // WiFiUDP propio (enganche de JWPLC_WiFi)
    uint8_t network_ = RED_NONE;
};
