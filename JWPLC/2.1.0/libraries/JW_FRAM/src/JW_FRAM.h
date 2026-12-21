#ifndef _JW_FRAM_H_
#define _JW_FRAM_H_

// En el package JWPLC, Adafruit_BusIO va dentro del package con otro nombre de
// librería; este include lo resuelve. Fuera del JWPLC no existe y se omite.
#if defined(__has_include)
#if __has_include(<JWPLC_Bundled_Adafruit_BusIO.h>)
#include <JWPLC_Bundled_Adafruit_BusIO.h>
#endif
#endif
#include <Adafruit_SPIDevice.h>
#include <Arduino.h>
#include <SPI.h>
#include <string.h>
#include <stdlib.h>
#include <type_traits>

/** Códigos de operación SPI FRAM */
typedef enum jw_fram_opcodes_e
{
  JW_FRAM_OPCODE_WREN = 0b0110,    /* Write Enable Latch */
  JW_FRAM_OPCODE_WRDI = 0b0100,    /* Reset Write Enable Latch */
  JW_FRAM_OPCODE_RDSR = 0b0101,    /* Read Status Register */
  JW_FRAM_OPCODE_WRSR = 0b0001,    /* Write Status Register */
  JW_FRAM_OPCODE_READ = 0b0011,    /* Read Memory */
  JW_FRAM_OPCODE_WRITE = 0b0010,   /* Write Memory */
  JW_FRAM_OPCODE_RDID = 0b10011111 /* Read Device ID */
} JW_FRAM_Opcode;

typedef bool (*JW_FRAM_BusLockCallback)(uint32_t timeoutMs, void *userData);
typedef void (*JW_FRAM_BusUnlockCallback)(void *userData);

/**
 * @brief Librería SPI FRAM con API de bajo nivel y API de alto nivel estilo EEPROM.
 */
class JW_FRAM
{
public:
  static constexpr uint8_t MAX_TEXT_LENGTH = 127;
  static constexpr uint16_t BLOCK_MAGIC = 0x4A57; // "JW"

  struct BlockHeader
  {
    uint16_t magic;
    uint8_t version;
    uint8_t reserved;
    uint16_t length;
    uint16_t checksum;
  } __attribute__((packed));

  JW_FRAM(int8_t cs, SPIClass *theSPI = &SPI, uint32_t freq = 1000000);
  JW_FRAM(int8_t clk, int8_t miso, int8_t mosi, int8_t cs);

  /// Avanzado: arranca la FRAM. En el JWPLC Basic, JWPLC_FRAM ya viene iniciada por el core.
  bool begin(uint32_t forcedSizeBytes = 0);

  /// Tamaño de la FRAM en bytes (8192 en el JWPLC Basic).
  uint32_t size() const;
  /// Avanzado: bytes de dirección que usa el chip (2 o 3).
  uint8_t addressSize() const;
  /// true si el rango addr..addr+len-1 cabe en la FRAM.
  bool isAddressValid(uint32_t addr, size_t len = 1) const;

  // API de bajo nivel (write enable manual)

  /// Avanzado: bajo nivel: habilita o bloquea la escritura (las funciones de alto nivel lo hacen solas).
  bool writeEnable(bool enable);
  /// Bajo nivel: escribe un byte en addr (requiere writeEnable(true)).
  bool write8(uint32_t addr, uint8_t value);
  /// Lee un byte de addr.
  uint8_t read8(uint32_t addr);
  /// Bajo nivel: escribe count bytes desde values en addr (requiere writeEnable(true)).
  bool write(uint32_t addr, const uint8_t *values, size_t count);
  /// Lee count bytes de addr en values.
  bool read(uint32_t addr, uint8_t *values, size_t count);

  /// Avanzado: lee el fabricante y el modelo del chip.
  bool getDeviceID(uint8_t *manufacturerID, uint16_t *productID);
  /// Avanzado: bajo nivel: registro de estado del chip.
  uint8_t getStatusRegister();
  /// Avanzado: bajo nivel: escribe el registro de estado (protección por bloques).
  bool setStatusRegister(uint8_t value);
  /// Avanzado: bajo nivel: bytes de dirección del chip (2 o 3).
  void setAddressSize(uint8_t nAddressSize);

  // API de alto nivel (write enable automático)

  /// Lee una variable (número, struct…) guardada en addr. Ej.: JWPLC_FRAM.get(0, contador).
  template <typename T>
  bool get(uint32_t addr, T &value);

  /// Guarda una variable (número, struct…) en addr. Ej.: JWPLC_FRAM.put(0, contador).
  template <typename T>
  bool put(uint32_t addr, const T &value);

  /// Como put(), pero solo escribe si el valor guardado es distinto.
  template <typename T>
  bool update(uint32_t addr, const T &value);

  /// Guarda un String en addr (hasta 127 caracteres).
  bool writeString(uint32_t addr, const String &value);
  /// Lee un String guardado con writeString().
  bool readString(uint32_t addr, String &value, uint8_t maxLen = MAX_TEXT_LENGTH);

