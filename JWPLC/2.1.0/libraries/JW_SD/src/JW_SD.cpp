#include "JW_SD.h"
#include "JW_SD_Format.h"

// JWPLC Basic v3 (A22): la microSD va por SDMMC de 1 bit (CLK 16, CMD 17, D0 18), no por SPI.
// La API de JW_SD no cambia; solo el sistema de archivos que hay debajo.
#if defined(JWPLC_BASIC_V3)
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <fcntl.h>
#include <unistd.h>
#if __has_include(<esp_memory_utils.h>)
#include <esp_memory_utils.h>
#define JW_SD_IN_PSRAM(data) esp_ptr_external_ram(data)
#else
#define JW_SD_IN_PSRAM(data) false // JWPLC IDE: el simulador no tiene PSRAM
#endif
#define JW_SD_FS SD_MMC
#define JW_SD_MMC_CLK 16
#define JW_SD_MMC_CMD 17
#define JW_SD_MMC_D0  18
extern volatile uint64_t jwSdRawCapacity;
JW_SDFault jwSdFindFault(int clk, int cmd, int d0); // JW_SD_Format.cpp
bool jwSdFormatFat32(int clk, int cmd, int d0, uint32_t clusterBytes);
#else
#define JW_SD_FS SD
#if defined(ESP32)
JW_SDFault jwSdFindFault(uint8_t cs, SPIClass *spi, uint32_t frequency); // JW_SD_Fault.cpp
#endif
#endif

#include <errno.h>

#include <atomic>

#if defined(ESP32)
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <esp_system.h>
#if __has_include("jwplc_peripherals.h")
#include "jwplc_peripherals.h"
#define JW_SD_HAS_CLOCK 1
#endif
#include <time.h>

// Hay un reinicio por programa en curso: los DataLog graban ya, sin esperar su plazo.
static volatile bool s_restarting = false;

extern TaskHandle_t loopTaskHandle; // main.cpp del core
#endif

// =====================================================
// Guardado por detrás
// =====================================================

static portMUX_TYPE s_fileJobMux = portMUX_INITIALIZER_UNLOCKED;
#define JW_SD_JOBS_ENTER() portENTER_CRITICAL(&s_fileJobMux)
#define JW_SD_JOBS_EXIT() portEXIT_CRITICAL(&s_fileJobMux)

#if defined(JWPLC_BASIC_V3)
static constexpr size_t WRITER_CHUNK = 4096;
static constexpr size_t WRITER_SIZES[] = {262144, 65536}; // PSRAM
#else
static constexpr size_t WRITER_CHUNK = 1024; // va en la tarea del sistema y toma el SPI compartido
#endif
static constexpr size_t WRITER_MIN_SIZE = 4096;

// Cola circular de un productor (la tarea de loop()) y un consumidor (la tarea de la microSD): sin mutex.
struct JW_SDWriter
{
    String path;
    bool append = false;
    uint32_t order = 0;

    File file;
    uint32_t generation = 0;
    bool opened = false;

    uint8_t *data = nullptr;
    uint8_t *chunk = nullptr;
    size_t capacity = 0;
    size_t head = 0;
    size_t tail = 0;
    std::atomic<size_t> count{0};

    std::atomic<bool> flushing{false};  // pedido de flush(); la tarea lo borra al cumplirlo
    std::atomic<bool> closing{false};
    std::atomic<bool> releasing{false}; // grabar lo pendiente y dejar el archivo abierto a quien lo pidió
    std::atomic<bool> failed{false};
    std::atomic<bool> finished{false};  // la tarea ya no lo toca

    ~JW_SDWriter()
    {
        free(data);
        free(chunk);
    }

