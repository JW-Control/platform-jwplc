/*
  JWPLC_Recovery: firmware de la partición factory del JWPLC Basic (plan A21 §3.2).

  Recibe el programa por Ethernet (Modbus TCP, puerto 502, códigos 0x64-0x6D) y lo escribe en app0. Una subida por red
  entra sin confirmar; restaurar una versión de la microSD pide OK en la placa. Responde a la búsqueda JWPLC_DISCOVER_V1 (UDP 54880) con
  run=recovery. En el puerto 80 sirve una página para ver, restaurar y cargar programas (rec_http.h, A22-7). La lógica del protocolo está en rec_protocol.cpp (probada en la PC); aquí va lo de la placa.

  Se compila con la tabla jwplc_app_recovery_4mb (v2) o jwplc_v3_app_recovery_16mb (v3) y se graba en la partición factory. Nunca se actualiza a sí misma
  por red. La pantalla de inicio es la lista de programas; ESC arranca el programa actual.

  Factory mínima (A21, A21_TCP_FACTORY_MINIMA_20261210.md): se compila con el core desde la fuente y
  -DJWPLC_RECOVERY_BUILD (tools/jwplc-recovery/build-recovery.cjs). Así no se enlazan JWPLC_Display, I2C, RTC, FRAM,
  RS-485 ni la UART: EN_IO queda en 0 (salidas apagadas) y la pantalla la dibuja este sketch con JWPLC_TFT.
  Compilar con -DJWREC_DEV_AUTO_OK acepta las restauraciones sin la botonera y con -DJWREC_SERIAL_LOG escribe por
  Serial: solo para el banco, nunca para publicar.
*/
#include <Arduino.h>
#include <JWPLC_GlobalPeripherals.h>
#include <JWPLC_TFT.h>
#include <Preferences.h>
#include <JWPLC_Ethernet.h>
#include <JWPLC_SysConfig.h>
#include <esp_image_format.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>

#include "rec_history.h"
#include "rec_http.h"
#include "rec_ota.h"
#include "rec_page.h"
#include "rec_protocol.h"

using namespace jwrec;

namespace
{
constexpr uint16_t MB_PORT = 502;
constexpr uint16_t WEB_PORT = 80;
constexpr uint16_t DISCOVERY_PORT = 54880;
constexpr uint32_t WEB_IDLE_MS = 5000; // conexión abierta sin pedir nada (el navegador las abre por adelantado)
constexpr uint32_t DHCP_FALLBACK_MS = 15000;
constexpr uint32_t MB_FRAME_TIMEOUT_MS = 1000;
constexpr uint8_t MBAP = 7;
const uint8_t FACTORY_IP[4] = {192, 168, 1, 250};
const uint8_t FACTORY_MASK[4] = {255, 255, 255, 0};
const uint8_t DEFAULT_MAC[6] = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x01};

// ---------------------------------------------------------------- red
struct NetConfig
{
    bool saved = false;
    bool dhcp = true;
    uint8_t ip[4] = {0, 0, 0, 0};
    uint8_t mask[4] = {255, 255, 255, 0};
    uint8_t gw[4] = {0, 0, 0, 0};
    uint8_t dns[4] = {0, 0, 0, 0};
    uint8_t mac[6] = {0, 0, 0, 0, 0, 0};
};

NetConfig net;
bool netFallback = false;
bool netUp = false;
uint32_t netStartMs = 0;
EthernetServer server(MB_PORT);
EthernetServer webServer(WEB_PORT);
EthernetUDP discovery;

struct Rx
{
    uint8_t buf[MBAP + MAX_PDU];
    uint16_t len;
    uint16_t port;
    uint32_t ip; // remoteIP/remotePort devuelven 0 si el bus SPI (SD, TFT) está ocupado: se guardan por socket
    uint32_t lastMs;
};
Rx rx[MAX_SOCK_NUM];

// Conexiones de la página web. Los 8 sockets del W5500 se reparten con Modbus, la búsqueda y el DHCP.
struct WebSlot
{
    EthernetClient client;
    WebRequest req;
    uint32_t lastMs = 0;
    bool open = false;
};
constexpr uint8_t WEB_SLOTS = 3;
WebSlot web[WEB_SLOTS];

// ---------------------------------------------------------------- estado que lee la pantalla
struct UiState
{
    volatile bool confirm = false;
    volatile bool confirmRestore = false;
    volatile uint32_t confirmIp = 0;
    volatile uint32_t confirmSize = 0;
    volatile uint16_t confirmId = 0;
    volatile uint32_t confirmMs = 0;
    volatile uint32_t revision = 0;
    // La TFT dibuja con el bus SPI tomado: ahí no se puede hablar con el W5500 (esperaría 20 ms al mismo bus).
    // El loop deja la red ya leída para la pantalla.
    volatile uint32_t ip = 0;
    volatile bool dhcp = false;
    volatile bool histReady = false;
    volatile bool leaving = false; // ESC: arranca el programa de app0
};
UiState ui;

// Menú de la placa. Lo arma el loop; la pantalla solo dibuja estas cadenas.
enum View : uint8_t
{
    VIEW_LIST = 0, // el programa actual y las versiones de la microSD
    VIEW_ASK,      // revisar antes de restaurar o arrancar
    VIEW_STATUS,   // carga, restauración, pedido de la red o error
    VIEW_SAFE,     // llegó por el modo seguro del programa: por qué se detuvo (v3, A22_11)
};

// Modo seguro (core main.cpp, v3): el programa se cayó 3 veces seguidas y dejó en «jwrec» el motivo, la causa
// de la última caída y el tiempo del vigilante. Se lee y se borra al arrancar; la pantalla se muestra una vez.
struct SafeStop
{
    uint8_t causa = 0;    // 1 loop() trabado, 2 loop1() trabado, 3 error del programa, 4 watchdog del sistema
    uint32_t limite = 0;  // ms del vigilante (Herramientas)
};
SafeStop safeStop;
constexpr uint8_t MENU_ROWS = 6; // máximo; las que entran salen del alto de la TFT
struct MenuRow
{
    char title[28];
    char info[48];
    uint16_t tone;
};
struct Menu
{
    volatile uint8_t view = VIEW_LIST;
    volatile uint32_t rev = 0;
    uint8_t sel = 0;   // 0 = programa actual; luego las versiones, de la más nueva a la más vieja
    uint8_t top = 0;   // primera fila visible
    uint8_t total = 1;
    uint8_t rows = 0;  // filas visibles armadas
    MenuRow row[MENU_ROWS];
    MenuRow ask;       // la versión a restaurar o el programa a arrancar
    MenuRow now;       // el programa actual, para comparar
    uint16_t askId = 0; // 0 = arrancar el programa actual
};
Menu menu;

// Colores de CONFIG (JWPLC_UIMenuBar en JWPLC_UI_Menu.h).
constexpr uint16_t COL_FOCUS = 0x0988;
constexpr uint16_t COL_ACCENT = 0x66DF;
constexpr uint16_t COL_HEAD = 0x1187;
constexpr uint16_t COL_TEXT = 0xF7BE;
constexpr uint16_t COL_MUTED = 0xA597;
constexpr uint16_t COL_AMBER = 0xFDE8;
constexpr uint16_t COL_GREEN = 0x572E;
constexpr uint16_t COL_RED = 0xFB0C;
constexpr uint16_t COL_EDIT = 0x5182;
constexpr uint16_t COL_LINE = 0x31E8;

// La TFT mide 320x170 (v2) o 320x240 (v3). setup() lee el alto real y de ahí salen el pie y las filas.
constexpr int16_t HEADER_H = 42;
constexpr int16_t FOOT_H = 25;
constexpr int16_t LIST_Y = 44;
constexpr int16_t ROW_H = 34;
constexpr int16_t TEXT_X = 18;
constexpr int16_t EDGE_X = 302;
int16_t screenH = 170;
int16_t footY = 145;
uint8_t visibleRows = 2;