  /// Guarda un texto en addr (hasta maxLen caracteres).
  bool writeCString(uint32_t addr, const char *str, uint8_t maxLen = MAX_TEXT_LENGTH);
  /// Lee un texto guardado con writeCString() en buffer.
  bool readCString(uint32_t addr, char *buffer, size_t bufferSize,
                   uint8_t maxLen = MAX_TEXT_LENGTH);

  /// Guarda un struct con cabecera, versión y suma de control (se valida al leer con readBlock()).
  template <typename T>
  bool writeBlock(uint32_t addr, const T &value, uint8_t version = 1);

  /// Como writeBlock(), pero solo escribe si el bloque guardado es distinto
  /// (cabecera válida, misma versión y mismos datos). Devuelve true si quedó
  /// guardado, se haya escrito o no. Sirve para guardar «cuando cambie» sin
  /// copia ni memcmp en el sketch:
  ///   JWPLC_FRAM.updateBlock(DIR_DATOS, datos);
  template <typename T>
  bool updateBlock(uint32_t addr, const T &value, uint8_t version = 1);

  /// Lee un struct guardado con writeBlock(); false si la cabecera, la versión o la suma no coinciden.
  template <typename T>
  bool readBlock(uint32_t addr, T &value, uint8_t expectedVersion = 1);

  /// Uso interno: el core comparte el bus SPI con la pantalla, Ethernet y SD.
  void setBusLockCallbacks(JW_FRAM_BusLockCallback lockCallback,
                           JW_FRAM_BusUnlockCallback unlockCallback,
                           void *userData = nullptr,
                           uint32_t timeoutMs = 50);

  /// Uso interno: quita el bloqueo del bus SPI.
  void clearBusLockCallbacks();

  /// Avanzado: mensajes de diagnóstico por el puerto indicado, p. ej. JWPLC_FRAM.enableDebug(Serial).
  void enableDebug(Stream &port);
  /// Avanzado: apaga los mensajes de diagnóstico.
  void disableDebug();
  /// Avanzado: true si los mensajes de diagnóstico están activos.
  bool debugEnabled() const;

private:
  Adafruit_SPIDevice *_spi_dev = nullptr;
  uint8_t _addressSizeBytes = 2;
  uint32_t _framSizeBytes = 0;
  Stream *_debugPort = nullptr;
  bool _debugEnabled = false;

  JW_FRAM_BusLockCallback _busLockCallback = nullptr;
  JW_FRAM_BusUnlockCallback _busUnlockCallback = nullptr;
  void *_busLockUserData = nullptr;
  uint32_t _busLockTimeoutMs = 50;

  bool lockBus();
  void unlockBus();

  bool spiWrite(const uint8_t *buffer, size_t len);
  bool spiWrite(const uint8_t *buffer, size_t len,
                const uint8_t *prefixBuffer, size_t prefixLen);
  bool spiWriteThenRead(const uint8_t *writeBuffer, size_t writeLen,
                        uint8_t *readBuffer, size_t readLen);

  void debugPrint(const __FlashStringHelper *msg);
  void debugPrintValue(const __FlashStringHelper *prefix, uint32_t value, int base = DEC);
  uint16_t computeChecksum(const uint8_t *data, size_t len) const;
};

template <typename T>
bool JW_FRAM::get(uint32_t addr, T &value)
{
  static_assert(std::is_trivially_copyable<T>::value,
                "JW_FRAM::get<T>() requiere un tipo trivially copyable");

  if (!isAddressValid(addr, sizeof(T)))
  {
    debugPrint(F("JW_FRAM::get() direccion fuera de rango"));
    return false;
  }

  return read(addr, reinterpret_cast<uint8_t *>(&value), sizeof(T));
}

template <typename T>
bool JW_FRAM::put(uint32_t addr, const T &value)
{
  static_assert(std::is_trivially_copyable<T>::value,
                "JW_FRAM::put<T>() requiere un tipo trivially copyable");

  if (!isAddressValid(addr, sizeof(T)))
  {
    debugPrint(F("JW_FRAM::put() direccion fuera de rango"));
    return false;
  }

  if (!writeEnable(true))
  {
    debugPrint(F("JW_FRAM::put() fallo al habilitar escritura"));
    return false;
  }

  const bool ok = write(addr, reinterpret_cast<const uint8_t *>(&value), sizeof(T));

  if (!writeEnable(false))
  {
    debugPrint(F("JW_FRAM::put() fallo al deshabilitar escritura"));
  }

  if (!ok)
  {
    debugPrint(F("JW_FRAM::put() fallo de escritura"));
  }

  return ok;
}

template <typename T>
bool JW_FRAM::update(uint32_t addr, const T &value)
{
  static_assert(std::is_trivially_copyable<T>::value,
                "JW_FRAM::update<T>() requiere un tipo trivially copyable");

  T current{};
  if (!get(addr, current))
  {
    return false;
  }

  if (memcmp(&current, &value, sizeof(T)) == 0)
  {
    return true;
  }

  return put(addr, value);
}

