// Formato de la microSD de la v3 en FAT32, también de las de 64 GB o más, que vienen en exFAT y no montan.
// Solo se ejecuta desde CONFIG (JW_SD_Format.h): ningún montaje formatea una tarjeta por su cuenta.
#include "JW_SD.h"

#if defined(JWPLC_BASIC_V3)
#include <driver/sdmmc_host.h>
#include <diskio_impl.h> // antes de diskio_sdmmc.h, que usa sus tipos sin incluirla
#include <diskio_sdmmc.h>
#include <esp_heap_caps.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>
#include "ff.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace
{
// Tarjeta sin montar: solo el controlador, la tarjeta y su unidad FatFs. Requiere SD_MMC cerrada.
struct RawCard
{
    sdmmc_card_t card = {};
    BYTE pdrv = FF_DRV_NOT_USED;
    char drive[3] = {0, ':', 0};
    bool host = false;

    bool open(int clk, int cmd, int d0)
    {
        sdmmc_host_t config = SDMMC_HOST_DEFAULT();
        config.flags = SDMMC_HOST_FLAG_1BIT;
        config.slot = SDMMC_HOST_SLOT_1;
        config.max_freq_khz = SDMMC_FREQ_HIGHSPEED;

        sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
        slot.clk = (gpio_num_t)clk;
        slot.cmd = (gpio_num_t)cmd;
        slot.d0 = (gpio_num_t)d0;
        slot.d1 = slot.d2 = slot.d3 = GPIO_NUM_NC;
        slot.width = 1;

        host = sdmmc_host_init() == ESP_OK;
        if (!host || sdmmc_host_init_slot(config.slot, &slot) != ESP_OK || sdmmc_card_init(&config, &card) != ESP_OK)
        {
            return false;
        }
        BYTE free = FF_DRV_NOT_USED;
        if (ff_diskio_get_drive(&free) != ESP_OK || free == FF_DRV_NOT_USED)
        {
            return false;
        }
        pdrv = free;
        drive[0] = (char)('0' + pdrv);
        ff_diskio_register_sdmmc(pdrv, &card);
        return true;
    }

    ~RawCard()
    {
        if (pdrv != FF_DRV_NOT_USED)
        {
            ff_diskio_unregister(pdrv);
        }
        if (host)
        {
            sdmmc_host_deinit();
        }
    }
};
} // namespace

volatile uint64_t jwSdRawCapacity = 0;
volatile bool jwSdRawExfat = false;

// exFAT: «EXFAT   » en el arranque del volumen, que está en el sector 0 o en el de la primera partición (MBR).
static bool isExfat(BYTE pdrv, uint32_t sectors)
{
    uint8_t *b = static_cast<uint8_t *>(heap_caps_malloc(512, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    if (b == nullptr)
    {
        return false;
    }
    bool found = false;
    uint32_t sector = 0;
    for (uint8_t i = 0; i < 2 && disk_read(pdrv, b, sector, 1) == RES_OK; ++i)
    {
        found = memcmp(b + 3, "EXFAT   ", 8) == 0;
        sector = b[454] | (b[455] << 8) | (b[456] << 16) | ((uint32_t)b[457] << 24);
        if (found || sector == 0 || sector >= sectors)
        {
            break;
        }
    }
    free(b);
    return found;
}

// La tarjeta responde pero no tiene FAT. Un fallo de lectura no cuenta: no se debe sugerir borrar una tarjeta con datos.
bool jwSdNeedsFormat(int clk, int cmd, int d0)
{
    RawCard raw;
    if (!raw.open(clk, cmd, d0))
    {
        return false;
    }
    jwSdRawCapacity = (uint64_t)raw.card.csd.capacity * raw.card.csd.sector_size;
    FATFS *fs = static_cast<FATFS *>(heap_caps_calloc(1, sizeof(FATFS), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    if (fs == nullptr)
    {
        return false;
    }
    const FRESULT result = f_mount(fs, raw.drive, 1);
    f_mount(nullptr, raw.drive, 0);
    free(fs);
    if (result != FR_NO_FILESYSTEM)
    {
        return false;
    }
    jwSdRawExfat = isExfat(raw.pdrv, (uint32_t)raw.card.csd.capacity);
    return true;
}

bool jwSdFormatFat32(int clk, int cmd, int d0, uint32_t clusterBytes)
{
    RawCard raw;
    if (!raw.open(clk, cmd, d0))
    {
        return false;
    }

    // Más memoria = escrituras más largas: en 128 GB hay que poner en cero unos 32 MB de tablas.
    size_t size = 32768;
    void *work = heap_caps_malloc(size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (work == nullptr)
    {
        size = 4096;
        work = heap_caps_malloc(size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    }
    if (work == nullptr)
    {
        return false;
    }

    // Más de 4 GB: FAT32 con los datos alineados a 4 MB, el bloque de borrado habitual. Menores: FAT16 o FAT32, lo que toque.
    const bool large = (uint32_t)raw.card.csd.capacity > 8388608UL;
    MKFS_PARM options = {};
    options.fmt = large ? FM_FAT32 : (FM_FAT | FM_FAT32);
    options.n_fat = 2;
    options.align = large ? 8192 : 0;
    // 0 = de fábrica: bloque de 32 KB, el más rápido de los medidos que toda PC acepta; en las menores lo elige FatFs.
    options.au_size = clusterBytes != 0 ? clusterBytes : (large ? 32768 : 0);
    const FRESULT result = f_mkfs(raw.drive, &options, work, size);
    free(work);
    return result == FR_OK;
}
#endif