uint32_t ipToU32(IPAddress ip)
{
    return (uint32_t)ip[0] << 24 | (uint32_t)ip[1] << 16 | (uint32_t)ip[2] << 8 | ip[3];
}

void formatIp(char *out, size_t n, uint32_t ip)
{
    snprintf(out, n, "%u.%u.%u.%u", (unsigned)(ip >> 24), (unsigned)(ip >> 16 & 0xFF), (unsigned)(ip >> 8 & 0xFF),
             (unsigned)(ip & 0xFF));
}

// ---------------------------------------------------------------- plataforma ESP32
class EspPlatform : public Platform
{
public:
    void begin()
    {
        _app0 = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
        refreshApp0();
    }

    uint32_t millis() override { return ::millis(); }
    uint32_t app0Capacity() override { return _app0 ? _app0->size : 0; }
    uint8_t app0State() override { return _app0State; }

    void refreshApp0()
    {
        _app0State = APP0_EMPTY;
        if (_app0 == nullptr)
            return;
        esp_partition_pos_t pos = {_app0->address, _app0->size};
        esp_image_metadata_t md;
        if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &pos, &md) != ESP_OK)
            return;
        esp_ota_img_states_t st;
        const bool aborted = esp_ota_get_state_partition(_app0, &st) == ESP_OK &&
                             (st == ESP_OTA_IMG_ABORTED || st == ESP_OTA_IMG_INVALID);
        _app0State = aborted ? APP0_ABORTED : APP0_VALID;
    }

    bool fwBegin(uint32_t size) override
    {
        if (_app0 == nullptr)
            return false;
        (void)size;
        // Borra a medida que escribe: app0 queda intacto hasta el primer bloque y nada bloquea segundos aquí.
        _app0State = APP0_EMPTY;
        return esp_ota_begin(_app0, OTA_WITH_SEQUENTIAL_WRITES, &_ota) == ESP_OK;
    }
    bool fwAccepts(const uint8_t *data, size_t len) override { return imageIsForThisChip(data, len); }
    bool fwWrite(const uint8_t *data, size_t len) override { return esp_ota_write(_ota, data, len) == ESP_OK; }
    bool fwEnd() override
    {
        const bool ok = esp_ota_end(_ota) == ESP_OK;
        _ota = 0;
        refreshApp0();
        return ok;
    }
    void fwAbort() override
    {
        if (_ota != 0)
            esp_ota_abort(_ota);
        _ota = 0;
        refreshApp0();
    }
    bool bootApp0() override
    {
        if (_app0 == nullptr)
            return false;
        // Con una sola partición OTA, esp_ota_set_boot_partition(app0) escribe la secuencia 1 en el otro sector de
        // otadata. Si se llegó aquí porque app0 no arrancaba, otadata sigue como lo dejó la subida USB (boot_app0.bin:
        // sector 0, secuencia 1, sin estado): empatan, el bootloader elige el sector 0 y el programa nuevo arranca sin
        // PENDING_VERIFY, es decir, sin rollback. Elegir antes la factory borra otadata, y así la entrada nueva (sector
        // 0, estado NEW) es la única. Si se corta la energía entre las dos llamadas, arranca la factory.
        const esp_partition_t *factory =
            esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
        if (factory != nullptr)
            (void)esp_ota_set_boot_partition(factory);
        return esp_ota_set_boot_partition(_app0) == ESP_OK;
    }
    void restartIn(uint32_t ms) override { _restartAt = ::millis() + ms; }
    bool restartDue() const { return _restartAt != 0 && (int32_t)(::millis() - _restartAt) >= 0; }

    void askConfirm(uint32_t ip, bool restore, uint16_t id, uint32_t size) override
    {
        ui.confirmIp = ip;
        ui.confirmRestore = restore;
        ui.confirmId = id;
        ui.confirmSize = size;
        ui.confirmMs = ::millis();
        ui.confirm = true;
        ui.revision++;
        char ipText[16];
        formatIp(ipText, sizeof(ipText), ip);
        REC_LOGF("[REC] %s pedido desde %s: OK en la placa para seguir\r\n", restore ? "restaurar" : "subir", ipText);
    }
    void endConfirm() override
    {
        ui.confirm = false;
        ui.revision++;
    }

    bool histReady() override { return history.ready(); }
    bool histBegin(const Upload &up) override { return history.begin(up, _app0); }
    bool histWrite(uint8_t stream, const uint8_t *data, size_t len) override
    {
        return history.write(stream, data, len);
    }
    bool histCommit(const Upload &up) override { return history.commit(up); }
    void histAbort() override { history.abort(); }
    uint8_t histList(uint8_t from, uint8_t *out, size_t cap, size_t &len, uint8_t &total, uint8_t &count) override
    {
        return history.list(from, out, cap, len, total, count);
    }
    uint8_t histRead(uint16_t id, uint8_t stream, uint32_t offset, uint8_t *out, size_t want, size_t &got,
                     uint32_t &total) override
    {
        return history.read(id, stream, offset, out, want, got, total);
    }
    uint8_t histCheck(uint16_t id) override { return history.check(id); }
    uint8_t histRestore(uint16_t id) override
    {
        const uint8_t st = history.restore(id, _app0);
        refreshApp0();
        return st;
    }
    uint8_t histDelete(uint16_t id) override { return history.remove(id, _app0); }

    void onChange() override { ui.revision++; }

    // A21 C4: PIN de la placa (JWPLC_SysConfig, NVS jwcfg) para el historial por la red.
    bool pinRequired() override { return !JWPLC_SysConfig.pinIsDefault(); }
    bool checkPin(const char *pin) override { return JWPLC_SysConfig.checkPin(pin); }

    History history;

private:
    const esp_partition_t *_app0 = nullptr;
    esp_ota_handle_t _ota = 0;
    uint8_t _app0State = APP0_EMPTY;
    uint32_t _restartAt = 0;
};

EspPlatform platform;
Protocol proto(platform);

// ---------------------------------------------------------------- red: arranque, Modbus TCP, búsqueda
void loadNetConfig()
{
    // Sin "jwnet" (el programa nunca usó la red) no se sale: abajo se cargan el PIN y la red de la placa (jwcfg) y la MAC.
    Preferences nvs;
    if (nvs.begin("jwnet", true))
    {
        if (nvs.isKey("ip") && nvs.getBytesLength("ip") == 4)
        {
            net.saved = true;
            net.dhcp = nvs.getUChar("mode", 0) == 0;
            nvs.getBytes("ip", net.ip, 4);
            nvs.getBytes("mask", net.mask, 4);
            nvs.getBytes("gw", net.gw, 4);
            nvs.getBytes("dns", net.dns, 4);
        }
        if (nvs.isKey("mac") && nvs.getBytesLength("mac") == 6)
            nvs.getBytes("mac", net.mac, 6);
        nvs.end();
    }

    // A21 C4: si la red la manda la placa (pantalla de sistema, NVS jwcfg), esa gana sobre jwnet: así la
    // recuperación queda en la misma IP aunque el programa no haya llegado a copiarla a jwnet.
    if (JWPLC_SysConfig.begin() && JWPLC_SysConfig.netFromBoard())
    {
        const jwcfg::NetConfig &n = JWPLC_SysConfig.net();
        net.saved = true;
        net.dhcp = n.dhcp;
        memcpy(net.ip, n.ip, 4);
        memcpy(net.mask, n.mask, 4);
        memcpy(net.gw, n.gw, 4);
        memcpy(net.dns, n.dns, 4);
        REC_LOGF("[REC] red de la placa (jwcfg)\r\n");
    }
    // Sin MAC guardada: la Ethernet propia del ESP32 (la misma que usa el programa), no DE:AD:BE:EF:00:01.
    bool macSet = false;
    for (uint8_t b : net.mac)
        macSet |= b != 0;
    if (!macSet)
        JWPLC_SysConfig.ethernetMac(net.mac);
}

