#include "rec_history.h"

#include <Arduino.h>
#include <JWPLC_GlobalPeripherals.h>
#include <esp_image_format.h>
#include <Preferences.h>
#include <esp_ota_ops.h>
#include <string.h>

#include "rec_sha256.h"

namespace jwrec
{

namespace
{
constexpr uint32_t INFO_MAGIC = 0x4A574831; // "JWH1"
const char *const ROOT = "/JWPLC";
const char *const HIST = "/JWPLC/HIST";
const char *const TMP = "/JWPLC/HIST/tmp";
const char *const USB_NAME = "anterior (USB)";
constexpr size_t COPY_CHUNK = 4096;

JWPLCFile fwFile;
JWPLCFile projFile;
uint8_t copyBuf[COPY_CHUNK];

// Id de la versión que se escribió en app0 por última vez. Dos versiones pueden tener el mismo binario: el SHA de
// app0 solo no alcanza para saber cuál se restauró.
uint16_t loadCurrentId()
{
    Preferences nvs;
    if (!nvs.begin("jwrec", true))
        return 0;
    const uint16_t id = nvs.getUShort("cur", 0);
    nvs.end();
    return id;
}

void saveCurrentId(uint16_t id)
{
    Preferences nvs;
    if (!nvs.begin("jwrec", false))
        return;
    if (nvs.getUShort("cur", 0) != id)
        nvs.putUShort("cur", id);
    nvs.end();
}

// JWPLCFile::write/read devuelven 0 sin tocar nada si no consiguen el bus SPI (lo comparten la TFT y el W5500):
// se reintenta un rato antes de dar la SD por fallada.
constexpr uint8_t IO_TRIES = 40;

size_t ioWrite(JWPLCFile &f, const uint8_t *data, size_t len)
{
    size_t done = 0;
    for (uint8_t tries = 0; done < len && tries < IO_TRIES;)
    {
        const size_t w = f.write(data + done, len - done);
        if (w == 0)
        {
            tries++;
            delay(2);
        }
        done += w;
    }
    return done;
}

size_t ioRead(JWPLCFile &f, uint8_t *out, size_t len)
{
    size_t done = 0;
    for (uint8_t tries = 0; done < len && tries < IO_TRIES;)
    {
        const size_t r = f.read(out + done, len - done);
        if (r == 0)
        {
            tries++;
            delay(2);
        }
        done += r;
    }
    return done;
}

// Print sobre un JWPLCFile con los mismos reintentos, para meta.json.
class SdPrint : public Print
{
public:
    explicit SdPrint(JWPLCFile &f) : _f(f) {}
    size_t write(uint8_t c) override { return ioWrite(_f, &c, 1); }
    size_t write(const uint8_t *b, size_t n) override { return ioWrite(_f, b, n); }

private:
    JWPLCFile &_f;
};

void entryDir(char *out, size_t n, uint16_t id) { snprintf(out, n, "%s/%05u", HIST, (unsigned)id); }

const char *baseName(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

void removeDir(const char *dir)
{
    char names[8][24];
    uint8_t n = 0;
    {
        JWPLCFile d = JWPLC_SD.open(dir);
        if (!d)
            return;
        if (!d.isDirectory())
        {
            d.close();
            JWPLC_SD.remove(dir);
            return;
        }
        for (;;)
        {
            JWPLCFile f = d.openNextFile();
            if (!f)
                break;
            if (n < 8)
                strlcpy(names[n++], baseName(f.name()), sizeof(names[0]));
            f.close();
        }
        d.close();
    }
    char path[64];
    for (uint8_t i = 0; i < n; i++)
    {
        snprintf(path, sizeof(path), "%s/%s", dir, names[i]);
        JWPLC_SD.remove(path);
    }
    JWPLC_SD.rmdir(dir);
}

void hex(char *out, const uint8_t *d, size_t n)
{
    static const char H[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++)
    {
        out[i * 2] = H[d[i] >> 4];
        out[i * 2 + 1] = H[d[i] & 15];
    }
    out[n * 2] = 0;
}

// Valor de texto "clave":"..." de un JSON plano, sin escapes. false si no está.
bool jsonString(const uint8_t *json, size_t len, const char *key, char *out, size_t cap)
{
    char pat[32];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const size_t pl = strlen(pat);
    for (size_t i = 0; i + pl < len; i++)
    {
        if (memcmp(json + i, pat, pl) != 0)
            continue;
        size_t j = i + pl;
        while (j < len && (json[j] == ' ' || json[j] == ':'))
            j++;
        if (j >= len || json[j] != '"')
            return false;
        j++;
        size_t o = 0;
        while (j < len && json[j] != '"' && o + 1 < cap)
        {
            if (json[j] == '\\' && j + 1 < len)
                j++;
            out[o++] = (char)json[j++];
        }
        out[o] = 0;
        return o > 0;
    }
    return false;
}

uint32_t jsonNumber(const uint8_t *json, size_t len, const char *key)
{
    char pat[32];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const size_t pl = strlen(pat);
    for (size_t i = 0; i + pl < len; i++)
    {
        if (memcmp(json + i, pat, pl) != 0)
            continue;
        size_t j = i + pl;
        while (j < len && (json[j] == ' ' || json[j] == ':'))
            j++;
        uint32_t v = 0;
        while (j < len && json[j] >= '0' && json[j] <= '9')
            v = v * 10 + (uint32_t)(json[j++] - '0');
        return v;
    }
    return 0;
}

void printJsonString(Print &out, const char *s)
{
    out.print('"');
    for (; *s; s++)
    {
        if (*s == '"' || *s == '\\')
            out.print('\\');
        if ((uint8_t)*s < 0x20)
            continue;
        out.print(*s);
    }
    out.print('"');
}
} // namespace

bool app0ImageSha(const esp_partition_t *app0, uint32_t &len, uint8_t sha[32])
{
    if (app0 == nullptr)
        return false;
    esp_partition_pos_t pos = {app0->address, app0->size};
    esp_image_metadata_t md;
    if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &pos, &md) != ESP_OK)
        return false;
    len = md.image_len;
    Sha256 h;
    for (uint32_t off = 0; off < len; off += COPY_CHUNK)
    {
        const size_t n = len - off < COPY_CHUNK ? len - off : COPY_CHUNK;
        if (esp_partition_read(app0, off, copyBuf, n) != ESP_OK)
            return false;
        h.update(copyBuf, n);
    }
    h.finish(sha);
    return true;
}