    bool allocate()
    {
#if defined(JWPLC_BASIC_V3)
        chunk = static_cast<uint8_t *>(heap_caps_malloc(WRITER_CHUNK, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
        if (chunk == nullptr)
        {
            return false;
        }
        for (size_t size : WRITER_SIZES)
        {
            data = static_cast<uint8_t *>(ps_malloc(size));
            if (data != nullptr)
            {
                capacity = size;
                return true;
            }
        }
#endif
        data = static_cast<uint8_t *>(malloc(WRITER_MIN_SIZE));
        capacity = data != nullptr ? WRITER_MIN_SIZE : 0;
        return data != nullptr;
    }

    size_t push(const uint8_t *buffer, size_t size)
    {
        size_t accepted = 0;
        while (accepted < size && !failed && !finished)
        {
            const size_t space = capacity - count;
            if (space == 0)
            {
                delay(1); // cola llena: se espera a la tarjeta
                continue;
            }
            size_t part = size - accepted;
            part = part < space ? part : space;
            part = part < capacity - head ? part : capacity - head;
            memcpy(data + head, buffer + accepted, part);
            head = (head + part) % capacity;
            count += part;
            accepted += part;
        }
        return accepted;
    }

    bool pending() const
    {
        return !finished && (!opened || count > 0 || flushing || closing || releasing);
    }
};

// =====================================================
// JWPLCFile
// =====================================================

JWPLCFile::JWPLCFile()
    : _file(), _owner(nullptr)
{
}

JWPLCFile::JWPLCFile(File file, JW_SD *owner)
    : _file(file), _owner(owner)
{
}

JWPLCFile::operator bool() const
{
    if (_writer)
    {
        return !_writer->failed;
    }
    return (bool)_file;
}

bool JWPLCFile::lock()
{
    if (_owner == nullptr)
    {
        return true;
    }

    return _owner->lockForOperation();
}

void JWPLCFile::unlock()
{
    if (_owner != nullptr)
    {
        _owner->unlockForOperation();
    }
}

void JWPLCFile::settle()
{
    if (!_writer)
    {
        return;
    }
    _writer->releasing = true;
    while (!_writer->finished)
    {
        delay(1);
    }
    _file = _writer->file;
    if (_writer.use_count() <= 2)
    {
        _writer->file = File(); // nadie más lo usa: así se cierra al soltar este objeto
    }
    _writer.reset();
}

size_t JWPLCFile::write(uint8_t value)
{
    return write(&value, 1);
}

size_t JWPLCFile::write(const uint8_t *buffer, size_t size)
{
    if (!_writer)
    {
        return writeDirect(buffer, size);
    }
    if (buffer == nullptr || size == 0)
    {
        return 0;
    }
    const bool released = _writer->finished && !_writer->failed; // otra copia de este archivo ya pasó al modo directo
    // Con la cola chica (v2) y más datos de los que caben, esperar por partes tardaría más que grabar directo.
    const bool tooBig = _writer->capacity <= WRITER_MIN_SIZE && size > _writer->capacity - _writer->count;
    if (released || (tooBig && !_writer->failed))
    {
        settle();
        return writeDirect(buffer, size);
    }
    const size_t written = _writer->push(buffer, size);
    if (written != size)
    {
        setWriteError();
    }
    return written;
}

size_t JWPLCFile::writeDirect(const uint8_t *buffer, size_t size)
{
    if (!_file || buffer == nullptr || size == 0)
    {
        return 0;
    }

    if (!lock())
    {
        return 0;
    }

    size_t written = 0;
    errno = 0;
#if defined(JWPLC_BASIC_V3)
    // Desde PSRAM la tarjeta grabaria sector por sector: se pasa por una parte en RAM interna (DMA).
    static constexpr size_t PART = 4096;
    uint8_t *part = JW_SD_IN_PSRAM(buffer)
                        ? static_cast<uint8_t *>(heap_caps_malloc(PART, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL))
                        : nullptr;
    if (part != nullptr)
    {
        while (written < size)
        {
            const size_t count = (size - written) < PART ? (size - written) : PART;
            memcpy(part, buffer + written, count);
            const size_t done = _file.write(part, count);
            written += done;
            if (done != count)
            {
                break;
            }
        }
        free(part);
    }
    else
#endif
    {
        written = _file.write(buffer, size);
    }
    if (_owner != nullptr)
    {
        _owner->noteWrite(errno, false);
    }
    unlock();

    return written;
}

int JWPLCFile::available()
{
    settle();
    if (!_file)
    {
        return 0;
    }

    if (!lock())
    {
        return 0;
    }

    int value = _file.available();
    unlock();

    return value;
}

int JWPLCFile::read()
{
    settle();
    if (!_file)
    {
        return -1;
    }

    if (!lock())
    {
        return -1;
    }

    int value = _file.read();
    unlock();

    return value;
}

size_t JWPLCFile::read(uint8_t *buffer, size_t size)
{
    settle();
    if (!_file || buffer == nullptr || size == 0)
    {
        return 0;
    }

    if (!lock())
    {
        return 0;
    }

    int value = _file.read(buffer, size);
    unlock();

    return (value > 0)
               ? static_cast<size_t>(value)
               : 0;
}

int JWPLCFile::peek()
{
    settle();
    if (!_file)
    {
        return -1;
    }

    if (!lock())
    {
        return -1;
    }

    int value = _file.peek();
    unlock();

    return value;
}

void JWPLCFile::flush()
{
    if (_writer && !_writer->finished)
    {
        _writer->flushing = true;
        while (_writer->flushing && !_writer->finished)
        {
            delay(1);
        }
        if (_writer->failed)
        {
            setWriteError();
        }
        return;
    }
    settle();
    if (!_file)
    {
        return;
    }

    if (!lock())
    {
        return;
    }

    errno = 0;
    _file.flush();
    if (_owner != nullptr)
    {
        _owner->noteWrite(errno, true);
    }
    unlock();
}

void JWPLCFile::close()
{
    if (_writer)
    {
        if (!_writer->finished)
        {
            _writer->closing = true;
            _writer.reset();
            return;
        }
        settle();
    }
    if (!_file)
    {
        return;
    }

    if (!lock())
    {
        return;
    }

    _file.close();
    unlock();
}

bool JWPLCFile::seek(uint32_t pos)
{
    settle();
    if (!_file)
    {
        return false;
    }

    if (!lock())
    {
        return false;
    }

    bool ok = _file.seek(pos);
    unlock();

    return ok;
}

uint32_t JWPLCFile::position()
{
    settle();
    if (!_file)
    {
        return 0;
    }

    if (!lock())
    {
        return 0;
    }

    uint32_t value = _file.position();
    unlock();

    return value;
}

uint32_t JWPLCFile::size()
{
    settle();
    if (!_file)
    {
        return 0;
    }

    if (!lock())
    {
        return 0;
    }

    uint32_t value = _file.size();
    unlock();

    return value;
}

bool JWPLCFile::isDirectory()
{
    settle();
    if (!_file)
    {
        return false;
    }

    if (!lock())
    {
        return false;
    }

    bool value = _file.isDirectory();
    unlock();

    return value;
}

const char *JWPLCFile::name()
{
    settle();
    if (!_file)
    {
        return "";
    }

    if (!lock())
    {
        return "";
    }

    const char *value = _file.name();
    unlock();

    return value;
}

JWPLCFile JWPLCFile::openNextFile()
{
#if defined(ESP32)
    return openNextFile(FILE_READ);
#else
    return openNextFile(FILE_READ);
#endif
}

#if defined(ESP32)
JWPLCFile JWPLCFile::openNextFile(const char *mode)
#else
JWPLCFile JWPLCFile::openNextFile(uint8_t mode)
#endif
{
    if (!_file)
    {
        return JWPLCFile();
    }

    if (!lock())
    {
        return JWPLCFile();
    }

    File next = _file.openNextFile(mode);
    unlock();

    return JWPLCFile(next, _owner);
}

void JWPLCFile::rewindDirectory()
{
    settle();
    if (!_file)
    {
        return;
    }

    if (!lock())
    {
        return;
    }

    _file.rewindDirectory();
    unlock();
}

File &JWPLCFile::native()
{
    settle();
    return _file;
}

// =====================================================
// JW_SD
// =====================================================

JW_SD::JW_SD()
    : _csPin(SS),
      _spi(&SPI),
      _frequency(4000000UL),
      _detectPin(-1),
      _detectActiveLow(true),
      _detectUsePullup(false),
      _enabled(true),
      _ready(false),
      _beginAttempted(false),
      _cardStateInitialized(false),
      _cardRawPresent(false),
      _cardStablePresent(false),
      _cardRecoveryRequired(false),
      _cardRawChangedMs(0),
      _lastRemountAttemptMs(0),
      _mountGeneration(0),
      _lockCallback(nullptr),
      _unlockCallback(nullptr),
      _lockUserData(nullptr),
      _callbackTimeoutMs(100),
      _operationTimeoutMs(100),
      _lastError(JW_SD_OK)
{
}

JW_SD::JW_SD(uint8_t csPin)
    : JW_SD()
{
    configure(csPin);
}

JW_SD::JW_SD(uint8_t csPin, SPIClass *spi, uint32_t frequency)
    : JW_SD()
{
    configure(csPin, spi, frequency);
}

void JW_SD::configure(uint8_t csPin)
{
    _csPin = csPin;
}

void JW_SD::configure(uint8_t csPin, SPIClass *spi, uint32_t frequency)
{
    _csPin = csPin;
    _spi = (spi != nullptr) ? spi : &SPI;
    _frequency = frequency;
}

void JW_SD::setDetectPin(int8_t detectPin, bool activeLow, bool usePullup)
{
    _detectPin = detectPin;
    _detectActiveLow = activeLow;
    _detectUsePullup = usePullup;
}

void JW_SD::setBusLockCallbacks(
    LockCallback lockCallback,
    UnlockCallback unlockCallback,
    void *userData,
    uint32_t timeoutMs)
{
    _lockCallback = lockCallback;
    _unlockCallback = unlockCallback;
    _lockUserData = userData;
    _callbackTimeoutMs = timeoutMs;
}

void JW_SD::setOperationTimeout(uint32_t timeoutMs)
{
    _operationTimeoutMs = timeoutMs;
}

uint32_t JW_SD::operationTimeout() const
{
    return _operationTimeoutMs;
}

void JW_SD::configureDetectPinIfNeeded()
{
    if (_detectPin < 0)
    {
        return;
    }

    pinMode((uint8_t)_detectPin, _detectUsePullup ? INPUT_PULLUP : INPUT);
}

bool JW_SD::mountCard(
    bool forceRemount)
{
    _ready = false;

    if (!_enabled)
    {
        setError(
            JW_SD_ERR_DISABLED);

        return false;
    }

    if (!isCardPresent())
    {
        newCard();
        setError(
            JW_SD_ERR_NO_CARD);

        return false;
    }

    if (!lock(
            _callbackTimeoutMs))
    {
        setError(
            JW_SD_ERR_LOCK_TIMEOUT);

        return false;
    }

    if (_spi == nullptr)
    {
        _spi =
            &SPI;
    }

#if defined(ESP32)
    if (forceRemount)
    {
        // Invalida el VFS/FS anterior antes de registrar
        // la tarjeta fisicamente reinsertada.
        JW_SD_FS.end();
    }

    // El último intento baja la velocidad: una tarjeta vieja o un contacto regular pueden funcionar así.
    const bool last = ++_mountAttempts >= MOUNT_ATTEMPTS;

#if defined(JWPLC_BASIC_V3)
    // 1 bit, sin formatear si falla el montaje. El reloj queda en 40 MHz, medido en placa.
    JW_SD_FS.setPins(JW_SD_MMC_CLK, JW_SD_MMC_CMD, JW_SD_MMC_D0);
    _ready =
        JW_SD_FS.begin(
            "/sdcard",
            true,
            false,
            last ? SDMMC_FREQ_DEFAULT : BOARD_MAX_SDMMC_FREQ);
#else
    _spi->begin();

    _ready =
        SD.begin(
            _csPin,
            *_spi,
            last && _frequency > 4000000UL ? 4000000UL : _frequency);
#endif
    if (!_ready && last)
    {
#if defined(JWPLC_BASIC_V3)
        _fault = jwSdFindFault(JW_SD_MMC_CLK, JW_SD_MMC_CMD, JW_SD_MMC_D0);
#else
        _fault = jwSdFindFault(_csPin, _spi, 4000000UL);
#endif
    }
#else
    (void)forceRemount;

    _ready =
        SD.begin(
            _csPin);
#endif

    unlock();

    if (!_ready)
    {
        setError(_fault >= JW_SD_FAULT_EXFAT && _fault <= JW_SD_FAULT_OTHER_FORMAT ? JW_SD_ERR_NO_FAT : JW_SD_ERR_BEGIN_FAILED);

        return false;
    }

    newCard();
    ++_mountGeneration;

    // Reservar 0 como "sin handle valido".
    if (_mountGeneration == 0)
    {
        ++_mountGeneration;
    }

    setError(JW_SD_OK);

    return true;
}

void JW_SD::unmountCard()
{
    _ready = false;

#if defined(ESP32)
    // JW_SD_FS.end() desmonta el filesystem anterior.
    // No se exige que la tarjeta siga presente.
    if (lock(
            _callbackTimeoutMs))
    {
        JW_SD_FS.end();
        unlock();
    }
#endif

    setError(
        JW_SD_ERR_NO_CARD);
}

void JW_SD::serviceCardLifecycle()
{
    if (_formatting)
    {
        return; // la tarjeta es de formatTask() hasta que termine
    }

    if (!_enabled)
    {
        _ready = false;

        setError(
            JW_SD_ERR_DISABLED);

        return;
    }

    const uint32_t now =
        millis();

    const bool present =
        isCardPresent();

    if (!_cardStateInitialized)
    {
        _cardStateInitialized =
            true;

        _cardRawPresent =
            present;

        _cardStablePresent =
            present;

        _cardRawChangedMs =
            now;

        _cardRecoveryRequired =
            !present || !_ready;

        if (!present)
        {
            _ready = false;

            setError(
                JW_SD_ERR_NO_CARD);
        }

        return;
    }

    if (present != _cardRawPresent)
    {
        _cardRawPresent =
            present;

        _cardRawChangedMs =
            now;

        // Seguridad primero:
        // el primer flanco de ausencia invalida de inmediato
        // el mount logico. Incluso si el contacto rebota,
        // no se vuelve a escribir hasta completar un remount.
        if (!present)
        {
            newCard();
            _cardRecoveryRequired =
                true;

            _ready =
                false;

            setError(
                JW_SD_ERR_NO_CARD);
        }

        return;
    }

    const uint32_t stableForMs =
        (uint32_t)(
            now -
            _cardRawChangedMs);

    if (
        stableForMs <
        CARD_DEBOUNCE_MS)
    {
        return;
    }

    if (!present)
    {
        if (
            _cardStablePresent ||
            _ready)
        {
            _cardStablePresent =
                false;

            unmountCard();
        }

        _cardRecoveryRequired =
            true;

        return;
    }

    // Presencia fisica ya estable.
    _cardStablePresent =
        true;

    if (
        !_cardRecoveryRequired &&
        _ready)
    {
        return;
    }

    if (_retryRequested)
    {
        newCard();
    }
    if (_mountAttempts >= MOUNT_ATTEMPTS)
    {
        return; // _fault ya dice por qué; insistir solo ocuparía el bus
    }

    if (
        (uint32_t)(
            now -
            _lastRemountAttemptMs) <
        REMOUNT_RETRY_MS)
    {
        return;
    }

    _lastRemountAttemptMs =
        now;

    if (mountCard(true))
    {
        _cardRecoveryRequired =
            false;

        return;
    }

    _cardRecoveryRequired =
        true;
}

bool JW_SD::begin()
{
    if (!_ready && _mountAttempts >= MOUNT_ATTEMPTS && _enabled && isCardPresent())
    {
        return false; // misma tarjeta que ya falló 4 veces
    }

    _beginAttempted =
        true;

    _ready =
        false;

    if (!_enabled)
    {
        setError(
            JW_SD_ERR_DISABLED);

        return false;
    }

    configureDetectPinIfNeeded();

    const bool present =
        isCardPresent();

    _cardStateInitialized =
        true;

    _cardRawPresent =
        present;

    _cardStablePresent =
        present;

    _cardRawChangedMs =
        millis();

    _lastRemountAttemptMs =
        millis();

    _cardRecoveryRequired =
        !present;

    if (!present)
    {
        setError(
            JW_SD_ERR_NO_CARD);

        return false;
    }

    const bool mounted =
        mountCard(false);

    _cardRecoveryRequired =
        !mounted;

    return mounted;
}

bool JW_SD::begin(uint8_t csPin)
{
    configure(csPin);
    return begin();
}

bool JW_SD::begin(uint8_t csPin, SPIClass *spi, uint32_t frequency)
{
    configure(csPin, spi, frequency);
    return begin();
}

bool JW_SD::isReady() const
{
    return _ready;
}

bool JW_SD::isCardPresent() const
{
    if (!_enabled)
    {
        return false;
    }

    if (_detectPin < 0)
    {
        return true;
    }

    int level = digitalRead((uint8_t)_detectPin);
    return _detectActiveLow ? (level == LOW) : (level == HIGH);
}

// =====================================================
// Formato a pedido (v3)
// =====================================================

bool JW_SD::startFormat()
{
#if defined(JWPLC_BASIC_V3)
    if (_formatting)
    {
        return false;
    }
    if (!_enabled || !isCardPresent())
    {
        setError(_enabled ? JW_SD_ERR_NO_CARD : JW_SD_ERR_DISABLED);
        return false;
    }
    _formatOk = false;
    _formatting = true;
    _ready = false; // desde aquí nadie abre ni escribe
    // Tarea propia: jwplcSD sigue y termina con error los archivos pendientes, así loop() no se queda esperándolos.
    if (xTaskCreatePinnedToCore(formatTask, "jwplcSDfmt", 6144, this, 1, nullptr, 0) != pdPASS)
    {
        _cardRecoveryRequired = true;
        setError(JW_SD_ERR_FILE_NO_MEMORY);
        _formatting = false;
        return false;
    }
    return true;
#else
    setError(JW_SD_ERR_UNSUPPORTED);
    return false;
#endif
}

#if defined(JWPLC_BASIC_V3)
void JW_SD::formatTask(void *storage)
{
    static_cast<JW_SD *>(storage)->runFormat();
    vTaskDelete(nullptr);
}

void JW_SD::runFormat()
{
    // Espera a la operación en curso, que ya tenía la tarjeta tomada.
    bool locked = false;
    for (uint8_t attempt = 0; attempt < 10 && !locked; ++attempt)
    {
        locked = lock(500);
    }
    bool formatted = false;
    if (locked)
    {
        _ready = false; // un montaje que estaba en curso pudo ponerla en true
        JW_SD_FS.end();
        formatted = jwSdFormatFat32(JW_SD_MMC_CLK, JW_SD_MMC_CMD, JW_SD_MMC_D0, 0);
        unlock();
    }
    newCard();
    const bool mounted = mountCard(true);
    _cardRecoveryRequired = !mounted;
    _formatOk = formatted && mounted;
    if (!_formatOk)
    {
        setError(!isCardPresent() ? JW_SD_ERR_NO_CARD : locked ? JW_SD_ERR_FORMAT_FAILED : JW_SD_ERR_LOCK_TIMEOUT);
    }
    _formatting = false;
}
#endif

bool JW_SDFormat::start(JW_SD &sd) { return sd.startFormat(); }
bool JW_SDFormat::running(const JW_SD &sd) { return sd._formatting; }
bool JW_SDFormat::ok(const JW_SD &sd) { return sd._formatOk; }
uint64_t JW_SDFormat::capacity()
{
#if defined(JWPLC_BASIC_V3)
    return jwSdRawCapacity;
#else
    return 0;
#endif
}

bool JW_SD::needsFormat() const
{
#if defined(JWPLC_BASIC_V3)
    const JW_SDFault f = fault();
    return f >= JW_SD_FAULT_EXFAT && f <= JW_SD_FAULT_OTHER_FORMAT && !_ready;
#else
    return false; // la v2 no formatea
#endif
}

// =====================================================
// Fallas
// =====================================================

void JW_SD::newCard()
{
    _mountAttempts = 0;
    _retryRequested = false;
    _fault = JW_SD_FAULT_NONE;
}

void JW_SD::retry()
{
    if (!_ready && !_formatting)
    {
        _retryRequested = true; // lo atiende la tarea de la tarjeta
    }
}

void JW_SD::noteWrite(int error, bool flushed)
{
    if (!_ready || !isCardPresent())
    {
        return;
    }
    if (error == ENOSPC || error == EIO)
    {
        _writeFaultMs = millis();
        _fault = error == ENOSPC ? JW_SD_FAULT_FULL : JW_SD_FAULT_WRITE;
    }
    // Otro archivo puede grabar bien en el espacio que ya tenía: la falla se retira si no se repite en un rato.
    else if (flushed && error == 0 && _fault != JW_SD_FAULT_NONE && millis() - _writeFaultMs > WRITE_FAULT_HOLD_MS)
    {
        _fault = JW_SD_FAULT_NONE;
    }
}

JW_SDFault JW_SD::fault() const
{
    return _enabled && !_formatting && isCardPresent() ? _fault : JW_SD_FAULT_NONE;
}

const char *JW_SD::faultText() const
{
    switch (fault())
    {
    case JW_SD_FAULT_NO_RESPONSE:
        return "NO RESPONDE";
    case JW_SD_FAULT_READ:
        return "ERROR LECTURA";
    case JW_SD_FAULT_EXFAT:
        return "FORMATO EXFAT";
    case JW_SD_FAULT_NTFS:
        return "FORMATO NTFS";
    case JW_SD_FAULT_NO_FORMAT:
        return "SIN FORMATO";
    case JW_SD_FAULT_CORRUPT:
        return "FAT DAÑADA";
    case JW_SD_FAULT_OTHER_FORMAT:
        return "OTRO FORMATO";
    case JW_SD_FAULT_MOUNT:
        return "NO MONTA";
    case JW_SD_FAULT_FULL:
        return "LLENA";
    case JW_SD_FAULT_WRITE:
        return "NO GRABA";
    default:
        return "";
    }
}

JW_SDError JW_SD::lastError() const
{
    return _lastError;
}

void JW_SD::setError(JW_SDError error)
{
    _lastError = error;
}

const char *JW_SD::lastErrorString() const
{
    return errorText(_lastError);
}

const char *JW_SD::errorText(JW_SDError error)
{
    switch (error)
    {
    case JW_SD_OK:
        return "OK";
    case JW_SD_ERR_DISABLED:
        return "SD disabled";
    case JW_SD_ERR_NO_CARD:
        return "No card";
    case JW_SD_ERR_LOCK_TIMEOUT:
        return "SPI lock timeout";
    case JW_SD_ERR_BEGIN_FAILED:
        return "SD begin failed";
    case JW_SD_ERR_NOT_READY:
        return "SD not ready";
    case JW_SD_ERR_OPEN_FAILED:
        return "Open failed";
    case JW_SD_ERR_OPERATION_FAILED:
        return "Operation failed";
    case JW_SD_ERR_DATALOG_INVALID_CONFIG:
        return "DataLog invalid config";
    case JW_SD_ERR_DATALOG_ALLOC_FAILED:
        return "DataLog RAM allocation failed";
    case JW_SD_ERR_DATALOG_NOT_ACTIVE:
        return "DataLog not active";
    case JW_SD_ERR_DATALOG_BUFFER_FULL:
        return "DataLog buffer full";
    case JW_SD_ERR_DATALOG_COMMIT_FAILED:
        return "DataLog commit failed";
    case JW_SD_ERR_DATALOG_NO_SLOT:
        return "No free DataLog slot";
    case JW_SD_ERR_DATALOG_BUSY:
        return "DataLog busy";
    case JW_SD_ERR_FILE_BUSY:
        return "File job busy";
    case JW_SD_ERR_FILE_NO_MEMORY:
        return "Not enough memory for file";
    case JW_SD_ERR_NO_FAT:
        return "Card is not FAT32";
    case JW_SD_ERR_FORMAT_FAILED:
        return "Format failed";
    case JW_SD_ERR_UNSUPPORTED:
        return "Not supported on this board";
    default:
        return "Unknown error";
    }
}

uint8_t JW_SD::cardType()
{
#if defined(ESP32)
    if (!_ready)
    {
        return 0;
    }

    if (!lockForOperation())
    {
        return 0;
    }

    uint8_t value = JW_SD_FS.cardType();
    unlockForOperation();

    return value;
#else
    return 0;
#endif
}

uint64_t JW_SD::cardSize()
{
#if defined(ESP32)
    if (!_ready)
    {
        return 0;
    }

    if (!lockForOperation())
    {
        return 0;
    }

    uint64_t value = JW_SD_FS.cardSize();
    unlockForOperation();

    return value;
#else
    return 0;
#endif
}

bool JW_SD::exists(const char *path)
{
    waitWriters();

    if (!_ready || path == nullptr)
    {
        setError(JW_SD_ERR_NOT_READY);
        return false;
    }

    if (!lockForOperation())
    {
        return false;
    }

    bool ok = JW_SD_FS.exists(path);
    unlockForOperation();

    setError(ok ? JW_SD_OK : JW_SD_ERR_OPERATION_FAILED);
    return ok;
}

bool JW_SD::mkdir(const char *path)
{
    waitWriters();

    if (!_ready || path == nullptr)
    {
        setError(JW_SD_ERR_NOT_READY);
        return false;
    }

    if (!lockForOperation())
    {
        return false;
    }

    bool ok = JW_SD_FS.mkdir(path);
    unlockForOperation();

    setError(ok ? JW_SD_OK : JW_SD_ERR_OPERATION_FAILED);
    return ok;
}

bool JW_SD::rmdir(const char *path)
{
    waitWriters();

    if (!_ready || path == nullptr)
    {
        setError(JW_SD_ERR_NOT_READY);
        return false;
    }

    if (!lockForOperation())
    {
        return false;
    }

    bool ok = JW_SD_FS.rmdir(path);
    unlockForOperation();

    setError(ok ? JW_SD_OK : JW_SD_ERR_OPERATION_FAILED);
    return ok;
}

bool JW_SD::remove(const char *path)
{
    waitWriters();

    if (!_ready || path == nullptr)
    {
        setError(JW_SD_ERR_NOT_READY);
        return false;
    }

    if (!lockForOperation())
    {
        return false;
    }

    bool ok = JW_SD_FS.remove(path);
    unlockForOperation();

    setError(ok ? JW_SD_OK : JW_SD_ERR_OPERATION_FAILED);
    return ok;
}

bool JW_SD::rename(const char *pathFrom, const char *pathTo)
{
    waitWriters();

    if (!_ready || pathFrom == nullptr || pathTo == nullptr)
    {
        setError(JW_SD_ERR_NOT_READY);
        return false;
    }

    if (!lockForOperation())
    {
        return false;
    }

#if defined(ESP32)
    bool ok = JW_SD_FS.rename(pathFrom, pathTo);
#else
    bool ok = false;
#endif

    unlockForOperation();

    setError(ok ? JW_SD_OK : JW_SD_ERR_OPERATION_FAILED);
    return ok;
}

JWPLCFile JW_SD::open(const char *path, const char *mode)
{
    if (_ready && path != nullptr && path[0] == '/' && path[1] != '\0' && mode != nullptr && canWriteBehind() &&
        (strcmp(mode, FILE_WRITE) == 0 || strcmp(mode, FILE_APPEND) == 0))
    {
        JWPLCFile file(File(), this);
        file._writer = startWriter(path, mode[0] == 'a');
        if (file._writer)
        {
            setError(JW_SD_OK);
            return file;
        }
    }
    waitWriters();
    return openDirect(path, mode);
}

JWPLCFile JW_SD::openDirect(const char *path, const char *mode)
{
    if (!_ready || path == nullptr)
    {
        setError(JW_SD_ERR_NOT_READY);
        return JWPLCFile();
    }

    if (!lockForOperation())
    {
        return JWPLCFile();
    }

    File file = JW_SD_FS.open(path, mode);
    unlockForOperation();

    if (!file)
    {
        setError(JW_SD_ERR_OPEN_FAILED);
        return JWPLCFile();
    }

    setError(JW_SD_OK);
    return JWPLCFile(file, this);
}

#if defined(ESP32)
File JW_SD::openNative(const char *path, const char *mode)
#else
File JW_SD::openNative(const char *path, uint8_t mode)
#endif
{
    waitWriters();

    if (!_ready || path == nullptr)
    {
        setError(JW_SD_ERR_NOT_READY);
        return File();
    }

    if (!lockForOperation())
    {
        return File();
    }

    File file = JW_SD_FS.open(path, mode);
    unlockForOperation();

    if (!file)
    {
        setError(JW_SD_ERR_OPEN_FAILED);
    }
    else
    {
        setError(JW_SD_OK);
    }

    return file;
}

bool JW_SD::lock(uint32_t timeoutMs)
{
    if (_lockCallback == nullptr)
    {
        return true;
    }

    return _lockCallback(timeoutMs, _lockUserData);
}

void JW_SD::unlock()
{
    if (_unlockCallback != nullptr)
    {
        _unlockCallback(_lockUserData);
    }
}

bool JW_SD::lockForOperation()
{
    if (_formatting)
    {
        setError(JW_SD_ERR_NOT_READY);
        return false; // sin esperar: el formato puede tardar decenas de segundos
    }

    if (!lock(_operationTimeoutMs))
    {
        setError(JW_SD_ERR_LOCK_TIMEOUT);
        return false;
    }

    return true;
}

void JW_SD::unlockForOperation()
{
    unlock();
}

void JW_SD::setEnabled(bool enabled)
{
    _enabled = enabled;

    if (!_enabled)
    {
        _ready = false;
        setError(JW_SD_ERR_DISABLED);
        return;
    }

    if (_lastError == JW_SD_ERR_DISABLED)
    {
        setError(JW_SD_OK);
    }
}

bool JW_SD::isEnabled() const
{
    return _enabled;
}


// =====================================================
// JW_SD - manager de DataLogs
// =====================================================

bool JW_SD::ensureDataLogRegistryMutex()
{
#if defined(ESP32)
    if (_dataLogRegistryMutex == nullptr)
    {
        SemaphoreHandle_t mutex =
            xSemaphoreCreateMutex();

        if (mutex == nullptr)
        {
            return false;
        }

        _dataLogRegistryMutex =
            static_cast<void *>(mutex);
    }
#endif

    return true;
}

void JW_SD::lockDataLogRegistry() const
{
#if defined(ESP32)
    if (_dataLogRegistryMutex != nullptr)
    {
        xSemaphoreTake(
            static_cast<SemaphoreHandle_t>(
                _dataLogRegistryMutex),
            portMAX_DELAY);
    }
#endif
}

void JW_SD::unlockDataLogRegistry() const
{
#if defined(ESP32)
    if (_dataLogRegistryMutex != nullptr)
    {
        xSemaphoreGive(
            static_cast<SemaphoreHandle_t>(
                _dataLogRegistryMutex));
    }
#endif
}

bool JW_SD::registerDataLog(
    JWPLCDataLog *dataLog)
{
    if (dataLog == nullptr)
    {
        return false;
    }

    if (!ensureDataLogRegistryMutex())
    {
        return false;
    }

    finishBeforeRestart();

    lockDataLogRegistry();

    for (
        uint8_t i = 0;
        i < MAX_DATALOGS;
        ++i)
    {
        if (_dataLogs[i] == dataLog)
        {
            unlockDataLogRegistry();
            return true;
        }
    }

    for (
        uint8_t i = 0;
        i < MAX_DATALOGS;
        ++i)
    {
        if (_dataLogs[i] == nullptr)
        {
            _dataLogs[i] =
                dataLog;

            unlockDataLogRegistry();
            return true;
        }
    }

    unlockDataLogRegistry();

    return false;
}

void JW_SD::unregisterDataLog(
    JWPLCDataLog *dataLog)
{
    if (
        dataLog == nullptr ||
        _dataLogRegistryMutex == nullptr)
    {
        return;
    }

    lockDataLogRegistry();

    for (
        uint8_t i = 0;
        i < MAX_DATALOGS;
        ++i)
    {
        if (_dataLogs[i] == dataLog)
        {
            _dataLogs[i] =
                nullptr;

            break;
        }
    }

    unlockDataLogRegistry();
}

void JW_SD::serviceDataLogs()
{
    // El ciclo de vida de la tarjeta se atiende incluso
    // cuando aun no existen DataLogs registrados.
    serviceCardLifecycle();

    // También sin tarjeta: así los pedidos pendientes terminan con error.
    serviceFileJobs();

    // Mientras la tarjeta esta ausente o esperando remount,
    // los datos permanecen en RAM. No se generan cientos de
    // intentos fallidos por segundo.
    if (!_ready)
    {
        return;
    }

    if (_dataLogRegistryMutex == nullptr)
    {
        return;
    }

    lockDataLogRegistry();

    for (
        uint8_t attempt = 0;
        attempt < MAX_DATALOGS;
        ++attempt)
    {
        const uint8_t index =
            _dataLogServiceCursor;

        _dataLogServiceCursor =
            static_cast<uint8_t>(
                (_dataLogServiceCursor + 1) %
                MAX_DATALOGS);

        JWPLCDataLog *dataLog =
            _dataLogs[index];

        if (dataLog != nullptr)
        {
            // El registry lock se conserva mientras service()
            // usa el puntero. close()/destructor esperan.
            dataLog->service();

            unlockDataLogRegistry();
            return;
        }
    }

    unlockDataLogRegistry();
}

uint8_t JW_SD::activeDataLogs() const
{
    if (_dataLogRegistryMutex == nullptr)
    {
        return 0;
    }

    lockDataLogRegistry();

    uint8_t active = 0;

    for (
        uint8_t i = 0;
        i < MAX_DATALOGS;
        ++i)
    {
        if (_dataLogs[i] != nullptr)
        {
            ++active;
        }
    }

    unlockDataLogRegistry();

    return active;
}


// =====================================================
// JWPLCDataLog
// =====================================================

JWPLCDataLog::JWPLCDataLog()
{
}

JWPLCDataLog::~JWPLCDataLog()
{
    stop();

    JW_SD *storage =
        _storage;

    if (storage != nullptr)
    {
        storage->unregisterDataLog(
            this);
    }

    if (_file)
    {
        _file.close();
    }

    resetState(true);

#if defined(ESP32)
    if (_stateMutex != nullptr)
    {
        vSemaphoreDelete(
            static_cast<SemaphoreHandle_t>(
                _stateMutex));

        _stateMutex = nullptr;
    }
#endif
}

bool JWPLCDataLog::ensureStateMutex()
{
#if defined(ESP32)
    if (_stateMutex == nullptr)
    {
        SemaphoreHandle_t mutex =
            xSemaphoreCreateMutex();

        if (mutex == nullptr)
        {
            return false;
        }

        _stateMutex =
            static_cast<void *>(mutex);
    }
#endif

    return true;
}

void JWPLCDataLog::lockState() const
{
#if defined(ESP32)
    if (_stateMutex != nullptr)
    {
        xSemaphoreTake(
            static_cast<SemaphoreHandle_t>(
                _stateMutex),
            portMAX_DELAY);
    }
#endif
}

void JWPLCDataLog::unlockState() const
{
#if defined(ESP32)
    if (_stateMutex != nullptr)
    {
        xSemaphoreGive(
            static_cast<SemaphoreHandle_t>(
                _stateMutex));
    }
#endif
}

bool JWPLCDataLog::begin(
    JW_SD &storage,
    const char *path)
{
    JW_SDDataLogConfig config;

    return begin(
        storage,
        path,
        config);
}

bool JWPLCDataLog::begin(
    JW_SD &storage,
    const char *path,
    size_t bufferSize,
    size_t commitThresholdBytes,
    uint32_t commitTimeoutMs)
{
    JW_SDDataLogConfig config(
        bufferSize,
        commitThresholdBytes,
        commitTimeoutMs);

    return begin(
        storage,
        path,
        config);
}

bool JWPLCDataLog::begin(
    JW_SD &storage,
    const char *path,
    const JW_SDDataLogConfig &config)
{
    if (!ensureStateMutex())
    {
        setError(
            JW_SD_ERR_DATALOG_ALLOC_FAILED);

        return false;
    }

    if (isActive())
    {
        if (!close(true))
        {
            return false;
        }
    }

    lockState();

    resetState(true);

    _storage =
        &storage;

    if (!_storage->isReady())
    {
        _storage = nullptr;

        setError(
            JW_SD_ERR_NOT_READY);

        unlockState();

        return false;
    }

    if (
        path == nullptr ||
        path[0] == '\0' ||
        strlen(path) >= MAX_PATH ||
        config.bufferSize == 0 ||
        config.commitThresholdBytes == 0 ||
        config.commitThresholdBytes >
            config.bufferSize ||
        config.commitTimeoutMs == 0)
    {
        _storage = nullptr;

        setError(
            JW_SD_ERR_DATALOG_INVALID_CONFIG);

        unlockState();

        return false;
    }

    _buffer =
        static_cast<uint8_t *>(
            malloc(config.bufferSize));

    if (_buffer == nullptr)
    {
        _storage = nullptr;

        setError(
            JW_SD_ERR_DATALOG_ALLOC_FAILED);

        unlockState();

        return false;
    }

    _bufferSize =
        config.bufferSize;

    _commitThresholdBytes =
        config.commitThresholdBytes;

    _commitTimeoutMs =
        config.commitTimeoutMs;

    strncpy(
        _path,
        path,
        MAX_PATH - 1);

    _path[MAX_PATH - 1] =
        '\0';

    unlockState();

    if (!openFile())
    {
        JW_SDError error =
            storage.lastError();

        if (error == JW_SD_OK)
        {
            error =
                JW_SD_ERR_OPEN_FAILED;
        }

        lockState();

        resetState(true);
        setError(error);

        unlockState();

        return false;
    }

    lockState();

    _active = true;

    unlockState();

    if (!storage.registerDataLog(this))
    {
        _file.close();

        lockState();

        resetState(true);

        setError(
            JW_SD_ERR_DATALOG_NO_SLOT);

        unlockState();

        return false;
    }

    lockState();

    setError(JW_SD_OK);

    unlockState();

    return true;
}

size_t JWPLCDataLog::freeBytesUnsafe() const
{
    if (
        _buffer == nullptr ||
        _bufferSize < _count)
    {
        return 0;
    }

    return (
        _bufferSize -
        _count);
}

bool JWPLCDataLog::enqueueUnsafe(
    const uint8_t *data,
    size_t size)
{
    if (
        _buffer == nullptr ||
        data == nullptr ||
        size == 0 ||
        size > freeBytesUnsafe())
    {
        return false;
    }

    const size_t remainingToEnd =
        _bufferSize -
        _head;

    const size_t first =
        (size < remainingToEnd)
            ? size
            : remainingToEnd;

    memcpy(
        _buffer + _head,
        data,
        first);

    const size_t second =
        size -
        first;

    if (second > 0)
    {
        memcpy(
            _buffer,
            data + first,
            second);
    }

    _head =
        (_head + size) %
        _bufferSize;

    _count +=
        size;

    return true;
}

size_t JWPLCDataLog::write(
    const uint8_t *data,
    size_t size)
{
    if (!ensureStateMutex())
    {
        return 0;
    }

    lockState();

    if (!_active)
    {
        setError(
            JW_SD_ERR_DATALOG_NOT_ACTIVE);

        unlockState();

        return 0;
    }

    if (_closing)
    {
        setError(
            JW_SD_ERR_DATALOG_BUSY);

        unlockState();

        return 0;
    }

    if (data == nullptr)
    {
        setError(
            JW_SD_ERR_DATALOG_INVALID_CONFIG);

        unlockState();

        return 0;
    }

    if (size == 0)
    {
        setError(JW_SD_OK);

        unlockState();

        return 0;
    }

    // Registro atomico: entra completo o no entra.
    if (size > freeBytesUnsafe())
    {
        setError(
            JW_SD_ERR_DATALOG_BUFFER_FULL);

        unlockState();

        return 0;
    }

    const bool wasEmpty =
        (_count == 0);

    if (!enqueueUnsafe(
            data,
            size))
    {
        setError(
            JW_SD_ERR_DATALOG_BUFFER_FULL);

        unlockState();

        return 0;
    }

    if (wasEmpty)
    {
        _pendingSinceMs =
            millis();
    }

    ++_acceptedWrites;

    _acceptedBytes +=
        size;

    setError(JW_SD_OK);

    unlockState();

    return size;
}

size_t JWPLCDataLog::write(
    const char *text)
{
    if (text == nullptr)
    {
        setError(
            JW_SD_ERR_DATALOG_INVALID_CONFIG);

        return 0;
    }

    return write(
        reinterpret_cast<const uint8_t *>(
            text),
        strlen(text));
}

size_t JWPLCDataLog::writeLine(
    const char *text)
{
    if (
        text == nullptr ||
        !ensureStateMutex())
    {
        return 0;
    }

    lockState();

    if (!_active)
    {
        setError(
            JW_SD_ERR_DATALOG_NOT_ACTIVE);

        unlockState();

        return 0;
    }

    if (_closing)
    {
        setError(
            JW_SD_ERR_DATALOG_BUSY);

        unlockState();

        return 0;
    }

    const size_t textSize =
        strlen(text);

    const size_t totalSize =
        textSize + 1;

    if (totalSize > freeBytesUnsafe())
    {
        setError(
            JW_SD_ERR_DATALOG_BUFFER_FULL);

        unlockState();

        return 0;
    }

    const bool wasEmpty =
        (_count == 0);

    if (
        textSize > 0 &&
        !enqueueUnsafe(
            reinterpret_cast<const uint8_t *>(
                text),
            textSize))
    {
        setError(
            JW_SD_ERR_DATALOG_BUFFER_FULL);

        unlockState();

        return 0;
    }

    static const uint8_t newline =
        '\n';

    if (!enqueueUnsafe(
            &newline,
            1))
    {
        setError(
            JW_SD_ERR_DATALOG_BUFFER_FULL);

        unlockState();

        return 0;
    }

    if (wasEmpty)
    {
        _pendingSinceMs =
            millis();
    }

    ++_acceptedWrites;

    _acceptedBytes +=
        totalSize;

    setError(JW_SD_OK);

    unlockState();

    return totalSize;
}

// FAT32 admite hasta 4 GB por archivo. Antes de llegar, el registro sigue en otro: datos.csv, datos_2.csv, datos_3.csv…
#ifndef JW_SD_DATALOG_FILE_LIMIT
#define JW_SD_DATALOG_FILE_LIMIT 4000000000ULL
#endif

bool JWPLCDataLog::fileFull()
{
    return (uint64_t)_file.size() + _bufferSize > JW_SD_DATALOG_FILE_LIMIT;
}

bool JWPLCDataLog::openFile()
{
    if (_storage == nullptr || !_storage->isReady() || _path[0] == '\0')
    {
        return false;
    }

    // Tarjeta recién montada (quizá otra): se busca desde el primer archivo.
    if (_fileGeneration != _storage->_mountGeneration)
    {
        _part = 1;
    }

    for (; _part < 10000; ++_part)
    {
        // Nunca reutilizar un File de una generacion anterior.
        _file = JWPLCFile();
        _fileGeneration = 0;

        String name = _path;
        if (_part > 1)
        {
            const int dot = name.lastIndexOf('.');
            const int slash = name.lastIndexOf('/');
            const int cut = dot > slash ? dot : (int)name.length();
            name = name.substring(0, cut) + "_" + String(_part) + name.substring(cut);
        }

#if defined(ESP32)
        _file = _storage->openDirect(name.c_str(), FILE_APPEND);
#else
        _file = _storage->open(name.c_str(), FILE_WRITE);
#endif
        if (!_file)
        {
            return false;
        }
        if (!fileFull())
        {
            _fileGeneration = _storage->_mountGeneration;
            return true;
        }
        _file.close();
    }
    return false;
}

bool JWPLCDataLog::shouldCommitUnsafe(
    uint32_t now) const
{
    if (
        !_active ||
        _closing ||
        _commitInProgress ||
        _count == 0)
    {
        return false;
    }

    if (
        s_restarting ||
        _count >=
        _commitThresholdBytes)
    {
        return true;
    }

    return (
        (uint32_t)(
            now -
            _pendingSinceMs) >=
        _commitTimeoutMs);
}

void JWPLCDataLog::service()
{
    if (!ensureStateMutex())
    {
        return;
    }

    lockState();

    const bool shouldCommit =
        shouldCommitUnsafe(
            millis());

    unlockState();

    if (shouldCommit)
    {
        (void)commit();
    }
}

bool JWPLCDataLog::commit()
{
    return commitInternal(false);
}

bool JWPLCDataLog::commitInternal(
    bool allowClosing)
{
    if (!ensureStateMutex())
    {
        return false;
    }

    lockState();

    if (!_active)
    {
        setError(
            JW_SD_ERR_DATALOG_NOT_ACTIVE);

        unlockState();

        return false;
    }

    if (
        _closing &&
        !allowClosing)
    {
        setError(
            JW_SD_ERR_DATALOG_BUSY);

        unlockState();

        return false;
    }

    if (_commitInProgress)
    {
        setError(
            JW_SD_ERR_DATALOG_BUSY);

        unlockState();

        return false;
    }

    if (_storage == nullptr)
    {
        setError(
            JW_SD_ERR_NOT_READY);

        unlockState();

        return false;
    }

    if (_count == 0)
    {
        setError(JW_SD_OK);

        unlockState();

        return true;
    }

    _commitInProgress =
        true;

    JW_SD *storage =
        _storage;

    // Snapshot del ring al iniciar el commit.
    //
    // Regla Alpha14:
    // NO se avanza tail ni se reduce count mientras el
    // almacenamiento fisico no haya terminado y la tarjeta
    // siga confirmada como presente.
    //
    // Esto preserva los datos en RAM ante extraccion durante
    // write()/flush().
    const size_t snapshotTail =
        _tail;

    const size_t snapshotCount =
        _count;

    unlockState();

    auto finishFailure =
        [this](JW_SDError error) -> bool
    {
        lockState();

        ++_failedCommits;

        _commitInProgress =
            false;

        setError(error);

        unlockState();

        return false;
    };

    if (!storage->isReady())
    {
        return finishFailure(
            JW_SD_ERR_NOT_READY);
    }

    // Primera barrera de presencia.
    if (!storage->isCardPresent())
    {
        return finishFailure(
            JW_SD_ERR_NO_CARD);
    }

    // Un remount incrementa _mountGeneration. Aunque el File
    // viejo siga evaluando true, nunca puede reutilizarse.
    // Un archivo que llega al límite de FAT32 se cierra aquí, entre dos líneas, y se sigue en el siguiente.
    const bool full = _file && _fileGeneration == storage->_mountGeneration && fileFull();
    if (full)
    {
        _file.close();
        _headerGeneration = 0; // el nuevo también lleva encabezado
    }

    if (
        full ||
        !_file ||
        _fileGeneration !=
            storage->_mountGeneration)
    {
        if (!openFile())
        {
            JW_SDError error =
                storage->lastError();

            if (error == JW_SD_OK)
            {
                error =
                    JW_SD_ERR_DATALOG_COMMIT_FAILED;
            }

            return finishFailure(
                error);
        }
    }

    // Encabezado del registro automático: solo si el archivo es nuevo, también tras cambiar la tarjeta.
    if (_header.length() > 0 && _headerGeneration != _fileGeneration)
    {
        if (_file.size() == 0)
        {
            _file.print(_header);
        }
        _headerGeneration = _fileGeneration;
    }

    size_t remaining =
        snapshotCount;

    size_t readIndex =
        snapshotTail;

    while (remaining > 0)
    {
        // La tarjeta puede desaparecer despues de la
        // comprobacion inicial. Revalidar antes de cada
        // transaccion fisica.
        if (!storage->isCardPresent())
        {
            return finishFailure(
                JW_SD_ERR_NO_CARD);
        }

        const size_t remainingToEnd =
            _bufferSize -
            readIndex;

        const size_t contiguous =
            (remaining < remainingToEnd)
                ? remaining
                : remainingToEnd;

        const size_t written =
            _file.write(
                _buffer + readIndex,
                contiguous);

        if (written != contiguous)
        {
            JW_SDError error =
                storage->isCardPresent()
                    ? storage->lastError()
                    : JW_SD_ERR_NO_CARD;

            if (error == JW_SD_OK)
            {
                error =
                    JW_SD_ERR_DATALOG_COMMIT_FAILED;
            }

            // El ring NO se consume.
            //
            // Una escritura fisica interrumpida puede haber
            // alcanzado parcialmente al filesystem, por lo que
            // la politica de recuperacion posterior se valida
            // fisicamente en G3b-R.
            return finishFailure(
                error);
        }

        readIndex =
            (readIndex + written) %
            _bufferSize;

        remaining -=
            written;
    }

    // flush() no devuelve estado en JWPLCFile.
    // Por eso no se considera durable hasta comprobar ademas
    // que la tarjeta continua fisicamente presente.
    _file.flush();

    // Segunda barrera: post-write / post-flush.
    if (!storage->isCardPresent())
    {
        return finishFailure(
            JW_SD_ERR_NO_CARD);
    }

    lockState();

    // Ningun otro commit puede mover tail mientras
    // _commitInProgress=true. Los productores solo pueden
    // agregar por head, por lo que el snapshot original sigue
    // retenido hasta este punto.
    const bool snapshotStillValid =
        _tail == snapshotTail &&
        _count >= snapshotCount;

    if (!snapshotStillValid)
    {
        ++_failedCommits;

        _commitInProgress =
            false;

        setError(
            JW_SD_ERR_DATALOG_BUSY);

        unlockState();

        return false;
    }

    // SOLO AHORA el snapshot pasa de PENDING a COMMITTED.
    _tail =
        (_tail + snapshotCount) %
        _bufferSize;

    _count -=
        snapshotCount;

    _committedBytes +=
        snapshotCount;

    ++_commitCount;

    if (_count == 0)
    {
        _pendingSinceMs = 0;
    }
    else
    {
        // Los registros añadidos durante el commit forman
        // la siguiente ventana pendiente.
        _pendingSinceMs =
            millis();
    }

    _commitInProgress =
        false;

    setError(JW_SD_OK);

    unlockState();

    return true;
}

// ---------------------------------------------------------------------------------------------------------------------
// Registro automático
// ---------------------------------------------------------------------------------------------------------------------
// Toma los datos la tarea del sistema, no la que graba: una pausa de la tarjeta no atrasa los registros.

static constexpr uint8_t MAX_SAMPLERS = 4;
static JWPLCDataLog *s_samplers[MAX_SAMPLERS] = {};

static SemaphoreHandle_t samplersMutex()
{
    static SemaphoreHandle_t mutex = xSemaphoreCreateMutex();
    return mutex;
}

bool JWPLCDataLog::addSource(const char *name, char type, uint8_t size, const void *source, uint16_t pin, uint8_t decimals)
{
    if (name == nullptr || _periodMs != 0 || _columns.size() >= MAX_COLUMNS)
    {
        setError(JW_SD_ERR_DATALOG_INVALID_CONFIG);
        return false;
    }
    _columns.push_back({String(name), source, pin, type, size, decimals > 6 ? (uint8_t)6 : decimals});
    return true;
}

bool JWPLCDataLog::addPin(const char *name, uint16_t pin)
{
    return addSource(name, 'p', 1, nullptr, pin, 0);
}

bool JWPLCDataLog::start(uint32_t periodMs)
{
    if (!isActive())
    {
        setError(JW_SD_ERR_DATALOG_NOT_ACTIVE);
        return false;
    }
    if (periodMs < 10 || _columns.empty())
    {
        setError(JW_SD_ERR_DATALOG_INVALID_CONFIG);
        return false;
    }
    stop();

    _header = "Fecha,Hora";
    for (const Column &column : _columns)
    {
        _header += ',';
        _header += column.name;
    }
    _header += '\n';
    _headerGeneration = _fileGeneration - 1;
    _clockMs = 0;
    _lostRecords = 0;
    _nextMs = millis();

    bool added = false;
    xSemaphoreTake(samplersMutex(), portMAX_DELAY);
    for (JWPLCDataLog *&slot : s_samplers)
    {
        if (slot == nullptr)
        {
            slot = this;
            _periodMs = periodMs;
            added = true;
            break;
        }
    }
    xSemaphoreGive(samplersMutex());
    if (!added)
    {
        setError(JW_SD_ERR_DATALOG_NO_SLOT);
    }
    return added;
}

void JWPLCDataLog::stop()
{
    if (_periodMs == 0)
    {
        return;
    }
    xSemaphoreTake(samplersMutex(), portMAX_DELAY);
    for (JWPLCDataLog *&slot : s_samplers)
    {
        if (slot == this)
        {
            slot = nullptr;
        }
    }
    _periodMs = 0;
    xSemaphoreGive(samplersMutex());
}

bool JWPLCDataLog::isRunning() const
{
    return _periodMs != 0;
}

uint32_t JWPLCDataLog::lostRecords() const
{
    return _lostRecords;
}

// Hora del RTC en ms desde 1970, sin zona horaria; 0 si el reloj no tiene hora.
static int64_t clockNowMs(uint32_t now)
{
#if defined(JW_SD_HAS_CLOCK)
    const JWPLC_RTCState *rtc = jwplcGetRTCState();
    if (rtc != nullptr && rtc->valid && rtc->year >= 2000 && rtc->month >= 1 && rtc->month <= 12)
    {
        const int32_t y = rtc->year - (rtc->month <= 2 ? 1 : 0);
        const uint32_t yoe = (uint32_t)(y % 400);
        const uint32_t doy = (153u * (rtc->month + (rtc->month > 2 ? -3 : 9)) + 2) / 5 + rtc->day - 1;
        const int64_t days = (int64_t)(y / 400) * 146097 + (yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468;
        const int64_t seconds = days * 86400 + rtc->hour * 3600 + rtc->minute * 60 + rtc->second;
        return seconds * 1000 + (uint32_t)(now - rtc->last_update_ms);
    }
#endif
    (void)now;
    return 0;
}

void JWPLCDataLog::sample(uint32_t now)
{
    if ((int32_t)(now - _nextMs) < 0)
    {
        return;
    }
    // Se cuenta desde la hora prevista: un atraso no corre los siguientes. Si se pasó más de un periodo, se anota.
    const uint32_t late = (now - _nextMs) / _periodMs;
    _lostRecords += late;
    _nextMs += (late + 1) * _periodMs;

    char line[320];
    size_t n;
    const int64_t rtcMs = clockNowMs(now);
    if (rtcMs != 0)
    {
        // La copia del RTC avanza de a un segundo: la hora del registro sigue el periodo y se corrige si difieren.
        _clockMs += (int64_t)(late + 1) * _periodMs;
        if (_clockMs - rtcMs > 1500 || rtcMs - _clockMs > 1500)
        {
            _clockMs = rtcMs / 1000 * 1000;
        }
        const time_t seconds = (time_t)(_clockMs / 1000);
        struct tm t;
        gmtime_r(&seconds, &t);
        n = strftime(line, sizeof(line), "%Y-%m-%d,%H:%M:%S", &t);
        if (_periodMs % 1000 != 0)
        {
            n += snprintf(line + n, sizeof(line) - n, ".%03u", (unsigned)(_clockMs % 1000));
        }
    }
    else
    {
        // Sin hora en el RTC: tiempo desde el encendido.
        _clockMs = 0;
        const uint32_t s = now / 1000;
        n = snprintf(line, sizeof(line), "SIN HORA,%lu:%02u:%02u.%03u", (unsigned long)(s / 3600), (unsigned)(s / 60 % 60),
                     (unsigned)(s % 60), (unsigned)(now % 1000));
    }

    for (const Column &column : _columns)
    {
        if (n + 48 >= sizeof(line))
        {
            break;
        }
        int32_t value = 0;
        switch (column.type)
        {
        case 'f':
            n += snprintf(line + n, sizeof(line) - n, ",%.*f", column.decimals, (double)*(const volatile float *)column.source);
            continue;
        case 'p':
            value = digitalRead(column.pin);
            break;
        case 'b':
            value = *(const volatile bool *)column.source;
            break;
        case 'u':
            n += snprintf(line + n, sizeof(line) - n, ",%lu",
                          (unsigned long)(column.size == 1   ? *(const volatile uint8_t *)column.source
                                          : column.size == 2 ? *(const volatile uint16_t *)column.source
                                                             : *(const volatile uint32_t *)column.source));
            continue;
        default:
            value = column.size == 1   ? *(const volatile int8_t *)column.source
                    : column.size == 2 ? *(const volatile int16_t *)column.source
                                       : *(const volatile int32_t *)column.source;
            break;
        }
        n += snprintf(line + n, sizeof(line) - n, ",%ld", (long)value);
    }

    if (writeLine(line) == 0)
    {
        _lostRecords = _lostRecords + 1;
    }
}

void JWPLCDataLog::sampleAll()
{
    xSemaphoreTake(samplersMutex(), portMAX_DELAY);
    const uint32_t now = millis();
    for (JWPLCDataLog *log : s_samplers)
    {
        if (log != nullptr)
        {
            log->sample(now);
        }
    }
    xSemaphoreGive(samplersMutex());
}

void JW_SD::sampleDataLogs()
{
    JWPLCDataLog::sampleAll();
}

bool JWPLCDataLog::close(
    bool commitPending)
{
    stop();

    if (!ensureStateMutex())
    {
        return false;
    }

    lockState();

    if (!_active)
    {
        setError(
            JW_SD_ERR_DATALOG_NOT_ACTIVE);

        unlockState();

        return false;
    }

    // Nunca cerrar el File mientras otro commit fisico
    // sigue usando el mismo handle.
    if (_commitInProgress)
    {
        setError(
            JW_SD_ERR_DATALOG_BUSY);

        unlockState();

        return false;
    }

    _closing =
        true;

    const bool hasPending =
        (_count > 0);

    JW_SD *storage =
        _storage;

    unlockState();

    // Al desregistrarse, el runtime ya no puede iniciar
    // otro service() sobre este objeto.
    if (storage != nullptr)
    {
        storage->unregisterDataLog(
            this);
    }

    if (
        commitPending &&
        hasPending)
    {
        if (!commitInternal(true))
        {
            lockState();

            _closing = false;

            unlockState();

            if (storage != nullptr)
            {
                (void)storage->registerDataLog(
                    this);
            }

            return false;
        }
    }

    if (_file)
    {
        _file.close();
    }

    lockState();

    _columns.clear();
    resetState(true);

    setError(JW_SD_OK);

    unlockState();

    return true;
}

bool JWPLCDataLog::isActive() const
{
    if (_stateMutex == nullptr)
    {
        return false;
    }

    lockState();

    const bool value =
        _active;

    unlockState();

    return value;
}

const char *JWPLCDataLog::path() const
{
    return _path;
}

size_t JWPLCDataLog::bufferSize() const
{
    if (_stateMutex == nullptr)
    {
        return 0;
    }

    lockState();

    const size_t value =
        _bufferSize;

    unlockState();

    return value;
}

size_t JWPLCDataLog::pendingBytes() const
{
    if (_stateMutex == nullptr)
    {
        return 0;
    }

    lockState();

    const size_t value =
        _count;

    unlockState();

    return value;
}

size_t JWPLCDataLog::freeBytes() const
{
    if (_stateMutex == nullptr)
    {
        return 0;
    }

    lockState();

    const size_t value =
        freeBytesUnsafe();

    unlockState();

    return value;
}

size_t JWPLCDataLog::commitThreshold() const
{
    if (_stateMutex == nullptr)
    {
        return 0;
    }

    lockState();

    const size_t value =
        _commitThresholdBytes;

    unlockState();

    return value;
}

uint32_t JWPLCDataLog::commitTimeout() const
{
    if (_stateMutex == nullptr)
    {
        return 0;
    }

    lockState();

    const uint32_t value =
        _commitTimeoutMs;

    unlockState();

    return value;
}

uint32_t JWPLCDataLog::acceptedWrites() const
{
    if (_stateMutex == nullptr)
    {
        return 0;
    }

    lockState();

    const uint32_t value =
        _acceptedWrites;

    unlockState();

    return value;
}

uint64_t JWPLCDataLog::acceptedBytes() const
{
    if (_stateMutex == nullptr)
    {
        return 0;
    }

    lockState();

    const uint64_t value =
        _acceptedBytes;

    unlockState();

    return value;
}

uint64_t JWPLCDataLog::committedBytes() const
{
    if (_stateMutex == nullptr)
    {
        return 0;
    }

    lockState();

    const uint64_t value =
        _committedBytes;

    unlockState();

    return value;
}

uint32_t JWPLCDataLog::commitCount() const
{
    if (_stateMutex == nullptr)
    {
        return 0;
    }

    lockState();

    const uint32_t value =
        _commitCount;

    unlockState();

    return value;
}

uint32_t JWPLCDataLog::failedCommits() const
{
    if (_stateMutex == nullptr)
    {
        return 0;
    }

    lockState();

    const uint32_t value =
        _failedCommits;

    unlockState();

    return value;
}

JW_SDError JWPLCDataLog::lastError() const
{
    if (_stateMutex == nullptr)
    {
        return _lastError;
    }

    lockState();

    const JW_SDError value =
        _lastError;

    unlockState();

    return value;
}

const char *JWPLCDataLog::lastErrorString() const
{
    switch (lastError())
    {
    case JW_SD_OK:
        return "OK";

    case JW_SD_ERR_DISABLED:
        return "SD disabled";

    case JW_SD_ERR_NO_CARD:
        return "No card";

    case JW_SD_ERR_LOCK_TIMEOUT:
        return "SPI lock timeout";

    case JW_SD_ERR_BEGIN_FAILED:
        return "SD begin failed";

    case JW_SD_ERR_NOT_READY:
        return "SD not ready";

    case JW_SD_ERR_OPEN_FAILED:
        return "Open failed";

    case JW_SD_ERR_OPERATION_FAILED:
        return "Operation failed";

    case JW_SD_ERR_DATALOG_INVALID_CONFIG:
        return "DataLog invalid config";

    case JW_SD_ERR_DATALOG_ALLOC_FAILED:
        return "DataLog RAM allocation failed";

    case JW_SD_ERR_DATALOG_NOT_ACTIVE:
        return "DataLog not active";

    case JW_SD_ERR_DATALOG_BUFFER_FULL:
        return "DataLog buffer full";

    case JW_SD_ERR_DATALOG_COMMIT_FAILED:
        return "DataLog commit failed";

    case JW_SD_ERR_DATALOG_NO_SLOT:
        return "No free DataLog slot";

    case JW_SD_ERR_DATALOG_BUSY:
        return "DataLog busy";

    default:
        return "Unknown error";
    }
}

JW_SDDataLogStatus JWPLCDataLog::status() const
{
    JW_SDDataLogStatus result{};

    if (_stateMutex == nullptr)
    {
        result.lastError =
            _lastError;

        return result;
    }

    lockState();

    result.active =
        _active;

    result.capacityBytes =
        _bufferSize;

    result.pendingBytes =
        _count;

    result.freeBytes =
        freeBytesUnsafe();

    result.commitThresholdBytes =
        _commitThresholdBytes;

    result.commitTimeoutMs =
        _commitTimeoutMs;

    result.acceptedWrites =
        _acceptedWrites;

    result.acceptedBytes =
        _acceptedBytes;

    result.committedBytes =
        _committedBytes;

    result.commitCount =
        _commitCount;

    result.failedCommits =
        _failedCommits;

    result.lastError =
        _lastError;

    unlockState();

    return result;
}

void JWPLCDataLog::resetState(
    bool releaseBuffer)
{
    if (
        releaseBuffer &&
        _buffer != nullptr)
    {
        free(_buffer);

        _buffer =
            nullptr;
    }

    _storage = nullptr;

    _bufferSize = 0;

    _head = 0;
    _tail = 0;
    _count = 0;

    _commitThresholdBytes = 0;
    _commitTimeoutMs = 0;
    _pendingSinceMs = 0;

    _active = false;
    _closing = false;
    _commitInProgress = false;

    _file =
        JWPLCFile();

    _fileGeneration =
        0;

    _path[0] =
        '\0';

    _header = "";

    _acceptedWrites = 0;
    _acceptedBytes = 0;
    _committedBytes = 0;

    _commitCount = 0;
    _failedCommits = 0;
}

void JWPLCDataLog::setError(
    JW_SDError error)
{
    _lastError =
        error;
}


// =====================================================
// JWPLCFileJob
// =====================================================

// Bytes por vuelta de servicio. v3: tarea propia y tarjeta sin bus compartido.
// v2: va en la tarea del sistema y toma el SPI compartido, por eso la parte es más chica.
#if defined(JWPLC_BASIC_V3)
// Con partes de 32 KB la tarjeta graba más del doble de rápido que con 4 KB (medido el 30/12). Se piden solo mientras dura el
// pedido y si después queda RAM interna para WiFi, TLS y la web; si no, se baja.
static constexpr size_t FILE_JOB_SIZES[] = {32768, 16384, 4096};
// Una conexión TLS pide unos 50 KB de RAM interna: el pedido nunca debe quitárselos.
static constexpr size_t FILE_JOB_RESERVE = 80 * 1024;
#else
static constexpr size_t FILE_JOB_CHUNK = 1024;
#endif

static uint8_t *allocFileData(size_t size)
{
#if defined(JWPLC_BASIC_V3)
    uint8_t *data = static_cast<uint8_t *>(ps_malloc(size));
    if (data != nullptr)
    {
        return data;
    }
#endif
    return static_cast<uint8_t *>(malloc(size));
}

void JW_SD::enqueueFileJob(JWPLCFileJob &job)
{
    JW_SD_JOBS_ENTER();
    job._next = nullptr;
    if (_jobFirst == nullptr)
    {
        _jobFirst = &job;
    }
    else
    {
        JWPLCFileJob *last = _jobFirst;
        while (last->_next != nullptr)
        {
            last = last->_next;
        }
        last->_next = &job;
    }
    JW_SD_JOBS_EXIT();
}

void JW_SD::cancelFileJob(JWPLCFileJob &job)
{
    JW_SD_JOBS_ENTER();
    job._cancel = true;
    JWPLCFileJob *previous = nullptr;
    for (JWPLCFileJob *it = _jobFirst; it != nullptr; previous = it, it = it->_next)
    {
        if (it != &job)
        {
            continue;
        }
        if (previous == nullptr)
        {
            _jobFirst = job._next;
        }
        else
        {
            previous->_next = job._next;
        }
        break;
    }
    JW_SD_JOBS_EXIT();

    // Si ya estaba en curso, la tarea lo suelta al terminar la parte actual.
    while (_jobActive == &job)
    {
        delay(1);
    }
}

bool JW_SD::fileJobsPending() const
{
    return _jobActive != nullptr || _jobFirst != nullptr;
}

bool JW_SD::writesPending() const
{
    bool pending = false;
    JW_SD_JOBS_ENTER();
    for (const auto &writer : _writers)
    {
        pending = pending || (writer && writer->pending());
    }
    JW_SD_JOBS_EXIT();
    return pending;
}

uint32_t JW_SD::failedWrites() const
{
    return _failedWrites;
}

bool JW_SD::canWriteBehind() const
{
    // Solo setup() y loop(), y solo si otra tarea ya atiende esta tarjeta (v2: empieza después de setup()): si no, nadie grabaría.
    return _serviceTask != nullptr && loopTaskHandle != nullptr && xTaskGetCurrentTaskHandle() == loopTaskHandle;
}

// Reinicio por programa (ESP.restart(), OTA): antes se graba lo pendiente, con un límite por si la tarjeta falla.
static JW_SD *s_writeBehindCard = nullptr;

static void finishWritesBeforeRestart()
{
    s_restarting = true;
    for (uint16_t ms = 0; ms < 3000 && (s_writeBehindCard->writesPending() || s_writeBehindCard->dataLogsPending()); ++ms)
    {
        vTaskDelay(1);
    }
}

void JW_SD::finishBeforeRestart()
{
    if (s_writeBehindCard == nullptr)
    {
        s_writeBehindCard = this;
        esp_register_shutdown_handler(finishWritesBeforeRestart);
    }
}

bool JW_SD::dataLogsPending() const
{
    if (!_ready)
    {
        return false;
    }
    for (JWPLCDataLog *log : _dataLogs)
    {
        if (log != nullptr && log->pendingBytes() > 0)
        {
            return true;
        }
    }
    return false;
}

std::shared_ptr<JW_SDWriter> JW_SD::startWriter(const char *path, bool append)
{
    finishBeforeRestart();

    auto writer = std::make_shared<JW_SDWriter>();
    if (!writer->allocate())
    {
        return nullptr;
    }
    writer->path = path;
    writer->append = append;
    writer->order = ++_writerOrder;

    std::shared_ptr<JW_SDWriter> previous; // se libera fuera de la sección crítica
    bool placed = false;
    JW_SD_JOBS_ENTER();
    for (auto &slot : _writers)
    {
        if (!slot || slot->finished)
        {
            previous.swap(slot);
            slot = writer;
            placed = true;
            break;
        }
    }
    JW_SD_JOBS_EXIT();
    return placed ? writer : nullptr;
}

void JW_SD::waitWriters()
{
    if (xTaskGetCurrentTaskHandle() == _serviceTask)
    {
        return;
    }
    while (writesPending())
    {
        delay(1);
    }
}

void JW_SD::serviceWriters()
{
    std::shared_ptr<JW_SDWriter> writers[MAX_WRITERS]; // lo que se suelte se libera al salir, fuera de la sección crítica
    JW_SD_JOBS_ENTER();
    for (uint8_t i = 0; i < MAX_WRITERS; ++i)
    {
        writers[i] = _writers[i];
        if (!writers[i] || writers[i].use_count() > 2)
        {
            continue;
        }
        // Solo la lista y esta función: el sketch ya lo soltó, con close() o sin él.
        if (writers[i]->finished)
        {
            _writers[i].reset();
        }
        else
        {
            writers[i]->closing = true;
        }
    }
    JW_SD_JOBS_EXIT();

    for (const auto &writer : writers)
    {
        if (!writer || !writer->pending())
        {
            continue;
        }
        // El mismo archivo pedido dos veces: el segundo se abre cuando el primero ya se cerró.
        bool wait = false;
        for (const auto &other : writers)
        {
            wait = wait || (!writer->opened && other && other != writer && other->closing && !other->finished &&
                            (int32_t)(other->order - writer->order) < 0 && other->path == writer->path);
        }
        if (!wait && stepWriter(*writer))
        {
            writer->finished = true;
        }
    }
}

bool JW_SD::stepWriter(JW_SDWriter &writer)
{
    JW_SDError error = JW_SD_OK;

    // Antes de mirar count: quien pide cerrar ya dejó todos sus datos.
    const bool close = writer.closing;
    const bool finish = close || writer.releasing;
    const bool flush = writer.flushing;

    if (!_ready || !isCardPresent() || (writer.opened && writer.generation != _mountGeneration))
    {
        error = JW_SD_ERR_NO_CARD;
    }
    else if (!lockForOperation())
    {
        return false; // bus ocupado: se intenta en la siguiente vuelta
    }
    else
    {
        if (!writer.opened)
        {
            // La carpeta que falte se crea: el sketch ya no puede enterarse por open().
            for (int slash = writer.path.indexOf('/', 1); slash > 0; slash = writer.path.indexOf('/', slash + 1))
            {
                const String folder = writer.path.substring(0, slash);
                if (!JW_SD_FS.exists(folder))
                {
                    JW_SD_FS.mkdir(folder);
                }
            }
            writer.file = JW_SD_FS.open(writer.path, writer.append ? FILE_APPEND : FILE_WRITE);
            writer.generation = _mountGeneration;
            writer.opened = true;
            if (!writer.file)
            {
                error = JW_SD_ERR_OPEN_FAILED;
            }
        }
        else if (writer.count > 0)
        {
            size_t part = writer.count;
            part = part < WRITER_CHUNK ? part : WRITER_CHUNK;
            part = part < writer.capacity - writer.tail ? part : writer.capacity - writer.tail;
            const uint8_t *data = writer.data + writer.tail;
            if (writer.chunk != nullptr)
            {
                memcpy(writer.chunk, data, part);
                data = writer.chunk;
            }
            errno = 0;
            const bool stored = writer.file.write(data, part) == part;
            noteWrite(errno, false);
            if (stored)
            {
                writer.tail = (writer.tail + part) % writer.capacity;
                writer.count -= part;
            }
            else
            {
                error = JW_SD_ERR_OPERATION_FAILED;
            }
        }
        else
        {
            if (flush || finish)
            {
                errno = 0;
                writer.file.flush();
                noteWrite(errno, true);
            }
            if (flush)
            {
                writer.flushing = false;
            }
            if (close)
            {
                writer.file.close();
            }
            unlockForOperation();
            return finish;
        }
        unlockForOperation();
    }

    if (error == JW_SD_OK)
    {
        return false;
    }
    writer.file = File();
    writer.failed = true;
    _failedWrites = _failedWrites + 1;
    setError(error);
    return true;
}

void JW_SD::serviceFileJobs()
{
    // serviceDataLogs() también la puede llamar el sketch: la tarjeta la atiende uno a la vez.
    JW_SD_JOBS_ENTER();
    const bool busy = _servicing;
    _servicing = true;
    JW_SD_JOBS_EXIT();
    if (busy)
    {
        return;
    }
    if (xTaskGetCurrentTaskHandle() != loopTaskHandle)
    {
        _serviceTask = xTaskGetCurrentTaskHandle();
    }
    serviceWriters();
    stepFileJob();
    _servicing = false;
}

void JW_SD::stepFileJob()
{
    JW_SD_JOBS_ENTER();
    if (_jobActive == nullptr && _jobFirst != nullptr)
    {
        _jobActive = _jobFirst;
        _jobFirst = _jobFirst->_next;
    }
    JWPLCFileJob *job = _jobActive;
    JW_SD_JOBS_EXIT();

    if (job == nullptr || !job->step(*this))
    {
        return;
    }

    // Desde FINISHED el dueño puede volver a pedir o destruir el objeto: es lo último que se toca de él.
    JW_SD_JOBS_ENTER();
    job->_state = JWPLCFileJob::FINISHED;
    _jobActive = nullptr;
    JW_SD_JOBS_EXIT();
}

JWPLCFileJob::~JWPLCFileJob()
{
    if (_storage != nullptr)
    {
        _storage->cancelFileJob(*this);
    }
    releaseData();
}

bool JWPLCFileJob::fail(JW_SDError error)
{
    _error = error;
    return false;
}

bool JWPLCFileJob::prepare(JW_SD &storage, Operation operation, const String &path)
{
    if (_state == BUSY)
    {
        return false; // el pedido en curso sigue igual
    }

    clear();
    _size = 0;
    _transferred = 0;
    _doneReported = true;
    _state = IDLE;

    if (path.length() < 2 || path[0] != '/')
    {
        return fail(JW_SD_ERR_OPEN_FAILED);
    }
    if (!storage.isReady())
    {
        return fail(storage.isCardPresent() ? JW_SD_ERR_NOT_READY : JW_SD_ERR_NO_CARD);
    }

    _storage = &storage;
    _operation = operation;
    _path = path;
    _started = false;
    _cancel = false;
    _error = JW_SD_OK;
    return true;
}

bool JWPLCFileJob::read(JW_SD &storage, const String &path)
{
    return submitData(storage, READ, path, nullptr, 0);
}

bool JWPLCFileJob::submitData(JW_SD &storage, Operation operation, const String &path, const uint8_t *data, size_t size,
                              bool copy)
{
    if (!prepare(storage, operation, path))
    {
        return false;
    }
    if (size > 0)
    {
        if (data == nullptr)
        {
            return fail(JW_SD_ERR_OPERATION_FAILED);
        }
        _ownsData = copy;
        _data = copy ? allocFileData(size) : const_cast<uint8_t *>(data); // al guardar solo se lee
        if (_data == nullptr)
        {
            return fail(JW_SD_ERR_FILE_NO_MEMORY);
        }
        if (copy)
        {
            memcpy(_data, data, size);
        }
    }
    _size = size;
    _doneReported = false;
    _state = BUSY;
    storage.enqueueFileJob(*this);
    return true;
}

bool JWPLCFileJob::write(JW_SD &storage, const String &path, const char *text)
{
    return submitData(storage, WRITE, path, reinterpret_cast<const uint8_t *>(text), text != nullptr ? strlen(text) : 0);
}

bool JWPLCFileJob::write(JW_SD &storage, const String &path, const String &text)
{
    return submitData(storage, WRITE, path, reinterpret_cast<const uint8_t *>(text.c_str()), text.length());
}

bool JWPLCFileJob::write(JW_SD &storage, const String &path, const uint8_t *data, size_t size)
{
    return submitData(storage, WRITE, path, data, size);
}

bool JWPLCFileJob::writeFrom(JW_SD &storage, const String &path, const uint8_t *data, size_t size)
{
    return submitData(storage, WRITE, path, data, size, false);
}

bool JWPLCFileJob::append(JW_SD &storage, const String &path, const char *text)
{
    return submitData(storage, APPEND, path, reinterpret_cast<const uint8_t *>(text), text != nullptr ? strlen(text) : 0);
}

bool JWPLCFileJob::append(JW_SD &storage, const String &path, const String &text)
{
    return submitData(storage, APPEND, path, reinterpret_cast<const uint8_t *>(text.c_str()), text.length());
}

bool JWPLCFileJob::append(JW_SD &storage, const String &path, const uint8_t *data, size_t size)
{
    return submitData(storage, APPEND, path, data, size);
}

bool JWPLCFileJob::busy() const
{
    return _state == BUSY;
}

bool JWPLCFileJob::done()
{
    if (_state != FINISHED || _doneReported)
    {
        return false;
    }
    _doneReported = true;
    return true;
}

bool JWPLCFileJob::ok() const
{
    return _state == FINISHED && _error == JW_SD_OK;
}

JW_SDError JWPLCFileJob::error() const
{
    return _state == BUSY ? JW_SD_ERR_FILE_BUSY : _error;
}

const char *JWPLCFileJob::errorString() const
{
    return JW_SD::errorText(error());
}

size_t JWPLCFileJob::size() const
{
    return _size;
}

size_t JWPLCFileJob::transferred() const
{
    return _transferred;
}

bool JWPLCFileJob::readable() const
{
    return _operation == READ && ok() && _data != nullptr;
}

const char *JWPLCFileJob::text() const
{
    return readable() ? reinterpret_cast<const char *>(_data) : "";
}

uint8_t JWPLCFileJob::byteAt(size_t index) const
{
    return (readable() && index < _size) ? _data[index] : 0;
}

size_t JWPLCFileJob::copyTo(uint8_t *destination, size_t maxSize) const
{
    if (!readable() || destination == nullptr)
    {
        return 0;
    }
    const size_t count = _size < maxSize ? _size : maxSize;
    memcpy(destination, _data, count);
    return count;
}

void JWPLCFileJob::releaseData()
{
    if (_ownsData)
    {
        free(_data);
    }
    _data = nullptr;
    _ownsData = true;
}

void JWPLCFileJob::clear()
{
    if (_state == BUSY)
    {
        return;
    }
    releaseData();
}

JW_SDError JWPLCFileJob::start(JW_SD &storage)
{
    _generation = storage._mountGeneration;

#if defined(JWPLC_BASIC_V3)
    // El contenido va en PSRAM; la tarjeta trabaja con esta parte en RAM interna (DMA).
    for (size_t size : FILE_JOB_SIZES)
    {
        if (size > 4096 && ((_operation != READ && size / 2 >= _size) ||
                            heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL) < size + FILE_JOB_RESERVE))
        {
            continue; // el archivo entra en una parte menor, o faltaría RAM
        }
        _chunk = static_cast<uint8_t *>(heap_caps_malloc(size, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
        if (_chunk != nullptr)
        {
            _chunkSize = size;
            break;
        }
    }
    if (_chunk == nullptr)
    {
        return JW_SD_ERR_FILE_NO_MEMORY;
    }
#else
    _chunkSize = FILE_JOB_CHUNK;
#endif

    if (_operation == WRITE)
    {
        _file = storage.open((_path + ".tmp").c_str(), FILE_WRITE);
        return _file ? JW_SD_OK : JW_SD_ERR_OPEN_FAILED;
    }
    if (_operation == APPEND)
    {
        _file = storage.open(_path.c_str(), FILE_APPEND);
        return _file ? JW_SD_OK : JW_SD_ERR_OPEN_FAILED;
    }

    _file = storage.open(_path.c_str(), FILE_READ);
    if (!_file || _file.isDirectory())
    {
        return JW_SD_ERR_OPEN_FAILED;
    }
    _size = _file.size();
    _data = allocFileData(_size + 1);
    if (_data == nullptr)
    {
        return JW_SD_ERR_FILE_NO_MEMORY;
    }
    _data[_size] = 0;
#if defined(JWPLC_BASIC_V3)
    // File lee con fread() y su búfer de 4 KB, así que la tarjeta recibe lecturas de 4 KB aunque se pida más. Con read() llega
    // la parte entera. Si no se puede abrir así, se sigue con File.
    if (_chunkSize > 4096 && _size > 4096 && storage.lockForOperation())
    {
        _fd = ::open((String(JW_SD_FS.mountpoint()) + (_path.startsWith("/") ? "" : "/") + _path).c_str(), O_RDONLY);
        storage.unlockForOperation();
        if (_fd >= 0)
        {
            _file.close();
        }
    }
#endif
    return JW_SD_OK;
}

JW_SDError JWPLCFileJob::transfer()
{
    const size_t remaining = _size - _transferred;
    const size_t count = remaining < _chunkSize ? remaining : _chunkSize;
    uint8_t *data = _data + _transferred;
    uint8_t *io = _chunk != nullptr ? _chunk : data;
    size_t moved = 0;

    if (_operation == READ)
    {
#if defined(JWPLC_BASIC_V3)
        if (_fd >= 0)
        {
            if (!_storage->lockForOperation())
            {
                return JW_SD_ERR_OPERATION_FAILED;
            }
            const int got = ::read(_fd, io, count);
            _storage->unlockForOperation();
            moved = got > 0 ? (size_t)got : 0;
        }
        else
#endif
        {
            moved = _file.read(io, count);
        }
        if (io != data)
        {
            memcpy(data, io, moved);
        }
    }
    else
    {
        if (io != data)
        {
            memcpy(io, data, count);
        }
        moved = _file.write(io, count);
    }

    _transferred += moved;
    return moved == count ? JW_SD_OK : JW_SD_ERR_OPERATION_FAILED;
}

JW_SDError JWPLCFileJob::finish(JW_SD &storage)
{
    if (_operation == READ)
    {
        return JW_SD_OK;
    }

    _file.flush();
    _file.close();
    if (_operation == APPEND)
    {
        return JW_SD_OK;
    }

    // El tamaño confirma que la tarjeta recibió todo antes de reemplazar el archivo anterior.
    const String temporary = _path + ".tmp";
    _file = storage.open(temporary.c_str(), FILE_READ);
    const bool complete = _file && _file.size() == _size;
    _file.close();
    if (!complete || (storage.exists(_path.c_str()) && !storage.remove(_path.c_str())) ||
        !storage.rename(temporary.c_str(), _path.c_str()))
    {
        return JW_SD_ERR_OPERATION_FAILED;
    }
    return JW_SD_OK;
}

bool JWPLCFileJob::step(JW_SD &storage)
{
    JW_SDError error = JW_SD_OK;
    bool finished = false;

    if (_cancel)
    {
        error = JW_SD_ERR_OPERATION_FAILED;
    }
    else if (!storage.isReady() || !storage.isCardPresent() ||
             (_started && _generation != storage._mountGeneration))
    {
        error = JW_SD_ERR_NO_CARD;
    }
    else if (!_started)
    {
        _started = true;
        error = start(storage);
    }
    else if (_transferred < _size)
    {
        error = transfer();
    }
    else
    {
        error = finish(storage);
        finished = true;
    }

    if (!finished && error == JW_SD_OK)
    {
        return false;
    }
    if (error != JW_SD_OK && !storage.isCardPresent())
    {
        error = JW_SD_ERR_NO_CARD;
    }

    if (_fd >= 0)
    {
        ::close(_fd);
        _fd = -1;
    }
    _file.close();
    _file = JWPLCFile();
    if (error != JW_SD_OK && _operation == WRITE && storage.isReady())
    {
        storage.remove((_path + ".tmp").c_str());
    }
    free(_chunk);
    _chunk = nullptr;
    if (_operation != READ || error != JW_SD_OK)
    {
        releaseData();
    }
    _error = error;
    return true;
}
