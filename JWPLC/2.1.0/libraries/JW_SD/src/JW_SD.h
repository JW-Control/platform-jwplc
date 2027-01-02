#ifndef JW_SD_H
#define JW_SD_H

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <memory>
#include <type_traits>
#include <vector>
#if defined(JWPLC_BASIC_V3)
#include <SD_MMC.h> // v3: microSD por SDMMC (A22)
#endif

class JW_SD;
struct JW_SDWriter; // archivo que se guarda por detrás (JW_SD.cpp)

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
    JW_SD_ERR_DATALOG_BUSY,
    JW_SD_ERR_FILE_BUSY,
    JW_SD_ERR_FILE_NO_MEMORY,
    JW_SD_ERR_NO_FAT,       // la tarjeta responde, pero no está en FAT32 (exFAT o sin formato)
    JW_SD_ERR_FORMAT_FAILED,
    JW_SD_ERR_UNSUPPORTED
};

// Falla de una microSD puesta. NO_RESPONSE a MOUNT: no montó en 4 intentos. FULL y WRITE: montó, pero no graba.
enum JW_SDFault : uint8_t
{
    JW_SD_FAULT_NONE = 0,
    JW_SD_FAULT_NO_RESPONSE,
    JW_SD_FAULT_READ,
    JW_SD_FAULT_EXFAT,
    JW_SD_FAULT_NTFS,
    JW_SD_FAULT_NO_FORMAT,
    JW_SD_FAULT_CORRUPT, // es FAT, pero con la estructura dañada
    JW_SD_FAULT_OTHER_FORMAT,
    JW_SD_FAULT_MOUNT, // ninguna de las anteriores
    JW_SD_FAULT_FULL,
    JW_SD_FAULT_WRITE
};

// =====================================================
// DataLog de alto nivel
// =====================================================

struct JW_SDDataLogConfig
{
    static constexpr size_t DEFAULT_BUFFER_SIZE = 4096;
    static constexpr size_t DEFAULT_COMMIT_THRESHOLD_BYTES = 512;
    static constexpr uint32_t DEFAULT_COMMIT_TIMEOUT_MS = 1000;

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
//
// En loop(), un archivo abierto con FILE_WRITE o FILE_APPEND se guarda por detrás: write(), print() y close()
// dejan los datos en RAM y la tarea de la microSD los graba. flush() espera a que estén en la tarjeta. Leer, y cualquier
// otra función del archivo, primero espera lo pendiente.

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
    friend class JW_SD;
    friend class JWPLCDataLog;

    File _file;
    JW_SD *_owner;
    std::shared_ptr<JW_SDWriter> _writer;

    size_t writeDirect(const uint8_t *buffer, size_t size);
    void settle(); // espera lo pendiente y sigue con el archivo nativo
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

    // Registro automático: se eligen las columnas una vez y start() guarda una línea por periodo, con fecha y hora.
    //
    //   registro.begin(JWPLC_SD, "/proceso.csv");
    //   registro.addColumn("Temp", temperatura);   // variable global
    //   registro.addPin("Bomba", Q0_0);
    //   registro.start(1000);
    //
    // La variable se lee en cada registro: tiene que ser global (no una local de setup()).
    template <typename T>
    bool addColumn(const char *name, T &variable, uint8_t decimals = 2)
    {
        typedef typename std::remove_cv<T>::type V;
        static_assert(!std::is_const<T>::value, "addColumn() necesita una variable, no una constante");
        static_assert(std::is_same<V, float>::value || ((std::is_integral<V>::value || std::is_enum<V>::value) && sizeof(V) <= 4),
                      "addColumn() acepta bool, enteros de hasta 32 bits y float (usa float en vez de double)");
        const char type = std::is_same<V, float>::value ? 'f'
                          : std::is_same<V, bool>::value ? 'b'
                          : std::is_unsigned<V>::value   ? 'u'
                                                         : 'i';
        return addSource(name, type, sizeof(V), const_cast<const V *>(&variable), 0, decimals);
    }

    // Estado de una entrada o salida (0 o 1).
    bool addPin(const char *name, uint16_t pin);

    bool start(uint32_t periodMs);
    void stop();
    bool isRunning() const;
    uint32_t lostRecords() const; // registros que no se guardaron: búfer lleno (sin tarjeta) o un periodo que no se alcanzó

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
    static constexpr size_t MAX_COLUMNS = 16;