// La recuperación no usa el RTC (factory mínima): la fecha es la de la PC que manda el editor en la subida.
uint32_t History::nowUnix() const
{
    return _pcUnix;
}

// Días desde 1970-01-01 a fecha civil (algoritmo de H. Hinnant, válido para todo uint32_t).
void civilFromUnix(uint32_t unix, CivilTime &out)
{
    const uint32_t days = unix / 86400U;
    const uint32_t secs = unix % 86400U;
    out.hour = (uint8_t)(secs / 3600U);
    out.minute = (uint8_t)(secs / 60U % 60U);
    out.second = (uint8_t)(secs % 60U);
    const uint32_t z = days + 719468U;
    const uint32_t era = z / 146097U;
    const uint32_t doe = z - era * 146097U;
    const uint32_t yoe = (doe - doe / 1460U + doe / 36524U - doe / 146096U) / 365U;
    const uint32_t doy = doe - (365U * yoe + yoe / 4U - yoe / 100U);
    const uint32_t mp = (5U * doy + 2U) / 153U;
    out.day = (uint8_t)(doy - (153U * mp + 2U) / 5U + 1U);
    out.month = (uint8_t)(mp < 10U ? mp + 3U : mp - 9U);
    out.year = (uint16_t)(yoe + era * 400U + (out.month <= 2U ? 1U : 0U));
}

