#ifndef JW_SD_H
#define JW_SD_H

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>

class JW_SD;

// =====================================================
// Resultado / error interno
// =====================================================

enum JW_SDError : uint8_t
{
    JW_SD_OK = 0,
    JW_SD_ERR_DISABLED,
    JW_SD_ERR_NO_CARD,
    JW_SD_ERR_LOCK_TIMEOUT,
    JW_SD_ERR_BEGIN_FAILED,
    JW_SD_ERR_NOT_READY,
    JW_SD_ERR_OPEN_FAILED,
    JW_SD_ERR_OPERATION_FAILED,
    JW_SD_ERR_DATALOG_INVALID_CONFIG,
    JW_SD_ERR_DATALOG_ALLOC_FAILED,
    JW_SD_ERR_DATALOG_NOT_ACTIVE,
    JW_SD_ERR_DATALOG_BUFFER_FULL,
    JW_SD_ERR_DATALOG_COMMIT_FAILED,
    JW_SD_ERR_DATALOG_NO_SLOT,
    JW_SD_ERR_DATALOG_BUSY
};

// =====================================================
// DataLog de alto nivel
// =====================================================

struct JW_SDDataLogConfig
{
    static constexpr size_t DEFAULT_BUFFER_SIZE = 4096;
    static constexpr size_t DEFAULT_COMMIT_THRESHOLD_BYTES = 512;
    static constexpr uint32_t DEFAULT_COMMIT_TIMEOUT_MS = 5000;

    size_t bufferSize;
    size_t commitThresholdBytes;
    uint32_t commitTimeoutMs;

    JW_SDDataLogConfig(
        size_t buffer = DEFAULT_BUFFER_SIZE,
        size_t threshold = DEFAULT_COMMIT_THRESHOLD_BYTES,
        uint32_t timeoutMs = DEFAULT_COMMIT_TIMEOUT_MS)
        : bufferSize(buffer),
          commitThresholdBytes(threshold),
          commitTimeoutMs(timeoutMs)
    {
    }
};

struct JW_SDDataLogStatus
{
    bool active;
    size_t capacityBytes;
    size_t pendingBytes;
    size_t freeBytes;
    size_t commitThresholdBytes;
    uint32_t commitTimeoutMs;
    uint32_t acceptedWrites;
    uint64_t acceptedBytes;
    uint64_t committedBytes;
    uint32_t commitCount;
    uint32_t failedCommits;
    JW_SDError lastError;
};

// =====================================================
// Wrapper de archivo protegido
// =====================================================
//
// JWPLCFile envuelve un File nativo y ejecuta lock/unlock del bus
// alrededor de operaciones comunes. Esto permite usar microSD en un
// bus SPI compartido con TFT, FRAM, Ethernet, etc.

class JWPLCFile : public Stream
{
public:
    JWPLCFile();
    JWPLCFile(File file, JW_SD *owner);

    explicit operator bool() const;

    // Print / Stream
    size_t write(uint8_t value) override;
    size_t write(const uint8_t *buffer, size_t size) override;
    int available() override;
    int read() override;

    // Lectura bulk protegida por el mismo lock SPI que read() byte a byte.
    size_t read(uint8_t *buffer, size_t size);

    int peek() override;
    void flush() override;

    using Print::write;

    // File-like helpers
    void close();
    bool seek(uint32_t pos);
    uint32_t position();
    uint32_t size();
    bool isDirectory();
    const char *name();

    JWPLCFile openNextFile();

#if defined(ESP32)
    JWPLCFile openNextFile(const char *mode);
#else
    JWPLCFile openNextFile(uint8_t mode);
#endif

    void rewindDirectory();

    // Acceso avanzado al File nativo.
    // Usar con cuidado: las operaciones posteriores no quedan protegidas
    // automaticamente por JW_SD.
    File &native();

private:
    File _file;
    JW_SD *_owner;

    bool lock();
    void unlock();
};

// =====================================================
// DataLog de alto nivel
// =====================================================
//
// Cada objeto JWPLCDataLog representa un archivo independiente.
// JW_SD sigue siendo responsable de la tarjeta, filesystem y SPI.
//
// El buffer se asigna solamente al ejecutar begin().
// Los objetos no son copiables porque poseen RAM dinamica y un
// handle persistente de archivo.

class JWPLCDataLog
{
public:
    JWPLCDataLog();
    ~JWPLCDataLog();

    JWPLCDataLog(
        const JWPLCDataLog &) = delete;

    JWPLCDataLog &operator=(
        const JWPLCDataLog &) = delete;

    bool begin(
        JW_SD &storage,
        const char *path);

    bool begin(
        JW_SD &storage,
        const char *path,
        size_t bufferSize,
        size_t commitThresholdBytes,
        uint32_t commitTimeoutMs);

