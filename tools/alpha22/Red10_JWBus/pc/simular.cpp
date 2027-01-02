// Simula en la PC el modo de órdenes de la red de 10 (red10_comun.h): 9 esclavos y un maestro en un mismo par, con bytes
// dañados, ecos, placas ausentes y reinicios. No simula el JW-Bus ni Modbus RTU: esos se miden en placa.
//   g++ -std=c++17 -O1 -Wall -I../Red10_Maestro simular.cpp -o /tmp/simular && /tmp/simular
#include "red10_comun.h"
#include <deque>
#include <random>
#include <vector>
using namespace red10;

static uint32_t ahora = 0;
static double ruido = 0;
static std::mt19937 azar(1);
struct Byte { double t; char c; int de; bool choque; };
static std::vector<Byte> cable;
static double libre[10];
static unsigned choques = 0;
struct Puerto
{
    int yo;
    void enviar(const char *s, size_t n)
    {
        double t = std::max<double>(ahora, libre[yo]);
        for (size_t i = 0; i < n; i++)
        {
            t += 10000.0 / BAUD_ORDENES;
            bool ch = false;
            for (auto &b : cable) if (b.de != yo && std::abs(b.t - t) < 0.08) { b.choque = ch = true; choques++; }
            cable.push_back({t, s[i], yo, ch});
        }
        libre[yo] = t;
    }
};
struct Placa
{
    Puerto p; char mac[13]; EsclavoOrdenes<Puerto> *o = nullptr;
    bool viva = true; uint32_t enciende = 0, finCaso = 0; bool enCaso = false; Orden orden{}; unsigned ultimo = 0; std::vector<unsigned> corridos;
};
static bool prueba(const char *titulo, double r, uint16_t vivas, uint32_t semilla, int pierdeCaso = -1)
{
    ahora = 0; ruido = r; azar.seed(semilla); cable.clear(); choques = 0;
    for (auto &l : libre) l = 0;
    std::vector<Placa> e(ESCLAVOS);
    for (int i = 0; i < ESCLAVOS; i++)
    {
        e[i].p.yo = i + 1; e[i].viva = vivas >> i & 1; snprintf(e[i].mac, 13, "44bd8de8ad%02x", i);
        e[i].enciende = azar() % 3000;
    }
    Puerto pm{0}; auto *m = new MaestroOrdenes<Puerto>(pm);
    bool mCaso = false, corriendo = false; uint32_t mFin = 0, mEspera = 0; unsigned id = 0; uint8_t caso = 0;
    uint16_t pres = 0, contados = 0xFFFF; int completas = 0; uint32_t rv = 0; double maxDesfase = 0; uint32_t t0caso = 0; unsigned mal = 0;
    std::uniform_real_distribution<double> u(0, 1);
    for (; ahora < 1500000; ahora++)
    {
        std::vector<Byte> llegan, quedan;
        for (auto &b : cable) (b.t <= ahora ? llegan : quedan).push_back(b);
        cable.swap(quedan);
        for (auto &b : llegan)
        {
            char c = b.choque || u(azar) < ruido ? (char)azar() : b.c;
            if (!mCaso) m->recibir(c); // incluye el eco propio
            for (auto &x : e) if (x.viva && x.o) x.o->recibir(c, ahora);
        }
        // mientras los demás siguen en el caso, el maestro o un esclavo en órdenes ve bytes sin sentido
        for (size_t i = 0; i < e.size(); i++)
        {
            auto &x = e[i];
            if (!x.viva) continue;
            if (x.enCaso) { if (ahora >= x.finCaso) { x.enCaso = false; x.ultimo = x.orden.id; x.enciende = ahora + 700 + azar() % 800; } continue; }
            if (!x.o)
            {
                if (ahora >= x.enciende) { x.o = new EsclavoOrdenes<Puerto>(x.p, SERIE[i], x.mac); x.o->ultimoCaso = x.ultimo; x.o->conteo = {id, id, 0, 0}; }
                continue;
            }
            if (azar() % 50 == 0) x.o->recibir((char)azar(), ahora);
            if (x.o->paso(ahora))
            {
                x.orden = x.o->orden; delete x.o; x.o = nullptr; x.enCaso = true; x.corridos.push_back(x.orden.id);
                x.finCaso = ahora + 700 + azar() % 800 + x.orden.seg * 1000 + MARGEN_ESCLAVO_MS;
                if (t0caso) maxDesfase = std::max(maxDesfase, std::abs((double)ahora - t0caso));
                if (equipoDe(x.orden.participan, i) == 0xFF && (x.orden.participan >> i & 1)) mal++;
            }
        }
        if (mCaso)
        {
            if (ahora < mFin) continue;
            mCaso = false; delete m; m = new MaestroOrdenes<Puerto>(pm); rv = 0; completas = 0; mEspera = ahora; contados = 0; caso++;
            if (caso >= NUM_CASOS) break;
            continue;
        }
        if (m->paso(ahora))
        {
            t0caso = ahora; mCaso = true; mFin = ahora + 1000 + ESPERA_ARRANQUE_MS + 60000 + 1000;
            continue;
        }
        if (m->ordenando) continue;
        if (!corriendo)
        {
            if (m->rondas != rv) { rv = m->rondas; completas = m->presentes == vivas ? completas + 1 : 0; }
            if (completas >= 5) { corriendo = true; pres = m->presentes; mEspera = ahora; }
            continue;
        }
        for (int i = 0; i < ESCLAVOS; i++) if (m->resp[i].serie && m->resp[i].caso == id) contados |= 1u << i;
        uint16_t pa = caso ? elegir(pres, CASOS[caso - 1].equipos) : 0;
        if ((m->rondas >= 2 && !(pres & ~m->presentes) && !(pa & ~contados)) || ahora - mEspera > 30000)
        {
            if (ahora - mEspera > 30000) mal += 100;
            id++; Orden o{id, CASOS[caso].proto, elegir(pres, CASOS[caso].equipos), 60, 0, CASOS[caso].baud};
            m->ordenar(o, ahora); t0caso = 0;
            if (caso == pierdeCaso) ruido = 0.2; else ruido = r;
        }
    }
    unsigned faltan = 0;
    for (int i = 0; i < ESCLAVOS; i++)
        if (e[i].viva)
            for (int c = 0; c < NUM_CASOS; c++)
                if (elegir(pres, CASOS[c].equipos) >> i & 1)
                {
                    bool esta = false;
                    for (auto x : e[i].corridos) esta |= x == (unsigned)c + 1;
                    faltan += !esta;
                }
    const bool ok = caso == NUM_CASOS && faltan == 0 && mal == 0;
    printf("%-44s %s | casos=%u min=%.1f faltas=%u avisos=%u choques=%u desfase_max=%.0f ms\n", titulo, ok ? "BIEN" : "MAL", caso,
           ahora / 60000.0, faltan, mal, choques, maxDesfase);
    return ok;
}
int main()
{
    bool ok = true;
    { // formato
        char l[MAX_LINEA]; Lector x; bool v = false;
        cerrar(l, sizeof l, "C,7,1,4000000,1ff,60,3900");
        for (char *c = l; *c; c++) v |= x.feed(*c);
        Orden o; ok &= v && leerOrden(x.b, o) && o.participan == 0x1ff && o.baud == 4000000 && o.faltanMs == 3900;
        ok &= equipoDe(0x1ff, 8) == 8 && equipoDe(elegir(0x1ff, 1), 8) == 0 && equipoDe(elegir(0x1ff, 4), 5) == 0 && equipoDe(elegir(0x1ff, 4), 4) == 0xFF;
        printf("formato y reparto: %s\n", ok ? "BIEN" : "MAL");
    }
    for (uint32_t s = 1; s <= 5; s++) ok &= prueba("9 placas, cable limpio", 0, 0x1ff, s);
    for (uint32_t s = 1; s <= 5; s++) ok &= prueba("9 placas, 1 de cada 500 bytes dañado", 0.002, 0x1ff, s);
    ok &= prueba("faltan 0004 y 0009", 0, 0x1ff & ~(1 << 2) & ~(1 << 6), 3);
    ok &= prueba("solo 0011", 0, 1 << 8, 4);
    printf(ok ? "TODO BIEN\n" : "HAY FALLAS\n");
    return ok ? 0 : 1;
}