int History::find(uint16_t id) const
{
    for (uint8_t i = 0; i < _count; i++)
        if (_index[i].id == id)
            return i;
    return -1;
}

int History::findSha(const uint8_t sha[32]) const
{
    for (int i = _count - 1; i >= 0; i--)
        if (memcmp(_index[i].fwSha, sha, 32) == 0)
            return i;
    return -1;
}

void History::sortIndex()
{
    for (uint8_t i = 1; i < _count; i++)
        for (uint8_t j = i; j > 0 && _index[j - 1].id > _index[j].id; j--)
        {
            const HistEntry t = _index[j];
            _index[j] = _index[j - 1];
            _index[j - 1] = t;
        }
}

const HistEntry *History::entry(uint8_t newestFirst) const
{
    return newestFirst < _count ? &_index[_count - 1 - newestFirst] : nullptr;
}

uint16_t History::nextVersion(const char *project) const
{
    uint16_t v = 0;
    for (uint8_t i = 0; i < _count; i++)
        if (strcmp(_index[i].project, project) == 0 && _index[i].version > v)
            v = _index[i].version;
    return (uint16_t)(v + 1);
}

bool History::load(uint16_t id, HistEntry &e)
{
    char path[48];
    entryDir(path, sizeof(path), id);
    strlcat(path, "/info.bin", sizeof(path));
    JWPLCFile f = JWPLC_SD.open(path, FILE_READ);
    if (!f)
        return false;
    const bool ok = ioRead(f, (uint8_t *)&e, sizeof(e)) == sizeof(e) && e.magic == INFO_MAGIC && e.id == id;
    f.close();
    e.project[HIST_NAME] = 0;
    return ok;
}

void History::begin()
{
    _ready = JWPLC_SD.isReady();
    _count = 0;
    _nextId = 1;
    _current = 0;
    if (!_ready)
        return;
    if (!JWPLC_SD.exists(ROOT))
        JWPLC_SD.mkdir(ROOT);
    if (!JWPLC_SD.exists(HIST) && !JWPLC_SD.mkdir(HIST))
    {
        _ready = false;
        return;
    }
    removeDir(TMP); // una subida cortada

    uint16_t ids[64];
    uint8_t n = 0;
    {
        JWPLCFile d = JWPLC_SD.open(HIST);
        for (;;)
        {
            JWPLCFile f = d.openNextFile();
            if (!f)
                break;
            const char *nm = baseName(f.name());
            if (f.isDirectory() && strlen(nm) == 5 && n < 64)
                ids[n++] = (uint16_t)atoi(nm);
            f.close();
        }
        d.close();
    }
    for (uint8_t i = 0; i < n; i++)
    {
        HistEntry e;
        if (ids[i] >= _nextId)
            _nextId = (uint16_t)(ids[i] + 1);
        if (_count < HIST_MAX + 2 && load(ids[i], e))
            _index[_count++] = e;
    }
    sortIndex();

    uint32_t len = 0;
    const esp_partition_t *app0 =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
    _app0ShaKnown = app0ImageSha(app0, len, _app0Sha);
    const uint16_t saved = loadCurrentId();
    for (uint8_t i = 0; _app0ShaKnown && i < _count; i++)
        if (memcmp(_index[i].fwSha, _app0Sha, 32) == 0 && (_current == 0 || _index[i].id == saved))
            _current = _index[i].id; // la guardada si coincide; si no, la más nueva con ese binario
    REC_LOGF("[REC] historial: %u versiones en la microSD, app0 = %u\r\n", _count, _current);
}

