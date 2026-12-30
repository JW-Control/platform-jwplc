// A21 F0 (banco): marcador de la partición factory.
// Hace de JWPLC_Recovery hasta la F1: se graba con esptool en la factory (0x2F0000 en la tabla de F0; hoy 0x390000) y sirve para comprobar
// que el bootloader cae aquí cuando app0 no es válido o un programa nuevo no se valida.
// Monitor serie 115200. Órdenes: i = info, a = arrancar app0 como lo hará la recuperación,
// r = reiniciar. Guía: jwplc-dev-mcp (privado) knowledge/projects/platform-jwplc/banco/alpha.21/modbus-tcp/A21_TCP_F0_PARTICIONES_20261208.md
#include <Arduino.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>

static const char *stateName(esp_ota_img_states_t s)
{
  switch (s)
  {
  case ESP_OTA_IMG_NEW: return "NEW";
  case ESP_OTA_IMG_PENDING_VERIFY: return "PENDING_VERIFY";
  case ESP_OTA_IMG_VALID: return "VALID";
  case ESP_OTA_IMG_INVALID: return "INVALID";
  case ESP_OTA_IMG_ABORTED: return "ABORTED";
  case ESP_OTA_IMG_UNDEFINED: return "UNDEFINED";
  default: return "?";
  }
}

static const esp_partition_t *app0()
{
  return esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
}

static void info()
{
  const esp_partition_t *run = esp_ota_get_running_partition();
  Serial.printf("[F0] FACTORY corriendo: %s @0x%06lX\r\n", run->label, (unsigned long)run->address);

  const esp_partition_t *app = app0();
  if (app == NULL)
  {
    Serial.println("[F0] sin app0: la tabla no es jwplc_app_recovery_4mb");
    return;
  }
  esp_ota_img_states_t state;
  const esp_err_t st = esp_ota_get_state_partition(app, &state);
  Serial.printf("[F0] app0 @0x%06lX estado: %s\r\n", (unsigned long)app->address,
                st == ESP_OK ? stateName(state) : esp_err_to_name(st));
  esp_app_desc_t desc;
  const esp_err_t dsc = esp_ota_get_partition_description(app, &desc);
  Serial.printf("[F0] app0 imagen: %s\r\n", dsc == ESP_OK ? desc.project_name : "no válida");
}

void setup()
{
  Serial.begin(115200);
  Preferences nvs;
  nvs.begin("jwf0", false);
  const uint32_t boots = nvs.getUInt("boots", 0) + 1;
  nvs.putUInt("boots", boots);
  nvs.end();

  Serial.println();
  Serial.println("[F0] ===== FACTORY (marcador de recuperación) =====");
  Serial.printf("[F0] arranques guardados en NVS: %lu\r\n", (unsigned long)boots);
  info();
  Serial.println("[F0] órdenes: i=info  a=arrancar app0  r=reiniciar");
}

void loop()
{
  if (!Serial.available())
    return;
  const int c = Serial.read();
  if (c == 'i')
  {
    info();
  }
  else if (c == 'a')
  {
    const esp_partition_t *app = app0();
    const esp_err_t err = app ? esp_ota_set_boot_partition(app) : ESP_ERR_NOT_FOUND;
    Serial.printf("[F0] esp_ota_set_boot_partition(app0): %s\r\n", esp_err_to_name(err));
    if (err == ESP_OK)
    {
      Serial.println("[F0] reiniciando en app0 (debe quedar PENDING_VERIFY)");
      Serial.flush();
      esp_restart();
    }
  }
  else if (c == 'r')
  {
    Serial.flush();
    esp_restart();
  }
}
