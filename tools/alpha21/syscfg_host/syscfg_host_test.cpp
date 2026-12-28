// Pruebas en host del núcleo de JWPLC_SysConfig (jwcfg_core): valores por defecto, validación, NVS "jwcfg" simulada,
// prioridad placa/proyecto y PIN. Uso: node tools/alpha21/syscfg_host/run.cjs
#include "jwcfg_core.h"
#include "jwcfg_sha256.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace jwcfg;

static int failures = 0;
static void check(bool cond, const char *what)
{
    printf("  %s %s\n", cond ? "PASS" : "FAIL", what);
    if (!cond)
        failures++;
}

// NVS simulada: un mapa clave -> bytes, con contador de escrituras.
class MapStore : public Store
{
public:
    std::map<std::string, std::vector<uint8_t>> data;
    int writes = 0;
    bool failWrites = false;

    bool getU8(const char *k, uint8_t &o) override
    {
        auto it = data.find(k);
        if (it == data.end() || it->second.size() != 1) return false;
        o = it->second[0];
        return true;
    }
    bool getU32(const char *k, uint32_t &o) override
    {
        auto it = data.find(k);
        if (it == data.end() || it->second.size() != 4) return false;
        memcpy(&o, it->second.data(), 4);
        return true;
    }
    size_t getBlob(const char *k, uint8_t *o, size_t len) override
    {
        auto it = data.find(k);
        if (it == data.end() || it->second.size() != len) return 0;
        memcpy(o, it->second.data(), len);
        return len;
    }
    bool put(const char *k, const void *p, size_t n)
    {
        if (failWrites) return false;
        writes++;
        data[k] = std::vector<uint8_t>((const uint8_t *)p, (const uint8_t *)p + n);
        return true;
    }
    bool putU8(const char *k, uint8_t v) override { return put(k, &v, 1); }
    bool putU32(const char *k, uint32_t v) override { return put(k, &v, 4); }
    bool putBlob(const char *k, const uint8_t *d, size_t n) override { return put(k, d, n); }
    bool remove(const char *k) override { data.erase(k); return true; }
};

static NetConfig staticNet(const char *ip, const char *mask, const char *gw)
{
    NetConfig n = defaultNet();
    n.dhcp = false;
    unsigned a, b, c, d;
    sscanf(ip, "%u.%u.%u.%u", &a, &b, &c, &d); n.ip[0] = a; n.ip[1] = b; n.ip[2] = c; n.ip[3] = d;
    sscanf(mask, "%u.%u.%u.%u", &a, &b, &c, &d); n.mask[0] = a; n.mask[1] = b; n.mask[2] = c; n.mask[3] = d;
    sscanf(gw, "%u.%u.%u.%u", &a, &b, &c, &d); n.gw[0] = a; n.gw[1] = b; n.gw[2] = c; n.gw[3] = d;
    memcpy(n.dns, n.gw, 4);
    return n;
}

