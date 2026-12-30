// A21 F0 (banco): programa de prueba en app0.
// Valida como el HAL del VPP (verifyRollbackLater() = true y marcar válido después de un tiempo),
// pero con una ventana de 15 s y la orden «c» para caerse antes de validarse.
// Monitor serie 115200. Órdenes: i = info, c = abort() (sólo antes de validar),
// f = volver a la factory (anticipo de la entrada a recuperación de la F2), r = reiniciar.
// Guía: jwplc-dev-mcp (privado) knowledge/projects/platform-jwplc/banco/alpha.21/modbus-tcp/A21_TCP_F0_PARTICIONES_20261208.md
#include <Arduino.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>

static constexpr uint32_t VALIDATE_AFTER_MS = 15000UL;
static bool validated = false;

extern "C" bool verifyRollbackLater()
{
  return true;
}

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

static void info()
{
  const esp_partition_t *run = esp_ota_get_running_partition();
  esp_ota_img_states_t state;
  const esp_err_t st = esp_ota_get_state_partition(run, &state);
  Serial.printf("[F0] APP corriendo: %s @0x%06lX estado: %s\r\n", run->label, (unsigned long)run->address,
                st == ESP_OK ? stateName(state) : esp_err_to_name(st));
  const esp_partition_t *factory =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
  Serial.printf("[F0] factory en la tabla: %s\r\n", factory ? "sí" : "no (tabla jwplc_max_app_4mb)");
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
  Serial.println("[F0] ===== APP (programa de prueba) =====");
  Serial.printf("[F0] arranques guardados en NVS: %lu\r\n", (unsigned long)boots);
  info();
  Serial.printf("[F0] se valida a los %lu s; antes, «c» lo tira (rollback)\r\n",
                (unsigned long)(VALIDATE_AFTER_MS / 1000));
  Serial.println("[F0] órdenes: i=info  c=caerse  f=ir a factory  r=reiniciar");
}

void loop()
{
  if (!validated && millis() >= VALIDATE_AFTER_MS)
  {
    validated = true;
    const esp_partition_t *run = esp_ota_get_running_partition();
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(run, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY)
    {
      Serial.printf("[F0] validando: %s\r\n", esp_err_to_name(esp_ota_mark_app_valid_cancel_rollback()));
    }
    else
    {
      Serial.println("[F0] nada que validar (subido por USB o ya válido)");
    }
    info();
  }

  if (!Serial.available())
    return;
  const int c = Serial.read();
  if (c == 'i')
  {
    info();
  }
  else if (c == 'c')
  {
    if (validated)
    {
      Serial.println("[F0] ya validado: «c» no hace nada");
      return;
    }
    Serial.println("[F0] abort() antes de validar: el próximo arranque debe ir a factory");
    Serial.flush();
    abort();
  }
  else if (c == 'f')
  {
    const esp_partition_t *factory =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
    const esp_err_t err = factory ? esp_ota_set_boot_partition(factory) : ESP_ERR_NOT_FOUND;
    Serial.printf("[F0] esp_ota_set_boot_partition(factory): %s\r\n", esp_err_to_name(err));
    if (err == ESP_OK)
    {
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