bool History::writeEntryFiles(const char *dir, const HistEntry &e, const Upload *up, uint32_t ip)
{
    char path[48];
    snprintf(path, sizeof(path), "%s/info.bin", dir);
    JWPLCFile info = JWPLC_SD.open(path, FILE_WRITE);
    if (!info)
        return false;
    const bool infoOk = ioWrite(info, (const uint8_t *)&e, sizeof(e)) == sizeof(e);
    info.close();
    if (!infoOk)
        return false;

    snprintf(path, sizeof(path), "%s/meta.json", dir);
    JWPLCFile mf = JWPLC_SD.open(path, FILE_WRITE);
    if (!mf)
        return false;
    SdPrint m(mf);
    char shaHex[65];
    char date[24] = "";
    if (e.unix != 0)
    {
        CivilTime dt;
        civilFromUnix(e.unix, dt);
        snprintf(date, sizeof(date), "%04u-%02u-%02uT%02u:%02u:%02u", dt.year, dt.month, dt.day, dt.hour, dt.minute,
                 dt.second);
    }
    m.printf("{\n  \"id\": %u,\n  \"version\": %u,\n  \"proyecto\": ", e.id, e.version);
    printJsonString(m, e.project);
    m.printf(",\n  \"fecha\": \"%s\",\n  \"fecha_unix\": %lu,\n", date, (unsigned long)e.unix);
    m.printf("  \"origen\": \"%s\",\n", (e.flags & HFLAG_OTA) ? "ota" : (e.flags & HFLAG_USB) ? "usb" : "red");
    if (ip != 0)
        m.printf("  \"ip\": \"%u.%u.%u.%u\",\n", (unsigned)(ip >> 24), (unsigned)(ip >> 16 & 0xFF),
                 (unsigned)(ip >> 8 & 0xFF), (unsigned)(ip & 0xFF));
    hex(shaHex, e.fwSha, 32);
    m.printf("  \"firmware\": {\"tam\": %lu, \"sha256\": \"%s\"},\n", (unsigned long)e.fwSize, shaHex);
    if (up != nullptr && up->projSize > 0)
    {
        hex(shaHex, up->projSha, 32);
        m.printf("  \"proyecto_zip\": {\"tam\": %lu, \"sha256\": \"%s\"},\n", (unsigned long)up->projSize, shaHex);
    }
    else
    {
        m.print("  \"proyecto_zip\": null,\n");
    }
    m.print("  \"editor\": ");
    if (up != nullptr && up->metaSize > 1 && up->meta[0] == '{')
        m.write(up->meta, up->metaSize);
    else
        m.print("null");
    m.print("\n}\n");
    mf.close();
    return true;
}

bool History::backupApp0(const esp_partition_t *app0, const char *name)
{
    uint32_t len = 0;
    if (!_app0ShaKnown)
        _app0ShaKnown = app0ImageSha(app0, len, _app0Sha);
    else
    {
        esp_partition_pos_t pos = {app0->address, app0->size};
        esp_image_metadata_t md;
        if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &pos, &md) == ESP_OK)
            len = md.image_len;
    }
    if (!_app0ShaKnown || len == 0)
        return false;
    if (findSha(_app0Sha) >= 0)
        return true; // ya está guardado

    HistEntry e = {};
    e.magic = INFO_MAGIC;
    e.id = _nextId++;
    const bool named = name != nullptr && name[0] != 0; // el programa dijo cómo se llama (OTA)
    strlcpy(e.project, named ? name : USB_NAME, sizeof(e.project));
    e.version = nextVersion(e.project);
    e.unix = nowUnix();
    e.fwSize = len;
    e.flags = (uint8_t)(HFLAG_USB | (named ? HFLAG_OTA : 0));
    memcpy(e.fwSha, _app0Sha, 32);

    char dir[32];
    char path[48];
    entryDir(dir, sizeof(dir), e.id);
    if (!JWPLC_SD.mkdir(dir))
        return false;
    snprintf(path, sizeof(path), "%s/firmware.bin", dir);
    JWPLCFile f = JWPLC_SD.open(path, FILE_WRITE);
    bool ok = (bool)f;
    for (uint32_t off = 0; ok && off < len; off += COPY_CHUNK)
    {
        const size_t n = len - off < COPY_CHUNK ? len - off : COPY_CHUNK;
        ok = esp_partition_read(app0, off, copyBuf, n) == ESP_OK && ioWrite(f, copyBuf, n) == n;
    }
    if (f)
        f.close();
    if (!ok || !writeEntryFiles(dir, e, nullptr, 0))
    {
        removeDir(dir);
        return false;
    }
    _index[_count++] = e;
    _current = e.id;
    saveCurrentId(_current);
    REC_LOGF("[REC] historial: programa anterior respaldado como %u\r\n", e.id);
    prune();
    return true;
}

