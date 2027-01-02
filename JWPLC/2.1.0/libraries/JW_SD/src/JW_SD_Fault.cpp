// Por qué no monta la microSD. Solo lee: la llama JW_SD una vez, en el último intento, con la tarjeta desmontada.
#include "JW_SD.h"

#if defined(ESP32)
#include <diskio_impl.h>
#include <esp_heap_caps.h>
#include <string.h>
#include "ff.h"
#if !defined(JWPLC_BASIC_V3)
#include <sd_diskio.h>
#endif

static JW_SDFault bootSector(const uint8_t *b)
{
    if (memcmp(b + 3, "EXFAT   ", 8) == 0)
    {
        return JW_SD_FAULT_EXFAT;
    }
    if (memcmp(b + 3, "NTFS    ", 8) == 0)
    {
        return JW_SD_FAULT_NTFS;
    }
    if (memcmp(b + 54, "FAT", 3) == 0 || memcmp(b + 82, "FAT32", 5) == 0)
    {
        return JW_SD_FAULT_CORRUPT; // es FAT y aun así no montó
    }
    return JW_SD_FAULT_NO_FORMAT;
}

// La tarjeta responde y se lee, pero FatFs no reconoce su contenido: se mira el sector 0 y la primera partición.
static JW_SDFault contents(BYTE pdrv, uint32_t sectors)
{
    uint8_t *b = static_cast<uint8_t *>(heap_caps_malloc(512, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    if (b == nullptr)
    {
        return JW_SD_FAULT_MOUNT;
    }
    JW_SDFault fault = JW_SD_FAULT_READ;
    if (disk_read(pdrv, b, 0, 1) == RES_OK)
    {
        fault = bootSector(b);
        const uint8_t type = b[450];
        const uint32_t start = b[454] | (b[455] << 8) | (b[456] << 16) | ((uint32_t)b[457] << 24);
        if (fault == JW_SD_FAULT_NO_FORMAT && b[510] == 0x55 && b[511] == 0xAA && type != 0)
        {
            if (start == 0 || start >= sectors)
            {
                fault = JW_SD_FAULT_CORRUPT; // tabla de particiones sin sentido
            }
            else if (disk_read(pdrv, b, start, 1) != RES_OK)
            {
                fault = JW_SD_FAULT_READ;
            }
            else
            {
                fault = bootSector(b);
                if (fault == JW_SD_FAULT_NO_FORMAT)
                {
                    const bool fat = type == 0x01 || type == 0x04 || type == 0x06 || type == 0x0B || type == 0x0C || type == 0x0E;
                    fault = fat ? JW_SD_FAULT_CORRUPT : JW_SD_FAULT_OTHER_FORMAT;
                }
            }
        }
    }
    free(b);
    return fault;
}

JW_SDFault jwSdDriveFault(uint8_t pdrv, uint32_t sectors)
{
    FATFS *fs = static_cast<FATFS *>(heap_caps_calloc(1, sizeof(FATFS), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    if (fs == nullptr)
    {
        return JW_SD_FAULT_MOUNT;
    }
    const char drive[3] = {(char)('0' + pdrv), ':', 0};
    const FRESULT result = f_mount(fs, drive, 1);
    JW_SDFault fault = JW_SD_FAULT_MOUNT;
    if (result == FR_NOT_READY)
    {
        fault = JW_SD_FAULT_NO_RESPONSE;
    }
    else if (result == FR_DISK_ERR)
    {
        fault = JW_SD_FAULT_READ;
    }
    else if (result == FR_NO_FILESYSTEM)
    {
#if !defined(JWPLC_BASIC_V3)
        sectors = sdcard_num_sectors(pdrv);
#endif
        fault = contents(pdrv, sectors);
    }
    f_mount(nullptr, drive, 0);
    free(fs);
    return fault;
}

#if !defined(JWPLC_BASIC_V3)
JW_SDFault jwSdFindFault(uint8_t cs, SPIClass *spi, uint32_t frequency)
{
    const uint8_t pdrv = sdcard_init(cs, spi, (int)frequency);
    if (pdrv == 0xFF)
    {
        return JW_SD_FAULT_MOUNT;
    }
    const JW_SDFault fault = jwSdDriveFault(pdrv, 0);
    sdcard_uninit(pdrv);
    return fault;
}
#endif
#endif
