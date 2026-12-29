// Pruebas de host del protocolo de JWPLC_Recovery (g++). Las corre tests/run-host-tests.cjs.
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "../JWPLC_Recovery/rec_http.h"
#include "../JWPLC_Recovery/rec_protocol.h"
#include "../JWPLC_Recovery/rec_sha256.h"

using namespace jwrec;

static int failures = 0;
static int checks = 0;
#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        checks++;                                                                                                      \
        if (!(cond))                                                                                                   \
        {                                                                                                              \
            failures++;                                                                                                \
            printf("  FALLA %s:%d  %s\n", __FILE__, __LINE__, #cond);                                                  \
        }                                                                                                              \
    } while (0)

struct Fake : Platform
{
    uint32_t now = 1000;
    uint32_t capacity = 0x380000; // app0 de jwplc_app_recovery_4mb
    uint8_t app0 = APP0_EMPTY;
    bool histOk = true;
    bool histWriteOk = true;
    bool flashOk = true;
    bool imageOk = true;
    bool chipOk = true;
    std::vector<uint8_t> flash, histFw, histProj;
    std::string committedMeta;
    int fwBegins = 0, fwAborts = 0, fwEnds = 0, boots = 0, restarts = 0, asks = 0, endAsks = 0;
    int histBegins = 0, histAborts = 0, histCommits = 0, restores = 0;
    uint16_t restoredId = 0;
    bool lastAskRestore = false;

    uint32_t millis() override { return now; }
    uint32_t app0Capacity() override { return capacity; }
    uint8_t app0State() override { return app0; }
    bool fwBegin(uint32_t) override
    {
        fwBegins++;
        flash.clear();
        return flashOk;
    }
    bool fwAccepts(const uint8_t *, size_t) override { return chipOk; }
    bool fwWrite(const uint8_t *d, size_t n) override
    {
        flash.insert(flash.end(), d, d + n);
        return flashOk;
    }
    bool fwEnd() override
    {
        fwEnds++;
        return imageOk;
    }
    void fwAbort() override { fwAborts++; }
    bool bootApp0() override
    {
        boots++;
        return true;
    }
    void restartIn(uint32_t) override { restarts++; }
    void askConfirm(uint32_t, bool restore, uint16_t, uint32_t) override
    {
        asks++;
        lastAskRestore = restore;
    }
    void endConfirm() override { endAsks++; }
    bool histReady() override { return histOk; }
    bool histBegin(const Upload &) override
    {
        histBegins++;
        histFw.clear();
        histProj.clear();
        return true;
    }
    bool histWrite(uint8_t s, const uint8_t *d, size_t n) override
    {
        auto &v = s == STREAM_FW ? histFw : histProj;
        v.insert(v.end(), d, d + n);
        return histWriteOk;
    }
    bool histCommit(const Upload &up) override
    {
        histCommits++;
        committedMeta.assign((const char *)up.meta, up.metaSize);
        return true;
    }
    void histAbort() override { histAborts++; }
    uint8_t histList(uint8_t, uint8_t *out, size_t, size_t &len, uint8_t &total, uint8_t &count) override
    {
        out[0] = 0xAB;
        len = 1;
        total = 3;
        count = 1;
        return ST_OK;
    }
    uint8_t histRead(uint16_t id, uint8_t, uint32_t, uint8_t *out, size_t want, size_t &got, uint32_t &total) override
    {
        if (id != 7)
            return ST_NOT_FOUND;
        memset(out, 0x5A, want);
        got = want;
        total = 1000;
        return ST_OK;
    }
    uint8_t histCheck(uint16_t id) override { return id == 7 ? ST_OK : ST_NOT_FOUND; }
    uint8_t histRestore(uint16_t id) override
    {
        restores++;
        restoredId = id;
        return ST_OK;
    }
    uint8_t histDelete(uint16_t id) override { return id == 7 ? ST_OK : ST_NOT_FOUND; }
    void onChange() override {}
    std::string pin; // vacío = PIN de fábrica (el historial no lo pide)
    bool pinRequired() override { return !pin.empty(); }
    bool checkPin(const char *p) override { return pin == p; }
};

static const uint32_t ED = 0xC0A80164; // 192.168.1.100
static const uint32_t OTHER = 0xC0A80165;