    bool begin(
        JW_SD &storage,
        const char *path,
        const JW_SDDataLogConfig &config);

    size_t write(
        const uint8_t *data,
        size_t size);

    size_t write(
        const char *text);

    size_t writeLine(
        const char *text);

    // Servicio manual opcional. El runtime JWPLC ya atiende automáticamente
    // los DataLogs registrados mediante jwplcDataLogTickCallback().
    void service();

    bool commit();

    bool close(
        bool commitPending = true);

    bool isActive() const;

    const char *path() const;

    size_t bufferSize() const;
    size_t pendingBytes() const;
    size_t freeBytes() const;

    size_t commitThreshold() const;
    uint32_t commitTimeout() const;

    uint32_t acceptedWrites() const;
    uint64_t acceptedBytes() const;
    uint64_t committedBytes() const;

    uint32_t commitCount() const;
    uint32_t failedCommits() const;

    JW_SDError lastError() const;
    const char *lastErrorString() const;

    JW_SDDataLogStatus status() const;

private:
    friend class JW_SD;

    static constexpr size_t MAX_PATH = 96;

    JW_SD *_storage = nullptr;

    uint8_t *_buffer = nullptr;

    size_t _bufferSize = 0;
    size_t _head = 0;
    size_t _tail = 0;
    size_t _count = 0;

    size_t _commitThresholdBytes = 0;
    uint32_t _commitTimeoutMs = 0;
    uint32_t _pendingSinceMs = 0;

    bool _active = false;
    bool _closing = false;
    bool _commitInProgress = false;

    JWPLCFile _file;

    // Generacion del montaje con el que se abrio _file.
    // Si JW_SD remonta la tarjeta, este valor queda obsoleto
    // y el DataLog debe abrir un handle nuevo.
    uint32_t _fileGeneration = 0;

    char _path[MAX_PATH] = {0};

    uint32_t _acceptedWrites = 0;
    uint64_t _acceptedBytes = 0;
    uint64_t _committedBytes = 0;

    uint32_t _commitCount = 0;
    uint32_t _failedCommits = 0;

    JW_SDError _lastError = JW_SD_OK;

    // void* evita exponer tipos FreeRTOS en la API publica.
    mutable void *_stateMutex = nullptr;

    bool ensureStateMutex();

    void lockState() const;
    void unlockState() const;

    size_t freeBytesUnsafe() const;

    bool enqueueUnsafe(
        const uint8_t *data,
        size_t size);

    bool openFile();

    bool shouldCommitUnsafe(
        uint32_t now) const;

    bool commitInternal(
        bool allowClosing);

    void resetState(
        bool releaseBuffer);

    void setError(
        JW_SDError error);
};

// =====================================================
// Clase principal JW_SD
// =====================================================

class JW_SD
{
public:
    typedef bool (*LockCallback)(uint32_t timeoutMs, void *userData);
    typedef void (*UnlockCallback)(void *userData);

    JW_SD();
    JW_SD(uint8_t csPin);
    JW_SD(uint8_t csPin, SPIClass *spi, uint32_t frequency);

    /// Uso interno: pin CS, bus SPI y frecuencia de la tarjeta (el JWPLC Basic ya trae los correctos).
    void configure(uint8_t csPin);
    /// Uso interno: pin CS, bus SPI y frecuencia de la tarjeta (el JWPLC Basic ya trae los correctos).
    void configure(uint8_t csPin, SPIClass *spi, uint32_t frequency);

    /// Uso interno: pin que detecta si hay tarjeta.
    void setDetectPin(int8_t detectPin, bool activeLow = true, bool usePullup = false);
    /// Uso interno: el core comparte el bus SPI con la pantalla, Ethernet y FRAM.
    void setBusLockCallbacks(
        LockCallback lockCallback,
        UnlockCallback unlockCallback,
        void *userData = nullptr,
        uint32_t timeoutMs = 100);

    /// Tiempo máximo de espera del bus SPI por operación (ms).
    void setOperationTimeout(uint32_t timeoutMs);
    /// Tiempo máximo de espera del bus SPI por operación (ms).
    uint32_t operationTimeout() const;

    /// Monta la microSD. En el JWPLC Basic, JWPLC_SD la monta el core solo al insertarla.
    bool begin();
    /// Monta la microSD. En el JWPLC Basic, JWPLC_SD la monta el core solo al insertarla.
    bool begin(uint8_t csPin);
    /// Monta la microSD. En el JWPLC Basic, JWPLC_SD la monta el core solo al insertarla.
    bool begin(uint8_t csPin, SPIClass *spi, uint32_t frequency);

    /// true si la microSD está montada y lista.
    bool isReady() const;
    /// true si hay una microSD insertada.
    bool isCardPresent() const;

