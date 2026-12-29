/*
  JWPLC_Recovery: firmware de la partición factory del JWPLC Basic (plan A21 §3.2).

  Recibe el programa por Ethernet (Modbus TCP, puerto 502, códigos 0x64-0x6D) y lo escribe en app0. Una subida por red
  entra sin confirmar; restaurar una versión de la microSD pide OK en la placa. Responde a la búsqueda JWPLC_DISCOVER_V1 (UDP 54880) con
  run=recovery. En el puerto 80 sirve una página para ver, restaurar y cargar programas (rec_http.h, A22-7). La lógica del protocolo está en rec_protocol.cpp (probada en la PC); aquí va lo de la placa.

  Se compila con la tabla jwplc_app_recovery_4mb (v2) o jwplc_v3_app_recovery_16mb (v3) y se graba en la partición factory. Nunca se actualiza a sí misma
  por red. Si el programa pidió «Programas» (configuración de la placa, JWPLC_SysConfig.rebootToPrograms()), arranca
  con el historial abierto y ESC vuelve al programa.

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
constexpr uint16_t COLOR_ORANGE = 0xFD20;
constexpr uint16_t COLOR_GREY = 0x8410;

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
    volatile uint8_t histCount = 0;
    volatile bool histReady = false;
    volatile bool leaving = false; // ESC: arranca el programa de app0
};
UiState ui;

// Menú de historial (F1c). Lo arma el loop; la pantalla solo dibuja estas cadenas.
enum View : uint8_t
{
    VIEW_MAIN = 0,
    VIEW_LIST,
    VIEW_ASK,
};
constexpr uint8_t MENU_ROWS = 6; // máximo; las que entran salen del alto de la TFT
struct MenuRow
{
    char title[28];
    char info[48];
    bool current;
};
struct Menu
{
    volatile uint8_t view = VIEW_MAIN;
    volatile uint32_t rev = 0;
    uint8_t sel = 0;        // índice en el historial, de la más nueva a la más vieja
    uint8_t top = 0;        // primera fila visible
    uint8_t total = 0;
    uint8_t rows = 0;       // filas visibles armadas
    uint8_t selRow = 0;     // fila marcada
    MenuRow row[MENU_ROWS];
    MenuRow ask;            // la versión a restaurar
    uint16_t askId = 0;
};
Menu menu;
// A21 C3: el programa pidió «Programas». Se abre el historial cuando la microSD está lista; desde ahí ESC arranca el
// programa (no vuelve a la pantalla principal de la recuperación).
bool programsPending = false;
bool fromPrograms = false;

// La TFT mide 320x170 (v2) o 320x240 (v3). setup() lee el alto real y de ahí salen el pie y las filas.
constexpr int16_t HEADER_H = 20;
constexpr int16_t LIST_Y = 40;
constexpr int16_t ROW_H = 27;
int16_t screenH = 170;
int16_t footY = 152; // pie: barra de teclas de 18 px
uint8_t visibleRows = 4;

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

    // Decidido el 08/12/2026: subir por red (Modbus TCP, Ethernet o WiFi) no pide OK en la placa. El OK/ESC queda
    // solo para restaurar una versión de la microSD (menú de la placa o HIST_RESTAURAR).
    bool takePermit(uint32_t, uint32_t, const uint8_t *) override { return true; }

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
    Preferences nvs;
    if (!nvs.begin("jwnet", true))
        return;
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
    char info[160];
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
        len = (size_t)snprintf(info, sizeof(info),
                               "{\"recuperacion\":1,\"placa\":\"%s\",\"chip\":%u,\"max\":%lu,\"pin\":%s}", MODEL,
                               (unsigned)CONFIG_IDF_FIRMWARE_CHIP_ID, (unsigned long)platform.app0Capacity(),
                               platform.pinRequired() ? "true" : "false");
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

// ---------------------------------------------------------------- menú de historial (F1c)
void formatRow(MenuRow &r, const HistEntry &e, uint16_t current)
{
    snprintf(r.title, sizeof(r.title), "v%u %.21s", (unsigned)e.version, e.project); // 12 px por letra
    char date[20] = "sin fecha";
    if (e.unix != 0)
    {
        CivilTime dt;
        civilFromUnix(e.unix, dt);
        snprintf(date, sizeof(date), "%04u-%02u-%02u %02u:%02u", dt.year, dt.month, dt.day, dt.hour, dt.minute);
    }
    snprintf(r.info, sizeof(r.info), "%s  %lu KB%s%s", date, (unsigned long)((e.fwSize + 1023) / 1024),
             (e.flags & HFLAG_PROJECT) ? "  +proyecto" : "", e.id == current ? "  EN EL PLC" : "");
    r.current = e.id == current;
}

void buildMenu()
{
    History &h = platform.history;
    menu.total = h.count();
    if (menu.total == 0)
        menu.sel = 0;
    else if (menu.sel >= menu.total)
        menu.sel = (uint8_t)(menu.total - 1);
    if (menu.sel < menu.top)
        menu.top = menu.sel;
    if (menu.sel >= menu.top + visibleRows)
        menu.top = (uint8_t)(menu.sel - visibleRows + 1);
    menu.rows = 0;
    for (uint8_t i = menu.top; i < menu.total && menu.rows < visibleRows; i++)
    {
        const HistEntry *e = h.entry(i);
        if (e == nullptr)
            break;
        formatRow(menu.row[menu.rows], *e, h.currentId());
        if (i == menu.sel)
            menu.selRow = menu.rows;
        menu.rows++;
    }
    menu.rev++;
}

void openView(uint8_t view)
{
    static const char *NAMES[] = {"principal", "historial", "confirmar"};
    REC_LOGF("[REC] pantalla: %s\r\n", NAMES[view % 3]);
    menu.view = view;
    if (view == VIEW_LIST)
        buildMenu();
    menu.rev++;
}

// ESC: arranca el programa de app0 (si hay uno).
void leaveToProgram()
{
    if (platform.app0State() != APP0_EMPTY && !ui.leaving && platform.bootApp0())
    {
        REC_LOGF("[REC] ESC en la placa: arranca el programa\r\n");
        ui.leaving = true;
        ui.revision++;
        platform.restartIn(RESTART_DELAY_MS);
    }
}

void serviceMenu(bool ok, bool esc, bool up, bool down)
{
    static uint32_t seenRevision = 0;
    if (proto.busy())
    {
        // Una subida o restauración (de la red o de este menú) manda: la pantalla vuelve a la principal.
        if (menu.view != VIEW_MAIN)
            openView(VIEW_MAIN);
        return;
    }
    if (menu.view == VIEW_LIST && seenRevision != ui.revision)
        buildMenu(); // el historial cambió por la red (p. ej. HIST_BORRAR)
    seenRevision = ui.revision;

    if (programsPending && menu.view == VIEW_MAIN && platform.history.ready())
    {
        programsPending = false;
        fromPrograms = true;
        menu.sel = 0;
        menu.top = 0;
        REC_LOGF("[REC] Programas: historial abierto\r\n");
        openView(VIEW_LIST);
        return;
    }

    switch (menu.view)
    {
    case VIEW_MAIN:
        if (ok && platform.history.ready())
        {
            menu.sel = 0;
            menu.top = 0;
            openView(VIEW_LIST);
        }
        else if (esc)
            leaveToProgram();
        break;
    case VIEW_LIST:
        if (esc && fromPrograms)
            leaveToProgram();
        else if (esc)
            openView(VIEW_MAIN);
        else if (up && menu.sel > 0)
        {
            menu.sel--;
            buildMenu();
        }
        else if (down && menu.sel + 1 < menu.total)
        {
            menu.sel++;
            buildMenu();
        }
        else if (ok && menu.total > 0)
        {
            const HistEntry *e = platform.history.entry(menu.sel);
            if (e != nullptr)
            {
                formatRow(menu.ask, *e, platform.history.currentId());
                menu.askId = e->id;
                openView(VIEW_ASK);
            }
        }
        break;
    case VIEW_ASK:
        if (esc)
            openView(VIEW_LIST);
        else if (ok)
        {
            const uint8_t st = proto.restoreLocal(menu.askId);
            REC_LOGF("[REC] restaurar version %u desde la placa: %u\r\n", (unsigned)menu.askId, st);
            (void)st;
            openView(VIEW_MAIN);
        }
        break;
    default:
        break;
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
    ui.histCount = platform.history.count();
    if (ui.confirm)
    {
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

// ---------------------------------------------------------------- pantalla (sistema JWPLC, dirty refresh)
struct Drawn
{
    uint32_t revision = 0xFFFFFFFF;
    uint8_t phase = 0xFF;
    uint8_t reason = 0xFF;
    uint8_t app0 = 0xFF;
    bool netUp = false;
    bool confirm = false;
    int8_t percent = -2;
    int16_t countdown = -1;
    uint32_t ip = 1;
    uint8_t view = 0xFF;
    uint32_t menuRev = 0xFFFFFFFF;
    int16_t hist = -1;
    bool leaving = false;
};
Drawn drawn;

const char *phaseText(uint8_t ph)
{
    switch (ph)
    {
    case PH_IDLE: return "Esperando programa";
    case PH_WAIT_OK: return "Esperando OK";
    case PH_PREPARING: return "Preparando...";
    case PH_RECEIVING: return "Recibiendo programa";
    case PH_VERIFYING: return "Verificando";
    case PH_DONE: return "Listo: reiniciando";
    case PH_ERROR: return "Error";
    case PH_RESTORING: return "Restaurando de la SD";
    default: return "";
    }
}

const char *reasonText(uint8_t st)
{
    switch (st)
    {
    case ST_REJECTED: return "cancelado en la placa";
    case ST_SHA: return "SHA-256 no coincide";
    case ST_FLASH: return "falla al escribir";
    case ST_IMAGE: return "imagen invalida o de otra placa";
    case ST_NO_SESSION: return "el editor dejo de enviar";
    case ST_SD: return "falla en la microSD";
    case ST_NOT_FOUND: return "version no encontrada";
    default: return "";
    }
}

// Texto con fuente proporcional. Con FreeFonts print() parte de la línea base y no pinta el fondo: quien llama
// limpia el rectángulo antes. Al terminar se vuelve a GLCD (JWPLC_Display dibuja en GLCD).
void text(const JWPLC_TFTFont &font, int16_t x, int16_t baseline, uint16_t color, const char *s)
{
    JWPLC_TFT.setFont(font);
    JWPLC_TFT.setTextSize(1);
    JWPLC_TFT.setTextColor(color);
    JWPLC_TFT.setCursor(x, baseline);
    JWPLC_TFT.print(s);
    JWPLC_TFT.setFont(JWPLC_FONT_GLCD);
}

void textCenter(const JWPLC_TFTFont &font, int16_t baseline, uint16_t color, const char *s)
{
    JWPLC_TFT.setFont(font);
    const int16_t w = JWPLC_TFT.textWidth(s);
    text(font, (int16_t)(w < 316 ? (320 - w) / 2 : 2), baseline, color, s);
}

// Texto chico (GLCD 6x8): etiquetas y ayudas.
void small(int16_t x, int16_t y, uint16_t color, uint16_t bg, const char *s)
{
    JWPLC_TFT.setFont(JWPLC_FONT_GLCD);
    JWPLC_TFT.setTextSize(1);
    JWPLC_TFT.setTextColor(color, bg);
    JWPLC_TFT.setCursor(x, y);
    JWPLC_TFT.print(s);
}

void clear(int16_t y, int16_t h)
{
    JWPLC_TFT.fillRect(0, y, 320, h, JWPLC_TFT_BLACK);
}

constexpr uint16_t COLOR_SEL = 0x3186;  // gris oscuro de la fila marcada
constexpr uint16_t COLOR_FOOT = 0x2104; // barra de teclas
constexpr uint16_t COLOR_LINE = 0x39E7; // separadores

// Barra inferior con las teclas, centrada.
void footer(uint16_t color, const char *s)
{
    JWPLC_TFT.fillRect(0, footY, 320, screenH - footY, COLOR_FOOT);
    const int16_t w = (int16_t)(strlen(s) * 6);
    small((int16_t)(w < 316 ? (320 - w) / 2 : 2), (int16_t)(footY + (screenH - footY - 8) / 2), color, COLOR_FOOT, s);
}

// Fila «etiqueta  valor» de la pantalla principal (alto 20).
void field(int16_t y, const char *label, uint16_t color, const char *value)
{
    clear(y, 20);
    small(8, (int16_t)(y + 6), COLOR_GREY, JWPLC_TFT_BLACK, label);
    text(JWPLC_FONT_SANS_BOLD_9, 76, (int16_t)(y + 15), color, value);
}

void drawRow(int16_t y, const MenuRow &r, bool selected)
{
    const uint16_t bg = selected ? COLOR_SEL : JWPLC_TFT_BLACK;
    JWPLC_TFT.fillRect(0, y, 320, ROW_H - 1, bg);
    if (selected)
        JWPLC_TFT.fillRect(0, y, 4, ROW_H - 1, COLOR_ORANGE);
    text(JWPLC_FONT_SANS_BOLD_9, 10, (int16_t)(y + 14), r.current ? JWPLC_TFT_GREEN : JWPLC_TFT_WHITE, r.title);
    small(10, (int16_t)(y + 17), COLOR_GREY, bg, r.info);
}

void drawList(bool force)
{
    if (!force && menu.rev == drawn.menuRev)
        return;
    drawn.menuRev = menu.rev;
    char buf[40];
    clear(HEADER_H, LIST_Y - HEADER_H);
    text(JWPLC_FONT_SANS_BOLD_9, 8, (int16_t)(HEADER_H + 15), JWPLC_TFT_CYAN, "Historial de la microSD");
    snprintf(buf, sizeof(buf), "%u de %u (max %u)", menu.total ? menu.sel + 1 : 0, menu.total, HIST_MAX);
    small((int16_t)(312 - (int16_t)strlen(buf) * 6), (int16_t)(HEADER_H + 7), COLOR_GREY, JWPLC_TFT_BLACK, buf);
    clear(LIST_Y, (int16_t)(ROW_H * visibleRows));
    if (menu.total == 0)
        textCenter(JWPLC_FONT_SANS_9, (int16_t)(LIST_Y + 40), COLOR_GREY, "No hay versiones guardadas");
    for (uint8_t i = 0; i < menu.rows; i++)
        drawRow((int16_t)(LIST_Y + i * ROW_H), menu.row[i], i == menu.selRow);
    footer(JWPLC_TFT_WHITE, fromPrograms ? "ARRIBA/ABAJO elegir  OK restaurar  ESC al programa"
                                         : "ARRIBA/ABAJO elegir  OK restaurar  ESC volver");
}

void drawAsk(bool force)
{
    if (!force && menu.rev == drawn.menuRev)
        return;
    drawn.menuRev = menu.rev;
    clear(HEADER_H, (int16_t)(footY - HEADER_H));
    textCenter(JWPLC_FONT_SANS_BOLD_12, (int16_t)(HEADER_H + 24), JWPLC_TFT_YELLOW, "Restaurar esta version?");
    drawRow((int16_t)(HEADER_H + 34), menu.ask, true);
    textCenter(JWPLC_FONT_SANS_9, (int16_t)(HEADER_H + 88), JWPLC_TFT_WHITE, "Se copia de la microSD al PLC");
    textCenter(JWPLC_FONT_SANS_9, (int16_t)(HEADER_H + 108), JWPLC_TFT_WHITE, "y el PLC reinicia con ese programa.");
    footer(JWPLC_TFT_WHITE, "OK = si      ESC = no");
}

// Zonas de la pantalla principal (cabecera 20, pie 18). La v3 tiene 70 px más: se reparten entre red, programa y estado.
#if defined(JWPLC_BASIC_V3)
constexpr int16_t MAIN_NET_Y = 32;
constexpr int16_t MAIN_APP_Y = 56;
constexpr int16_t MAIN_SEP_Y = 86;
constexpr int16_t MAIN_STATUS_Y = 108;
#else
constexpr int16_t MAIN_NET_Y = 24;
constexpr int16_t MAIN_APP_Y = 44;
constexpr int16_t MAIN_SEP_Y = 67;
constexpr int16_t MAIN_STATUS_Y = 70;
#endif
constexpr int16_t MAIN_STATUS_H = 58;

void drawAll(bool force)
{
    // Una confirmación pedida por la red se muestra siempre en la pantalla principal.
    const uint8_t view = ui.confirm ? (uint8_t)VIEW_MAIN : menu.view;
    if (view != drawn.view)
    {
        clear(HEADER_H, (int16_t)(screenH - HEADER_H));
        drawn = Drawn();
        drawn.view = view;
        force = true;
    }
    if (view == VIEW_LIST)
    {
        drawList(force);
        return;
    }
    if (view == VIEW_ASK)
    {
        drawAsk(force);
        return;
    }

    char buf[64];
    if (force)
        JWPLC_TFT.fillRect(8, MAIN_SEP_Y, 304, 1, COLOR_LINE);

    const uint32_t ip = netUp ? ui.ip : 0;
    if (force || netUp != drawn.netUp || ip != drawn.ip)
    {
        if (netUp)
        {
            char ipText[16];
            formatIp(ipText, sizeof(ipText), ip);
            snprintf(buf, sizeof(buf), "%s  %s", ipText, ui.dhcp ? "DHCP" : "fija");
            field(MAIN_NET_Y, "Red", JWPLC_TFT_WHITE, buf);
        }
        else
        {
            field(MAIN_NET_Y, "Red", COLOR_GREY, "conectando...");
        }
        drawn.netUp = netUp;
        drawn.ip = ip;
    }
    const uint8_t app0 = platform.app0State();
    if (force || app0 != drawn.app0)
    {
        static const char *TXT[] = {"vacio", "valido", "no arranco"};
        field(MAIN_APP_Y, "Programa", app0 == APP0_VALID ? JWPLC_TFT_GREEN : JWPLC_TFT_YELLOW, TXT[app0 % 3]);
        drawn.app0 = app0;
    }

    const bool confirm = ui.confirm;
    const uint8_t ph = proto.phase();
    const uint8_t reason = proto.reason();
    const bool statusChanged = force || confirm != drawn.confirm || ph != drawn.phase || reason != drawn.reason;
    if (statusChanged)
    {
        clear(MAIN_STATUS_Y, MAIN_STATUS_H);
        if (confirm)
        {
            char ipText[16];
            formatIp(ipText, sizeof(ipText), ui.confirmIp);
            if (ui.confirmRestore)
                snprintf(buf, sizeof(buf), "Restaurar version %u?", (unsigned)ui.confirmId);
            else
                snprintf(buf, sizeof(buf), "Actualizar programa?");
            textCenter(JWPLC_FONT_SANS_BOLD_12, (int16_t)(MAIN_STATUS_Y + 20), JWPLC_TFT_YELLOW, buf);
            snprintf(buf, sizeof(buf), "Pedido desde %s", ipText);
            textCenter(JWPLC_FONT_SANS_9, (int16_t)(MAIN_STATUS_Y + 42), JWPLC_TFT_WHITE, buf);
        }
        else
        {
            textCenter(JWPLC_FONT_SANS_BOLD_12, (int16_t)(MAIN_STATUS_Y + 20), ph == PH_ERROR ? JWPLC_TFT_RED : JWPLC_TFT_CYAN,
                       phaseText(ph));
            if (ph == PH_ERROR)
                textCenter(JWPLC_FONT_SANS_9, (int16_t)(MAIN_STATUS_Y + 42), JWPLC_TFT_RED, reasonText(reason));
        }
        drawn.confirm = confirm;
        drawn.phase = ph;
        drawn.reason = reason;
        drawn.percent = -2;
        drawn.countdown = -1;
    }

    const int16_t hist = ui.histReady ? ui.histCount : -1;
    const bool leaving = ui.leaving;
    if (statusChanged || hist != drawn.hist || leaving != drawn.leaving)
    {
        const int16_t y = (int16_t)(MAIN_STATUS_Y + MAIN_STATUS_H);
        clear(y, (int16_t)(footY - y));
        if (hist < 0)
            snprintf(buf, sizeof(buf), "Sin microSD: no se guarda historial");
        else
            snprintf(buf, sizeof(buf), "Historial: %d version%s en la microSD", hist, hist == 1 ? "" : "es");
        textCenter(JWPLC_FONT_SANS_9, (int16_t)(footY - 6), COLOR_GREY, buf);
        if (confirm)
            footer(JWPLC_TFT_WHITE, "OK = si      ESC = no");
        else if (leaving)
            footer(JWPLC_TFT_CYAN, "Arrancando el programa...");
        else
            footer(JWPLC_TFT_WHITE, hist < 0 ? "ESC salir al programa" : "OK historial      ESC salir al programa");
        drawn.hist = hist;
        drawn.leaving = leaving;
    }

    if (confirm)
    {
        const uint32_t left = (CONFIRM_TIMEOUT_MS - (millis() - ui.confirmMs)) / 1000;
        if ((int16_t)left != drawn.countdown)
        {
            snprintf(buf, sizeof(buf), "%2lu s", (unsigned long)left);
            small(284, (int16_t)(MAIN_STATUS_Y + 2), COLOR_GREY, JWPLC_TFT_BLACK, buf);
            drawn.countdown = (int16_t)left;
        }
    }
    else if (ph == PH_RECEIVING && proto.fwTotal() > 0)
    {
        const int8_t pct = (int8_t)((uint64_t)proto.fwDone() * 100 / proto.fwTotal());
        if (pct != drawn.percent)
        {
            const int16_t by = (int16_t)(MAIN_STATUS_Y + 28);
            JWPLC_TFT.drawRect(8, by, 304, 12, JWPLC_TFT_WHITE);
            JWPLC_TFT.fillRect(10, (int16_t)(by + 2), (int16_t)(300 * pct / 100), 8, COLOR_ORANGE);
            snprintf(buf, sizeof(buf), "%d %%   %lu / %lu KB", pct, (unsigned long)(proto.fwDone() / 1024),
                     (unsigned long)(proto.fwTotal() / 1024));
            clear((int16_t)(by + 15), 10);
            const int16_t w = (int16_t)(strlen(buf) * 6);
            small((int16_t)((320 - w) / 2), (int16_t)(by + 16), JWPLC_TFT_WHITE, JWPLC_TFT_BLACK, buf);
            drawn.percent = pct;
        }
    }
}

// ---------------------------------------------------------------- ciclo de pantalla (sin JWPLC_Display)
// Se dibuja cada 200 ms con el bus SPI tomado (beginBatch), como lo hacía el sistema JWPLC: dentro de drawAll() no se
// habla con el W5500 ni con la SD.
constexpr uint32_t UI_PERIOD_MS = 200;
bool tftReady = false;
uint32_t uiAt = 0;

void screenEnter()
{
    JWPLC_TFT.fillScreen(JWPLC_TFT_BLACK);
    JWPLC_TFT.fillRect(0, 0, 320, HEADER_H, COLOR_ORANGE);
    text(JWPLC_FONT_SANS_BOLD_9, 8, 15, JWPLC_TFT_BLACK, "MODO RECUPERACION");
#if defined(JWPLC_BASIC_V3)
    small(230, 6, JWPLC_TFT_BLACK, COLOR_ORANGE, "JWPLC Basic v3");
#else
    small(248, 6, JWPLC_TFT_BLACK, COLOR_ORANGE, "JWPLC Basic");
#endif
    drawAll(true);
}

void serviceScreen(bool enter)
{
    if (!tftReady || !JWPLC_TFT.beginBatch(50))
        return;
    if (enter)
        screenEnter();
    else
        drawAll(false);
    JWPLC_TFT.endBatch();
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
    programsPending = JWPLC_SysConfig.takeProgramsRequest();
    if (programsPending)
        REC_LOGF("[REC] pedido del programa: abrir Programas\r\n");
    loadNetConfig();
    startNet();

    JWPLC_Buttons.clearPendingInput();
    tftReady = JWPLC_TFT.begin(100);
    const int16_t h = tftReady ? JWPLC_TFT.height() : 0;
    if (h >= 120)
    {
        screenH = h;
        footY = (int16_t)(h - 18);
        const int16_t rows = (int16_t)((footY - 2 - LIST_Y) / ROW_H);
        visibleRows = (uint8_t)(rows < 1 ? 1 : rows > MENU_ROWS ? MENU_ROWS : rows);
    }
    REC_LOGF("[REC] TFT %s %dx%d, %u filas de historial\r\n", tftReady ? "lista" : "NO RESPONDE",
             tftReady ? JWPLC_TFT.width() : 0, h, visibleRows);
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