template <typename T>
bool JW_FRAM::writeBlock(uint32_t addr, const T &value, uint8_t version)
{
  static_assert(std::is_trivially_copyable<T>::value,
                "JW_FRAM::writeBlock<T>() requiere un tipo trivially copyable");
  static_assert(sizeof(T) <= 0xFFFF,
                "JW_FRAM::writeBlock<T>() excede el tamano permitido por uint16_t");

  const size_t totalSize = sizeof(BlockHeader) + sizeof(T);
  if (!isAddressValid(addr, totalSize))
  {
    debugPrint(F("JW_FRAM::writeBlock() direccion fuera de rango"));
    return false;
  }

  BlockHeader header{};
  header.magic = BLOCK_MAGIC;
  header.version = version;
  header.reserved = 0;
  header.length = static_cast<uint16_t>(sizeof(T));
  header.checksum = computeChecksum(reinterpret_cast<const uint8_t *>(&value), sizeof(T));

  // Header y payload se envían como dos comandos WRITE independientes.
  // Cada WRITE usa put() para ejecutar su propio ciclo WREN -> WRITE -> WRDI.
  // Esto evita perder el payload en dispositivos que limpian WEL al terminar
  // la primera transacción de escritura.
  bool ok = put(addr, header);
  if (ok)
  {
    ok = put(addr + sizeof(header), value);
  }

  if (!ok)
  {
    debugPrint(F("JW_FRAM::writeBlock() fallo de escritura"));
  }

  return ok;
}

template <typename T>
bool JW_FRAM::updateBlock(uint32_t addr, const T &value, uint8_t version)
{
  static_assert(std::is_trivially_copyable<T>::value,
                "JW_FRAM::updateBlock<T>() requiere un tipo trivially copyable");
  static_assert(sizeof(T) <= 0xFFFF,
                "JW_FRAM::updateBlock<T>() excede el tamano permitido por uint16_t");

  if (!isAddressValid(addr, sizeof(BlockHeader) + sizeof(T)))
  {
    debugPrint(F("JW_FRAM::updateBlock() direccion fuera de rango"));
    return false;
  }

  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&value);
  BlockHeader header{};
  bool same = read(addr, reinterpret_cast<uint8_t *>(&header), sizeof(header)) &&
              header.magic == BLOCK_MAGIC &&
              header.version == version &&
              header.length == sizeof(T) &&
              header.checksum == computeChecksum(bytes, sizeof(T));

  // Comparar por tramos: sin reservar sizeof(T) en el stack ni en el heap.
  uint8_t chunk[32];
  for (size_t off = 0; same && off < sizeof(T); off += sizeof(chunk))
  {
    const size_t n = (sizeof(T) - off < sizeof(chunk)) ? (sizeof(T) - off) : sizeof(chunk);
    same = read(addr + sizeof(header) + off, chunk, n) && memcmp(chunk, bytes + off, n) == 0;
  }

  if (same)
  {
    return true;
  }
  return writeBlock(addr, value, version);
}

template <typename T>
bool JW_FRAM::readBlock(uint32_t addr, T &value, uint8_t expectedVersion)
{
  static_assert(std::is_trivially_copyable<T>::value,
                "JW_FRAM::readBlock<T>() requiere un tipo trivially copyable");
  static_assert(sizeof(T) <= 0xFFFF,
                "JW_FRAM::readBlock<T>() excede el tamano permitido por uint16_t");

  const size_t totalSize = sizeof(BlockHeader) + sizeof(T);
  if (!isAddressValid(addr, totalSize))
  {
    debugPrint(F("JW_FRAM::readBlock() direccion fuera de rango"));
    return false;
  }

  BlockHeader header{};
  if (!read(addr, reinterpret_cast<uint8_t *>(&header), sizeof(header)))
  {
    debugPrint(F("JW_FRAM::readBlock() fallo al leer header"));
    return false;
  }

  if (header.magic != BLOCK_MAGIC)
  {
    debugPrint(F("JW_FRAM::readBlock() magic invalido"));
    return false;
  }

  if (header.version != expectedVersion)
  {
    debugPrint(F("JW_FRAM::readBlock() version incompatible"));
    return false;
  }

  if (header.length != sizeof(T))
  {
    debugPrint(F("JW_FRAM::readBlock() tamano de payload incompatible"));
    return false;
  }

  // No publicar datos en el objeto del usuario hasta validar el checksum.
  // El buffer dinamico evita reservar sizeof(T) sobre el stack limitado del ESP32.
  // Conserva la API para todos los tipos trivially copyable, incluso si T
  // no tiene constructor por defecto.
  uint8_t *payload = static_cast<uint8_t *>(malloc(sizeof(T)));
  if (payload == nullptr)
  {
    debugPrint(F("JW_FRAM::readBlock() memoria insuficiente"));
    return false;
  }

  if (!read(addr + sizeof(header), payload, sizeof(T)))
  {
    free(payload);
    debugPrint(F("JW_FRAM::readBlock() fallo al leer payload"));
    return false;
  }

  const uint16_t checksum = computeChecksum(payload, sizeof(T));
  if (checksum != header.checksum)
  {
    free(payload);
    debugPrint(F("JW_FRAM::readBlock() checksum invalido"));
    return false;
  }

  memcpy(&value, payload, sizeof(T));
  free(payload);
  return true;
}

#endif