static std::string hex(const uint8_t *d, size_t n)
{
    std::string s;
    char b[3];
    for (size_t i = 0; i < n; i++)
    {
        snprintf(b, sizeof(b), "%02x", d[i]);
        s += b;
    }
    return s;
}

static std::vector<uint8_t> sha(const std::vector<uint8_t> &v)
{
    Sha256 h;
    h.update(v.data(), v.size());
    std::vector<uint8_t> out(32);
    h.finish(out.data());
    return out;
}

static std::vector<uint8_t> beginReq(uint8_t flags, const std::vector<uint8_t> &fw, const std::vector<uint8_t> &proj,
                                     uint16_t metaSize)
{
    std::vector<uint8_t> r(80);
    r[0] = FC_BEGIN;
    memcpy(&r[1], "JWR1", 4);
    r[5] = flags;
    put32(&r[6], (uint32_t)fw.size());
    auto s = sha(fw);
    memcpy(&r[10], s.data(), 32);
    put32(&r[42], (uint32_t)proj.size());
    s = sha(proj);
    memcpy(&r[46], s.data(), 32);
    put16(&r[78], metaSize);
    return r;
}

struct Io
{
    explicit Io(Protocol &proto) : p(proto) {}
    Protocol &p;
    uint8_t resp[260] = {};
    size_t n = 0;
    uint8_t send(const std::vector<uint8_t> &req, uint32_t ip = ED)
    {
        n = p.handle(req.data(), req.size(), ip, resp, sizeof(resp));
        return n >= 2 ? resp[1] : 0xFF;
    }
    uint8_t block(uint8_t stream, uint32_t off, const uint8_t *d, size_t len, uint32_t ip = ED)
    {
        std::vector<uint8_t> r(6 + len);
        r[0] = FC_BLOCK;
        r[1] = stream;
        put32(&r[2], off);
        memcpy(&r[6], d, len);
        return send(r, ip);
    }
    uint32_t next() const { return be32(resp + 2); }
    uint8_t sendStream(uint8_t stream, const std::vector<uint8_t> &v)
    {
        for (size_t off = 0; off < v.size(); off += MAX_BLOCK)
        {
            const size_t len = v.size() - off < MAX_BLOCK ? v.size() - off : MAX_BLOCK;
            const uint8_t st = block(stream, (uint32_t)off, v.data() + off, len);
            if (st != ST_OK)
                return st;
        }
        return ST_OK;
    }
};

static std::vector<uint8_t> bytes(size_t n, uint32_t seed)
{
    std::vector<uint8_t> v(n);
    for (size_t i = 0; i < n; i++)
    {
        seed = seed * 1103515245u + 12345u;
        v[i] = (uint8_t)(seed >> 16);
    }
    return v;
}