bool History::begin(const Upload &up, const esp_partition_t *app0)
{
    if (!_ready)
        return false;
    abort();
    _pcUnix = jsonNumber(up.meta, up.metaSize, "fecha_pc_unix");
    backupApp0(app0); // si falla, la subida sigue igual
    removeDir(TMP);
    if (!JWPLC_SD.mkdir(TMP))
        return false;
    char path[48];
    snprintf(path, sizeof(path), "%s/firmware.bin", TMP);
    fwFile = JWPLC_SD.open(path, FILE_WRITE);
    _hasProject = up.projSize > 0;
    if (_hasProject)
    {
        snprintf(path, sizeof(path), "%s/proyecto.zip", TMP);
        projFile = JWPLC_SD.open(path, FILE_WRITE);
    }
    _open = (bool)fwFile && (!_hasProject || (bool)projFile);
    if (!_open)
        abort();
    return _open;
}

bool History::write(uint8_t stream, const uint8_t *data, size_t len)
{
    if (!_open)
        return false;
    JWPLCFile &f = stream == STREAM_FW ? fwFile : projFile;
    return ioWrite(f, data, len) == len;
}

bool History::commit(const Upload &up)
{
    if (!_open)
        return false;
    fwFile.close();
    if (_hasProject)
        projFile.close();
    _open = false;

    HistEntry e = {};
    e.magic = INFO_MAGIC;
    e.id = _nextId++;
    if (!jsonString(up.meta, up.metaSize, "proyecto", e.project, sizeof(e.project)))
        strlcpy(e.project, "sin nombre", sizeof(e.project));
    e.version = nextVersion(e.project);
    e.unix = nowUnix();
    if (e.unix == 0)
        e.unix = jsonNumber(up.meta, up.metaSize, "fecha_pc_unix");
    e.fwSize = up.fwSize;
    e.projSize = up.projSize;
    e.flags = _hasProject ? HFLAG_PROJECT : 0;
    memcpy(e.fwSha, up.fwSha, 32);

    char dir[32];
    entryDir(dir, sizeof(dir), e.id);
    if (!writeEntryFiles(TMP, e, &up, up.ip) || !JWPLC_SD.rename(TMP, dir))
    {
        removeDir(TMP);
        return false;
    }
    _index[_count++] = e;
    _current = e.id;
    saveCurrentId(_current);
    memcpy(_app0Sha, e.fwSha, 32);
    _app0ShaKnown = true;
    REC_LOGF("[REC] historial: %s v%u guardado como %u\r\n", e.project, e.version, e.id);
    prune();
    return true;
}

void History::abort()
{
    if (fwFile)
        fwFile.close();
    if (projFile)
        projFile.close();
    _open = false;
    if (_ready)
        removeDir(TMP);
}

void History::prune()
{
    while (_count > HIST_MAX)
    {
        uint8_t victim = 0;
        while (victim < _count && _index[victim].id == _current)
            victim++;
        if (victim >= _count)
            return;
        char dir[32];
        entryDir(dir, sizeof(dir), _index[victim].id);
        removeDir(dir);
        for (uint8_t i = victim; i + 1 < _count; i++)
            _index[i] = _index[i + 1];
        _count--;
    }
}