    struct Column
    {
        String name;
        const void *source;
        uint16_t pin;
        char type; // 'b' bool, 'i' con signo, 'u' sin signo, 'f' float, 'p' pin
        uint8_t size;
        uint8_t decimals;
    };
    std::vector<Column> _columns;
    String _header;
    uint32_t _headerGeneration = 0;
    volatile uint32_t _periodMs = 0; // 0 = registro automático detenido
    uint32_t _nextMs = 0;
    int64_t _clockMs = 0; // hora del último registro, en ms
    volatile uint32_t _lostRecords = 0;

    bool addSource(const char *name, char type, uint8_t size, const void *source, uint16_t pin, uint8_t decimals);
    void sample(uint32_t now);
    static void sampleAll();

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
    uint16_t _part = 1; // 2 o más: el archivo llegó al límite de FAT32 y sigue en «nombre_2.csv», «nombre_3.csv»…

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
    bool fileFull();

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
// Leer o guardar un archivo completo sin detener loop()
// =====================================================
//
// read(), write() y append() solo dejan el pedido y vuelven enseguida; la tarea de la microSD lo hace por partes.
// done() avisa una vez cuando termina. write() y append() copian el contenido: se puede cambiar justo después.
// Cada objeto lleva un pedido a la vez; varios objetos se atienden en orden.

class JWPLCFileJob
{
public:
    JWPLCFileJob() = default;
    ~JWPLCFileJob();

    JWPLCFileJob(const JWPLCFileJob &) = delete;
    JWPLCFileJob &operator=(const JWPLCFileJob &) = delete;

    bool read(JW_SD &storage, const String &path);

    // Reemplaza el archivo: escribe en "<path>.tmp" y lo renombra al final. Un corte al escribir deja el anterior.
    bool write(JW_SD &storage, const String &path, const char *text);
    bool write(JW_SD &storage, const String &path, const String &text);
    bool write(JW_SD &storage, const String &path, const uint8_t *data, size_t size);

    // Igual que write(), pero sin copiar: para arreglos grandes, donde copiar detiene loop() unos milisegundos.
    // El arreglo no se toca ni se libera hasta que done() avise.
    bool writeFrom(JW_SD &storage, const String &path, const uint8_t *data, size_t size);

    bool append(JW_SD &storage, const String &path, const char *text);
    bool append(JW_SD &storage, const String &path, const String &text);
    bool append(JW_SD &storage, const String &path, const uint8_t *data, size_t size);

    bool busy() const;
    bool done();     // true una sola vez, cuando el pedido termina (bien o mal)
    bool ok() const; // el último pedido terminó bien
    JW_SDError error() const;
    const char *errorString() const;

    size_t size() const;        // bytes del archivo leído o del contenido por guardar
    size_t transferred() const; // avance, en bytes

    // Contenido leído. Vale hasta el siguiente pedido o clear().
    const char *text() const;
    uint8_t byteAt(size_t index) const;
    size_t copyTo(uint8_t *destination, size_t maxSize) const;
    void clear(); // libera la memoria del contenido

private:
    friend class JW_SD;

    enum Operation : uint8_t
    {
        READ,
        WRITE,
        APPEND
    };
    enum State : uint8_t
    {
        IDLE,
        BUSY,
        FINISHED
    };

    bool prepare(JW_SD &storage, Operation operation, const String &path);
    bool submitData(JW_SD &storage, Operation operation, const String &path, const uint8_t *data, size_t size, bool copy = true);
    void releaseData();
    bool fail(JW_SDError error);
    bool readable() const;

    // Los llama solo JW_SD::serviceFileJobs(). step() devuelve true cuando el pedido terminó.
    bool step(JW_SD &storage);
    JW_SDError start(JW_SD &storage);
    JW_SDError transfer();
    JW_SDError finish(JW_SD &storage);

    JW_SD *_storage = nullptr;
    JWPLCFileJob *_next = nullptr;
    JWPLCFile _file;
    String _path;
    uint8_t *_data = nullptr;
    uint8_t *_chunk = nullptr;
    size_t _chunkSize = 0;
    int _fd = -1;
    size_t _size = 0;
    size_t _transferred = 0;
    uint32_t _generation = 0;
    Operation _operation = READ;
    bool _ownsData = true;
    bool _started = false;
    bool _doneReported = true;
    volatile bool _cancel = false;
    volatile State _state = IDLE;
    volatile JW_SDError _error = JW_SD_OK;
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

    void configure(uint8_t csPin);
    void configure(uint8_t csPin, SPIClass *spi, uint32_t frequency);

    void setDetectPin(int8_t detectPin, bool activeLow = true, bool usePullup = false);
    void setBusLockCallbacks(
        LockCallback lockCallback,
        UnlockCallback unlockCallback,
        void *userData = nullptr,
        uint32_t timeoutMs = 100);