void startNet()
{
    bool macSet = false;
    for (uint8_t b : net.mac)
        macSet |= b != 0;
    const uint8_t *mac = macSet ? net.mac : DEFAULT_MAC;
    if (net.saved && !net.dhcp)
    {
        JWPLC_Ethernet.setMac(mac);
        JWPLC_Ethernet.begin(IPAddress(net.ip), IPAddress(net.dns), IPAddress(net.gw), IPAddress(net.mask));
    }
    else
    {
        JWPLC_Ethernet.useDHCP();
        JWPLC_Ethernet.begin(mac);
    }
    netStartMs = millis();
}

void netService()
{
    const bool up = JWPLC_Ethernet.isReady();
    static uint32_t lastIpMs;
    if (up && millis() - lastIpMs >= 1000)
    {
        lastIpMs = millis();
        const uint32_t ip = ipToU32(JWPLC_Ethernet.localIP());
        if (ip != 0 && ip != ui.ip)
        {
            ui.dhcp = JWPLC_Ethernet.mode() == JWPLC_ETH_MODE_DHCP;
            ui.ip = ip;
            ui.revision++;
        }
    }
    // El plazo del DHCP cuenta desde que hay cable. Al quitarlo se empieza de cero, también desde la IP de fábrica: con el
    // plazo contado desde el arranque, un corte dejaba el equipo en 192.168.1.250 aunque la red diera otra IP.
    if (!up && (!net.saved || net.dhcp))
    {
        static uint32_t linkMs;
        if (millis() - linkMs >= 250)
        {
            linkMs = millis();
            if (JWPLC_Ethernet.linkStatus() == LinkOFF)
            {
                netStartMs = millis();
                if (netFallback)
                {
                    netFallback = false;
                    JWPLC_Ethernet.useDHCP();
                    REC_LOGF("[REC] sin cable: al volver se pide IP por DHCP\r\n");
                }
            }
        }
    }
    if (!up && !netFallback && (!net.saved || net.dhcp) && millis() - netStartMs >= DHCP_FALLBACK_MS)
    {
        // Sin servidor DHCP: IP de fábrica documentada.
        netFallback = true;
        JWPLC_Ethernet.setMac(net.mac);
        JWPLC_Ethernet.begin(IPAddress(FACTORY_IP), IPAddress(FACTORY_IP), IPAddress(FACTORY_IP),
                             IPAddress(FACTORY_MASK));
        REC_LOGF("[REC] sin DHCP: IP de fábrica 192.168.1.250\r\n");
    }
    if (up == netUp)
        return;
    netUp = up;
    ui.revision++;
    if (up)
    {
        server.begin();
        webServer.begin();
        discovery.begin(DISCOVERY_PORT);
        REC_LOGF("[REC] red lista: %s\r\n", JWPLC_Ethernet.localIP().toString().c_str());
    }
}

void handleClient(EthernetClient &client)
{
    const uint8_t sock = client.getSocketNumber();
    if (sock >= MAX_SOCK_NUM)
        return;
    Rx &r = rx[sock];
    const uint32_t now = millis();
    const uint16_t port = client.remotePort();
    if (port != 0 && port != r.port)
    {
        r.len = 0; // otra conexión en este socket
        r.port = port;
        r.ip = 0;
    }
    if (r.len > 0 && now - r.lastMs >= MB_FRAME_TIMEOUT_MS)
        r.len = 0;
    r.lastMs = now;
    for (int i = 0; r.ip == 0 && i < 5; i++)
        r.ip = ipToU32(client.remoteIP());

    uint16_t need = MBAP;
    for (;;)
    {
        if (r.len >= MBAP)
        {
            const uint16_t pid = be16(r.buf + 2);
            const uint16_t len = be16(r.buf + 4);
            if (pid != 0 || len < 2 || len > MAX_PDU + 1)
            {
                r.len = 0;
                client.stop();
                return;
            }
            need = (uint16_t)(6 + len);
        }
        if (r.len >= need)
            break;
        const int avail = client.available();
        if (avail <= 0)
            return;
        uint16_t chunk = (uint16_t)(need - r.len);
        if ((uint16_t)avail < chunk)
            chunk = (uint16_t)avail;
        const int got = client.read(r.buf + r.len, chunk);
        if (got <= 0)
            return;
        r.len = (uint16_t)(r.len + got);
    }

    uint8_t out[MBAP + MAX_PDU + 8];
    const size_t n = proto.handle(r.buf + MBAP, need - MBAP, r.ip, out + MBAP, MAX_PDU + 8);
    memcpy(out, r.buf, MBAP);
    r.len = 0;
    if (n == 0)
        return;
    put16(out + 4, (uint16_t)(n + 1));
    // write() devuelve 0 si no consiguió el bus SPI: se reintenta un rato para no perder la respuesta.
    size_t sent = 0;
    const uint32_t t0 = millis();
    while (sent < MBAP + n && millis() - t0 < 500)
    {
        const size_t w = client.write(out + sent, MBAP + n - sent);
        if (w == 0)
            delay(1);
        sent += w;
    }
}

void serveModbus()
{
    if (!netUp)
        return;
    EthernetClient client = server.available();
    if (client)
        handleClient(client);
}

bool sendAll(EthernetClient &client, const uint8_t *data, size_t len)
{
    // write() devuelve 0 si no consiguió el bus SPI: se reintenta. El plazo cuenta desde el último avance.
    uint32_t t0 = millis();
    while (len > 0 && millis() - t0 < 1500)
    {
        const size_t w = client.write(data, len < 1024 ? len : 1024);
        if (w == 0)
        {
            if (!client.connected())
                return false;
            delay(1);
            continue;
        }
        data += w;
        len -= w;
        t0 = millis();
    }
    return len == 0;
}

void answerWeb(WebSlot &w)
{
    char head[256];
    char info[256];
    const uint8_t *body = nullptr;
    size_t len = 0;
    const char *type = "application/octet-stream";
    const WebRequest::Route route = w.req.route();
    if (route == WebRequest::ROUTE_PAGE)
    {
        type = "text/html; charset=utf-8";
        body = REC_PAGE_GZ;
        len = sizeof(REC_PAGE_GZ);
    }
    else if (route == WebRequest::ROUTE_INFO)
    {
#if defined(JWPLC_BASIC_V3)
        static const char MODEL[] = "JWPLC Basic v3";
#else
        static const char MODEL[] = "JWPLC Basic v2";
#endif
        type = "application/json";
        // La marca «ota» también tiene que quedar dentro del binario: JWPLC_OTA la busca en esta partición antes de
        // reiniciar aquí. build-recovery.cjs comprueba que esté.
        // «inicio» cambia en cada arranque: con él, «app» y «rst» la página sabe si el equipo no llegó a reiniciarse, si el
        // programa no arrancó o si arrancó y se volvió a pedir la recuperación.
        static const uint32_t bootId = esp_random();
        len = (size_t)snprintf(info, sizeof(info),
                               "{\"recuperacion\":1,\"inicio\":%lu,\"rst\":%u,\"app\":%u,\"placa\":\"%s\",\"chip\":%u,\"max\":%lu,"
                               "\"pin\":%s,\"ota\":\"%s\"}",
                               (unsigned long)bootId, (unsigned)esp_reset_reason(), (unsigned)platform.app0State(), MODEL,
                               (unsigned)CONFIG_IDF_FIRMWARE_CHIP_ID, (unsigned long)platform.app0Capacity(),
                               platform.pinRequired() ? "true" : "false", JWPLC_OTA_RECOVERY_MARK);
        body = (const uint8_t *)info;
    }
    else if (route == WebRequest::ROUTE_API)
    {
        body = w.req.reply();
        len = w.req.replyLen();
    }
    const size_t n = webHead(head, sizeof(head), w.req.status(), type, len, route == WebRequest::ROUTE_PAGE);
    if (sendAll(w.client, (const uint8_t *)head, n) && len > 0)
        (void)sendAll(w.client, body, len);
}

