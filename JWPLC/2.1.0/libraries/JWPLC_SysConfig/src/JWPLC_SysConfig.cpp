#include "JWPLC_SysConfig.h"

#include <Preferences.h>
#include <jwplc_peripherals.h>
#include <esp_mac.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <esp_random.h>

namespace
{
// Leer la NVS usa la flash, y todas las claves seguidas toman varios ms. En la tarea del sistema se cede el paso a loop() cada
// 1 ms (solo v3); en cualquier otra tarea jwplcSystemPause() no hace nada.
void restBetweenReads()
{
#if defined(JWPLC_BASIC_V3)
    static uint32_t lastUs = 0;
    if ((uint32_t)(micros() - lastUs) >= 1000)
    {
        jwplcSystemPause();
        lastUs = micros();
    }
#endif
}

// Almacén sobre Preferences. Cada operación abre y cierra el espacio: la configuración se lee al arrancar y se
// escribe sólo cuando el operador aplica un cambio, así que no hace falta mantenerlo abierto.
class PrefsStore : public jwcfg::Store
{
public:
    explicit PrefsStore(bool readOnly) : _ok(_prefs.begin(jwcfg::NAMESPACE, readOnly)) {}
    ~PrefsStore() override
    {
        if (_ok)
            _prefs.end();
    }
    bool ok() const { return _ok; }

    bool getU8(const char *key, uint8_t &out) override
    {
        restBetweenReads();
        if (!_ok || !_prefs.isKey(key))
            return false;
        out = _prefs.getUChar(key, 0);
        return true;
    }
    bool getU32(const char *key, uint32_t &out) override
    {
        restBetweenReads();
        if (!_ok || !_prefs.isKey(key))
            return false;
        out = _prefs.getULong(key, 0);
        return true;
    }
    size_t getBlob(const char *key, uint8_t *out, size_t len) override
    {
        restBetweenReads();
        if (!_ok || !_prefs.isKey(key) || _prefs.getBytesLength(key) != len)
            return 0;
        return _prefs.getBytes(key, out, len);
    }
    bool putU8(const char *key, uint8_t value) override
    {
        if (!_ok)
            return false;
        if (_prefs.isKey(key) && _prefs.getUChar(key, (uint8_t)~value) == value)
            return true; // sin cambios: no gastar escrituras
        return _prefs.putUChar(key, value) == 1;
    }
    bool putU32(const char *key, uint32_t value) override
    {
        if (!_ok)
            return false;
        if (_prefs.isKey(key) && _prefs.getULong(key, ~value) == value)
            return true;
        return _prefs.putULong(key, value) == 4;
    }
    bool putBlob(const char *key, const uint8_t *data, size_t len) override
    {
        return _ok && _prefs.putBytes(key, data, len) == len;
    }
    bool remove(const char *key) override
    {
        return _ok && (!_prefs.isKey(key) || _prefs.remove(key));
    }

private:
    Preferences _prefs;
    bool _ok;
};
} // namespace

JWPLC_SysConfigClass JWPLC_SysConfig;

bool JWPLC_SysConfigClass::begin()
{
    if (!_loaded)
    {
        reload();
        if (_state.hasPin && jwcfg::checkPin(_state, jwcfg::DEFAULT_PIN))
            resetPin(); // 0000 guardado como PIN propio por una versión anterior
    }
    return _loaded;
}

void JWPLC_SysConfigClass::reload()
{
    // Sólo lectura: si "jwcfg" no existe todavía, begin() falla y quedan los valores por defecto.
    PrefsStore store(true);
    _state = store.ok() ? jwcfg::load(store) : jwcfg::defaultState();
    JWPLC_DisplayConfig display; // aparte: otra tarea puede estar leyendo la actual
    if (store.ok())
    {
        uint8_t b = 0;
        uint32_t v = 0;
        if (store.getU8("lcd_b", b) && b >= 10 && b <= 100)
            display.brightness = b;
        if (store.getU32("lcd_d", v) && v <= 3600)
            display.dimSec = (uint16_t)v;
        if (store.getU32("lcd_o", v) && v <= 3600)
            display.offSec = (uint16_t)v;
        if (store.getU32("lcd_i", v) && v <= 3600)
            display.idleSec = (uint16_t)v;
    }
    _display = display;
    _loaded = true;
}

const JWPLC_DisplayConfig &JWPLC_SysConfigClass::display() const
{
    return _display;
}

bool JWPLC_SysConfigClass::saveDisplay(const JWPLC_DisplayConfig &cfg)
{
    if (cfg.brightness < 10 || cfg.brightness > 100)
    {
        _error = "BRILLO FUERA DE RANGO";
        return false;
    }
    if (cfg.dimSec > 0 && cfg.offSec > 0 && cfg.dimSec >= cfg.offSec)
    {
        _error = "APAGAR DEBE IR DESPUES DE ATENUAR";
        return false;
    }
    PrefsStore store(false);
    const bool ok = store.ok() && store.putU8("lcd_b", cfg.brightness) && store.putU32("lcd_d", cfg.dimSec) &&
                    store.putU32("lcd_o", cfg.offSec) && store.putU32("lcd_i", cfg.idleSec);
    _error = ok ? nullptr : "ERROR AL GUARDAR EN NVS";
    if (ok)
        _display = cfg;
    return ok;
}

bool JWPLC_SysConfigClass::netFromBoard() const
{
    return _state.netSource == jwcfg::SOURCE_BOARD;
}

bool JWPLC_SysConfigClass::rtuFromBoard() const
{
    return _state.rtuSource == jwcfg::SOURCE_BOARD;
}

