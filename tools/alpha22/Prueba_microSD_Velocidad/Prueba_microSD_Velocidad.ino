/*
  Prueba_microSD_Velocidad (banco, JWPLC Basic v3)

  Separa en qué se va el tiempo de guardar y leer un archivo: abrir, transferir y cerrar, a 20 y a 40 MHz, por la línea de
  datos única de la v3. Usa el driver directamente, sin JWPLC_SD, para no medir el grabado por detrás.
  Solo toca /p_vel.bin, que borra al final. No mueve salidas ni usa WiFi. Dura cerca de un minuto.

  Líneas (115200), tiempos en microsegundos:
    TARJETA | MHz pedidos | MHz reales | bits | tamaño
    FAT     | MHz | KB por bloque (cluster) con que se formateó la tarjeta: ninguna transferencia de archivo pasa de ahí
    CRUDO   | KB por lectura | lectura de sectores sin sistema de archivos: la velocidad del bus
    VEL     | MHz | acción | KB | parte KB | memoria | abrir | transferir | cerrar | total | KB/s   (promedio)
    MAX     | igual que VEL, con la ronda más lenta
  Acción: NUEVO crea el archivo; ENCIMA reescribe uno existente (no reserva espacio); LEE lo lee.
  Memoria: RAM interna (DMA) o PSRAM (el driver tiene que copiar por partes).
*/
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

static void crudo(int mhz, sdmmc_card_t *c)
{
    static const uint8_t KB[] = {4, 8, 16, 32};
    for (uint8_t kb : KB)
    {
        const size_t sectores = kb * 2;
        const uint16_t veces = 1024 / kb;
        uint32_t us = 0;
        uint16_t fallas = 0;
        for (uint16_t i = 0; i < veces; i++)
        {
            const uint32_t t0 = micros();
            if (sdmmc_read_sectors(c, g_ram, 65536 + i * sectores, sectores) != ESP_OK) fallas++;
            us += micros() - t0;
        }
        Serial.printf("CRUDO | %d | %u | %lu KB/s | fallas=%u\n", mhz, kb, (unsigned long)(1024ULL * 1000000ULL / us), fallas);
    }
}

static void bloque(int mhz)
{
    FATFS *fs = nullptr;
    DWORD libres = 0;
    if (f_getfree("0:", &libres, &fs) == FR_OK && fs != nullptr)
        Serial.printf("FAT | %d | %u KB por bloque\n", mhz, (unsigned)(fs->csize / 2));
    else
        Serial.printf("FAT | %d | ERROR\n", mhz);
}

// Cada byte se compara después de escribir a esta velocidad: subir los MHz no sirve si llegan datos malos.
static void verificar(int mhz)
{
    for (size_t i = 0; i < MAXIMO; i++) g_psram[i] = (uint8_t)((i * 31) ^ (i >> 8) ^ mhz);
    Tiempos t;
    bool ok = medir(NUEVO, MAXIMO, PARTE_MAX, true, t);
    memset(g_psram, 0, MAXIMO);
    ok = ok && medir(LEE, MAXIMO, PARTE_MAX, true, t);
    uint32_t malos = 0;
    for (size_t i = 0; i < MAXIMO; i++) malos += g_psram[i] != (uint8_t)((i * 31) ^ (i >> 8) ^ mhz);
    Serial.printf("VERIFICA | %d | ok=%d bytes malos=%lu\n", mhz, ok, (unsigned long)malos);
}

static void velocidad(int mhz)
{
    SD_MMC.end();
    SD_MMC.setPins(16, 17, 18);
    if (!SD_MMC.begin("/sdcard", true, false, mhz * 1000))
    {
        Serial.printf("TARJETA | %d | no monta\n", mhz);
        return;
    }
    sdmmc_card_t *c = Mirar::tarjeta();
    Serial.printf("TARJETA | %d | %.2f | %u | %llu MB | %s\n", mhz, c->real_freq_khz / 1000.0f, 1u << c->log_bus_width,
                  SD_MMC.cardSize() / 1048576ULL, c->cid.name);
    bloque(mhz);
    crudo(mhz, c);
    static const size_t TAM[] = {1024, 16384, MAXIMO};
    for (size_t bytes : TAM)
    {
        caso(mhz, NUEVO, bytes, 4096, false);
        caso(mhz, ENCIMA, bytes, 4096, false);
        caso(mhz, LEE, bytes, 4096, false);
    }
    caso(mhz, NUEVO, MAXIMO, PARTE_MAX, false);
    caso(mhz, ENCIMA, MAXIMO, PARTE_MAX, false);
    caso(mhz, LEE, MAXIMO, PARTE_MAX, false);
    caso(mhz, NUEVO, MAXIMO, PARTE_MAX, true);
    caso(mhz, LEE, MAXIMO, PARTE_MAX, true);
    verificar(mhz);
}

void setup()
{
    Serial.begin(115200);
    delay(3000);
    JWPLC_SD.setEnabled(false); // la librería suelta la tarjeta: solo la usa esta prueba
    delay(500);
    g_ram = (uint8_t *)heap_caps_malloc(PARTE_MAX, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    g_psram = (uint8_t *)ps_malloc(MAXIMO);
    if (g_ram == nullptr || g_psram == nullptr)
    {
        Serial.println("VEL | sin memoria");
        return;
    }
    memset(g_ram, 0x5A, PARTE_MAX);
    memset(g_psram, 0x5A, MAXIMO);
    velocidad(20);
    velocidad(40);
    unlink(ARCHIVO);
    Serial.println("VEL | FIN");
}

void loop()
{
    delay(100);
}