void closeWeb(WebSlot &w)
{
    w.client.setConnectionTimeout(100); // el loop no espera más por un navegador que no cierra su lado
    w.client.stop();
    w.open = false;
}

void serveWeb()
{
    if (!netUp)
        return;
    for (WebSlot &w : web)
    {
        if (!w.open)
        {
            EthernetClient c = webServer.accept();
            if (!c)
                continue;
            w.client = c;
            uint32_t ip = 0;
            for (int i = 0; ip == 0 && i < 5; i++)
                ip = ipToU32(c.remoteIP());
            w.req.begin(ip);
            w.lastMs = millis();
            w.open = true;
        }
        uint8_t buf[512];
        bool done = false;
        // Hasta 4 KB por vuelta: las teclas y la pantalla siguen atendidas durante la carga.
        for (int k = 0; k < 8 && !done; k++)
        {
            const int avail = w.client.available();
            if (avail <= 0)
                break;
            const int got = w.client.read(buf, (size_t)avail < sizeof(buf) ? (size_t)avail : sizeof(buf));
            if (got <= 0)
                break;
            w.lastMs = millis();
            done = w.req.feed(proto, buf, (size_t)got);
        }
        if (done)
        {
            answerWeb(w);
            closeWeb(w);
        }
        else if (millis() - w.lastMs >= WEB_IDLE_MS)
            closeWeb(w);
    }
}

void serveDiscovery()
{
    if (!netUp || discovery.parsePacket() <= 0)
        return;
    char req[40];
    const int len = discovery.read(req, sizeof(req) - 1);
    if (len <= 0)
        return;
    req[len] = 0;
    if (strncmp(req, "JWPLC_DISCOVER_V1", 17) != 0)
        return;
    const IPAddress ip = JWPLC_Ethernet.localIP();
    const uint8_t *m = JWPLC_Ethernet.mac();
    static const char *APP0[] = {"empty", "valid", "aborted"};
    char resp[240];
    snprintf(resp, sizeof(resp),
             "JWPLC_DEVICE_V1;vendor=JW Control;model=JWPLC BASIC;ip=%u.%u.%u.%u;"
             "mac=%02X:%02X:%02X:%02X:%02X:%02X;modbusTcp=1;port=%u;mode=%s;run=recovery;app0=%s;proto=%u",
             ip[0], ip[1], ip[2], ip[3], m[0], m[1], m[2], m[3], m[4], m[5], MB_PORT,
             JWPLC_Ethernet.mode() == JWPLC_ETH_MODE_DHCP ? "DHCP" : "STATIC", APP0[platform.app0State() % 3],
             PROTO_VERSION);
    discovery.beginPacket(discovery.remoteIP(), discovery.remotePort());
    discovery.write((const uint8_t *)resp, strlen(resp));
    discovery.endPacket();
}

// ---------------------------------------------------------------- menú (lo arma el loop; la pantalla solo dibuja)
void formatEntry(MenuRow &r, const HistEntry &e, bool current)
{
    if (e.flags & HFLAG_OTA)
        snprintf(r.title, sizeof(r.title), "%.23s", e.project); // el nombre ya trae la versión
    else if ((e.flags & HFLAG_USB) && e.version <= 1)
        snprintf(r.title, sizeof(r.title), "%.23s", e.project);
    else // número de carga de ese nombre: no es la versión del programa
        snprintf(r.title, sizeof(r.title), "%.19s #%u", e.project, (unsigned)e.version); // 12 px por letra
    char date[20] = "SIN FECHA";
    if (e.unix != 0)
    {
        CivilTime dt;
        civilFromUnix(e.unix, dt);
        snprintf(date, sizeof(date), "%04u/%02u/%02u %02u:%02u", dt.year, dt.month, dt.day, dt.hour, dt.minute);
    }
    snprintf(r.info, sizeof(r.info), "%s  %lu KB%s", date, (unsigned long)((e.fwSize + 1023) / 1024),
             current                    ? "  EN EL PLC"
             : (e.flags & HFLAG_USB) ? "  POR USB"
             : (e.flags & HFLAG_OTA) ? "  POR OTA"
                                     : "");
    r.tone = current ? COL_GREEN : COL_TEXT;
}

const HistEntry *findEntry(uint16_t id)
{
    const History &h = platform.history;
    for (uint8_t i = 0; id != 0 && i < h.count(); i++)
    {
        const HistEntry *e = h.entry(i);
        if (e != nullptr && e->id == id)
            return e;
    }
    return nullptr;
}

// Fila 0: el programa que está en el PLC, tenga o no copia en la microSD.
void formatCurrent(MenuRow &r)
{
    const uint8_t app0 = platform.app0State();
    const HistEntry *e = findEntry(platform.history.currentId());
    if (app0 == APP0_EMPTY)
    {
        strcpy(r.title, "SIN PROGRAMA");
        strcpy(r.info, "CARGUE UNO POR LA RED O ELIJA UNA VERSION");
        r.tone = COL_AMBER;
        return;
    }
    if (e != nullptr)
        formatEntry(r, *e, true);
    else
    {
        strcpy(r.title, "PROGRAMA ACTUAL");
        strcpy(r.info, "SIN COPIA EN LA microSD");
        r.tone = COL_GREEN;
    }
    if (app0 == APP0_ABORTED)
    {
        strcpy(r.info, "NO ARRANCO: ELIJA OTRA VERSION");
        r.tone = COL_AMBER;
    }
}

// Entrada de la fila `item` (1 = la más nueva que no está en el PLC).
const HistEntry *itemEntry(uint8_t item)
{
    const History &h = platform.history;
    for (uint8_t i = 0; item > 0 && i < h.count(); i++)
    {
        const HistEntry *e = h.entry(i);
        if (e == nullptr || (e->id == h.currentId() && platform.app0State() != APP0_EMPTY))
            continue;
        if (--item == 0)
            return e;
    }
    return nullptr;
}

void buildMenu()
{
    uint8_t total = 1;
    while (itemEntry(total) != nullptr)
        total++;
    menu.total = total;
    if (menu.sel >= total)
        menu.sel = (uint8_t)(total - 1);
    if (menu.sel < menu.top)
        menu.top = menu.sel;
    if (menu.sel >= menu.top + visibleRows)
        menu.top = (uint8_t)(menu.sel - visibleRows + 1);
    menu.rows = 0;
    for (uint8_t i = menu.top; i < total && menu.rows < visibleRows; i++)
    {
        MenuRow &r = menu.row[menu.rows++];
        const HistEntry *e = itemEntry(i);
        if (e == nullptr)
            formatCurrent(r);
        else
            formatEntry(r, *e, false);
    }
    menu.rev++;
}

void openView(uint8_t view)
{
    REC_LOGF("[REC] pantalla: %u\r\n", view);
    menu.view = view;
    buildMenu();
}

// ESC: arranca el programa de app0 (si hay uno).
void leaveToProgram()
{
    if (platform.app0State() != APP0_EMPTY && !ui.leaving && platform.bootApp0())
    {
        REC_LOGF("[REC] arranca el programa desde la placa\r\n");
        ui.leaving = true;
        openView(VIEW_STATUS);
        platform.restartIn(RESTART_DELAY_MS);
    }
}