    /// Último error.
    JW_SDError lastError() const;
    /// Último error en texto.
    const char *lastErrorString() const;

    /// Tipo de tarjeta (SD, SDHC…).
    uint8_t cardType();
    /// Capacidad de la tarjeta en bytes.
    uint64_t cardSize();

    /// true si existe el archivo o la carpeta path (p. ej. "/datos.csv").
    bool exists(const char *path);
    /// Crea la carpeta path.
    bool mkdir(const char *path);
    /// Borra la carpeta path (vacía).
    bool rmdir(const char *path);
    /// Borra el archivo path.
    bool remove(const char *path);
    /// Renombra o mueve un archivo.
    bool rename(const char *pathFrom, const char *pathTo);

#if defined(ESP32)
    /// Abre un archivo: FILE_READ, FILE_WRITE o FILE_APPEND. Cerrarlo con .close() al terminar.
    JWPLCFile open(const char *path, const char *mode = FILE_READ);
    /// Avanzado: abre un File nativo de Arduino (sin el bloqueo del bus SPI).
    File openNative(const char *path, const char *mode = FILE_READ);
#else
    /// Abre un archivo: FILE_READ, FILE_WRITE o FILE_APPEND. Cerrarlo con .close() al terminar.
    JWPLCFile open(const char *path, uint8_t mode = FILE_READ);
    /// Avanzado: abre un File nativo de Arduino (sin el bloqueo del bus SPI).
    File openNative(const char *path, uint8_t mode = FILE_READ);
#endif

    // =================================================
    // Manager de DataLogs
    // =================================================
    //
    // Cada JWPLCDataLog se registra automaticamente.
    // Se atiende como maximo un DataLog por llamada,
    // mediante round-robin.
    static constexpr uint8_t MAX_DATALOGS = 4;

    /// Uso interno: el core atiende los registros de datos (JWPLCDataLog).
    void serviceDataLogs();

    /// Cantidad de registros de datos (JWPLCDataLog) activos.
    uint8_t activeDataLogs() const;

    // Herramientas avanzadas de bloqueo manual.
    // Normalmente no son necesarias si se usa JWPLCFile.

    /// Avanzado: toma el bus SPI a mano (con JWPLCFile no hace falta).
    bool lock(uint32_t timeoutMs);
    /// Avanzado: suelta el bus SPI tomado con lock().
    void unlock();

    /// Habilita o deshabilita el uso de la microSD.
    void setEnabled(bool enabled);
    /// true si la microSD está habilitada.
    bool isEnabled() const;

private:
    friend class JWPLCFile;
    friend class JWPLCDataLog;

    uint8_t _csPin;
    SPIClass *_spi;
    uint32_t _frequency;

    int8_t _detectPin;
    bool _detectActiveLow;
    bool _detectUsePullup;

    bool _enabled;
    bool _ready;
    bool _beginAttempted;

    // =================================================
    // Ciclo de vida fisico de la microSD
    // =================================================
    //
    // El primer flanco de ausencia invalida inmediatamente
    // la disponibilidad logica. El remount solo ocurre tras
    // una presencia estable durante CARD_DEBOUNCE_MS.
    static constexpr uint32_t CARD_DEBOUNCE_MS = 300;
    static constexpr uint32_t REMOUNT_RETRY_MS = 500;

    bool _cardStateInitialized;
    bool _cardRawPresent;
    bool _cardStablePresent;
    bool _cardRecoveryRequired;

    uint32_t _cardRawChangedMs;
    uint32_t _lastRemountAttemptMs;

    // Se incrementa despues de cada montaje exitoso.
    // Los DataLogs usan esta generacion para detectar
    // handles persistentes pertenecientes a un mount viejo.
    uint32_t _mountGeneration;

    LockCallback _lockCallback;
    UnlockCallback _unlockCallback;
    void *_lockUserData;
    uint32_t _callbackTimeoutMs;
    uint32_t _operationTimeoutMs;

    JW_SDError _lastError;

    JWPLCDataLog *_dataLogs[MAX_DATALOGS] =
        {nullptr};

    uint8_t _dataLogServiceCursor = 0;

    mutable void *_dataLogRegistryMutex =
        nullptr;

    bool ensureDataLogRegistryMutex();

    void lockDataLogRegistry() const;
    void unlockDataLogRegistry() const;

    bool registerDataLog(
        JWPLCDataLog *dataLog);

    void unregisterDataLog(
        JWPLCDataLog *dataLog);

    void setError(JW_SDError error);
    bool lockForOperation();
    void unlockForOperation();
    void configureDetectPinIfNeeded();

    bool mountCard(bool forceRemount);
    void unmountCard();
    void serviceCardLifecycle();
};

#endif // JW_SD_H
