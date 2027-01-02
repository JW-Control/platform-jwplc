#include "jwcfg_core.h"
#include "jwcfg_sha256.h"

#include <string.h>

namespace jwcfg
{

namespace
{
struct FormatDef
{
    const char *name;
    Parity parity;
    uint8_t stopBits;
};

const FormatDef FORMATS[] = {
    {"8N1", PARITY_NONE, 1},
    {"8E1", PARITY_EVEN, 1},
    {"8O1", PARITY_ODD, 1},
    {"8N2", PARITY_NONE, 2},
    {"8E2", PARITY_EVEN, 2},
    {"8O2", PARITY_ODD, 2},
};

const uint32_t BAUDS[] = {1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200};

constexpr uint8_t FORMAT_COUNT = sizeof(FORMATS) / sizeof(FORMATS[0]);
constexpr uint8_t BAUD_COUNT = sizeof(BAUDS) / sizeof(BAUDS[0]);

bool allZero(const uint8_t ip[4])
{
    return ip[0] == 0 && ip[1] == 0 && ip[2] == 0 && ip[3] == 0;
}

bool getIp(Store &store, const char *key, uint8_t ip[4])
{
    uint32_t v = 0;
    if (!store.getU32(key, v))
        return false;
    unpackIp(v, ip);
    return true;
}
} // namespace

uint8_t formatCount()
{
    return FORMAT_COUNT;
}

const char *formatName(uint8_t format)
{
    return format < FORMAT_COUNT ? FORMATS[format].name : "?";
}

Parity formatParity(uint8_t format)
{
    return format < FORMAT_COUNT ? FORMATS[format].parity : PARITY_NONE;
}

uint8_t formatStopBits(uint8_t format)
{
    return format < FORMAT_COUNT ? FORMATS[format].stopBits : 1;
}

uint8_t baudCount()
{
    return BAUD_COUNT;
}

uint32_t baudAt(uint8_t index)
{
    return index < BAUD_COUNT ? BAUDS[index] : 0;
}

int16_t baudIndex(uint32_t baud)
{
    for (uint8_t i = 0; i < BAUD_COUNT; ++i)
    {
        if (BAUDS[i] == baud)
            return i;
    }
    return -1;
}

uint32_t packIp(const uint8_t ip[4])
{
    return ((uint32_t)ip[0] << 24) | ((uint32_t)ip[1] << 16) | ((uint32_t)ip[2] << 8) | ip[3];
}

void unpackIp(uint32_t value, uint8_t ip[4])
{
    ip[0] = (uint8_t)(value >> 24);
    ip[1] = (uint8_t)(value >> 16);
    ip[2] = (uint8_t)(value >> 8);
    ip[3] = (uint8_t)value;
}

NetConfig defaultNet()
{
    NetConfig n;
    n.dhcp = true;
    const uint8_t ip[4] = {192, 168, 1, 250};
    const uint8_t mask[4] = {255, 255, 255, 0};
    const uint8_t gw[4] = {192, 168, 1, 1};
    memcpy(n.ip, ip, 4);
    memcpy(n.mask, mask, 4);
    memcpy(n.gw, gw, 4);
    memcpy(n.dns, gw, 4);
    return n;
}

RtuConfig defaultRtu()
{
    RtuConfig r;
    r.baud = 19200;
    r.format = 0;
    r.slaveId = 1;
    return r;
}

bool validNet(const NetConfig &net, const char **why)
{
    const char *reason = nullptr;
    if (!net.dhcp)
    {
        const uint32_t ip = packIp(net.ip);
        const uint32_t mask = packIp(net.mask);
        const uint32_t gw = packIp(net.gw);
        // Máscara contigua (unos a la izquierda), entre /1 y /30.
        const uint32_t inv = ~mask;
        if (mask == 0 || (inv & (inv + 1)) != 0 || (mask & 0x3U) != 0)
            reason = "Mascara no valida";
        else if (allZero(net.ip) || net.ip[0] == 127 || net.ip[0] >= 224)
            reason = "IP no valida";
        else if ((ip & ~mask) == 0 || (ip & ~mask) == ~mask)
            reason = "IP es red o difusion";
        else if (gw != 0 && (gw & mask) != (ip & mask))
            reason = "Puerta fuera de la red";
        else if (gw != 0 && gw == ip)
            reason = "Puerta igual a la IP";
    }
    if (why != nullptr)
        *why = reason;
    return reason == nullptr;
}

bool validRtu(const RtuConfig &rtu, const char **why)
{
    const char *reason = nullptr;
    if (baudIndex(rtu.baud) < 0)
        reason = "Baudios no validos";
    else if (rtu.format >= FORMAT_COUNT)
        reason = "Formato no valido";
    else if (rtu.slaveId < 1 || rtu.slaveId > 247)
        reason = "ID fuera de 1..247";
    if (why != nullptr)
        *why = reason;
    return reason == nullptr;
}

bool validPin(const char *pin)
{
    if (pin == nullptr)
        return false;
    const size_t len = strlen(pin);
    if (len < PIN_MIN_DIGITS || len > PIN_MAX_DIGITS)
        return false;
    for (size_t i = 0; i < len; ++i)
    {
        if (pin[i] < '0' || pin[i] > '9')
            return false;
    }
    return true;
}

State defaultState()
{
    State s;
    s.netSource = SOURCE_PROJECT;
    s.rtuSource = SOURCE_PROJECT;
    s.net = defaultNet();
    s.rtu = defaultRtu();
    s.hasPin = false;
    memset(s.pinSalt, 0, sizeof(s.pinSalt));
    memset(s.pinHash, 0, sizeof(s.pinHash));
    return s;
}

State load(Store &store)
{
    State s = defaultState();

    uint8_t ver = 0;
    if (!store.getU8("ver", ver) || ver != FORMAT_VERSION)
        return s; // vacío o de otro formato: todo del proyecto, PIN de fábrica

    NetConfig net = defaultNet();
    uint8_t u8 = 0;
    bool netOk = store.getU8("dhcp", u8);
    net.dhcp = (u8 != 0);
    netOk = getIp(store, "ip", net.ip) && netOk;
    netOk = getIp(store, "mask", net.mask) && netOk;
    netOk = getIp(store, "gw", net.gw) && netOk;
    netOk = getIp(store, "dns", net.dns) && netOk;
    if (netOk && validNet(net))
    {
        s.net = net;
        uint8_t src = 0;
        if (store.getU8("net_src", src) && src == SOURCE_BOARD)
            s.netSource = SOURCE_BOARD;
    }

    RtuConfig rtu = defaultRtu();
    uint32_t baud = 0;
    bool rtuOk = store.getU32("baud", baud);
    rtu.baud = baud;
    rtuOk = store.getU8("fmt", rtu.format) && rtuOk;
    rtuOk = store.getU8("id", rtu.slaveId) && rtuOk;
    if (rtuOk && validRtu(rtu))
    {
        s.rtu = rtu;
        uint8_t src = 0;
        if (store.getU8("rtu_src", src) && src == SOURCE_BOARD)
            s.rtuSource = SOURCE_BOARD;
    }

    if (store.getBlob("pin_s", s.pinSalt, SALT_LEN) == SALT_LEN &&
        store.getBlob("pin_h", s.pinHash, sizeof(s.pinHash)) == sizeof(s.pinHash))
    {
        s.hasPin = true;
    }
    else
    {
        memset(s.pinSalt, 0, sizeof(s.pinSalt));
        memset(s.pinHash, 0, sizeof(s.pinHash));
    }
    return s;
}

bool saveNet(Store &store, State &state, const NetConfig &net)
{
    if (!validNet(net))
        return false;
    bool ok = store.putU8("ver", FORMAT_VERSION);
    ok = store.putU8("dhcp", net.dhcp ? 1 : 0) && ok;
    ok = store.putU32("ip", packIp(net.ip)) && ok;
    ok = store.putU32("mask", packIp(net.mask)) && ok;
    ok = store.putU32("gw", packIp(net.gw)) && ok;
    ok = store.putU32("dns", packIp(net.dns)) && ok;
    ok = store.putU8("net_src", SOURCE_BOARD) && ok;
    if (ok)
    {
        state.net = net;
        state.netSource = SOURCE_BOARD;
    }
    return ok;
}

bool saveRtu(Store &store, State &state, const RtuConfig &rtu)
{
    if (!validRtu(rtu))
        return false;
    bool ok = store.putU8("ver", FORMAT_VERSION);
    ok = store.putU32("baud", rtu.baud) && ok;
    ok = store.putU8("fmt", rtu.format) && ok;
    ok = store.putU8("id", rtu.slaveId) && ok;
    ok = store.putU8("rtu_src", SOURCE_BOARD) && ok;
    if (ok)
    {
        state.rtu = rtu;
        state.rtuSource = SOURCE_BOARD;
    }
    return ok;
}

bool useProjectNet(Store &store, State &state)
{
    const bool ok = store.putU8("ver", FORMAT_VERSION) && store.putU8("net_src", SOURCE_PROJECT);
    if (ok)
        state.netSource = SOURCE_PROJECT;
    return ok;
}

bool useProjectRtu(Store &store, State &state)
{
    const bool ok = store.putU8("ver", FORMAT_VERSION) && store.putU8("rtu_src", SOURCE_PROJECT);
    if (ok)
        state.rtuSource = SOURCE_PROJECT;
    return ok;
}

void hashPin(const uint8_t salt[SALT_LEN], const char *pin, uint8_t out[32])
{
    Sha256 sha;
    sha.update(salt, SALT_LEN);
    sha.update(reinterpret_cast<const uint8_t *>(pin), pin != nullptr ? strlen(pin) : 0);
    sha.finish(out);
}

bool checkPin(const State &state, const char *pin)
{
    if (!validPin(pin))
        return false;
    if (!state.hasPin)
        return strcmp(pin, DEFAULT_PIN) == 0;
    uint8_t h[32];
    hashPin(state.pinSalt, pin, h);
    uint8_t diff = 0; // comparación en tiempo constante
    for (size_t i = 0; i < sizeof(h); ++i)
        diff |= (uint8_t)(h[i] ^ state.pinHash[i]);
    return diff == 0;
}

bool setPin(Store &store, State &state, const char *pin, const uint8_t salt[SALT_LEN])
{
    if (!validPin(pin))
        return false;
    if (strcmp(pin, DEFAULT_PIN) == 0)
        return resetPin(store, state); // volver a 0000 es volver al PIN de fábrica
    uint8_t h[32];
    hashPin(salt, pin, h);
    bool ok = store.putU8("ver", FORMAT_VERSION);
    ok = store.putBlob("pin_s", salt, SALT_LEN) && ok;
    ok = store.putBlob("pin_h", h, sizeof(h)) && ok;
    if (ok)
    {
        memcpy(state.pinSalt, salt, SALT_LEN);
        memcpy(state.pinHash, h, sizeof(h));
        state.hasPin = true;
    }
    return ok;
}

bool resetPin(Store &store, State &state)
{
    store.remove("pin_h");
    store.remove("pin_s");
    state.hasPin = false;
    memset(state.pinSalt, 0, sizeof(state.pinSalt));
    memset(state.pinHash, 0, sizeof(state.pinHash));
    return true;
}

void ethernetMacFromBase(const uint8_t base[6], uint8_t out[6])
{
    memcpy(out, base, 6);
    out[5] = (uint8_t)(base[5] + 3); // como esp_derive_local_mac/ESP_MAC_ETH con 4 MAC universales
}

} // namespace jwcfg
