// Sirve la página de recuperación en la PC con el protocolo real (rec_protocol + rec_http) y una placa simulada.
// Lo usa web-e2e.cjs; también sirve para verla a mano: rec_web_server <puerto> [pin=1234] [chip=9] [sd=0] [app=0|1|2]
// [ok=ms] (pulsa OK en la placa) [vuelve=1|2|3] (no arranca | arranca y pide
// la recuperación | el equipo no se reinicia) [corta=N] (descarta la respuesta N de /api)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <new>
#include <string>
#include <vector>

#include "../JWPLC_Recovery/rec_http.h"
#include "../JWPLC_Recovery/rec_page.h"

using namespace jwrec;

static uint32_t ms()
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

struct Ver
{
    uint16_t id, version;
    uint32_t fecha, size;
    uint8_t flags;
    std::string name;
};

struct Placa : Platform
{
    std::string pin;
    bool sd = true;
    uint8_t app = APP0_VALID;
    uint16_t current = 4;
    std::vector<Ver> v = {{4, 3, 1798540200, 612352, 1, "Caldera"},
                          {3, 2, 1798191000, 610304, 1, "Caldera"},
                          {2, 1, 1797950000, 598016, 1, "Bombeo <b>azotea</b>"},
                          {1, 1, 1797000000, 545280, 2, "Programa USB"}};
    std::vector<uint8_t> flash;
    uint32_t askAt = 0, okMs = 0, restartAt = 0;
    std::string meta;

    uint32_t millis() override { return ms(); }
    uint32_t app0Capacity() override { return 3670016; }
    uint8_t app0State() override { return app; }
    bool fwBegin(uint32_t) override { return flash.clear(), true; }
    bool fwWrite(const uint8_t *d, size_t n) override { return flash.insert(flash.end(), d, d + n), true; }
    bool fwEnd() override { return app = APP0_VALID, true; }
    void fwAbort() override {}
    bool bootApp0() override { return true; }
    void restartIn(uint32_t t) override { restartAt = ms() + t; }
    bool takePermit(uint32_t, uint32_t, const uint8_t *) override { return true; }
    void askConfirm(uint32_t, bool, uint16_t, uint32_t) override { askAt = ms(); }
    void endConfirm() override { askAt = 0; }
    bool histReady() override { return sd; }
    bool histBegin(const Upload &) override { return usleep(300000), true; }
    bool histWrite(uint8_t, const uint8_t *, size_t) override { return true; }
    bool histCommit(const Upload &u) override { return meta.assign((const char *)u.meta, u.metaSize), true; }
    void histAbort() override {}
    uint8_t histList(uint8_t from, uint8_t *out, size_t cap, size_t &len, uint8_t &total, uint8_t &count) override
    {
        len = count = 0;
        total = (uint8_t)v.size();
        // Dos por respuesta: la página tiene que pedir el resto.
        for (size_t k = from; k < v.size() && count < 2 && len + 60 < cap; k++, count++)
        {
            uint8_t *p = out + len;
            put16(p, v[k].id);
            put32(p + 2, v[k].fecha);
            put32(p + 6, v[k].size);
            put32(p + 10, 0);
            put16(p + 14, v[k].version);
            p[16] = (uint8_t)(v[k].flags | (v[k].id == current ? 4 : 0));
            p[17] = (uint8_t)v[k].name.size();
            memcpy(p + 18, v[k].name.data(), v[k].name.size());
            len += 18 + v[k].name.size();
        }
        return ST_OK;
    }
    uint8_t histRead(uint16_t, uint8_t, uint32_t, uint8_t *, size_t, size_t &, uint32_t &) override { return ST_NOT_FOUND; }
    uint8_t histCheck(uint16_t id) override { return id <= 4 ? ST_OK : ST_NOT_FOUND; }
    uint8_t histRestore(uint16_t id) override { return usleep(1500000), current = id, app = APP0_VALID, ST_OK; }
    uint8_t histDelete(uint16_t) override { return ST_OK; }
    void onChange() override {}
    bool pinRequired() override { return !pin.empty(); }
    bool checkPin(const char *p) override { return pin == p; }
};