uint8_t History::list(uint8_t from, uint8_t *out, size_t cap, size_t &len, uint8_t &total, uint8_t &count)
{
    len = 0;
    count = 0;
    total = _count;
    for (uint8_t k = from; k < _count; k++)
    {
        const HistEntry &e = _index[_count - 1 - k];
        const size_t nameLen = strlen(e.project);
        const size_t need = 18 + nameLen;
        if (len + need > cap)
            break;
        uint8_t *p = out + len;
        put16(p, e.id);
        put32(p + 2, e.unix);
        put32(p + 6, e.fwSize);
        put32(p + 10, e.projSize);
        put16(p + 14, e.version);
        p[16] = (uint8_t)(e.flags | (e.id == _current ? HFLAG_CURRENT : 0));
        p[17] = (uint8_t)nameLen;
        memcpy(p + 18, e.project, nameLen);
        len += need;
        count++;
    }
    return ST_OK;
}

uint8_t History::read(uint16_t id, uint8_t stream, uint32_t offset, uint8_t *out, size_t want, size_t &got,
                      uint32_t &total)
{
    got = 0;
    total = 0;
    if (find(id) < 0)
        return ST_NOT_FOUND;
    char path[48];
    entryDir(path, sizeof(path), id);
    strlcat(path, stream == STREAM_META ? "/meta.json" : stream == STREAM_FW ? "/firmware.bin" : "/proyecto.zip",
            sizeof(path));
    JWPLCFile f = JWPLC_SD.open(path, FILE_READ);
    if (!f)
        return ST_NOT_FOUND;
    total = f.size();
    if (offset > total)
    {
        f.close();
        return ST_SIZE;
    }
    if (want > total - offset)
        want = total - offset;
    if (want > 0 && (!f.seek(offset) || ioRead(f, out, want) != want))
    {
        f.close();
        return ST_SD;
    }
    got = want;
    f.close();
    return ST_OK;
}

uint8_t History::check(uint16_t id)
{
    if (find(id) < 0)
        return ST_NOT_FOUND;
    char path[48];
    entryDir(path, sizeof(path), id);
    strlcat(path, "/firmware.bin", sizeof(path));
    return JWPLC_SD.exists(path) ? ST_OK : ST_NOT_FOUND;
}

uint8_t History::restore(uint16_t id, const esp_partition_t *app0)
{
    const int i = find(id);
    if (i < 0 || app0 == nullptr)
        return ST_NOT_FOUND;
    const HistEntry e = _index[i];
    char path[48];
    entryDir(path, sizeof(path), id);
    strlcat(path, "/firmware.bin", sizeof(path));
    JWPLCFile f = JWPLC_SD.open(path, FILE_READ);
    if (!f)
        return ST_NOT_FOUND;
    if (f.size() != e.fwSize || e.fwSize > app0->size)
    {
        f.close();
        return ST_SD;
    }
    esp_ota_handle_t h = 0;
    if (esp_ota_begin(app0, OTA_WITH_SEQUENTIAL_WRITES, &h) != ESP_OK)
    {
        f.close();
        return ST_FLASH;
    }
    Sha256 sha;
    uint8_t st = ST_OK;
    for (uint32_t off = 0; off < e.fwSize && st == ST_OK; off += COPY_CHUNK)
    {
        const size_t n = e.fwSize - off < COPY_CHUNK ? e.fwSize - off : COPY_CHUNK;
        if (ioRead(f, copyBuf, n) != n)
            st = ST_SD;
        else if (off == 0 && !imageIsForThisChip(copyBuf, n))
            st = ST_IMAGE;
        else if (esp_ota_write(h, copyBuf, n) != ESP_OK)
            st = ST_FLASH;
        else
            sha.update(copyBuf, n);
    }
    f.close();
    uint8_t digest[32];
    sha.finish(digest);
    if (st == ST_OK && memcmp(digest, e.fwSha, 32) != 0)
        st = ST_SHA;
    if (st != ST_OK)
    {
        esp_ota_abort(h);
        return st;
    }
    if (esp_ota_end(h) != ESP_OK)
        return ST_IMAGE;
    _current = id;
    saveCurrentId(_current);
    memcpy(_app0Sha, e.fwSha, 32);
    _app0ShaKnown = true;
    REC_LOGF("[REC] historial: versión %u restaurada en app0\r\n", id);
    return ST_OK;
}