static void testSha()
{
    printf("SHA-256\n");
    Sha256 h;
    uint8_t out[32];
    h.finish(out);
    CHECK(hex(out, 32) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    h.update((const uint8_t *)"abc", 3);
    h.finish(out);
    CHECK(hex(out, 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const char *m = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    h.update((const uint8_t *)m, strlen(m));
    h.finish(out);
    CHECK(hex(out, 32) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    std::vector<uint8_t> a(1000000, 'a');
    for (size_t off = 0; off < a.size(); off += 777) // trozos desalineados
        h.update(a.data() + off, a.size() - off < 777 ? a.size() - off : 777);
    h.finish(out);
    CHECK(hex(out, 32) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

static void testHappyPath()
{
    printf("Subida completa con OK en la placa e historial\n");
    Fake f;
    Protocol p(f);
    Io io{p};
    const auto fw = bytes(50000, 1), proj = bytes(3000, 2);
    const std::string meta = "{\"proyecto\":\"Caldera\",\"comentario\":\"prueba\"}";

    CHECK(io.send({FC_STATUS}) == ST_OK);
    CHECK(io.n == 15 && io.resp[2] == PH_IDLE && io.resp[12] == MODE_RECOVERY && io.resp[14] == PROTO_VERSION);

    CHECK(io.send(beginReq(FLAG_HISTORY, fw, proj, (uint16_t)meta.size())) == ST_NEED_OK);
    CHECK(f.asks == 1 && !f.lastAskRestore && p.phase() == PH_WAIT_OK);
    CHECK(io.block(STREAM_FW, 0, fw.data(), 10) == ST_NEED_OK);
    CHECK(io.send(beginReq(0, fw, proj, 0), OTHER) == ST_BUSY);

    p.confirm(true);
    CHECK(p.phase() == PH_PREPARING && f.endAsks == 1);
    CHECK(io.block(STREAM_FW, 0, fw.data(), 10) == ST_BUSY);
    p.tick();
    CHECK(p.phase() == PH_RECEIVING && f.fwBegins == 1 && f.histBegins == 1 && p.historyActive());

    CHECK(io.sendStream(STREAM_META, std::vector<uint8_t>(meta.begin(), meta.end())) == ST_OK);
    CHECK(io.sendStream(STREAM_PROJECT, proj) == ST_OK);
    CHECK(io.sendStream(STREAM_FW, fw) == ST_OK);
    CHECK(p.fwDone() == fw.size() && p.fwTotal() == fw.size());

    CHECK(io.send({FC_END}, OTHER) == ST_NO_SESSION);
    CHECK(io.send({FC_END}) == ST_OK);
    CHECK(p.phase() == PH_DONE && f.fwEnds == 1 && f.boots == 1 && f.restarts == 1 && f.fwAborts == 0);
    CHECK(f.flash == fw && f.histFw == fw && f.histProj == proj);
    CHECK(f.histCommits == 1 && f.committedMeta == meta);
    CHECK(io.send(beginReq(0, fw, proj, 0)) == ST_BUSY); // reiniciando
}

static std::vector<uint8_t> auth(const char *pin)
{
    std::vector<uint8_t> r{FC_AUTH, (uint8_t)strlen(pin)};
    for (const char *c = pin; *c; c++)
        r.push_back((uint8_t)*c);
    return r;
}

static void testPermitAndOffsets()
{
    printf("Permiso del programa, offsets, reanudar y tamaños\n");
    Fake f;
    f.pin = "4321";
    Protocol p(f);
    Io io{p};
    const auto fw = bytes(1000, 3);
    // Editor (502). PIN propio sin darlo: OK en la placa. Dado desde esa IP: entra directo; desde otra, no.
    CHECK(io.send(beginReq(0, fw, {}, 0)) == ST_NEED_OK && f.asks == 1);
    CHECK(io.send({FC_CANCEL}) == ST_OK);
    CHECK(io.send(auth("4321")) == ST_OK);
    CHECK(io.send(beginReq(0, fw, {}, 0), OTHER) == ST_NEED_OK && f.asks == 2);
    CHECK(io.send({FC_CANCEL}, OTHER) == ST_OK);
    f.asks = 0;
    CHECK(io.send(beginReq(0, fw, {}, 0)) == ST_OK);
    CHECK(f.asks == 0 && p.phase() == PH_PREPARING);
    p.tick();
    CHECK(p.phase() == PH_RECEIVING && f.histBegins == 0 && !p.historyActive());
    CHECK(io.block(STREAM_FW, 0, fw.data(), 240) == ST_OK && io.next() == 240);
    CHECK(io.block(STREAM_FW, 0, fw.data(), 240) == ST_OFFSET && io.next() == 240); // repetido: pide 240
    CHECK(io.block(STREAM_FW, 480, fw.data(), 10) == ST_OFFSET && io.next() == 240);
    CHECK(io.block(STREAM_FW, 240, fw.data() + 240, 760) == ST_FORMAT); // más de 240
    CHECK(io.block(STREAM_META, 0, fw.data(), 1) == ST_SIZE);             // sin metadatos declarados
    CHECK(io.block(5, 0, fw.data(), 1) == ST_FORMAT);
    CHECK(io.send({FC_END}) == ST_SIZE); // falta firmware
    for (uint32_t off = 240; off < 1000; off += 240)
        CHECK(io.block(STREAM_FW, off, fw.data() + off, off + 240 > 1000 ? 1000 - off : 240) == ST_OK);
    CHECK(io.send({FC_END}) == ST_OK && f.flash == fw);

    Fake g;
    Protocol q(g);
    Io jo{q};
    g.capacity = 500;
    CHECK(jo.send(beginReq(0, fw, {}, 0)) == ST_SIZE);
    auto bad = beginReq(0, fw, {}, 0);
    bad[1] = 'X';
    CHECK(jo.send(bad) == ST_FORMAT);
    bad.pop_back();
    CHECK(jo.send(bad) == ST_FORMAT);
    CHECK(jo.send({0x10}) == 0x01 && jo.resp[0] == 0x90); // función ilegal
}

static void testFailures()
{
    printf("SHA-256 errónea, imagen inválida, cancelar, tiempos y ESC\n");
    {
        Fake f;
        Protocol p(f);
        Io io{p};
        auto fw = bytes(600, 4);
        CHECK(io.send(beginReq(0, fw, {}, 0)) == ST_NEED_OK);
        p.confirm(true);
        p.tick();
        fw[10] ^= 1; // llega otro contenido
        CHECK(io.sendStream(STREAM_FW, fw) == ST_OK);
        CHECK(io.send({FC_END}) == ST_SHA);
        CHECK(p.phase() == PH_ERROR && p.reason() == ST_SHA && f.fwAborts == 1 && f.boots == 0);
        CHECK(io.send({FC_STATUS}) == ST_OK && io.resp[2] == PH_ERROR && io.resp[3] == ST_SHA);
        CHECK(io.send({FC_CANCEL}) == ST_OK && p.phase() == PH_IDLE);
    }
    {
        Fake f;
        f.chipOk = false; // programa de otra placa: se rechaza en el primer bloque, sin escribir nada
        Protocol p(f);
        Io io{p};
        const auto fw = bytes(600, 5);
        io.send(beginReq(0, fw, {}, 0));
        p.confirm(true);
        p.tick();
        CHECK(io.block(STREAM_FW, 0, fw.data(), 240) == ST_IMAGE);
        CHECK(f.flash.empty() && f.boots == 0 && p.phase() == PH_ERROR && p.reason() == ST_IMAGE);
    }
    {
        Fake f;
        f.imageOk = false;
        Protocol p(f);
        Io io{p};
        const auto fw = bytes(600, 5);
        io.send(beginReq(0, fw, {}, 0));
        p.confirm(true);
        p.tick();
        io.sendStream(STREAM_FW, fw);
        CHECK(io.send({FC_END}) == ST_IMAGE && f.boots == 0 && p.phase() == PH_ERROR);
    }
    {
        Fake f;
        Protocol p(f);
        Io io{p};
        const auto fw = bytes(600, 6);
        io.send(beginReq(0, fw, {}, 0));
        p.confirm(true);
        p.tick();
        io.block(STREAM_FW, 0, fw.data(), 240);
        CHECK(io.send({FC_CANCEL}, OTHER) == ST_NO_SESSION);
        CHECK(io.send({FC_CANCEL}) == ST_OK && p.phase() == PH_IDLE && f.fwAborts == 1);
    }
    {
        Fake f;
        Protocol p(f);
        Io io{p};
        const auto fw = bytes(600, 7);
        io.send(beginReq(0, fw, {}, 0));
        f.now += CONFIRM_TIMEOUT_MS;
        p.tick();
        CHECK(p.phase() == PH_ERROR && p.reason() == ST_REJECTED && f.endAsks == 1);
        CHECK(io.send(beginReq(0, fw, {}, 0)) == ST_NEED_OK); // tras el error se puede reintentar
        p.confirm(false);                                     // ESC
        CHECK(p.phase() == PH_ERROR && p.reason() == ST_REJECTED);
    }
    {
        Fake f;
        Protocol p(f);
        Io io{p};
        const auto fw = bytes(600, 8);
        io.send(beginReq(0, fw, {}, 0));
        p.confirm(true);
        p.tick();
        io.block(STREAM_FW, 0, fw.data(), 240);
        f.now += SESSION_TIMEOUT_MS;
        p.tick();
        CHECK(p.phase() == PH_ERROR && p.reason() == ST_NO_SESSION && f.fwAborts == 1);
    }
    {
        Fake f;
        f.histWriteOk = false;
        Protocol p(f);
        Io io{p};
        const auto fw = bytes(600, 9);
        io.send(beginReq(FLAG_HISTORY, fw, {}, 0));
        p.confirm(true);
        p.tick();
        CHECK(io.sendStream(STREAM_FW, fw) == ST_OK && !p.historyActive() && f.histAborts == 1);
        CHECK(io.send({FC_END}) == ST_OK && f.histCommits == 0 && f.boots == 1); // la subida sigue sin historial
    }
    {
        Fake f;
        f.histOk = false; // sin microSD
        Protocol p(f);
        Io io{p};
        const auto fw = bytes(300, 10);
        io.send(beginReq(FLAG_HISTORY, fw, {}, 0));
        p.confirm(true);
        p.tick();
        CHECK(f.histBegins == 0 && p.phase() == PH_RECEIVING);
        CHECK(io.send({FC_HIST_LIST, 0}) == ST_SD);
    }
}

static void testHistoryAndBoot()
{
    printf("Historial: lista, lectura, restaurar, borrar; arrancar app0\n");
    Fake f;
    Protocol p(f);
    Io io{p};
    CHECK(io.send({FC_HIST_LIST, 0}) == ST_OK && io.n == 5 && io.resp[2] == 3 && io.resp[3] == 1 &&
          io.resp[4] == 0xAB);
    CHECK(io.send({FC_HIST_LIST}) == ST_FORMAT);
    CHECK(io.send({FC_HIST_READ, 0, 7, STREAM_PROJECT, 0, 0, 0, 0, 100}) == ST_OK && io.n == 106 &&
          be32(io.resp + 2) == 1000 && io.resp[6] == 0x5A);
    CHECK(io.send({FC_HIST_READ, 0, 7, STREAM_FW, 0, 0, 0, 0, 255}) == ST_OK && io.n == 6 + MAX_BLOCK);
    CHECK(io.send({FC_HIST_READ, 0, 9, STREAM_FW, 0, 0, 0, 0, 10}) == ST_NOT_FOUND);
    CHECK(io.send({FC_HIST_DELETE, 0, 9}) == ST_NOT_FOUND);
    CHECK(io.send({FC_HIST_DELETE, 0, 7}) == ST_OK);
    CHECK(io.send({FC_HIST_RESTORE, 0, 9}) == ST_NOT_FOUND);
    CHECK(io.send({FC_HIST_RESTORE, 0, 7}) == ST_NEED_OK && f.lastAskRestore && p.phase() == PH_WAIT_OK);
    CHECK(io.send({FC_HIST_DELETE, 0, 7}) == ST_BUSY);
    p.confirm(true);
    CHECK(p.phase() == PH_RESTORING);
    CHECK(io.send({FC_HIST_LIST, 0}) == ST_BUSY);
    p.tick();
    CHECK(f.restores == 1 && f.restoredId == 7 && f.boots == 1 && f.restarts == 1 && p.phase() == PH_DONE);

    Fake g;
    Protocol q(g);
    Io jo{q};
    CHECK(jo.send({FC_BOOT_APP}) == ST_IMAGE);
    g.app0 = APP0_ABORTED;
    CHECK(jo.send({FC_STATUS}) == ST_OK && jo.resp[13] == APP0_ABORTED);
    CHECK(jo.send({FC_BOOT_APP}) == ST_OK && g.boots == 1 && g.restarts == 1 && q.phase() == PH_DONE);

    Fake h;
    Protocol r(h);
    CHECK(r.restoreLocal(9) == ST_NOT_FOUND);
    CHECK(r.restoreLocal(7) == ST_OK && r.phase() == PH_RESTORING && h.asks == 0);
    r.tick();
    CHECK(h.restores == 1 && h.boots == 1 && r.phase() == PH_DONE);
}


static void testAuth()
{
    printf("PIN: HIST_* pide AUTH, permiso por IP, caducidad y bloqueo\n");
    Fake f;
    Protocol p(f);
    Io io{p};
    // PIN de fábrica: sin AUTH.
    CHECK(io.send({FC_HIST_LIST, 0}) == ST_OK);
    CHECK(io.send(auth("0000")) == ST_OK && io.n == 4);

    f.pin = "4321";
    Protocol q(f);
    Io jo{q};
    CHECK(jo.send({FC_HIST_LIST, 0}) == ST_AUTH && jo.resp[0] == FC_HIST_LIST);
    CHECK(jo.send({FC_HIST_READ, 0, 7, STREAM_FW, 0, 0, 0, 0, 10}) == ST_AUTH);
    CHECK(jo.send({FC_HIST_RESTORE, 0, 7}) == ST_AUTH && f.asks == 0);
    CHECK(jo.send({FC_HIST_DELETE, 0, 7}) == ST_AUTH);
    CHECK(jo.send({FC_STATUS}) == ST_OK); // estado y subida no piden PIN
    CHECK(jo.send({FC_AUTH}) == ST_FORMAT);
    CHECK(jo.send({FC_AUTH, 3, '1', '2'}) == ST_FORMAT);
    CHECK(jo.send({FC_AUTH, 7, '1', '2', '3', '4', '5', '6', '7'}) == ST_FORMAT);
    CHECK(jo.send(auth("1111")) == ST_PIN);
    CHECK(jo.send(auth("4321")) == ST_OK && be16(jo.resp + 2) == AUTH_TTL_MS / 1000);
    CHECK(jo.send({FC_HIST_LIST, 0}) == ST_OK);
    CHECK(jo.send({FC_HIST_LIST, 0}, OTHER) == ST_AUTH); // el permiso es de la IP que dio el PIN
    // Cada uso renueva el permiso; 5 min sin usarlo, caduca.
    f.now += AUTH_TTL_MS - 1000;
    CHECK(jo.send({FC_HIST_LIST, 0}) == ST_OK);
    f.now += AUTH_TTL_MS - 1000;
    CHECK(jo.send({FC_HIST_LIST, 0}) == ST_OK);
    f.now += AUTH_TTL_MS;
    CHECK(jo.send({FC_HIST_LIST, 0}) == ST_AUTH);
    // 5 PIN malos seguidos: bloqueo de 1 min, aun con el PIN bueno.
    for (int i = 0; i < AUTH_MAX_FAILS - 1; i++)
        CHECK(jo.send(auth("9999")) == ST_PIN);
    CHECK(jo.send(auth("9999")) == ST_LOCKED && be16(jo.resp + 2) == AUTH_LOCK_MS / 1000);
    CHECK(jo.send(auth("4321")) == ST_LOCKED);
    f.now += AUTH_LOCK_MS;
    CHECK(jo.send(auth("4321")) == ST_OK);
    CHECK(jo.send({FC_HIST_RESTORE, 0, 7}) == ST_OK && f.asks == 0); // PIN ya dado: sin OK en la placa
}

// --- página web (A22-7)
static std::string httpPost(const std::vector<std::vector<uint8_t>> &pdus, const char *headers)
{
    std::string body;
    for (const auto &p : pdus)
    {
        body += (char)(p.size() >> 8);
        body += (char)(p.size() & 0xFF);
        body.append((const char *)p.data(), p.size());
    }
    return std::string("POST /api HTTP/1.1\r\n") + headers + "Content-Length: " + std::to_string(body.size()) +
           "\r\n\r\n" + body;
}

static WebRequest web(Protocol &p, const std::string &text, size_t chunk = 7)
{
    WebRequest r;
    r.begin(ED);
    bool done = false;
    for (size_t o = 0; o < text.size() && !done; o += chunk)
        done = r.feed(p, (const uint8_t *)text.data() + o, text.size() - o < chunk ? text.size() - o : chunk);
    if (!done)
        CHECK(r.status() == 0);
    return r;
}

static void testWeb()
{
    printf("Página web: rutas, cabeceras, varias PDU por pedido y reglas de PIN\n");
    const char *H = "Host: 192.168.1.250\r\nX-JWPLC: 1\r\n";
    Fake f;
    Protocol p(f);
    const std::string host = "Host: 192.168.1.250:80\r\n\r\n";
    CHECK(web(p, "GET / HTTP/1.1\r\n" + host).route() == WebRequest::ROUTE_PAGE);
    CHECK(web(p, "GET /info?x=1 HTTP/1.1\r\n" + host, 1).route() == WebRequest::ROUTE_INFO);
    CHECK(web(p, "GET /otra HTTP/1.1\r\n" + host).status() == 404);
    CHECK(web(p, "PUT / HTTP/1.1\r\n" + host).status() == 405);
    CHECK(web(p, "GET / HTTP/1.1\r\nHost: malo.example\r\n\r\n").status() == 403); // DNS rebinding
    CHECK(web(p, "GET / HTTP/1.1\r\n\r\n").status() == 403);
    CHECK(web(p, "GET / HTTP/1.1\r\nCookie: " + std::string(9000, 'a')).status() == 431);
    CHECK(web(p, "GET / HTTP/1.1\r\nCookie: " + std::string(3000, 'a') + "\r\n" + host).status() == 200);
    CHECK(web(p, httpPost({{FC_STATUS}}, "Host: 192.168.1.250\r\n")).status() == 403); // otra página del navegador
    CHECK(web(p, std::string("POST /api HTTP/1.1\r\n") + H + "Content-Length: 99999999999\r\n\r\n").status() == 413);
    CHECK(web(p, std::string("POST /api HTTP/1.1\r\n") + H + "Content-Length: 4\r\n\r\n" + std::string("\0\5ab", 4)).status() == 400);
    CHECK(web(p, std::string("POST /api HTTP/1.1\r\n") + H + "Content-Length: 2\r\n\r\n" + std::string("\0\0", 2)).status() == 400);
    {
        const WebRequest r = web(p, httpPost({{FC_STATUS}}, "host: 10.0.0.5\r\nx-jwplc: 1\r\n"), 1);
        CHECK(r.status() == 200 && r.replyLen() == 15 && r.reply()[0] == FC_STATUS);
    }

    const auto fw = bytes(5000, 9);
    const auto blocks = [&](uint32_t from) {
        std::vector<std::vector<uint8_t>> v;
        for (uint32_t o = from; o < fw.size(); o += 240)
        {
            const size_t n = fw.size() - o < 240 ? fw.size() - o : 240;
            std::vector<uint8_t> b(6 + n);
            b[0] = FC_BLOCK;
            b[1] = STREAM_FW;
            put32(&b[2], o);
            memcpy(&b[6], &fw[o], n);
            v.push_back(b);
        }
        return v;
    };
    // PIN de fábrica: la web, igual que el editor, pide OK en la placa.
    CHECK(web(p, httpPost({beginReq(0, fw, {}, 0)}, H)).reply()[1] == ST_NEED_OK && f.asks == 1);
    p.confirm(true);
    p.tick();
    CHECK(web(p, httpPost(blocks(240), H)).reply()[1] == ST_OFFSET); // se detiene en la primera
    CHECK(p.fwDone() == 0);
    {
        const WebRequest r = web(p, httpPost(blocks(0), H), 512);
        CHECK(r.reply()[1] == ST_OK && be32(r.reply() + 2) == fw.size());
    }
    CHECK(web(p, httpPost({{FC_END}}, H)).reply()[1] == ST_OK && f.flash == fw);

    // PIN propio: todo pide el PIN y nada pide OK en la placa.
    Fake g;
    g.pin = "4321";
    Protocol q(g);
    CHECK(web(q, httpPost({beginReq(0, fw, {}, 0)}, H)).reply()[1] == ST_AUTH && q.phase() == PH_IDLE);
    CHECK(web(q, httpPost({{FC_BOOT_APP}}, H)).reply()[1] == ST_AUTH && g.boots == 0);
    CHECK(web(q, httpPost({{FC_HIST_RESTORE, 0, 7}}, H)).reply()[1] == ST_AUTH);
    CHECK(web(q, httpPost({auth("4321")}, H)).reply()[1] == ST_OK);
    CHECK(web(q, httpPost({{FC_HIST_RESTORE, 0, 7}}, H)).reply()[1] == ST_OK && g.asks == 0);
    CHECK(q.phase() == PH_RESTORING);
    q.tick();
    CHECK(q.phase() == PH_DONE && g.boots == 1);
    Protocol e(g);
    CHECK(web(e, httpPost({auth("4321")}, H)).reply()[1] == ST_OK);
    CHECK(web(e, httpPost({beginReq(0, fw, {}, 0)}, H)).reply()[1] == ST_OK && e.phase() == PH_PREPARING && g.asks == 0);
    Protocol m(g);
    Io io{m};
    CHECK(io.send(beginReq(0, fw, {}, 0)) == ST_NEED_OK && g.asks == 1); // editor sin dar el PIN: OK en la placa
    CHECK(io.n == 2);

    char head[256];
    const size_t n = webHead(head, sizeof(head), 200, "text/html; charset=utf-8", 12345, true);
    CHECK(n > 0 && strstr(head, "Content-Length: 12345\r\n") && strcmp(head + n - 4, "\r\n\r\n") == 0);
    CHECK(webHead(head, 40, 200, "a", 1, false) == 0);
}

int main()
{
    testSha();
    testHappyPath();
    testPermitAndOffsets();
    testFailures();
    testHistoryAndBoot();
    testAuth();
    testWeb();
    printf("\n%d/%d comprobaciones OK\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
