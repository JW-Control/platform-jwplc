#include "rec_protocol.h"

#include <string.h>

namespace jwrec
{

namespace
{
constexpr size_t BEGIN_LEN = 1 + 4 + 1 + 4 + 32 + 4 + 32 + 2;
constexpr size_t STATUS_LEN = 15;

size_t reply(uint8_t *resp, uint8_t fc, uint8_t status)
{
    resp[0] = fc;
    resp[1] = status;
    return 2;
}

size_t replyNext(uint8_t *resp, uint8_t status, uint32_t next)
{
    resp[0] = FC_BLOCK;
    resp[1] = status;
    put32(resp + 2, next);
    return 6;
}
} // namespace

size_t Protocol::handle(const uint8_t *req, size_t len, uint32_t ip, uint8_t *resp, size_t cap, bool web)
{
    if (len < 1 || cap < STATUS_LEN)
        return 0;
    if (web && (req[0] == FC_BEGIN || req[0] == FC_BOOT_APP) && !authorized(ip))
        return reply(resp, req[0], ST_AUTH);
    switch (req[0])
    {
    case FC_BEGIN:
        return onBegin(req, len, ip, resp);
    case FC_BLOCK:
        return onBlock(req, len, ip, resp);
    case FC_END:
        return onEnd(ip, resp);
    case FC_STATUS:
        return onStatus(resp);
    case FC_CANCEL:
        return onCancel(ip, resp);
    case FC_AUTH:
        return onAuth(req, len, ip, resp);
    case FC_HIST_LIST:
    case FC_HIST_READ:
    case FC_HIST_RESTORE:
    case FC_HIST_DELETE:
        if (!authorized(ip))
            return reply(resp, req[0], ST_AUTH);
        break;
    default:
        break;
    }
    switch (req[0])
    {
    case FC_HIST_LIST:
        return onHistList(req, len, resp, cap);
    case FC_HIST_READ:
        return onHistRead(req, len, resp, cap);
    case FC_HIST_RESTORE:
        return onHistRestore(req, len, ip, resp);
    case FC_HIST_DELETE:
        return onHistDelete(req, len, resp);
    case FC_BOOT_APP:
        return onBootApp(resp);
    default:
        resp[0] = (uint8_t)(req[0] | 0x80);
        resp[1] = 0x01; // excepción Modbus: función ilegal
        return 2;
    }
}

bool Protocol::busy() const
{
    return _phase != PH_IDLE && _phase != PH_ERROR;
}

bool Protocol::sessionOwner(uint32_t ip) const
{
    return busy() && _up.ip == ip;
}

void Protocol::setPhase(Phase ph)
{
    _phase = ph;
    _p.onChange();
}

void Protocol::reset()
{
    if (_fwOpen)
        _p.fwAbort();
    if (_hist)
        _p.histAbort();
    _fwOpen = false;
    _hist = false;
    _pending = PEND_NONE;
    _reason = ST_OK;
    _next[0] = _next[1] = _next[2] = 0;
    _up = Upload();
    setPhase(PH_IDLE);
}

void Protocol::fail(uint8_t reason)
{
    if (_fwOpen)
        _p.fwAbort();
    if (_hist)
        _p.histAbort();
    _fwOpen = false;
    _hist = false;
    _pending = PEND_NONE;
    _reason = reason;
    setPhase(PH_ERROR);
}

void Protocol::accept()
{
    _p.endConfirm();
    _lastMs = _p.millis();
    setPhase(_pending == PEND_RESTORE ? PH_RESTORING : PH_PREPARING);
}

size_t Protocol::onBegin(const uint8_t *req, size_t len, uint32_t ip, uint8_t *resp)
{
    if (len != BEGIN_LEN || memcmp(req + 1, "JWR1", 4) != 0)
        return reply(resp, FC_BEGIN, ST_FORMAT);
    if (busy() && !sessionOwner(ip))
        return reply(resp, FC_BEGIN, ST_BUSY);
    if (_phase == PH_DONE || _phase == PH_RESTORING || _phase == PH_PREPARING)
        return reply(resp, FC_BEGIN, ST_BUSY);

    Upload up;
    up.ip = ip;
    up.flags = req[5];
    up.fwSize = be32(req + 6);
    memcpy(up.fwSha, req + 10, 32);
    up.projSize = be32(req + 42);
    memcpy(up.projSha, req + 46, 32);
    up.metaSize = be16(req + 78);
    if (up.fwSize == 0 || up.fwSize > _p.app0Capacity() || up.metaSize > MAX_META)
        return reply(resp, FC_BEGIN, ST_SIZE);

    if (busy())
    {
        // El mismo editor vuelve a empezar: se descarta su sesión anterior.
        if (_phase == PH_WAIT_OK)
            _p.endConfirm();
        reset();
    }
    _up = up;
    _up.meta = _meta;
    _next[0] = _next[1] = _next[2] = 0;
    _fwSha.reset();
    _projSha.reset();
    _reason = ST_OK;
    _pending = PEND_UPLOAD;
    _lastMs = _p.millis();

    // Regla única para la web y el editor (Modbus TCP 502), del propietario el 29/12/2026: con PIN propio basta haberlo
    // dado desde esa IP; con el de fábrica, o sin darlo, se confirma con OK en la placa.
    if (_p.pinRequired() && authorized(ip))
    {
        accept();
        return reply(resp, FC_BEGIN, ST_OK);
    }
    _confirmMs = _p.millis();
    setPhase(PH_WAIT_OK);
    _p.askConfirm(ip, false, 0, up.fwSize);
    return reply(resp, FC_BEGIN, ST_NEED_OK);
}

size_t Protocol::onBlock(const uint8_t *req, size_t len, uint32_t ip, uint8_t *resp)
{
    if (len < 6)
        return replyNext(resp, ST_FORMAT, 0);
    const uint8_t stream = req[1];
    if (!sessionOwner(ip))
        return replyNext(resp, ST_NO_SESSION, 0);
    if (_phase != PH_RECEIVING)
        return replyNext(resp, _phase == PH_WAIT_OK ? ST_NEED_OK : ST_BUSY, 0);
    if (stream > STREAM_PROJECT)
        return replyNext(resp, ST_FORMAT, 0);

    const uint32_t offset = be32(req + 2);
    const uint8_t *data = req + 6;
    const size_t n = len - 6;
    const uint32_t size = stream == STREAM_META ? _up.metaSize : stream == STREAM_FW ? _up.fwSize : _up.projSize;
    if (n > MAX_BLOCK)
        return replyNext(resp, ST_FORMAT, _next[stream]);
    if (offset != _next[stream])
        return replyNext(resp, ST_OFFSET, _next[stream]);
    if (offset + n > size)
        return replyNext(resp, ST_SIZE, _next[stream]);

    _lastMs = _p.millis();
    if (stream == STREAM_META)
    {
        memcpy(_meta + offset, data, n);
    }
    else if (stream == STREAM_FW)
    {
        if (offset == 0 && !_p.fwAccepts(data, n))
        {
            fail(ST_IMAGE);
            return replyNext(resp, ST_IMAGE, _next[stream]);
        }
        if (!_p.fwWrite(data, n))
        {
            fail(ST_FLASH);
            return replyNext(resp, ST_FLASH, _next[stream]);
        }
        _fwSha.update(data, n);
    }
    else
    {
        _projSha.update(data, n);
    }
    if (_hist && stream != STREAM_META && !_p.histWrite(stream, data, n))
    {
        _p.histAbort(); // sin historial, la subida sigue
        _hist = false;
    }
    _next[stream] = offset + (uint32_t)n;
    _p.onChange();
    return replyNext(resp, ST_OK, _next[stream]);
}

size_t Protocol::onEnd(uint32_t ip, uint8_t *resp)
{
    if (!sessionOwner(ip) || _phase != PH_RECEIVING)
        return reply(resp, FC_END, ST_NO_SESSION);
    if (_next[STREAM_META] != _up.metaSize || _next[STREAM_FW] != _up.fwSize || _next[STREAM_PROJECT] != _up.projSize)
        return reply(resp, FC_END, ST_SIZE);

    setPhase(PH_VERIFYING);
    uint8_t sha[32];
    _fwSha.finish(sha);
    if (memcmp(sha, _up.fwSha, 32) != 0)
    {
        fail(ST_SHA);
        return reply(resp, FC_END, ST_SHA);
    }
    if (_up.projSize > 0)
    {
        _projSha.finish(sha);
        if (memcmp(sha, _up.projSha, 32) != 0)
        {
            fail(ST_SHA);
            return reply(resp, FC_END, ST_SHA);
        }
    }
    _fwOpen = false;
    if (!_p.fwEnd())
    {
        fail(ST_IMAGE);
        return reply(resp, FC_END, ST_IMAGE);
    }
    if (_hist)
    {
        _hist = false;
        if (!_p.histCommit(_up))
            _p.histAbort();
    }
    if (!_p.bootApp0())
    {
        fail(ST_FLASH);
        return reply(resp, FC_END, ST_FLASH);
    }
    _pending = PEND_NONE;
    setPhase(PH_DONE);
    _p.restartIn(RESTART_DELAY_MS);
    return reply(resp, FC_END, ST_OK);
}

// A21 C4: el historial por la red pide el PIN de la placa (si ya no es el de fábrica). El permiso queda para la IP
// que lo dio y caduca a los 5 min sin usar el historial; 5 PIN equivocados seguidos bloquean AUTH 1 min.
bool Protocol::authorized(uint32_t ip)
{
    if (!_p.pinRequired())
        return true;
    const uint32_t now = _p.millis();
    if (_authIp == 0 || ip != _authIp || now - _authMs >= AUTH_TTL_MS)
        return false;
    _authMs = now;
    return true;
}

size_t Protocol::onAuth(const uint8_t *req, size_t len, uint32_t ip, uint8_t *resp)
{
    // Petición: fc, n, n dígitos. Respuesta: fc, estado, segundos (2 bytes: permiso que queda o bloqueo).
    const uint32_t now = _p.millis();
    resp[0] = FC_AUTH;
    if (_authFails >= AUTH_MAX_FAILS)
    {
        const uint32_t elapsed = now - _authLockMs;
        if (elapsed < AUTH_LOCK_MS)
        {
            resp[1] = ST_LOCKED;
            put16(resp + 2, (uint16_t)((AUTH_LOCK_MS - elapsed + 999) / 1000));
            return 4;
        }
        _authFails = 0;
    }
    if (len < 2 || req[1] < 1 || req[1] > PIN_MAX || len != (size_t)(2 + req[1]))
    {
        resp[1] = ST_FORMAT;
        put16(resp + 2, 0);
        return 4;
    }
    char pin[PIN_MAX + 1];
    memcpy(pin, req + 2, req[1]);
    pin[req[1]] = '\0';
    if (!_p.pinRequired() || _p.checkPin(pin))
    {
        _authFails = 0;
        _authIp = ip;
        _authMs = now;
        resp[1] = ST_OK;
        put16(resp + 2, (uint16_t)(AUTH_TTL_MS / 1000));
        return 4;
    }
    if (++_authFails >= AUTH_MAX_FAILS)
        _authLockMs = now;
    if (ip == _authIp)
        _authIp = 0; // un PIN malo desde la IP con permiso lo retira
    resp[1] = _authFails >= AUTH_MAX_FAILS ? ST_LOCKED : ST_PIN;
    put16(resp + 2, _authFails >= AUTH_MAX_FAILS ? (uint16_t)(AUTH_LOCK_MS / 1000) : 0);
    return 4;
}

size_t Protocol::onStatus(uint8_t *resp)
{
    resp[0] = FC_STATUS;
    resp[1] = ST_OK;
    resp[2] = _phase;
    resp[3] = _reason;
    put32(resp + 4, _next[STREAM_FW]);
    put32(resp + 8, _up.fwSize);
    resp[12] = MODE_RECOVERY;
    resp[13] = _p.app0State();
    resp[14] = PROTO_VERSION;
    return STATUS_LEN;
}

size_t Protocol::onCancel(uint32_t ip, uint8_t *resp)
{
    if (!busy())
    {
        if (_phase == PH_ERROR)
            reset();
        return reply(resp, FC_CANCEL, ST_OK);
    }
    if (!sessionOwner(ip))
        return reply(resp, FC_CANCEL, ST_NO_SESSION);
    if (_phase != PH_WAIT_OK && _phase != PH_RECEIVING)
        return reply(resp, FC_CANCEL, ST_BUSY);
    if (_phase == PH_WAIT_OK)
        _p.endConfirm();
    reset();
    return reply(resp, FC_CANCEL, ST_OK);
}

size_t Protocol::onHistList(const uint8_t *req, size_t len, uint8_t *resp, size_t cap)
{
    if (len != 2)
        return reply(resp, FC_HIST_LIST, ST_FORMAT);
    if (_phase == PH_PREPARING || _phase == PH_RESTORING)
        return reply(resp, FC_HIST_LIST, ST_BUSY);
    if (!_p.histReady())
        return reply(resp, FC_HIST_LIST, ST_SD);
    size_t used = 0;
    uint8_t total = 0;
    uint8_t count = 0;
    const size_t room = (cap < MAX_PDU ? cap : MAX_PDU) - 4;
    const uint8_t st = _p.histList(req[1], resp + 4, room, used, total, count);
    resp[0] = FC_HIST_LIST;
    resp[1] = st;
    resp[2] = total;
    resp[3] = count;
    return st == ST_OK ? 4 + used : 4;
}

size_t Protocol::onHistRead(const uint8_t *req, size_t len, uint8_t *resp, size_t cap)
{
    if (len != 9)
        return reply(resp, FC_HIST_READ, ST_FORMAT);
    if (_phase == PH_PREPARING || _phase == PH_RESTORING)
        return reply(resp, FC_HIST_READ, ST_BUSY);
    if (!_p.histReady())
        return reply(resp, FC_HIST_READ, ST_SD);
    const uint16_t id = be16(req + 1);
    const uint8_t stream = req[3];
    const uint32_t offset = be32(req + 4);
    size_t want = req[8];
    const size_t room = (cap < MAX_PDU ? cap : MAX_PDU) - 6;
    if (want > room)
        want = room;
    if (want > MAX_BLOCK)
        want = MAX_BLOCK;
    if (stream > STREAM_PROJECT)
        return reply(resp, FC_HIST_READ, ST_FORMAT);
    size_t got = 0;
    uint32_t total = 0;
    const uint8_t st = _p.histRead(id, stream, offset, resp + 6, want, got, total);
    resp[0] = FC_HIST_READ;
    resp[1] = st;
    put32(resp + 2, total);
    return st == ST_OK ? 6 + got : 6;
}

size_t Protocol::onHistRestore(const uint8_t *req, size_t len, uint32_t ip, uint8_t *resp)
{
    if (len != 3)
        return reply(resp, FC_HIST_RESTORE, ST_FORMAT);
    if (busy())
        return reply(resp, FC_HIST_RESTORE, ST_BUSY);
    if (!_p.histReady())
        return reply(resp, FC_HIST_RESTORE, ST_SD);
    const uint16_t id = be16(req + 1);
    const uint8_t st = _p.histCheck(id);
    if (st != ST_OK)
        return reply(resp, FC_HIST_RESTORE, st);
    _up = Upload();
    _up.ip = ip;
    _restoreId = id;
    _reason = ST_OK;
    _pending = PEND_RESTORE;
    if (_p.pinRequired())
    {
        accept();
        return reply(resp, FC_HIST_RESTORE, ST_OK);
    }
    _confirmMs = _p.millis();
    setPhase(PH_WAIT_OK);
    _p.askConfirm(ip, true, id, 0);
    return reply(resp, FC_HIST_RESTORE, ST_NEED_OK);
}

size_t Protocol::onHistDelete(const uint8_t *req, size_t len, uint8_t *resp)
{
    if (len != 3)
        return reply(resp, FC_HIST_DELETE, ST_FORMAT);
    if (busy())
        return reply(resp, FC_HIST_DELETE, ST_BUSY);
    if (!_p.histReady())
        return reply(resp, FC_HIST_DELETE, ST_SD);
    return reply(resp, FC_HIST_DELETE, _p.histDelete(be16(req + 1)));
}

size_t Protocol::onBootApp(uint8_t *resp)
{
    if (busy())
        return reply(resp, FC_BOOT_APP, ST_BUSY);
    if (_p.app0State() == APP0_EMPTY)
        return reply(resp, FC_BOOT_APP, ST_IMAGE);
    if (!_p.bootApp0())
        return reply(resp, FC_BOOT_APP, ST_FLASH);
    setPhase(PH_DONE);
    _p.restartIn(RESTART_DELAY_MS);
    return reply(resp, FC_BOOT_APP, ST_OK);
}

uint8_t Protocol::restoreLocal(uint16_t id)
{
    if (busy())
        return ST_BUSY;
    if (!_p.histReady())
        return ST_SD;
    const uint8_t st = _p.histCheck(id);
    if (st != ST_OK)
        return st;
    _up = Upload();
    _restoreId = id;
    _reason = ST_OK;
    _pending = PEND_RESTORE;
    _lastMs = _p.millis();
    setPhase(PH_RESTORING);
    return ST_OK;
}

void Protocol::confirm(bool accepted)
{
    if (_phase != PH_WAIT_OK)
        return;
    if (accepted)
        accept();
    else
    {
        _p.endConfirm();
        fail(ST_REJECTED);
    }
}

void Protocol::tick()
{
    const uint32_t now = _p.millis();
    switch (_phase)
    {
    case PH_WAIT_OK:
        if (now - _confirmMs >= CONFIRM_TIMEOUT_MS)
        {
            _p.endConfirm();
            fail(ST_REJECTED);
        }
        break;
    case PH_PREPARING:
        _hist = (_up.flags & FLAG_HISTORY) != 0 && _p.histReady() && _p.histBegin(_up);
        if (!_p.fwBegin(_up.fwSize))
        {
            fail(ST_FLASH);
            break;
        }
        _fwOpen = true;
        _lastMs = _p.millis();
        setPhase(PH_RECEIVING);
        break;
    case PH_RECEIVING:
        if (now - _lastMs >= SESSION_TIMEOUT_MS)
            fail(ST_NO_SESSION);
        break;
    case PH_RESTORING:
    {
        const uint8_t st = _p.histRestore(_restoreId);
        if (st != ST_OK)
        {
            fail(st);
            break;
        }
        if (!_p.bootApp0())
        {
            fail(ST_FLASH);
            break;
        }
        _pending = PEND_NONE;
        setPhase(PH_DONE);
        _p.restartIn(RESTART_DELAY_MS);
        break;
    }
    default:
        break;
    }
}

} // namespace jwrec