uint8_t History::importOta(const jwota::Record &r, const esp_partition_t *app0, uint16_t &newId, uint16_t &prevId)
{
    if (!_ready || app0 == nullptr)
        return ST_SD;
    if (r.size == 0 || r.size > app0->size)
        return ST_SIZE;
    int i = findSha(r.sha);
    if (i < 0)
    {
        // El programa ya la verificó al descargarla, pero la microSD se pudo cambiar o dañar después.
        JWPLCFile f = JWPLC_SD.open(JWPLC_OTA_FILE, FILE_READ);
        if (!f)
            return ST_NOT_FOUND;
        uint8_t st = f.size() == r.size ? ST_OK : ST_SIZE;
        Sha256 sha;
        for (uint32_t off = 0; off < r.size && st == ST_OK; off += COPY_CHUNK)
        {
            const size_t n = r.size - off < COPY_CHUNK ? r.size - off : COPY_CHUNK;
            if (ioRead(f, copyBuf, n) != n)
                st = ST_SD;
            else if (off == 0 && !imageIsForThisChip(copyBuf, n))
                st = ST_IMAGE;
            else
                sha.update(copyBuf, n);
        }
        f.close();
        uint8_t digest[32];
        sha.finish(digest);
        if (st == ST_OK && memcmp(digest, r.sha, 32) != 0)
            st = ST_SHA;
        if (st != ST_OK)
            return st;
    }

    _pcUnix = 0; // la fecha de la copia de app0 no se conoce
    if (!backupApp0(app0, r.prevName))
        return ST_SD;
    if (_current == 0)
        return ST_SD;
    prevId = _current;

    i = findSha(r.sha); // el índice se movió con la copia
    if (i >= 0)
    {
        newId = _index[i].id; // ya estaba en la microSD (la misma versión, o un corte después de guardarla)
        JWPLC_SD.remove(JWPLC_OTA_FILE);
        return ST_OK;
    }
    HistEntry e = {};
    e.magic = INFO_MAGIC;
    e.id = _nextId++;
    e.version = 1;
    strlcpy(e.project, r.name, sizeof(e.project));
    e.unix = r.date;
    e.fwSize = r.size;
    e.flags = HFLAG_OTA;
    memcpy(e.fwSha, r.sha, 32);
    char dir[32];
    char path[48];
    entryDir(dir, sizeof(dir), e.id);
    removeDir(TMP);
    snprintf(path, sizeof(path), "%s/firmware.bin", TMP);
    if (!JWPLC_SD.mkdir(TMP) || !writeEntryFiles(TMP, e, nullptr, 0) || !JWPLC_SD.rename(JWPLC_OTA_FILE, path) ||
        !JWPLC_SD.rename(TMP, dir))
        return ST_SD;
    _index[_count++] = e;
    newId = e.id;
    prune(); // borra la más vieja; ni la actual ni esta, que es la más nueva
    return ST_OK;
}

uint8_t History::remove(uint16_t id, const esp_partition_t *)
{
    const int i = find(id);
    if (i < 0)
        return ST_NOT_FOUND;
    if (id == _current)
        return ST_BUSY; // la que está en app0 no se borra
    char dir[32];
    entryDir(dir, sizeof(dir), id);
    removeDir(dir);
    for (int k = i; k + 1 < _count; k++)
        _index[k] = _index[k + 1];
    _count--;
    return ST_OK;
}

} // namespace jwrec
