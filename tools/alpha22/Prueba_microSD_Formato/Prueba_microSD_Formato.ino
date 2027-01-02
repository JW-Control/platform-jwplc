/*
  Prueba_microSD_Formato (banco, JWPLC Basic v3)   *** BORRA LA MICROSD ***

  Busca el tamaño de bloque (cluster) que más conviene: formatea en FAT32 con 4, 8, 16, 32 y 64 KB y mide cada uno a 40 MHz.
  Al arrancar solo muestra lo que hay en la tarjeta. No formatea nada hasta recibir F por el monitor serie.
  Al final la deja formateada con 32 KB. No mueve salidas ni usa WiFi.

  Líneas (115200), tiempos en microsegundos:
    HAY     | nombre | bytes                                       lo que se va a borrar (carpeta raíz)
    FORMATO | KB por bloque pedidos | KB reales | ok | ms          lo que tardó en formatear
    VEL     | KB por bloque | acción | KB | parte KB | memoria | abrir | transferir | cerrar | total | KB/s   (promedio)
    MAX     | igual que VEL, con la ronda más lenta
*/
#include <dirent.h>
#include <esp_vfs_fat.h>
#include <sys/stat.h>
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <ff.h>
#include <sdmmc_cmd.h>

#ifndef RONDAS
#define RONDAS 5
#endif

static const char *ARCHIVO = "/sdcard/p_vel.bin";
static constexpr size_t MAXIMO = 262144;
static constexpr size_t PARTE_MAX = 32768;

static uint8_t *g_ram = nullptr, *g_psram = nullptr;

// La tarjeta es un miembro protegido de SDMMCFS: aquí solo se lee.
struct Mirar : public fs::SDMMCFS
{
    static sdmmc_card_t *tarjeta() { return SD_MMC.*(&Mirar::_card); }
};

struct Tiempos
{
    uint32_t abrir, mover, cerrar;
    uint32_t total() const { return abrir + mover + cerrar; }
};

enum Accion : uint8_t { NUEVO, ENCIMA, LEE };
static const char *NOMBRES[] = {"NUEVO", "ENCIMA", "LEE"};

static bool medir(Accion a, size_t bytes, size_t parte, bool psram, Tiempos &t)
{
    if (a == NUEVO) unlink(ARCHIVO);
    uint8_t *base = psram ? g_psram : g_ram;

    uint32_t t0 = micros();
    const int fd = open(ARCHIVO, a == NUEVO ? (O_WRONLY | O_CREAT | O_TRUNC) : a == ENCIMA ? O_WRONLY : O_RDONLY, 0666);
    t.abrir = micros() - t0;
    if (fd < 0) return false;

    bool ok = true;
    t0 = micros();
    for (size_t hecho = 0; hecho < bytes && ok; hecho += parte)
    {
        uint8_t *p = psram ? base + hecho : base;
        ok = (a == LEE ? read(fd, p, parte) : write(fd, p, parte)) == (ssize_t)parte;
    }
    t.mover = micros() - t0;

    t0 = micros();
    ok = close(fd) == 0 && ok;
    t.cerrar = micros() - t0;
    return ok;
}

static void caso(int mhz, Accion a, size_t bytes, size_t parte, bool psram)
{
    if (parte > bytes) parte = bytes;
    Tiempos suma = {0, 0, 0}, peor = {0, 0, 0};
    for (uint8_t i = 0; i < RONDAS; i++)
    {
        Tiempos t = {0, 0, 0};
        if (!medir(a, bytes, parte, psram, t))
        {
            Serial.printf("VEL | %d | %s | %u | ERROR\n", mhz, NOMBRES[a], (unsigned)(bytes / 1024));
            return;
        }
        suma.abrir += t.abrir;
        suma.mover += t.mover;
        suma.cerrar += t.cerrar;
        if (t.total() > peor.total()) peor = t;
        delay(20);
    }
    const Tiempos prom = {suma.abrir / RONDAS, suma.mover / RONDAS, suma.cerrar / RONDAS};
    const Tiempos *filas[] = {&prom, &peor};
    for (uint8_t f = 0; f < 2; f++)
    {
        const Tiempos &t = *filas[f];
        Serial.printf("%s | %d | %s | %u | %u | %s | %lu | %lu | %lu | %lu | %lu\n", f == 0 ? "VEL" : "MAX", mhz, NOMBRES[a],
                      (unsigned)(bytes / 1024), (unsigned)(parte / 1024), psram ? "PSRAM" : "RAM", (unsigned long)t.abrir,
                      (unsigned long)t.mover, (unsigned long)t.cerrar, (unsigned long)t.total(),
                      (unsigned long)((uint64_t)bytes * 1000000ULL / 1024 / t.total()));
    }
}

static unsigned bloqueReal()
{
    FATFS *fs = nullptr;
    DWORD libres = 0;
    return f_getfree("0:", &libres, &fs) == FR_OK && fs != nullptr ? fs->csize / 2 : 0;
}

static bool formatear(uint8_t kb)
{
    esp_vfs_fat_mount_config_t cfg = {};
    cfg.max_files = 5;
    cfg.allocation_unit_size = kb * 1024;
    const uint32_t t0 = millis();
    const esp_err_t e = esp_vfs_fat_sdcard_format_cfg("/sdcard", Mirar::tarjeta(), &cfg);
    const uint32_t ms = millis() - t0;
    const unsigned real = e == ESP_OK ? bloqueReal() : 0;
    Serial.printf("FORMATO | %u | %u | %d | %lu\n", kb, real, e == ESP_OK && real == kb, (unsigned long)ms);
    return e == ESP_OK && real == kb;
}

static void mostrar()
{
    DIR *d = opendir("/sdcard");
    if (d == nullptr) return;
    while (struct dirent *f = readdir(d))
    {
        struct stat st = {};
        const String ruta = String("/sdcard/") + f->d_name;
        stat(ruta.c_str(), &st);
        Serial.printf("HAY | %s%s | %lu\n", f->d_name, f->d_type == DT_DIR ? "/" : "", (unsigned long)st.st_size);
    }
    closedir(d);
}

void setup()
{
    Serial.begin(115200);
    delay(3000);
    JWPLC_SD.setEnabled(false); // la librería suelta la tarjeta: solo la usa esta prueba
    delay(500);
    g_ram = (uint8_t *)heap_caps_malloc(PARTE_MAX, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (g_ram == nullptr)
    {
        Serial.println("FORMATO | sin memoria");
        return;
    }
    memset(g_ram, 0x5A, PARTE_MAX);
    SD_MMC.end();
    SD_MMC.setPins(16, 17, 18);
    if (!SD_MMC.begin("/sdcard", true, false, 40000))
    {
        Serial.println("FORMATO | no monta");
        return;
    }
    mostrar();
    Serial.printf("FORMATO | ahora %u KB | envia F para BORRAR la tarjeta y medir\n", bloqueReal());
    while (Serial.read() != 'F') delay(20);

    static const uint8_t BLOQUES[] = {4, 8, 16, 32, 64};
    static const size_t TAM[] = {1024, 16384, MAXIMO};
    static const size_t PARTES[] = {4096, 16384, 32768};
    for (uint8_t kb : BLOQUES)
    {
        if (!formatear(kb)) continue;
        for (size_t bytes : TAM)
            for (size_t parte : PARTES)
            {
                if (parte > bytes && parte != PARTES[0]) continue;
                caso(kb, NUEVO, bytes, parte, false);
                caso(kb, LEE, bytes, parte, false);
            }
        unlink(ARCHIVO);
    }
    formatear(32);
    Serial.println("FORMATO | FIN");
}

void loop() { delay(100); }