void serviceMenu(bool ok, bool esc, bool up, bool down)
{
    static uint32_t seenRevision = 0xFFFFFFFF;
    const uint8_t ph = proto.phase();
    // Una carga o restauración, de la red o de este menú, ocupa la pantalla. Un error se queda hasta que se lea.
    if (proto.busy() || ph == PH_ERROR)
    {
        if (menu.view != VIEW_STATUS)
        {
            openView(VIEW_STATUS);
            return;
        }
        if (ph == PH_ERROR && (ok || esc))
        {
            proto.clearError();
            openView(VIEW_LIST);
        }
        return;
    }
    if (menu.view == VIEW_STATUS)
        openView(VIEW_LIST);
    else if (seenRevision != ui.revision)
        buildMenu(); // el historial cambió por la red
    seenRevision = ui.revision;

    if (menu.view == VIEW_SAFE)
    {
        if (ok)
            openView(VIEW_LIST);
        else if (esc && platform.app0State() != APP0_EMPTY)
        {
            menu.sel = 0;
            menu.askId = 0;
            formatCurrent(menu.ask);
            formatCurrent(menu.now);
            openView(VIEW_ASK); // arrancar igual, con el aviso de salidas
        }
        return;
    }
    if (menu.view == VIEW_ASK)
    {
        if (esc)
            openView(VIEW_LIST);
        else if (ok && menu.askId == 0)
            leaveToProgram();
        else if (ok)
        {
            const uint8_t st = proto.restoreLocal(menu.askId);
            REC_LOGF("[REC] restaurar version %u desde la placa: %u\r\n", (unsigned)menu.askId, st);
            (void)st;
            openView(VIEW_LIST);
        }
        return;
    }
    if (esc)
        leaveToProgram();
    else if ((up || down) && menu.total > 1)
    {
        menu.sel = (uint8_t)((menu.sel + (down ? 1 : menu.total - 1)) % menu.total);
        buildMenu();
    }
    else if (ok)
    {
        const HistEntry *e = itemEntry(menu.sel);
        if (e == nullptr && platform.app0State() == APP0_EMPTY)
            return;
        menu.askId = e != nullptr ? e->id : 0;
        if (e != nullptr)
            formatEntry(menu.ask, *e, false);
        else
            formatCurrent(menu.ask);
        formatCurrent(menu.now);
        openView(VIEW_ASK);
    }
}

// ---------------------------------------------------------------- botonera
void serviceButtons()
{
    const bool ok = JWPLC_Buttons.pressed(BTN_OK);
    const bool esc = JWPLC_Buttons.pressed(BTN_ESC);
    const bool up = JWPLC_Buttons.pressed(BTN_UP);
    const bool down = JWPLC_Buttons.pressed(BTN_DOWN);
    if (ok || esc || up || down)
        REC_LOGF("[REC] tecla:%s%s%s%s\r\n", ok ? " OK" : "", esc ? " ESC" : "", up ? " ARRIBA" : "",
                 down ? " ABAJO" : "");
    ui.histReady = platform.history.ready();
    if (ui.confirm)
    {
        if (menu.view != VIEW_STATUS)
        {
            // Primero se muestra qué se pide: una tecla pulsada para el menú no debe aceptar el pedido.
            const HistEntry *e = findEntry(ui.confirmId);
            if (ui.confirmRestore && e != nullptr)
                formatEntry(menu.ask, *e, false);
            openView(VIEW_STATUS);
            return;
        }
#if defined(JWREC_DEV_AUTO_OK)
        proto.confirm(true);
        return;
#endif
        if (ok)
            proto.confirm(true);
        else if (esc)
            proto.confirm(false);
        return;
    }
    if (ui.leaving)
        return;
    serviceMenu(ok, esc, up, down);
}

// ---------------------------------------------------------------- pantalla (estilo de CONFIG, dirty refresh)
// Mismo lenguaje que CONFIG (JWPLC_UI_Menu, estilo BAR): cabecera con ruta, título y estado; filas GLCD ×2 con barra a la
// izquierda; pie con lo que hace cada tecla. Aquí no se enlaza JWPLC_Display: por eso se dibuja en este archivo.
struct Drawn
{
    uint8_t view = 0xFF;
    uint8_t phase = 0xFF;
    uint8_t reason = 0xFF;
    bool confirm = false;
    bool leaving = false;
    uint32_t menuRev = 0xFFFFFFFF;
    uint32_t net = 0xFFFFFFFF;
    uint32_t row[MENU_ROWS] = {};
    uint32_t scroll = 0;
    int16_t percent = -1;
    int16_t countdown = -1;
};
Drawn drawn;

const char *reasonText(uint8_t st)
{
    switch (st)
    {
    case ST_REJECTED: return "NO SE CONFIRMO";
    case ST_SHA: return "LOS DATOS NO COINCIDEN";
    case ST_FLASH: return "FALLA AL ESCRIBIR";
    case ST_IMAGE: return "NO ES PARA ESTA PLACA";
    case ST_NO_SESSION: return "SE CORTO LA CARGA";
    case ST_SD: return "FALLA EN LA microSD";
    case ST_NOT_FOUND: return "VERSION NO ENCONTRADA";
    default: return "ERROR";
    }
}

void text(int16_t x, int16_t y, const char *s, uint16_t color, uint16_t bg, uint8_t size)
{
    JWPLC_TFT.setTextSize(size);
    JWPLC_TFT.setTextColor(color, bg);
    JWPLC_TFT.setCursor(x, y);
    JWPLC_TFT.print(s);
}

void textRight(int16_t end, int16_t y, const char *s, uint16_t color, uint16_t bg, uint8_t size)
{
    text((int16_t)(end - (int16_t)strlen(s) * 6 * size), y, s, color, bg, size);
}

void header(const char *title, const char *tag, bool amber)
{
    const uint16_t bg = amber ? COL_EDIT : COL_HEAD;
    JWPLC_TFT.fillRect(0, 0, 320, HEADER_H, bg);
#if defined(JWPLC_BASIC_V3)
    text(TEXT_X, 7, "JWPLC BASIC V3 > RECUPERACION", COL_MUTED, bg, 1);
#else
    text(TEXT_X, 7, "JWPLC BASIC V2 > RECUPERACION", COL_MUTED, bg, 1);
#endif
    text(TEXT_X, 22, title, COL_TEXT, bg, 2);
    textRight(EDGE_X, 22, tag, amber ? COL_AMBER : COL_ACCENT, bg, 2);
}

// Pie: qué hace ESC y qué hace OK.
void footer(const char *esc, const char *ok, uint16_t okColor)
{
    JWPLC_TFT.fillRect(0, footY, 320, (int16_t)(screenH - footY), JWPLC_TFT_BLACK);
    JWPLC_TFT.fillRect(7, footY, 306, 1, COL_LINE);
    text(TEXT_X, (int16_t)(footY + 6), esc, COL_MUTED, JWPLC_TFT_BLACK, 2);
    textRight(EDGE_X, (int16_t)(footY + 6), ok, okColor, JWPLC_TFT_BLACK, 2);
}

// La IP va siempre a la vista: es la que se escribe en el navegador.
void drawNet(bool force)
{
    const uint32_t ip = netUp ? ui.ip : 0;
    if (!force && ip == drawn.net)
        return;
    drawn.net = ip;
    char buf[24] = "SIN RED";
    if (ip != 0)
        formatIp(buf, sizeof(buf), ip);
    JWPLC_TFT.fillRect(214, 5, 106, 12, COL_HEAD);
    textRight(EDGE_X, 7, buf, ip != 0 ? COL_ACCENT : COL_MUTED, COL_HEAD, 1);
}

