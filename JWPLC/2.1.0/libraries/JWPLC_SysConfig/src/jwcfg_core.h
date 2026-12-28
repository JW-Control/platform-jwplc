// Núcleo de JWPLC_SysConfig sin Arduino ni NVS: tipos, valores por defecto, validación, tablas de Modbus RTU, PIN
// y carga/guardado sobre un almacén de claves (Store). Se compila igual en la placa y en la PC (pruebas de host).
//
// Espacio NVS "jwcfg" (formato 1):
//   ver      u8    versión del formato (JWCFG_FORMAT)
//   net_src  u8    0 = la red del proyecto, 1 = la de la placa
//   dhcp     u8    1 = DHCP
//   ip mask gw dns u32  (a.b.c.d = a<<24 | b<<16 | c<<8 | d)
//   rtu_src  u8    0 = el Modbus RTU del proyecto, 1 = el de la placa
//   baud     u32   baudios
//   fmt      u8    índice en JWCFG_FORMATS (8N1, 8E1…)
//   id       u8    número de esclavo (1..247)
//   pin_s    blob  sal del PIN (8 bytes)
//   pin_h    blob  SHA-256(sal || PIN) (32 bytes). Sin pin_h el PIN es JWCFG_DEFAULT_PIN.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace jwcfg
{

static constexpr uint8_t FORMAT_VERSION = 1;
static constexpr const char *NAMESPACE = "jwcfg";
static constexpr const char *DEFAULT_PIN = "0000";
static constexpr uint8_t PIN_MIN_DIGITS = 4;
static constexpr uint8_t PIN_MAX_DIGITS = 6;
static constexpr uint8_t SALT_LEN = 8;

enum Source : uint8_t
{
    SOURCE_PROJECT = 0,
    SOURCE_BOARD = 1
};

struct NetConfig
{
    bool dhcp;
    uint8_t ip[4];
    uint8_t mask[4];
    uint8_t gw[4];
    uint8_t dns[4];
};

struct RtuConfig
{
    uint32_t baud;
    uint8_t format; // índice en formatName()
    uint8_t slaveId;
};

// Formato de trama del RS-485 (8 bits de datos).
enum Parity : uint8_t
{
    PARITY_NONE = 0,
    PARITY_EVEN,
    PARITY_ODD
};

uint8_t formatCount();
const char *formatName(uint8_t format); // "8N1", "8E1"… o "?" fuera de rango
Parity formatParity(uint8_t format);
uint8_t formatStopBits(uint8_t format);

uint8_t baudCount();
uint32_t baudAt(uint8_t index);         // 1200 … 115200
int16_t baudIndex(uint32_t baud);       // -1 si no está en la lista

uint32_t packIp(const uint8_t ip[4]);
void unpackIp(uint32_t value, uint8_t ip[4]);

NetConfig defaultNet();                 // DHCP, 192.168.1.250/24 como IP fija de respaldo
RtuConfig defaultRtu();                 // 19200 8N1, ID 1

// Validación. why recibe un texto corto en español para mostrar en la TFT o enviar al editor.
bool validNet(const NetConfig &net, const char **why = nullptr);
bool validRtu(const RtuConfig &rtu, const char **why = nullptr);
bool validPin(const char *pin);         // 4..6 dígitos ASCII

// Almacén de claves (NVS en la placa, mapa en las pruebas). Las lecturas devuelven false si la clave no existe.
class Store
{
public:
    virtual ~Store() {}
    virtual bool getU8(const char *key, uint8_t &out) = 0;
    virtual bool getU32(const char *key, uint32_t &out) = 0;
    virtual size_t getBlob(const char *key, uint8_t *out, size_t len) = 0; // bytes leídos (0 = no existe)
    virtual bool putU8(const char *key, uint8_t value) = 0;
    virtual bool putU32(const char *key, uint32_t value) = 0;
    virtual bool putBlob(const char *key, const uint8_t *data, size_t len) = 0;
    virtual bool remove(const char *key) = 0;
};

// Estado completo del espacio "jwcfg".
struct State
{
    Source netSource;
    Source rtuSource;
    NetConfig net;   // lo último guardado en la placa (o los valores por defecto)
    RtuConfig rtu;
    bool hasPin;     // false = PIN de fábrica
    uint8_t pinSalt[SALT_LEN];
    uint8_t pinHash[32];
};

State defaultState();

// Carga: lo que falte o no valide queda con su valor por defecto y la sección vuelve a "proyecto".
State load(Store &store);
// Guardar una sección pone su origen en "placa". Devuelve false si no valida o falla el almacén.
bool saveNet(Store &store, State &state, const NetConfig &net);
bool saveRtu(Store &store, State &state, const RtuConfig &rtu);
// «Usar la del proyecto»: el origen vuelve a "proyecto" (los valores quedan guardados para volver a elegirlos).
bool useProjectNet(Store &store, State &state);
bool useProjectRtu(Store &store, State &state);

// PIN: salt lo pone quien llama (aleatorio en la placa).
void hashPin(const uint8_t salt[SALT_LEN], const char *pin, uint8_t out[32]);
bool checkPin(const State &state, const char *pin);
bool setPin(Store &store, State &state, const char *pin, const uint8_t salt[SALT_LEN]);
bool resetPin(Store &store, State &state); // vuelve a JWCFG_DEFAULT_PIN

// MAC del W5500: la MAC de Ethernet que Espressif asigna a cada ESP32 (MAC base del eFuse + 3 en el último byte,
// como esp_read_mac(ESP_MAC_ETH)). Es única por placa y no se edita.
void ethernetMacFromBase(const uint8_t base[6], uint8_t out[6]);

} // namespace jwcfg