int main()
{
    printf("SHA-256\n");
    {
        Sha256 sha;
        sha.update((const uint8_t *)"abc", 3);
        uint8_t h[32];
        sha.finish(h);
        check(h[0] == 0xBA && h[1] == 0x78 && h[31] == 0xAD, "vector FIPS «abc» = ba7816bf…f20015ad");
    }

    printf("TABLAS\n");
    check(formatCount() == 6 && strcmp(formatName(0), "8N1") == 0 && strcmp(formatName(5), "8O2") == 0, "formatos 8N1…8O2");
    check(formatParity(1) == PARITY_EVEN && formatStopBits(3) == 2, "8E1 par, 8N2 dos bits de parada");
    check(strcmp(formatName(99), "?") == 0, "formato fuera de rango = ?");
    check(baudCount() == 8 && baudAt(0) == 1200 && baudAt(7) == 115200 && baudIndex(19200) == 4 && baudIndex(14400) == -1, "baudios 1200…115200");

    printf("VALIDACIÓN\n");
    const char *why = nullptr;
    check(validNet(defaultNet()), "DHCP valida sin mirar las direcciones");
    check(validNet(staticNet("192.168.0.87", "255.255.255.0", "192.168.0.1")), "192.168.0.87/24 gw .1");
    check(validNet(staticNet("10.0.0.5", "255.0.0.0", "0.0.0.0")), "sin puerta de enlace (0.0.0.0) vale");
    check(!validNet(staticNet("192.168.0.87", "255.0.255.0", "192.168.0.1"), &why) && why && strstr(why, "Mascara"), "máscara no contigua");
    check(!validNet(staticNet("192.168.0.87", "255.255.255.0", "192.168.1.1"), &why) && why && strstr(why, "Puerta"), "puerta fuera de la red");
    check(!validNet(staticNet("192.168.0.255", "255.255.255.0", "192.168.0.1")), "IP de difusión");
    check(!validNet(staticNet("192.168.0.0", "255.255.255.0", "192.168.0.1")), "IP de red");
    check(!validNet(staticNet("0.0.0.0", "255.255.255.0", "0.0.0.0")), "IP 0.0.0.0");
    check(!validNet(staticNet("127.0.0.1", "255.0.0.0", "0.0.0.0")), "IP de loopback");
    check(!validNet(staticNet("192.168.0.87", "255.255.255.255", "0.0.0.0")), "máscara /32");
    check(!validNet(staticNet("192.168.0.1", "255.255.255.0", "192.168.0.1")), "puerta igual a la IP");
    RtuConfig rtu = defaultRtu();
    check(validRtu(rtu) && rtu.baud == 19200 && rtu.format == 0 && rtu.slaveId == 1, "RTU por defecto 19200 8N1 ID 1");
    rtu.slaveId = 0; check(!validRtu(rtu), "ID 0 rechazado");
    rtu.slaveId = 248; check(!validRtu(rtu), "ID 248 rechazado");
    rtu = defaultRtu(); rtu.baud = 14400; check(!validRtu(rtu), "baudios fuera de la lista");
    rtu = defaultRtu(); rtu.format = 6; check(!validRtu(rtu), "formato fuera de rango");
    check(validPin("0000") && validPin("123456") && !validPin("123") && !validPin("1234567") && !validPin("12a4") && !validPin(nullptr), "PIN de 4 a 6 dígitos");

    printf("NVS VACÍA\n");
    MapStore store;
    State st = load(store);
    check(st.netSource == SOURCE_PROJECT && st.rtuSource == SOURCE_PROJECT, "sin jwcfg: red y RTU del proyecto");
    check(!st.hasPin && checkPin(st, "0000") && !checkPin(st, "1234"), "PIN de fábrica 0000");

    printf("GUARDAR RED\n");
    NetConfig n = staticNet("192.168.0.87", "255.255.255.0", "192.168.0.1");
    check(saveNet(store, st, n) && st.netSource == SOURCE_BOARD, "saveNet guarda y pasa a la placa");
    State re = load(store);
    check(re.netSource == SOURCE_BOARD && !re.net.dhcp && re.net.ip[3] == 87 && re.net.mask[3] == 0 && re.net.gw[3] == 1, "al recargar: placa, IP fija 192.168.0.87/24");
    check(re.rtuSource == SOURCE_PROJECT, "el RTU sigue siendo del proyecto");
    NetConfig bad = staticNet("192.168.0.87", "255.255.255.0", "10.0.0.1");
    const int before = store.writes;
    check(!saveNet(store, st, bad) && store.writes == before, "una red inválida no se escribe");
    check(useProjectNet(store, st) && st.netSource == SOURCE_PROJECT, "«Usar la del proyecto»");
    re = load(store);
    check(re.netSource == SOURCE_PROJECT && re.net.ip[3] == 87, "vuelve al proyecto y conserva lo guardado");

    printf("GUARDAR RTU\n");
    RtuConfig r = {9600, 1, 17};
    check(saveRtu(store, st, r) && st.rtuSource == SOURCE_BOARD, "saveRtu 9600 8E1 ID 17");
    re = load(store);
    check(re.rtuSource == SOURCE_BOARD && re.rtu.baud == 9600 && re.rtu.format == 1 && re.rtu.slaveId == 17, "al recargar: placa, 9600 8E1 ID 17");
    check(useProjectRtu(store, st) && load(store).rtuSource == SOURCE_PROJECT, "RTU «Usar la del proyecto»");

    printf("PIN\n");
    const uint8_t salt[SALT_LEN] = {1, 2, 3, 4, 5, 6, 7, 8};
    check(!setPin(store, st, "12", salt), "un PIN corto se rechaza");
    check(setPin(store, st, "482913", salt) && st.hasPin, "setPin 482913");
    re = load(store);
    check(re.hasPin && checkPin(re, "482913") && !checkPin(re, "0000") && !checkPin(re, "482914"), "al recargar: sólo vale el PIN nuevo");
    check(store.data["pin_h"].size() == 32 && store.data["pin_s"].size() == 8, "se guarda hash (32) y sal (8), no el PIN");
    bool plain = false;
    for (auto &kv : store.data)
        if (kv.second.size() >= 6 && memcmp(kv.second.data(), "482913", 6) == 0) plain = true;
    check(!plain, "el PIN no aparece en claro en la NVS");
    uint8_t salt2[SALT_LEN] = {9, 9, 9, 9, 9, 9, 9, 9};
    uint8_t h1[32], h2[32];
    hashPin(salt, "482913", h1);
    hashPin(salt2, "482913", h2);
    check(memcmp(h1, h2, 32) != 0, "otra sal da otro hash");
    check(resetPin(store, st) && !load(store).hasPin && checkPin(load(store), "0000"), "resetPin vuelve a 0000");

    printf("DATOS DAÑADOS\n");
    {
        MapStore s2;
        State x = defaultState();
        saveNet(s2, x, n);
        s2.data.erase("mask");
        check(load(s2).netSource == SOURCE_PROJECT, "falta una clave de red: la red vuelve al proyecto");
        MapStore s3;
        State y = defaultState();
        saveRtu(s3, y, r);
        uint8_t badFmt = 9;
        s3.putU8("fmt", badFmt);
        check(load(s3).rtuSource == SOURCE_PROJECT && load(s3).rtu.baud == 19200, "formato inválido en NVS: RTU del proyecto y valores por defecto");
        MapStore s4;
        State z = defaultState();
        saveNet(s4, z, n);
        s4.putU8("ver", 2);
        check(load(s4).netSource == SOURCE_PROJECT, "otra versión del formato: se ignora");
        MapStore s5;
        State w = defaultState();
        s5.failWrites = true;
        check(!saveNet(s5, w, n) && w.netSource == SOURCE_PROJECT, "si la NVS falla, el estado no cambia");
    }

    printf("MAC\n");
    const uint8_t base[6] = {0xC4, 0xD8, 0xD5, 0x8D, 0x13, 0x80};
    uint8_t eth[6];
    ethernetMacFromBase(base, eth);
    check(eth[0] == 0xC4 && eth[3] == 0x8D && eth[4] == 0x13 && eth[5] == 0x83, "MAC Ethernet = MAC base + 3 (C4:D8:D5:8D:13:83), única por placa");

    printf("\n%s (%d fallas)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