uint32_t rowKey(const MenuRow &r, bool selected)
{
    uint32_t k = 2166136261u ^ r.tone ^ (selected ? 0x80000000u : 0);
    for (const char *c = r.title; *c; c++)
        k = (k ^ (uint8_t)*c) * 16777619u;
    for (const char *c = r.info; *c; c++)
        k = (k ^ (uint8_t)*c) * 16777619u;
    return k | 1u;
}

void drawRow(int16_t y, const MenuRow &r, bool selected)
{
    const uint16_t bg = selected ? COL_FOCUS : (uint16_t)JWPLC_TFT_BLACK;
    JWPLC_TFT.fillRect(7, y, 306, ROW_H - 2, bg);
    if (selected)
        JWPLC_TFT.fillRect(7, y, 4, ROW_H - 2, COL_ACCENT);
    text(TEXT_X, (int16_t)(y + 3), r.title, r.tone, bg, 2);
    text(TEXT_X, (int16_t)(y + 22), r.info, COL_MUTED, bg, 1);
}

void drawList(bool force)
{
    if (force)
        header("PROGRAMAS", ui.histReady ? "" : "SIN SD", false);
    drawNet(force);
    if (!force && menu.rev == drawn.menuRev)
        return;
    drawn.menuRev = menu.rev;
    for (uint8_t i = 0; i < visibleRows; i++)
    {
        const int16_t y = (int16_t)(LIST_Y + i * ROW_H);
        const bool selected = menu.top + i == menu.sel;
        const uint32_t key = i < menu.rows ? rowKey(menu.row[i], selected) : 0;
        if (!force && key == drawn.row[i])
            continue;
        drawn.row[i] = key;
        if (key != 0)
            drawRow(y, menu.row[i], selected);
        else
            JWPLC_TFT.fillRect(0, y, 316, ROW_H, JWPLC_TFT_BLACK);
    }
    const uint32_t scroll = (uint32_t)menu.total << 8 | menu.top;
    if (force || scroll != drawn.scroll)
    {
        drawn.scroll = scroll;
        const int16_t h = (int16_t)(ROW_H * visibleRows - 2);
        JWPLC_TFT.fillRect(315, LIST_Y, 3, h, menu.total > visibleRows ? COL_LINE : (uint16_t)JWPLC_TFT_BLACK);
        if (menu.total > visibleRows)
            JWPLC_TFT.fillRect(315, (int16_t)(LIST_Y + h * menu.top / menu.total), 3, (int16_t)(h * visibleRows / menu.total),
                               COL_ACCENT);
    }
    const bool program = platform.app0State() != APP0_EMPTY;
    footer(program ? "ESC SALIR" : "", menu.sel > 0 ? "OK REVISAR" : program ? "OK ARRANCAR" : "", COL_ACCENT);
}

// Un programa: rótulo, nombre y fecha con tamaño, con una barra a la izquierda que separa el actual del nuevo.
void drawBlock(int16_t y, int16_t gap, const char *label, const MenuRow &r, uint16_t bar, uint16_t color)
{
    const int16_t h = (int16_t)(34 + 2 * gap);
    JWPLC_TFT.fillRect(7, y, 4, h, bar);
    text(TEXT_X, y, label, COL_MUTED, JWPLC_TFT_BLACK, 1);
    text(TEXT_X, (int16_t)(y + 9 + gap), r.title, color, JWPLC_TFT_BLACK, 2);
    text(TEXT_X, (int16_t)(y + 26 + 2 * gap), r.info, COL_TEXT, JWPLC_TFT_BLACK, 1);
}

void drawAsk()
{
    const bool boot = menu.askId == 0;
    const bool tall = screenH >= 240;
    const int16_t gap = tall ? 4 : 1;
    header(boot ? "ARRANCAR?" : "RESTAURAR?", "CONFIRMAR", true);
    if (boot)
        drawBlock(LIST_Y + (tall ? 14 : 8), gap, "PROGRAMA", menu.ask, COL_ACCENT, COL_ACCENT);
    else
    {
        drawBlock(LIST_Y + (tall ? 10 : 3), gap, "ACTUAL", menu.now, COL_LINE, COL_TEXT);
        drawBlock(LIST_Y + (tall ? 78 : 47), gap, "NUEVO", menu.ask, COL_ACCENT, COL_ACCENT);
    }
    text(TEXT_X, (int16_t)(footY - (tall ? 16 : 11)), "AL ARRANCAR PUEDE ACTIVAR LAS SALIDAS", COL_AMBER, JWPLC_TFT_BLACK, 1);
    footer("ESC VOLVER", boot ? "OK ARRANCAR" : "OK RESTAURAR", COL_AMBER);
}

// Llegó por el modo seguro: motivo, qué pasó y cómo seguir (maqueta aprobada por el propietario el 30/12/2026).
void drawSafe(bool force)
{
    static uint32_t ipDrawn = 0xFFFFFFFF;
    const bool tall = screenH >= 240;
    const int16_t step = tall ? 50 : 34;
    const uint32_t ip = netUp ? ui.ip : 0;
    char ipText[20] = "";
    if (ip != 0)
        formatIp(ipText, sizeof(ipText), ip);
    if (force)
    {
        header("DETENIDO", "MODO SEGURO", true);
        drawNet(true);
        const char *titulo = "CAIDAS SEGUIDAS";
        char info[48] = "EL PROGRAMA SE REINICIO VARIAS VECES";
        switch (safeStop.causa)
        {
        case 1:
        case 2:
        {
            titulo = safeStop.causa == 1 ? "LOOP() TRABADO" : "LOOP1() TRABADO";
            const uint32_t ms = safeStop.limite;
            if (ms >= 1000 && ms % 1000 == 0)
                snprintf(info, sizeof(info), "GIRO MAS DE %lu S SIN TERMINAR NI ESPERAR", (unsigned long)(ms / 1000));
            else if (ms > 0)
                snprintf(info, sizeof(info), "GIRO MAS DE %lu,%lu S SIN TERMINAR NI ESPERAR", (unsigned long)(ms / 1000),
                         (unsigned long)(ms % 1000 / 100));
            else
                snprintf(info, sizeof(info), "GIRO SIN TERMINAR NI ESPERAR");
            break;
        }
        case 3:
            titulo = "ERROR DEL PROGRAMA";
            snprintf(info, sizeof(info), "PUNTERO NULO, DIVISION POR CERO O PILA LLENA");
            break;
        case 4:
            titulo = "WATCHDOG DEL SISTEMA";
            snprintf(info, sizeof(info), "UNA TAREA O INTERRUPCION NO SOLTO EL NUCLEO");
            break;
        }
        MenuRow r = {};
        snprintf(r.title, sizeof(r.title), "%s", titulo);
        snprintf(r.info, sizeof(r.info), "%s", info);
        int16_t y = (int16_t)(LIST_Y + (tall ? 8 : 2));
        drawBlock(y, tall ? 1 : 0, "MOTIVO", r, COL_AMBER, COL_AMBER);
        if (tall)
        {
            y = (int16_t)(y + step);
            snprintf(r.title, sizeof(r.title), "3 CAIDAS SEGUIDAS");
            snprintf(r.info, sizeof(r.info), "POR ESO NO SE ARRANCO. LAS SALIDAS ESTAN EN 0");
            drawBlock(y, 1, "QUE PASO", r, COL_LINE, COL_TEXT);
        }
        footer(platform.app0State() != APP0_EMPTY ? "ESC ARRANCAR" : "", "OK LISTA", COL_ACCENT);
        ipDrawn = 0xFFFFFFFF;
    }
    if (ip == ipDrawn)
        return;
    ipDrawn = ip;
    const int16_t y = (int16_t)(LIST_Y + (tall ? 8 : 2) + (tall ? 2 : 1) * step);
    JWPLC_TFT.fillRect(0, y, 320, tall ? 42 : 36, JWPLC_TFT_BLACK);
    MenuRow r = {};
    snprintf(r.title, sizeof(r.title), "SUBA EL PROGRAMA");
    if (ip != 0)
        snprintf(r.info, sizeof(r.info), "CORREGIDO POR USB, O EN LA WEB %s", ipText);
    else
        snprintf(r.info, sizeof(r.info), "CORREGIDO POR USB O POR RED");
    drawBlock(y, tall ? 1 : 0, "COMO SEGUIR", r, COL_ACCENT, COL_ACCENT);
    drawNet(false);
}

