// Carga por USB protegida con el PIN y nombre del programa (ver jwplc_usb_guard.h).
#include "../include/jwplc_usb_guard.h"

#if defined(JWPLC_BASIC_V3)
#include "soc/soc_caps.h"
#if SOC_USB_SERIAL_JTAG_SUPPORTED
#include "soc/usb_serial_jtag_struct.h"
#endif
#if !defined(JWPLC_RECOVERY_BUILD)
#include <atomic>
#include <string.h>
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"
#endif

// El host ve la desconexión al soltar el pull-up de D+.
static void usbPads(bool on)
{
#if SOC_USB_SERIAL_JTAG_SUPPORTED
    if (on)
    {
        USB_SERIAL_JTAG.conf0.pad_pull_override = 0;
        USB_SERIAL_JTAG.conf0.dp_pullup = 1;
        USB_SERIAL_JTAG.conf0.usb_pad_enable = 1;
    }
    else
    {
        USB_SERIAL_JTAG.conf0.dp_pullup = 0;
        USB_SERIAL_JTAG.conf0.dm_pullup = 0;
        USB_SERIAL_JTAG.conf0.pad_pull_override = 1;
        USB_SERIAL_JTAG.conf0.usb_pad_enable = 0;
    }
#else
    (void)on;
#endif
}

#if defined(JWPLC_RECOVERY_BUILD)
// El programa pudo dejar el USB desconectado y el reinicio por software no repone esos registros.
extern "C" void jwplcUsbGuardBegin(void) { usbPads(true); }
extern "C" bool jwplcUsbProtected(void) { return false; }
extern "C" bool jwplcUsbEnabled(void) { return true; }
extern "C" uint32_t jwplcUsbRemaining_s(void) { return 0; }
extern "C" void jwplcUsbUnlock(uint32_t) {}
extern "C" void jwplcUsbLock(void) {}
extern "C" void jwplcUsbPinChanged(bool) {}
#else

extern "C" const char jwplcSketchName[] __attribute__((weak)); // lo define Arduino.h en el sketch

static std::atomic<bool> g_protected{false};
static std::atomic<bool> g_enabled{true};
static std::atomic<int64_t> g_untilUs{0};
static esp_timer_handle_t g_timer = nullptr;

static void apply(bool on)
{
    g_enabled = on;
    usbPads(on);
}

static void expired(void *)
{
    g_untilUs = 0;
    if (g_protected)
        apply(false);
}

// Las mismas claves que lee JWPLC_SysConfig (jwcfg_core.h).
static bool ownPinStored()
{
    nvs_handle_t h;
    if (nvs_open("jwcfg", NVS_READONLY, &h) != ESP_OK)
        return false;
    size_t salt = 0, hash = 0;
    const bool own = nvs_get_blob(h, "pin_s", nullptr, &salt) == ESP_OK && salt == 8 &&
                     nvs_get_blob(h, "pin_h", nullptr, &hash) == ESP_OK && hash == 32;
    nvs_close(h);
    return own;
}

static void saveSketchName()
{
    if (jwplcSketchName == nullptr)
        return;
    size_t len = strlen(jwplcSketchName);
    if (len > 4 && strcmp(jwplcSketchName + len - 4, ".ino") == 0)
        len -= 4;
    char old[64];
    if (len == 0)
        return;
    if (len > sizeof(old))
        len = sizeof(old);
    nvs_handle_t h;
    if (nvs_open("jwapp", NVS_READWRITE, &h) != ESP_OK)
        return;
    size_t oldLen = sizeof(old);
    if (nvs_get_blob(h, "nombre", old, &oldLen) != ESP_OK || oldLen != len || memcmp(old, jwplcSketchName, len) != 0)
    {
        nvs_set_blob(h, "nombre", jwplcSketchName, len); // solo cuando cambia: no gasta la flash
        nvs_commit(h);
    }
    nvs_close(h);
}

// Al pasar a la recuperación el USB queda conectado aunque la grabada en la placa sea anterior a este cambio.
static void onRestart()
{
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    if (boot != nullptr && boot->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY)
        usbPads(true);
}

extern "C" void jwplcUsbGuardBegin(void)
{
    g_protected = ownPinStored();
    apply(!g_protected);
    esp_register_shutdown_handler(onRestart);
    saveSketchName();
}

extern "C" bool jwplcUsbProtected(void) { return g_protected; }
extern "C" bool jwplcUsbEnabled(void) { return g_enabled; }

extern "C" uint32_t jwplcUsbRemaining_s(void)
{
    const int64_t until = g_untilUs;
    const int64_t left = until - esp_timer_get_time();
    return until == 0 || left <= 0 ? 0 : (uint32_t)((left + 999999) / 1000000);
}

extern "C" void jwplcUsbUnlock(uint32_t ms)
{
    if (!g_protected)
        return;
    if (g_timer == nullptr)
    {
        esp_timer_create_args_t args = {};
        args.callback = expired;
        args.name = "jw_usb";
        if (esp_timer_create(&args, &g_timer) != ESP_OK)
            return; // sin temporizador no se habilita: quedaría abierto
    }
    esp_timer_stop(g_timer);
    if (esp_timer_start_once(g_timer, (uint64_t)ms * 1000ULL) != ESP_OK)
        return;
    g_untilUs = esp_timer_get_time() + (int64_t)ms * 1000;
    apply(true);
}

extern "C" void jwplcUsbLock(void)
{
    if (!g_protected)
        return;
    if (g_timer != nullptr)
        esp_timer_stop(g_timer);
    g_untilUs = 0;
    apply(false);
}

extern "C" void jwplcUsbPinChanged(bool ownPin)
{
    g_protected = ownPin;
    if (ownPin)
    {
        jwplcUsbUnlock(JWPLC_USB_UNLOCK_MS);
        return;
    }
    if (g_timer != nullptr)
        esp_timer_stop(g_timer);
    g_untilUs = 0;
    apply(true);
}
#endif
#endif