    void setOperationTimeout(uint32_t timeoutMs);
    uint32_t operationTimeout() const;

    bool begin();
    bool begin(uint8_t csPin);
    bool begin(uint8_t csPin, SPIClass *spi, uint32_t frequency);

    bool isReady() const;
    bool isCardPresent() const;

    bool needsFormat() const; // hay tarjeta y se lee, pero no tiene un FAT32 sano (v3): se formatea en CONFIG

    JW_SDFault fault() const; // JW_SD_FAULT_NONE: lista, sin tarjeta o todavía probando
    const char *faultText() const; // la misma falla en texto corto, como sale en la pantalla
    void retry(); // vuelve a probar una tarjeta que no montó, sin sacarla

    JW_SDError lastError() const;
    const char *lastErrorString() const;
    static const char *errorText(JW_SDError error);

    uint8_t cardType();
    uint64_t cardSize();

    bool exists(const char *path);
    bool mkdir(const char *path);
    bool rmdir(const char *path);
    bool remove(const char *path);
    bool rename(const char *pathFrom, const char *pathTo);

#if defined(ESP32)
    JWPLCFile open(const char *path, const char *mode = FILE_READ);
    File openNative(const char *path, const char *mode = FILE_READ);
#else
    JWPLCFile open(const char *path, uint8_t mode = FILE_READ);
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

    void serviceDataLogs();

    // Toma los registros automáticos que tocan. La llama el runtime; no espera a la tarjeta.
    void sampleDataLogs();

    uint8_t activeDataLogs() const;

    // Atiende una parte del pedido JWPLCFileJob en curso. serviceDataLogs() ya la llama.
    void serviceFileJobs();
    bool fileJobsPending() const;

    // Archivos que print(), write() y close() dejaron pendientes, y cuántos no se pudieron grabar desde el arranque.
    bool writesPending() const;
    bool dataLogsPending() const; // hay registros de un DataLog sin grabar
    uint32_t failedWrites() const;

    // Herramientas avanzadas de bloqueo manual.
    // Normalmente no son necesarias si se usa JWPLCFile.
    bool lock(uint32_t timeoutMs);
    void unlock();

    void setEnabled(bool enabled);
    bool isEnabled() const;

private:
    friend class JWPLCFile;
    friend class JWPLCDataLog;
    friend class JWPLCFileJob;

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
    static constexpr uint8_t MOUNT_ATTEMPTS = 4; // luego no se toca más la tarjeta hasta sacarla o pedir retry()
    static constexpr uint32_t WRITE_FAULT_HOLD_MS = 10000;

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

    friend struct JW_SDFormat; // interno: solo CONFIG, detrás del PIN
    bool startFormat();
    volatile bool _formatting = false;
    volatile bool _formatOk = false;
    uint8_t _mountAttempts = 0;
    volatile bool _retryRequested = false;
    volatile JW_SDFault _fault = JW_SD_FAULT_NONE;
    volatile uint32_t _writeFaultMs = 0;
    void newCard(); // la tarjeta puesta merece otros 4 intentos
    void noteWrite(int error, bool flushed); // errno tras grabar: tarjeta llena o que ya no graba
    static void formatTask(void *storage);
    void runFormat();

    void finishBeforeRestart(); // ESP.restart() y OTA: primero se graba lo pendiente

    JWPLCDataLog *_dataLogs[MAX_DATALOGS] =
        {nullptr};

    uint8_t _dataLogServiceCursor = 0;

    mutable void *_dataLogRegistryMutex =
        nullptr;

    // Cola de pedidos: se toca solo en secciones críticas cortas, así pedir nunca espera a la tarjeta.
    JWPLCFileJob *volatile _jobActive = nullptr;
    JWPLCFileJob *volatile _jobFirst = nullptr;

    static constexpr uint8_t MAX_WRITERS = 4; // el siguiente archivo abierto a la vez se guarda directo
    std::shared_ptr<JW_SDWriter> _writers[MAX_WRITERS];
    void *volatile _serviceTask = nullptr;
    volatile bool _servicing = false;
    volatile uint32_t _failedWrites = 0;
    uint32_t _writerOrder = 0;

    bool canWriteBehind() const;
    std::shared_ptr<JW_SDWriter> startWriter(const char *path, bool append);
    void serviceWriters();
    bool stepWriter(JW_SDWriter &writer);
    void waitWriters();
    JWPLCFile openDirect(const char *path, const char *mode);

    void stepFileJob();
    void enqueueFileJob(JWPLCFileJob &job);
    void cancelFileJob(JWPLCFileJob &job);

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
