// Identidad de fábrica del JWPLC Basic v3 (variante, serie y revisiones). Ver jwplc_identity.h.
#include "jwplc_hardware_config.h"

#if defined(JWPLC_BASIC_V3)

#include "jwplc_identity.h"

#include <Arduino.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "esp_efuse.h"
#include "nvs.h"

static_assert(sizeof(JWPLC_IdentityRecord) == JWPLC_ID_RECORD_SIZE, "registro de identidad: 25 bytes");

namespace
{
    constexpr const char *NVS_NS  = "jwid";
    constexpr const char *NVS_KEY = "rec";
    constexpr size_t EFUSE_BITS   = JWPLC_ID_RECORD_SIZE * 8;  // bits 0..199 de USER_DATA (BLOCK3)

    JWPLC_IdentityRecord g_rec = {};
    uint8_t g_source = JWPLC_ID_NONE;
    volatile bool g_loaded = false;
    portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

    uint8_t crc8(const uint8_t *p, size_t n)
    {
        uint8_t c = 0;
        while (n--)
        {
            c ^= *p++;
            for (uint8_t b = 0; b < 8; ++b)
                c = (c & 0x80u) ? (uint8_t)((c << 1) ^ 0x07u) : (uint8_t)(c << 1);
        }
        return c;
    }

    bool leerEfuse(JWPLC_IdentityRecord *out)
    {
        return esp_efuse_read_block(EFUSE_BLK3, out, 0, EFUSE_BITS) == ESP_OK && jwplcIdentityValid(out);
    }

    bool leerNvs(JWPLC_IdentityRecord *out)
    {
        nvs_handle_t h;
        if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK)
            return false;
        size_t len = sizeof(*out);
        const bool ok = nvs_get_blob(h, NVS_KEY, out, &len) == ESP_OK && len == sizeof(*out);
        nvs_close(h);
        return ok && jwplcIdentityValid(out);
    }

    void cargar()
    {
        if (g_loaded)
            return;
        JWPLC_IdentityRecord r = {};
        uint8_t src = JWPLC_ID_NONE;
        if (leerEfuse(&r))
            src = JWPLC_ID_EFUSE;
        else if (leerNvs(&r))
            src = JWPLC_ID_NVS;
        else
            memset(&r, 0, sizeof(r));
        portENTER_CRITICAL(&g_mux);
        g_rec = r;
        g_source = src;
        g_loaded = true;
        portEXIT_CRITICAL(&g_mux);
    }

    String revision(const uint8_t v[3])
    {
        return String(v[0]) + "." + String(v[1]) + "." + String(v[2]);
    }
}

extern "C" bool jwplcIdentityValid(const JWPLC_IdentityRecord *rec)
{
    if (!rec || rec->magic[0] != 'J' || rec->magic[1] != 'W' || rec->format != JWPLC_ID_FORMAT)
        return false;
    if (rec->analogInputs != 0 && rec->analogInputs != 2 && rec->analogInputs != 4)
        return false;
    if (rec->serial[0] == '\0')
        return false;
    return crc8((const uint8_t *)rec, JWPLC_ID_RECORD_SIZE - 1) == rec->crc;
}

extern "C" void jwplcIdentitySeal(JWPLC_IdentityRecord *rec)
{
    rec->magic[0] = 'J';
    rec->magic[1] = 'W';
    rec->format = JWPLC_ID_FORMAT;
    rec->crc = crc8((const uint8_t *)rec, JWPLC_ID_RECORD_SIZE - 1);
}

extern "C" const JWPLC_IdentityRecord *jwplcIdentity(void)
{
    cargar();
    return g_source == JWPLC_ID_NONE ? nullptr : &g_rec;
}

extern "C" uint8_t jwplcIdentitySource(void)
{
    cargar();
    return g_source;
}

extern "C" uint8_t jwplcIdentityAnalogInputs(void)
{
    cargar();
    return g_source == JWPLC_ID_NONE ? 4 : g_rec.analogInputs;
}

extern "C" void jwplcIdentityReload(void)
{
    g_loaded = false;
    cargar();
}

extern "C" bool jwplcIdentityWriteNvs(const JWPLC_IdentityRecord *rec)
{
    if (!jwplcIdentityValid(rec))
        return false;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK)
        return false;
    const bool ok = nvs_set_blob(h, NVS_KEY, rec, sizeof(*rec)) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    jwplcIdentityReload();
    return ok;
}

extern "C" bool jwplcIdentityEraseNvs(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK)
        return false;
    const esp_err_t e = nvs_erase_key(h, NVS_KEY);
    const bool ok = (e == ESP_OK || e == ESP_ERR_NVS_NOT_FOUND) && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    jwplcIdentityReload();
    return ok;
}

extern "C" bool jwplcIdentityEfuseBlank(void)
{
    uint8_t b[JWPLC_ID_RECORD_SIZE] = {};
    if (esp_efuse_read_block(EFUSE_BLK3, b, 0, EFUSE_BITS) != ESP_OK)
        return false;
    for (uint8_t i = 0; i < sizeof(b); ++i)
        if (b[i] != 0)
            return false;
    return true;
}

extern "C" bool jwplcIdentityBurnEfuse(const JWPLC_IdentityRecord *rec)
{
    if (!jwplcIdentityValid(rec) || !jwplcIdentityEfuseBlank())
        return false;
    if (esp_efuse_write_block(EFUSE_BLK3, rec, 0, EFUSE_BITS) != ESP_OK)
        return false;
    JWPLC_IdentityRecord leido = {};
    const bool ok = leerEfuse(&leido) && memcmp(&leido, rec, sizeof(leido)) == 0;
    jwplcIdentityReload();
    return ok;
}

// =====================================================
// JWPLC_Identity
// =====================================================

JWPLC_IdentityClass JWPLC_Identity;

bool JWPLC_IdentityClass::known()
{
    return jwplcIdentitySource() != JWPLC_ID_NONE;
}

uint8_t JWPLC_IdentityClass::analogInputs()
{
    return jwplcIdentityAnalogInputs();
}

String JWPLC_IdentityClass::serial()
{
    const JWPLC_IdentityRecord *r = jwplcIdentity();
    if (!r)
        return String();
    char s[JWPLC_ID_SERIAL_LEN + 1] = {};
    memcpy(s, r->serial, JWPLC_ID_SERIAL_LEN);
    return String(s);
}

String JWPLC_IdentityClass::name()
{
    const JWPLC_IdentityRecord *r = jwplcIdentity();
    if (!r || r->analogInputs == 0)
        return String("JWPLC Basic v3");
    return String("JWPLC Basic v3 ") + String(r->analogInputs) + "AI";
}

String JWPLC_IdentityClass::topRevision()
{
    const JWPLC_IdentityRecord *r = jwplcIdentity();
    return r ? revision(r->top) : String();
}

String JWPLC_IdentityClass::bottomRevision()
{
    const JWPLC_IdentityRecord *r = jwplcIdentity();
    return r ? revision(r->bottom) : String();
}

String JWPLC_IdentityClass::source()
{
    switch (jwplcIdentitySource())
    {
    case JWPLC_ID_EFUSE:
        return String("EFUSE");
    case JWPLC_ID_NVS:
        return String("NVS");
    default:
        return String("NINGUNA");
    }
}

#endif // JWPLC_BASIC_V3