const jwcfg::NetConfig &JWPLC_SysConfigClass::net() const
{
    return _state.net;
}

const jwcfg::RtuConfig &JWPLC_SysConfigClass::rtu() const
{
    return _state.rtu;
}

bool JWPLC_SysConfigClass::saveNet(const jwcfg::NetConfig &net)
{
    if (!jwcfg::validNet(net, &_error))
        return false;
    PrefsStore store(false);
    const bool ok = store.ok() && jwcfg::saveNet(store, _state, net);
    _error = ok ? nullptr : "Error al guardar";
    return ok;
}

bool JWPLC_SysConfigClass::saveRtu(const jwcfg::RtuConfig &rtu)
{
    if (!jwcfg::validRtu(rtu, &_error))
        return false;
    PrefsStore store(false);
    const bool ok = store.ok() && jwcfg::saveRtu(store, _state, rtu);
    _error = ok ? nullptr : "Error al guardar";
    return ok;
}

bool JWPLC_SysConfigClass::useProjectNet()
{
    PrefsStore store(false);
    const bool ok = store.ok() && jwcfg::useProjectNet(store, _state);
    _error = ok ? nullptr : "Error al guardar";
    return ok;
}

bool JWPLC_SysConfigClass::useProjectRtu()
{
    PrefsStore store(false);
    const bool ok = store.ok() && jwcfg::useProjectRtu(store, _state);
    _error = ok ? nullptr : "Error al guardar";
    return ok;
}

const char *JWPLC_SysConfigClass::lastError() const
{
    return _error;
}

bool JWPLC_SysConfigClass::checkPin(const char *pin) const
{
    return jwcfg::checkPin(_state, pin);
}

bool JWPLC_SysConfigClass::setPin(const char *pin)
{
    if (!jwcfg::validPin(pin))
    {
        _error = "PIN de 4 a 6 digitos";
        return false;
    }
    uint8_t salt[jwcfg::SALT_LEN];
    esp_fill_random(salt, sizeof(salt));
    PrefsStore store(false);
    const bool ok = store.ok() && jwcfg::setPin(store, _state, pin, salt);
#if defined(JWPLC_BASIC_V3)
    if (ok)
        jwplcUsbPinChanged(_state.hasPin);
#endif
    _error = ok ? nullptr : "Error al guardar";
    return ok;
}

bool JWPLC_SysConfigClass::pinIsDefault() const
{
    return !_state.hasPin;
}

bool JWPLC_SysConfigClass::resetPin()
{
    PrefsStore store(false);
    const bool ok = store.ok() && jwcfg::resetPin(store, _state);
#if defined(JWPLC_BASIC_V3)
    if (ok)
        jwplcUsbPinChanged(false);
#endif
    return ok;
}

void JWPLC_SysConfigClass::ethernetMac(uint8_t out[6]) const
{
    if (esp_read_mac(out, ESP_MAC_ETH) != ESP_OK)
    {
        uint8_t base[6];
        baseMac(base);
        jwcfg::ethernetMacFromBase(base, out);
    }
}

void JWPLC_SysConfigClass::baseMac(uint8_t out[6]) const
{
    esp_efuse_mac_get_default(out);
}

bool JWPLC_SysConfigClass::rebootToPrograms()
{
    const esp_partition_t *factory =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
    if (factory == nullptr)
    {
        _error = "Sin recuperacion";
        return false;
    }
    Preferences nvs;
    if (!nvs.begin(JWPLC_SYSCONFIG_REC_NAMESPACE, false))
    {
        _error = "Error al guardar";
        return false;
    }
    const bool saved = nvs.putUChar(JWPLC_SYSCONFIG_REC_OPEN_KEY, JWPLC_SYSCONFIG_REC_OPEN_PROGRAMS) == 1;
    if (!saved || esp_ota_set_boot_partition(factory) != ESP_OK)
    {
        nvs.remove(JWPLC_SYSCONFIG_REC_OPEN_KEY);
        nvs.end();
        _error = saved ? "No se pudo reiniciar" : "Error al guardar";
        return false;
    }
    nvs.end();
    esp_restart();
    return true; // no llega
}

bool JWPLC_SysConfigClass::takeProgramsRequest()
{
    Preferences nvs;
    if (!nvs.begin(JWPLC_SYSCONFIG_REC_NAMESPACE, false))
        return false;
    const bool requested = nvs.isKey(JWPLC_SYSCONFIG_REC_OPEN_KEY) &&
                           nvs.getUChar(JWPLC_SYSCONFIG_REC_OPEN_KEY, 0) == JWPLC_SYSCONFIG_REC_OPEN_PROGRAMS;
    if (nvs.isKey(JWPLC_SYSCONFIG_REC_OPEN_KEY))
        nvs.remove(JWPLC_SYSCONFIG_REC_OPEN_KEY);
    nvs.end();
    return requested;
}

uint32_t JWPLC_SysConfigClass::serialConfig(uint8_t format)
{
    const bool two = jwcfg::formatStopBits(format) == 2;
    switch (jwcfg::formatParity(format))
    {
    case jwcfg::PARITY_EVEN:
        return two ? SERIAL_8E2 : SERIAL_8E1;
    case jwcfg::PARITY_ODD:
        return two ? SERIAL_8O2 : SERIAL_8O1;
    default:
        return two ? SERIAL_8N2 : SERIAL_8N1;
    }
}

const char *JWPLC_SysConfigClass::formatName(uint8_t format)
{
    return jwcfg::formatName(format);
}