void drawStatus(bool force)
{
    const bool confirm = ui.confirm;
    const bool leaving = ui.leaving;
    const uint8_t ph = proto.phase();
    const uint8_t reason = proto.reason();
    const int16_t y = LIST_Y + 8;
    char buf[40];
    if (force || confirm != drawn.confirm || leaving != drawn.leaving || ph != drawn.phase || reason != drawn.reason)
    {
        JWPLC_TFT.fillRect(0, HEADER_H, 320, (int16_t)(screenH - HEADER_H), JWPLC_TFT_BLACK);
        drawn.confirm = confirm;
        drawn.leaving = leaving;
        drawn.phase = ph;
        drawn.reason = reason;
        drawn.percent = -1;
        drawn.countdown = -1;
        const char *title = "PREPARANDO";
        const char *line = "GUARDANDO COPIA ACTUAL";
        if (leaving || ph == PH_DONE)
        {
            title = leaving ? "ARRANCANDO" : "LISTO";
            line = "REINICIANDO...";
        }
        else if (confirm)
        {
            title = ui.confirmRestore ? "RESTAURAR?" : "CARGAR PROGRAMA?";
            line = ui.confirmRestore ? menu.ask.title : "PROGRAMA NUEVO";
        }
        else if (ph == PH_RECEIVING)
        {
            title = "CARGANDO";
            line = "";
        }
        else if (ph == PH_VERIFYING)
        {
            title = "COMPROBANDO";
            line = "";
        }
        else if (ph == PH_RESTORING)
        {
            title = "RESTAURANDO";
            line = "COPIANDO DE LA microSD";
        }
        else if (ph == PH_ERROR)
        {
            title = "NO SE COMPLETO";
            line = reasonText(reason);
        }
        const bool working = !confirm && ph != PH_ERROR && ph != PH_DONE && !leaving;
        header(title, working ? "NO APAGAR" : "", confirm || working || ph == PH_ERROR);
        text(TEXT_X, y, line, ph == PH_ERROR ? COL_RED : confirm ? COL_ACCENT : COL_TEXT, JWPLC_TFT_BLACK, 2);
        if (confirm)
        {
            char ip[16];
            formatIp(ip, sizeof(ip), ui.confirmIp);
            if (ui.confirmRestore)
                strlcpy(buf, menu.ask.info, sizeof(buf));
            else
                snprintf(buf, sizeof(buf), "%lu KB", (unsigned long)((ui.confirmSize + 1023) / 1024));
            text(TEXT_X, (int16_t)(y + 20), buf, COL_MUTED, JWPLC_TFT_BLACK, 1);
            snprintf(buf, sizeof(buf), "PEDIDO DESDE %s", ip);
            text(TEXT_X, (int16_t)(y + 38), buf, COL_TEXT, JWPLC_TFT_BLACK, 1);
            footer("ESC RECHAZAR", "OK ACEPTAR", COL_AMBER);
        }
        else if (ph == PH_ERROR)
        {
            text(TEXT_X, (int16_t)(y + 24), "EL EQUIPO SIGUE EN RECUPERACION", COL_MUTED, JWPLC_TFT_BLACK, 1);
            footer("", "OK CONTINUAR", COL_ACCENT);
        }
    }
    if (confirm)
    {
        const uint32_t used = millis() - ui.confirmMs;
        const int16_t left = used < CONFIRM_TIMEOUT_MS ? (int16_t)((CONFIRM_TIMEOUT_MS - used) / 1000) : 0;
        if (left != drawn.countdown)
        {
            drawn.countdown = left;
            snprintf(buf, sizeof(buf), "%2d S", left);
            textRight(EDGE_X, 22, buf, COL_AMBER, COL_EDIT, 2);
        }
    }
    else if (ph == PH_RECEIVING && proto.fwTotal() > 0)
    {
        const int16_t pct = (int16_t)((uint64_t)proto.fwDone() * 100 / proto.fwTotal());
        if (pct != drawn.percent)
        {
            const int16_t w = (int16_t)((EDGE_X - TEXT_X) * pct / 100);
            JWPLC_TFT.fillRect(TEXT_X, (int16_t)(y + 26), w, 12, COL_ACCENT);
            JWPLC_TFT.fillRect((int16_t)(TEXT_X + w), (int16_t)(y + 26), (int16_t)(EDGE_X - TEXT_X - w), 12, COL_LINE);
            drawn.percent = pct;
            snprintf(buf, sizeof(buf), "%d %%", pct);
            text(TEXT_X, y, buf, COL_TEXT, JWPLC_TFT_BLACK, 2);
            snprintf(buf, sizeof(buf), "%lu DE %lu KB", (unsigned long)(proto.fwDone() / 1024),
                     (unsigned long)(proto.fwTotal() / 1024));
            text(TEXT_X, (int16_t)(y + 46), buf, COL_MUTED, JWPLC_TFT_BLACK, 1);
        }
    }
}

void drawAll(bool force)
{
    const uint8_t view = menu.view;
    // La lista cambia entera (p. ej. montó la microSD) o solo la fila que se mueve.
    if (view != drawn.view || force)
    {
        JWPLC_TFT.fillRect(0, HEADER_H, 320, (int16_t)(screenH - HEADER_H), JWPLC_TFT_BLACK);
        drawn = Drawn();
        drawn.view = view;
        force = true;
    }
    if (view == VIEW_LIST)
        drawList(force);
    else if (view == VIEW_STATUS)
        drawStatus(force);
    else if (view == VIEW_SAFE)
        drawSafe(force);
    else if (force)
        drawAsk();
}

// ---------------------------------------------------------------- ciclo de pantalla (sin JWPLC_Display)
// Se dibuja cada 100 ms con el bus SPI tomado (beginBatch): dentro de drawAll() no se habla con el W5500 ni con la SD.
constexpr uint32_t UI_PERIOD_MS = 100;
bool tftReady = false;
uint32_t uiAt = 0;

void serviceScreen(bool enter)
{
    if (!tftReady || !JWPLC_TFT.beginBatch(50))
        return;
    drawAll(enter);
    JWPLC_TFT.endBatch();
}

