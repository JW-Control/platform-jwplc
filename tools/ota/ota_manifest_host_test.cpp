// Prueba de host del manifiesto de JWPLC_OTA. La corre tools/ota/pruebas.mjs, que pasa un manifiesto hecho por
// publicar.mjs (argumento 1).
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "../../JWPLC/2.1.0/libraries/JWPLC_OTA/src/JWPLC_OTA_Manifest.h"

using namespace jwota;
static int fails = 0, checks = 0;
#define CHECK(c) (checks++, (c) ? (void)0 : (void)(fails++, printf("FALLA %d: %s\n", __LINE__, #c)))

static uint8_t parse(const std::string &t, Manifest &m) { return parseManifest(t.data(), t.size(), m); }
static bool newer(const char *offered, const char *mine, const char *from = "")
{
    Manifest m = {};
    strcpy(m.program, "P");
    strcpy(m.board, "v3");
    strcpy(m.version, offered);
    strcpy(m.downgradeFrom, from);
    bool n = false;
    CHECK(checkManifest(m, "P", mine, "v3", n) == MF_OK);
    return n;
}

int main(int, char **argv)
{
    std::ifstream f(argv[1], std::ios::binary);
    const std::string real((std::istreambuf_iterator<char>(f)), {});
    Manifest m;
    CHECK(parse(real, m) == MF_OK);
    CHECK(std::string(m.program) == "Bombeo" && std::string(m.version) == "1.2.0" && std::string(m.board) == "v3");
    CHECK(m.size == 4096 && m.date == 1767024000 && m.sigLen > 60 && real.compare(m.signedLen, 4, "sig=") == 0);
    CHECK(std::string(m.notes) == "Corrige la alternancia");
    bool n = false;
    CHECK(checkManifest(m, "Bombeo", "1.1.9", "v3", n) == MF_OK && n);
    CHECK(checkManifest(m, "Bombeo", "1.1.9", "v2", n) == MF_BOARD && !n);
    CHECK(checkManifest(m, "Otro", "1.1.9", "v3", n) == MF_PROGRAM);
    CHECK(checkManifest(m, "Bombeo", "beta", "v3", n) == MF_VERSION);

    CHECK(parse(real + "url=http://malo/x.bin\n", m) == MF_FORMAT); // nada después de la firma
    CHECK(parse(real.substr(0, real.find("sha256=")), m) == MF_FORMAT);
    CHECK(parse("", m) == MF_FORMAT && parse("<html>no existe</html>", m) == MF_FORMAT);
    CHECK(parse(std::string(3000, '#'), m) == MF_FORMAT);
    const std::string base = "format=jwplc-ota-3\r\nprogram=P\r\nversion=1\r\nboard=v2\r\nurl=a.bin\r\nsha256=" +
                             std::string(64, 'a') + "\r\n";
    CHECK(parse(base + "size=10\r\nnueva=1\r\n", m) == MF_OK && m.size == 10 && m.sigLen == 0);
    for (const char *bad : {"size=0\n", "size=-1\n", "size=99999999999\n", "size=1x\n", "size=\n", "sin igual\n", ""})
        CHECK(parse(base + bad, m) == MF_FORMAT);
    CHECK(parse(base + "size=10\nurl=" + std::string(250, 'a') + "\n", m) == MF_FORMAT);
    CHECK(parse(base + "size=10\nnotes=" + std::string(250, 'a') + "\n", m) == MF_OK && strlen(m.notes) == 99);
    for (size_t k = 0; k < real.size(); k++) // recortado en cualquier punto: ni se cae ni se acepta a medias
        CHECK(parse(real.substr(0, k), m) != MF_OK || k > real.find("url="));

    CHECK(newer("1.10.0", "1.9.9") && newer("2", "1.9.9") && newer("v1.2.1", "1.2") && newer("1.2.0.1", "1.2.0"));
    CHECK(!newer("1.2.0", "1.2") && !newer("1.1", "1.2") && !newer("1.1", "1.2", "1.3") && newer("1.1", "1.2", "1.2.0"));
    uint64_t c;
    CHECK(!versionCode("", c) && !versionCode("1.", c) && !versionCode("1.2.3.4.5", c) && !versionCode("70000", c));

    Url u, r;
    CHECK(parseUrl("https://a.com/x/m.txt?t=1", u) && u.tls && u.port == 443 && std::string(u.path) == "/x/m.txt?t=1");
    CHECK(resolveUrl(u, "b.bin", r) && r.tls && std::string(r.host) == "a.com" && std::string(r.path) == "/x/b.bin");
    CHECK(resolveUrl(u, "/b.bin", r) && std::string(r.path) == "/b.bin");
    CHECK(resolveUrl(u, "http://c.com:81/z", r) && !r.tls && r.port == 81 && std::string(r.host) == "c.com");
    CHECK(parseUrl("http://10.0.0.1:8080", u) && u.port == 8080 && std::string(u.path) == "/");
    CHECK(resolveUrl(u, "b.bin", r) && r.port == 8080 && std::string(r.path) == "/b.bin");
    CHECK(!parseUrl("ftp://a/x", u) && !parseUrl("http:///x", u) && !parseUrl("http://a/x y", u));
    CHECK(!parseUrl("http://a/x\r\nHost: b", u) && !parseUrl("http://a:0/", u) && !parseUrl("http://a:99999/", u));
    CHECK(isPrivateHost("192.168.1.10") && isPrivateHost("10.1.2.3") && isPrivateHost("172.16.0.1"));
    CHECK(!isPrivateHost("172.32.0.1") && !isPrivateHost("8.8.8.8") && !isPrivateHost("192.168.1.10.malo.com") &&
          !isPrivateHost("10.malo.com") && !isPrivateHost("192.168.1"));
    printf("manifiesto OTA: %d comprobaciones, %d fallas\n", checks, fails);
    return fails != 0;
}
