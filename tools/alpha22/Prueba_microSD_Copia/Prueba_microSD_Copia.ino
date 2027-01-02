/*
  Prueba_microSD_Copia (banco, JWPLC Basic v3)

  Deja copiar a la PC lo que hay en la microSD, por el USB, antes de una prueba que la borra. Solo lee: no escribe en
  la tarjeta ni mueve salidas. Se usa con copiar_microsd.py, que esta en esta carpeta.

  Pedidos (una linea) y respuestas:
    L                         LISTO, luego «D | ruta» o «F | bytes | ruta» por cada carpeta o archivo, y «FIN | cantidad | fallas»
    G <posicion> <bytes> <ruta>   «B | bytes | crc32 | datos en hexadecimal», o «E | motivo»
*/
#include <dirent.h>
#include <esp_rom_crc.h>
#include <sys/stat.h>

static const char *const RAIZ = "/sdcard";
static const size_t MAX_TROZO = 2048;
static uint8_t g_trozo[MAX_TROZO];
static char g_hex[MAX_TROZO * 2 + 1];
static uint32_t g_cuantos, g_fallas;

static void listar(const String &carpeta, int nivel)
{
    DIR *d = nivel < 12 ? opendir((String(RAIZ) + carpeta).c_str()) : nullptr;
    if (!d)
    {
        g_fallas++;
        Serial.printf("E | no se pudo abrir | %s\n", carpeta.c_str());
        return;
    }
    while (struct dirent *f = readdir(d))
    {
        const String ruta = carpeta + "/" + f->d_name;
        g_cuantos++;
        if (f->d_type == DT_DIR)
        {
            Serial.printf("D | %s\n", ruta.c_str());
            listar(ruta, nivel + 1);
            continue;
        }
        struct stat st = {};
        if (stat((String(RAIZ) + ruta).c_str(), &st) != 0)
        {
            g_fallas++;
            Serial.printf("E | sin datos | %s\n", ruta.c_str());
            continue;
        }
        Serial.printf("F | %lu | %s\n", (unsigned long)st.st_size, ruta.c_str());
    }
    closedir(d);
}

static void enviar(const String &pedido)
{
    unsigned long pos = 0, largo = 0;
    int ruta = 0;
    if (sscanf(pedido.c_str(), "G %lu %lu %n", &pos, &largo, &ruta) < 2 || ruta == 0 || largo == 0 || largo > MAX_TROZO)
    {
        Serial.println("E | pedido");
        return;
    }
    FILE *f = fopen((String(RAIZ) + pedido.substring(ruta)).c_str(), "rb");
    if (!f || fseek(f, pos, SEEK_SET) != 0)
    {
        if (f) fclose(f);
        Serial.println("E | abrir");
        return;
    }
    const size_t n = fread(g_trozo, 1, largo, f);
    const bool mal = ferror(f);
    fclose(f);
    if (mal)
    {
        Serial.println("E | leer");
        return;
    }
    for (size_t i = 0; i < n; i++) snprintf(g_hex + i * 2, 3, "%02x", g_trozo[i]);
    g_hex[n * 2] = 0;
    Serial.printf("B | %u | %08lx | ", (unsigned)n, (unsigned long)esp_rom_crc32_le(0, g_trozo, n));
    Serial.println(g_hex);
}

void setup()
{
    Serial.begin(115200);
    Serial.setTimeout(1000);
}

void loop()
{
    if (!Serial.available()) return;
    String pedido = Serial.readStringUntil('\n');
    pedido.replace("\r", "");
    if (pedido == "L")
    {
        g_cuantos = g_fallas = 0;
        Serial.printf("LISTO | microSD=%d\n", JWPLC_SD.isReady());
        listar("", 0);
        Serial.printf("FIN | %lu | %lu\n", (unsigned long)g_cuantos, (unsigned long)g_fallas);
    }
    else if (pedido.startsWith("G ")) enviar(pedido);
}
