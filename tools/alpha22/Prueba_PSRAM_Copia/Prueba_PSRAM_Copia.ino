/*
  Prueba_PSRAM_Copia (banco, JWPLC Basic v3)

  Dice de donde sale el tiempo de copiar 256 KB dentro de la PSRAM (lo que espera loop() al guardar con copia).
  No usa la microSD, la red ni las salidas. Tarda unos segundos.

  Lineas, en us, con interrupciones y tareas normales (menor y mayor de RONDAS):
    COPIA | caso | KB | menor | mayor | MB/s del menor | iguales (solo se comprueba de DIRECTA en adelante)
  Casos:
    LEER       PSRAM -> 4 KB de RAM interna, avanzando por los 256 KB (sin repetir datos: no los da la cache)
    ESCRIBIR   4 KB de RAM interna -> PSRAM, avanzando por los 256 KB
    DIRECTA    memcpy de PSRAM a PSRAM
    PUENTE     PSRAM -> 1 KB de RAM interna -> PSRAM (lo que hace JW_SD)
    DMA        PSRAM a PSRAM con el DMA; loop() queda libre mientras tanto
  Tope fisico: PSRAM de 4 hilos a 80 MHz = 40 MB/s, y al escribir con la CPU la cache primero lee cada linea.
*/
#include <esp_async_memcpy.h>
#include <esp_heap_caps.h>

static const size_t TOTAL = 262144, PARTE = 4096;
static const uint8_t RONDAS = 10;
static uint8_t *g_origen, *g_destino, *g_ram;
static async_memcpy_handle_t g_dma = nullptr;
static SemaphoreHandle_t g_fin = nullptr;

static bool IRAM_ATTR alTerminar(async_memcpy_handle_t, async_memcpy_event_t *, void *)
{
    BaseType_t cambiar = pdFALSE;
    xSemaphoreGiveFromISR(g_fin, &cambiar);
    return cambiar == pdTRUE;
}

static void correr(uint8_t caso)
{
    uint32_t puente[256];
    switch (caso)
    {
    case 0:
        for (size_t i = 0; i < TOTAL; i += PARTE) memcpy(g_ram, g_origen + i, PARTE);
        break;
    case 1:
        for (size_t i = 0; i < TOTAL; i += PARTE) memcpy(g_destino + i, g_ram, PARTE);
        break;
    case 2:
        memcpy(g_destino, g_origen, TOTAL);
        break;
    case 3:
        for (size_t i = 0; i < TOTAL; i += sizeof(puente))
        {
            memcpy(puente, g_origen + i, sizeof(puente));
            memcpy(g_destino + i, puente, sizeof(puente));
        }
        break;
    default:
        if (g_dma == nullptr || esp_async_memcpy(g_dma, g_destino, g_origen, TOTAL, alTerminar, nullptr) != ESP_OK ||
            xSemaphoreTake(g_fin, pdMS_TO_TICKS(500)) != pdTRUE)
        {
            Serial.println("COPIA | DMA | no disponible");
        }
        break;
    }
}

void setup()
{
    Serial.begin(115200);
    delay(3000);
    g_origen = (uint8_t *)heap_caps_aligned_alloc(64, TOTAL, MALLOC_CAP_SPIRAM);
    g_destino = (uint8_t *)heap_caps_aligned_alloc(64, TOTAL, MALLOC_CAP_SPIRAM);
    g_ram = (uint8_t *)heap_caps_aligned_alloc(64, PARTE, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    g_fin = xSemaphoreCreateBinary();
    async_memcpy_config_t cfg = ASYNC_MEMCPY_DEFAULT_CONFIG();
    cfg.backlog = 80;
    cfg.dma_burst_size = 64;
    const esp_err_t e = esp_async_memcpy_install(&cfg, &g_dma);
    if (g_origen == nullptr || g_destino == nullptr || g_ram == nullptr || g_fin == nullptr)
    {
        Serial.println("COPIA | sin memoria");
        return;
    }
    Serial.printf("COPIA | INICIO | dma=%s\n", esp_err_to_name(e));

    static const char *const CASOS[] = {"LEER", "ESCRIBIR", "DIRECTA", "PUENTE", "DMA"};
    for (uint8_t caso = 0; caso < 5; caso++)
    {
        uint32_t menor = UINT32_MAX, mayor = 0;
        bool iguales = true;
        for (uint8_t r = 0; r < RONDAS; r++)
        {
            for (size_t i = 0; i < TOTAL; i++) g_origen[i] = (uint8_t)((i * 31) ^ (i >> 8) ^ (r + caso));
            memset(g_destino, 0, TOTAL);
            const uint32_t t0 = micros();
            correr(caso);
            const uint32_t us = micros() - t0;
            menor = min(menor, us);
            mayor = max(mayor, us);
            if (caso >= 2) iguales = iguales && memcmp(g_origen, g_destino, TOTAL) == 0;
            delay(5);
        }
        Serial.printf("COPIA | %s | %u | %lu | %lu | %.1f | %d\n", CASOS[caso], (unsigned)(TOTAL / 1024), (unsigned long)menor,
                      (unsigned long)mayor, (float)TOTAL / menor, iguales);
    }
    Serial.println("COPIA | FIN");
}

void loop() {}