// ---------------------------------------------------------------- instalación por OTA (rec_ota.h)
class EspOtaHost : public OtaHost
{
public:
    bool load(jwota::Record &r) override
    {
        Preferences nvs;
        if (!nvs.begin(JWPLC_OTA_NVS_NAMESPACE, true))
            return false;
        const bool ok = nvs.isKey(JWPLC_OTA_NVS_KEY) && nvs.getBytesLength(JWPLC_OTA_NVS_KEY) == sizeof(r) &&
                        nvs.getBytes(JWPLC_OTA_NVS_KEY, &r, sizeof(r)) == sizeof(r);
        nvs.end();
        r.name[sizeof(r.name) - 1] = 0;
        r.prevName[sizeof(r.prevName) - 1] = 0;
        if (ok)
            strlcpy(_name, r.name, sizeof(_name));
        return ok;
    }
    bool save(const jwota::Record &r) override
    {
        REC_LOGF("[REC] OTA: etapa %u, intento %u, motivo %u\r\n", r.stage, r.tries, r.reason);
        Preferences nvs;
        if (!nvs.begin(JWPLC_OTA_NVS_NAMESPACE, false))
            return false;
        const bool ok = nvs.putBytes(JWPLC_OTA_NVS_KEY, &r, sizeof(r)) == sizeof(r);
        nvs.end();
        return ok;
    }
    uint8_t app0State() override { return platform.app0State(); }
    uint16_t currentId() override { return platform.history.currentId(); }
    bool histReady() override { return platform.history.ready(); }
    uint8_t import(const jwota::Record &r, uint16_t &newId, uint16_t &prevId) override
    {
        return platform.history.importOta(
            r, esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr), newId, prevId);
    }
    uint8_t restore(uint16_t id) override { return platform.histRestore(id); }
    void show(uint8_t stage) override
    {
        if (!tftReady || !JWPLC_TFT.beginBatch(200))
            return;
        const bool back = stage == jwota::STAGE_ROLLED_BACK;
        JWPLC_TFT.fillRect(0, HEADER_H, 320, (int16_t)(screenH - HEADER_H), JWPLC_TFT_BLACK);
        header(back ? "VOLVIENDO" : "ACTUALIZANDO", "NO APAGAR", true);
        // Lo principal en grande: qué paso va y qué versión. El resto, en chico.
        const bool tall = screenH >= 240;
        const int16_t y = (int16_t)(LIST_Y + (tall ? 14 : 5));
        const int16_t stepY = (int16_t)(y + (tall ? 62 : 45));
        const bool first = stage == jwota::STAGE_REQUESTED;
        text(TEXT_X, y, back ? "LA VERSION NUEVA NO ARRANCO" : "VERSION NUEVA", COL_MUTED, JWPLC_TFT_BLACK, 1);
        const char *what = back ? "VUELVE LA ANTERIOR" : _name;
        const uint8_t size = tall && strlen(what) <= 15 ? 3 : 2;
        text(TEXT_X, (int16_t)(y + 13), what, back ? COL_AMBER : COL_ACCENT, JWPLC_TFT_BLACK, size);
        JWPLC_TFT.fillRect(TEXT_X, (int16_t)(stepY - 10), EDGE_X - TEXT_X, 1, COL_LINE);
        text(TEXT_X, stepY, back ? "RESTAURANDO COPIA" : first ? "1/2 GUARDANDO COPIA" : "2/2 INSTALANDO", COL_TEXT, JWPLC_TFT_BLACK, 2);
        text(TEXT_X, (int16_t)(stepY + 21),
             back    ? "DESDE LA microSD"
             : first ? "DEL PROGRAMA ACTUAL, EN LA microSD"
                     : "SI NO ARRANCA, VUELVE LA VERSION ANTERIOR",
             COL_MUTED, JWPLC_TFT_BLACK, 1);
        text(TEXT_X, (int16_t)(screenH - 16), "EL EQUIPO ARRANCA SOLO AL TERMINAR", COL_MUTED, JWPLC_TFT_BLACK, 1);
        JWPLC_TFT.endBatch();
    }

private:
    char _name[24] = "";
};

// true si hay que arrancar app0 ya, sin pasar por la lista.
bool serviceOta()
{
    EspOtaHost host;
    return runOta(host, esp_reset_reason() != ESP_RST_SW) == OTA_BOOT && platform.app0State() != APP0_EMPTY && platform.bootApp0();
}

} // namespace

void setup()
{
#if defined(JWREC_SERIAL_LOG)
    Serial.begin(115200);
    Serial.println();
#endif
    REC_LOGF("[REC] JWPLC_Recovery: modo recuperación\r\n");
#if defined(JWREC_DEV_AUTO_OK)
    REC_LOGF("[REC] AVISO: build de banco, acepta sin OK en la placa\r\n");
#endif
    platform.begin();
    platform.history.begin();
    if (JWPLC_SysConfig.takeProgramsRequest()) // consume la marca: la lista de programas es la pantalla de inicio
        REC_LOGF("[REC] pedido del programa: abrir Programas\r\n");
    {
        Preferences nvs;
        if (nvs.begin("jwrec", false))
        {
            if (nvs.getUChar("motivo", 0) == 1)
            {
                safeStop.causa = nvs.getUChar("causa", 0);
                safeStop.limite = nvs.getULong("limite", 0);
                menu.view = VIEW_SAFE;
                REC_LOGF("[REC] modo seguro: causa %u, vigilante %lu ms\r\n", safeStop.causa,
                         (unsigned long)safeStop.limite);
            }
            if (nvs.isKey("motivo"))
            {
                nvs.remove("motivo");
                nvs.remove("causa");
                nvs.remove("limite");
            }
            nvs.end();
        }
    }
    JWPLC_Buttons.clearPendingInput();
    tftReady = JWPLC_TFT.begin(100);
    const int16_t h = tftReady ? JWPLC_TFT.height() : 0;
    if (h >= 120)
    {
        screenH = h;
        footY = (int16_t)(h - FOOT_H);
        const int16_t rows = (int16_t)((footY + 2 - LIST_Y) / ROW_H);
        visibleRows = (uint8_t)(rows < 1 ? 1 : rows > MENU_ROWS ? MENU_ROWS : rows);
    }
    REC_LOGF("[REC] TFT %s %dx%d, %u filas de historial\r\n", tftReady ? "lista" : "NO RESPONDE",
             tftReady ? JWPLC_TFT.width() : 0, h, visibleRows);
    if (serviceOta())
    {
        REC_LOGF("[REC] OTA: arranca el programa\r\n");
        delay(50);
        esp_restart();
    }
    loadNetConfig();
    startNet();
    buildMenu();
    ui.histReady = platform.history.ready();
    serviceScreen(true);
    uiAt = millis();
}

#if defined(JWREC_PROFILE)
// Build de banco: máximo por tramo del loop (µs), cada 2 s por Serial.
uint32_t profMax[6];
uint32_t profAt;
#define PROF(i, call)                                                                                                      do                                                                                                                     {                                                                                                                          const uint32_t t0 = micros();                                                                                          call;                                                                                                                  const uint32_t dt = micros() - t0;                                                                                     if (dt > profMax[i])                                                                                                       profMax[i] = dt;                                                                                               } while (0)
#else
#define PROF(i, call) call
#endif

void loop()
{
#if defined(JWREC_PROFILE)
    static uint32_t lastLoop = micros();
    const uint32_t gap = micros() - lastLoop;
    if (gap > profMax[5])
        profMax[5] = gap;
    if (millis() - profAt >= 2000)
    {
        profAt = millis();
        Serial.printf("[PROF] net %lu modbus %lu disc %lu btn %lu tick %lu gap %lu\r\n", (unsigned long)profMax[0],
                      (unsigned long)profMax[1], (unsigned long)profMax[2], (unsigned long)profMax[3],
                      (unsigned long)profMax[4], (unsigned long)profMax[5]);
        memset(profMax, 0, sizeof(profMax));
    }
#endif
    PROF(0, netService());
    PROF(1, serveModbus());
    serveWeb();
    PROF(2, serveDiscovery());
    PROF(3, serviceButtons());
    // Preparar (respaldo) y restaurar bloquean el loop unos segundos: la pantalla se actualiza antes.
    const uint8_t phaseNow = proto.phase();
    if (phaseNow == PH_PREPARING || phaseNow == PH_RESTORING)
        serviceScreen(false);
    PROF(4, proto.tick());
#if defined(JWREC_PROFILE)
    lastLoop = micros();
#endif
    if (millis() - uiAt >= UI_PERIOD_MS)
    {
        uiAt = millis();
        serviceScreen(false);
    }
    if (platform.restartDue())
    {
        REC_LOGF("[REC] reiniciando\r\n");
#if defined(JWREC_SERIAL_LOG)
        Serial.flush();
#endif
        delay(50);
        esp_restart();
    }
}