int main(int argc, char **argv)
{
    Placa b;
    int chip = 9, cut = 0, api = 0;
    int back = 0, inicio = 1;
    for (int i = 2; i < argc; i++)
    {
        const std::string a = argv[i], k = a.substr(0, a.find('=')), x = a.substr(a.find('=') + 1);
        if (k == "pin") b.pin = x;
        if (k == "chip") chip = atoi(x.c_str());
        if (k == "sd") b.sd = x == "1";
        if (k == "app") b.app = (uint8_t)atoi(x.c_str());
        if (k == "ok") b.okMs = (uint32_t)atoi(x.c_str());
        if (k == "vuelve") back = atoi(x.c_str());
        if (k == "corta") cut = atoi(x.c_str());
    }
    if (b.app == APP0_EMPTY) b.current = 0;
    static Protocol p(b);
    const int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    a.sin_port = htons((uint16_t)atoi(argv[1]));
    if (bind(s, (sockaddr *)&a, sizeof(a)) != 0 || listen(s, 8) != 0) return 1;
    puts("listo");
    fflush(stdout);
    struct Conn { int fd; WebRequest r; };
    std::vector<Conn> c;
    uint32_t offUntil = 0;
    for (;;)
    {
        std::vector<pollfd> f{{s, POLLIN, 0}};
        for (auto &x : c) f.push_back({x.fd, POLLIN, 0});
        poll(f.data(), f.size(), 10);
        p.tick();
        if (b.askAt && b.okMs && ms() - b.askAt >= b.okMs) p.confirm(true);
        if (b.restartAt && (int32_t)(ms() - b.restartAt) >= 0)
        {
            printf("reinicio %zu %u %s\n", b.flash.size(), b.current, b.meta.c_str());
            fflush(stdout);
            if (!back) return 0; // arrancó el programa: aquí ya no responde nadie
            b.restartAt = 0;
            if (back == 1) b.app = APP0_ABORTED;
            if (back == 3) continue;
            inicio++;
            offUntil = ms() + 2500;
            p.~Protocol();
            new (&p) Protocol(b);
        }
        if (f[0].revents & POLLIN)
        {
            Conn n{accept(s, nullptr, nullptr), {}};
            n.r.begin(0x0A000001);
            if (offUntil && (int32_t)(ms() - offUntil) < 0) close(n.fd);
            else c.push_back(n);
        }
        for (size_t i = 0; i < c.size();)
        {
            uint8_t buf[512];
            const ssize_t n = recv(c[i].fd, buf, sizeof(buf), MSG_DONTWAIT);
            bool end = n == 0;
            if (n > 0 && c[i].r.feed(p, buf, (size_t)n))
            {
                end = true;
                const WebRequest &r = c[i].r;
                std::string body, type = "application/octet-stream";
                if (r.route() == WebRequest::ROUTE_PAGE) body.assign((const char *)REC_PAGE_GZ, sizeof(REC_PAGE_GZ)), type = "text/html; charset=utf-8";
                if (r.route() == WebRequest::ROUTE_API) body.assign((const char *)r.reply(), r.replyLen());
                if (r.route() == WebRequest::ROUTE_INFO)
                    type = "application/json", body = std::string("{\"recuperacion\":1,\"rst\":3,\"inicio\":") + std::to_string(inicio) + ",\"app\":" +
                           std::to_string(b.app) + ",\"placa\":\"JWPLC Basic v" + (chip == 9 ? "3" : "2") +
                           "\",\"chip\":" + std::to_string(chip) + ",\"max\":3670016,\"pin\":" + (b.pin.empty() ? "false}" : "true}");
                char h[256];
                const size_t hn = webHead(h, sizeof(h), r.status(), type.c_str(), body.size(), r.route() == WebRequest::ROUTE_PAGE);
                const std::string out = std::string(h, hn) + body;
                if (r.route() != WebRequest::ROUTE_API || ++api != cut)
                    (void)!send(c[i].fd, out.data(), out.size(), MSG_NOSIGNAL);
                shutdown(c[i].fd, SHUT_WR);
            }
            if (end) close(c[i].fd), c.erase(c.begin() + (long)i);
            else i++;
        }
    }
}
