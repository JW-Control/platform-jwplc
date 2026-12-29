// Manifiesto de JWPLC_OTA (formato jwplc-ota-3): el texto que describe la versión publicada en el servidor.
//
//   format=jwplc-ota-3
//   program=Bombeo
//   version=1.2.0
//   board=v3                      (v2 = ESP32, v3 = ESP32-S3)
//   date=1767024000               (opcional, segundos unix en hora local)
//   size=982144
//   sha256=<64 hex>
//   url=Bombeo-1.2.0-v3.bin       (junto al manifiesto, o una dirección http/https completa)
//   notes=Corrige la alternancia  (opcional)
//   downgrade_from=1.3.0          (opcional: permite volver atrás desde esa versión)
//   sig=<DER hex>                 (opcional: ECDSA P-256 / SHA-256 de todos los bytes anteriores)
//
// Una línea por campo; las vacías y las que empiezan con # se ignoran, y las claves desconocidas también. Es la misma
// idea y la misma firma que jwplc-ota-2 del JWPLC Laundry (JW Cloud), con los campos de un programa cualquiera.
// C++ puro: se prueba en la PC (tools/ota/pruebas.mjs).
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace jwota
{

constexpr size_t MANIFEST_MAX = 2048;
constexpr size_t SIG_MAX = 80; // ECDSA P-256 en DER: hasta 72 bytes

struct Manifest
{
    char format[16];
    char program[24];
    char version[16];
    char board[8];
    char url[200];
    char notes[100];
    char downgradeFrom[16];
    char shaHex[65];
    uint8_t sha[32];
    uint32_t date;
    uint32_t size;
    uint8_t sig[SIG_MAX];
    size_t sigLen;    // 0 = sin firma
    size_t signedLen; // bytes cubiertos por la firma
};

enum ManifestError : uint8_t
{
    MF_OK = 0,
    MF_FORMAT,  // no es un manifiesto o le falta un campo
    MF_PROGRAM, // es de otro programa
    MF_BOARD,   // es para la otra placa
    MF_VERSION, // versión que no se entiende
};

inline int hexNibble(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// Hex a bytes. Devuelve cuántos bytes, o 0 si hay algo que no es hex o no cabe.
inline size_t hexBytes(const char *hex, uint8_t *out, size_t cap)
{
    const size_t n = strlen(hex);
    if (n == 0 || n % 2 != 0 || n / 2 > cap)
        return 0;
    for (size_t i = 0; i < n; i += 2)
    {
        const int hi = hexNibble(hex[i]);
        const int lo = hexNibble(hex[i + 1]);
        if (hi < 0 || lo < 0)
            return 0;
        out[i / 2] = (uint8_t)(hi << 4 | lo);
    }
    return n / 2;
}

// "1.2.0" o "v1.2" a un número comparable. false si no tiene esa forma (1 a 4 números de 0 a 65535).
inline bool versionCode(const char *v, uint64_t &out)
{
    out = 0;
    if (*v == 'v' || *v == 'V')
        v++;
    int parts = 0;
    while (parts < 4)
    {
        if (*v < '0' || *v > '9')
            return false;
        uint32_t n = 0;
        while (*v >= '0' && *v <= '9')
        {
            n = n * 10 + (uint32_t)(*v++ - '0');
            if (n > 65535)
                return false;
        }
        out = out << 16 | n;
        parts++;
        if (*v == '\0')
        {
            out <<= 16 * (4 - parts);
            return true;
        }
        if (*v++ != '.')
            return false;
    }
    return false;
}

inline uint8_t parseManifest(const char *text, size_t len, Manifest &m)
{
    memset(&m, 0, sizeof(m));
    if (text == nullptr || len == 0 || len > MANIFEST_MAX)
        return MF_FORMAT;
    char sigHex[SIG_MAX * 2 + 1] = "";
    char number[12];
    struct Field
    {
        const char *key;
        char *dst;
        size_t cap;
    };
    size_t pos = 0;
    while (pos < len)
    {
        const size_t start = pos;
        const char *nl = (const char *)memchr(text + pos, '\n', len - pos);
        size_t end = nl != nullptr ? (size_t)(nl - text) : len;
        pos = end + 1;
        while (end > start && (text[end - 1] == '\r' || text[end - 1] == ' '))
            end--;
        if (end == start || text[start] == '#')
            continue;
        if (m.signedLen != 0)
            return MF_FORMAT; // nada puede seguir a la firma: lo que no está firmado no se acepta
        const char *eq = (const char *)memchr(text + start, '=', end - start);
        if (eq == nullptr)
            return MF_FORMAT;
        const size_t kl = (size_t)(eq - (text + start));
        const char *val = eq + 1;
        const size_t vl = (size_t)(text + end - val);
        char sizeText[12] = "", dateText[12] = "";
        const Field fields[] = {
            {"format", m.format, sizeof(m.format)},    {"program", m.program, sizeof(m.program)},
            {"version", m.version, sizeof(m.version)}, {"board", m.board, sizeof(m.board)},
            {"url", m.url, sizeof(m.url)},             {"notes", m.notes, sizeof(m.notes)},
            {"sha256", m.shaHex, sizeof(m.shaHex)},    {"downgrade_from", m.downgradeFrom, sizeof(m.downgradeFrom)},
            {"size", sizeText, sizeof(sizeText)},      {"date", dateText, sizeof(dateText)},
            {"sig", sigHex, sizeof(sigHex)},
        };
        for (const Field &f : fields)
        {
            if (strlen(f.key) != kl || memcmp(f.key, text + start, kl) != 0)
                continue;
            if (vl >= f.cap && f.dst != m.notes)
                return MF_FORMAT;
            const size_t n = vl < f.cap ? vl : f.cap - 1; // las notas largas se recortan
            memcpy(f.dst, val, n);
            f.dst[n] = '\0';
            if (f.dst == sizeText || f.dst == dateText)
            {
                memcpy(number, f.dst, sizeof(number));
                char *stop = nullptr;
                const unsigned long long v = strtoull(number, &stop, 10);
                if (number[0] < '0' || number[0] > '9' || *stop != '\0' || v > 0xFFFFFFFFull)
                    return MF_FORMAT;
                (f.dst == sizeText ? m.size : m.date) = (uint32_t)v;
            }
            else if (f.dst == sigHex)
            {
                m.sigLen = hexBytes(sigHex, m.sig, sizeof(m.sig));
                m.signedLen = start;
                if (m.sigLen < 8 || start == 0)
                    return MF_FORMAT;
            }
        }
    }
    if (strcmp(m.format, "jwplc-ota-3") != 0 || m.program[0] == '\0' || m.url[0] == '\0' || m.size == 0 ||
        strlen(m.shaHex) != 64 || hexBytes(m.shaHex, m.sha, sizeof(m.sha)) != 32)
        return MF_FORMAT;
    return MF_OK;
}

// ¿Sirve para este programa y esta placa? newer = hay que instalarla.
inline uint8_t checkManifest(const Manifest &m, const char *program, const char *version, const char *board, bool &newer)
{
    newer = false;
    if (strcmp(m.program, program) != 0)
        return MF_PROGRAM;
    if (strcmp(m.board, board) != 0)
        return MF_BOARD;
    uint64_t mine = 0, offered = 0, from = 0;
    if (!versionCode(version, mine) || !versionCode(m.version, offered))
        return MF_VERSION;
    newer = offered > mine ||
            (offered < mine && m.downgradeFrom[0] != '\0' && versionCode(m.downgradeFrom, from) && from == mine);
    return MF_OK;
}

struct Url
{
    bool tls;
    char host[96];
    uint16_t port;
    char path[256];
};

inline bool parseUrl(const char *u, Url &out)
{
    if (strncmp(u, "https://", 8) == 0)
    {
        out.tls = true;
        out.port = 443;
        u += 8;
    }
    else if (strncmp(u, "http://", 7) == 0)
    {
        out.tls = false;
        out.port = 80;
        u += 7;
    }
    else
        return false;
    const size_t hl = strcspn(u, "/:?");
    if (hl == 0 || hl >= sizeof(out.host))
        return false;
    memcpy(out.host, u, hl);
    out.host[hl] = '\0';
    u += hl;
    if (*u == ':')
    {
        const long port = strtol(u + 1, nullptr, 10);
        if (port < 1 || port > 65535)
            return false;
        out.port = (uint16_t)port;
        u += strcspn(u, "/?");
    }
    // Sin espacios ni caracteres de control: la ruta va tal cual en la petición.
    for (const char *c = u; *c; c++)
        if ((uint8_t)*c <= ' ' || (uint8_t)*c >= 0x7F)
            return false;
    if (strlen(u) + 2 > sizeof(out.path))
        return false;
    out.path[0] = '/';
    strcpy(out.path + (*u == '/' ? 0 : 1), u);
    return true;
}

// Dirección del binario: completa, o relativa a la carpeta del manifiesto.
inline bool resolveUrl(const Url &manifest, const char *url, Url &out)
{
    if (strstr(url, "://") != nullptr)
        return parseUrl(url, out);
    char full[400];
    const size_t cut = strcspn(manifest.path, "?");
    size_t dir = cut;
    while (dir > 0 && manifest.path[dir - 1] != '/')
        dir--;
    if (url[0] == '/')
        dir = 0;
    if (dir + strlen(url) >= sizeof(out.path))
        return false;
    memcpy(full, "http://x", 8);
    memcpy(full + 8, manifest.path, dir);
    strcpy(full + 8 + dir, url);
    if (!parseUrl(full, out))
        return false;
    out.tls = manifest.tls;
    out.port = manifest.port;
    strcpy(out.host, manifest.host);
    return true;
}

// Dirección IP de una red privada (10.x, 172.16-31.x, 192.168.x). Solo ahí se acepta HTTP sin cifrar ni firma.
inline bool isPrivateHost(const char *host)
{
    unsigned p[4];
    const char *c = host;
    for (int i = 0; i < 4; i++)
    {
        if (*c < '0' || *c > '9')
            return false;
        char *stop = nullptr;
        p[i] = (unsigned)strtoul(c, &stop, 10);
        if (p[i] > 255 || *stop != (i < 3 ? '.' : '\0'))
            return false;
        c = stop + 1;
    }
    return p[0] == 10 || (p[0] == 192 && p[1] == 168) || (p[0] == 172 && p[1] >= 16 && p[1] <= 31);
}

} // namespace jwota
