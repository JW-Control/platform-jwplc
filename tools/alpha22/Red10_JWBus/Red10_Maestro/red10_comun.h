// red10_comun.h - orden de las pruebas de la red de 10 JWPLC Basic v3 (JW Control, 02/01/2027).
//
// Un solo programa de esclavo para las 9 placas: entre caso y caso todas vuelven al modo de órdenes (texto a 115200 por el
// RS-485) y el maestro les dice el protocolo, la velocidad y quiénes participan. Cada caso empieza con un reinicio PROVOCADO
// por el programa, así cada controlador de la UART se abre una sola vez. El esclavo vuelve solo al modo de órdenes por tiempo.
//
// Sin Arduino aquí: la misma lógica se simula en la PC (pc/simular.cpp). Este archivo es igual en Maestro y Esclavo.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef RED10_CORRIDA
#define RED10_CORRIDA 2
#endif

namespace red10
{
static constexpr uint8_t ESCLAVOS = 9;
static constexpr uint16_t SERIE[ESCLAVOS] = {2, 3, 4, 6, 7, 8, 9, 10, 11}; // orden en el cable; 0011 es el último
static constexpr uint32_t BAUD_ORDENES = 115200;
static constexpr uint32_t ESPERA_ARRANQUE_MS = 4000;  // maestro: desde que arranca el caso hasta el primer ciclo
static constexpr uint32_t MARGEN_ESCLAVO_MS = 8000;   // esclavo: sigue en el caso este tiempo además de la duración

enum Proto : uint8_t { RTU = 0, JWB = 1 };
struct Caso
{
    uint8_t proto;
    uint32_t baud;
    uint8_t equipos; // máximo de esclavos que participan, desde el último hacia el maestro
    bool rapido = false;  // maestro con CRC por tabla y aviso de la UART cada 8 bytes (JWB_CRC_TABLA y JWB_RX_UMBRAL de 28/12)
    bool seguido = false; // sin el ritmo de 5 ms: un ciclo tras otro (el RTU siempre va así)
    bool fantasma = false; // suma un equipo que no existe: el módulo 10 falta todo el caso
};
static constexpr Caso CASOS[] = {
#if RED10_CORRIDA == 1 // cable de 5 m entre maestro y primer esclavo (02/01, 11:22)
    {RTU, 500000, 9}, {JWB, 500000, 9}, {JWB, 4000000, 9}, {JWB, 5000000, 9},
    {JWB, 2000000, 9}, {JWB, 4000000, 4}, {JWB, 4000000, 1}, {RTU, 500000, 1}};
#else // velocidad máxima, maestro rápido, techo sin pausa y una placa ausente
    {RTU, 500000, 9}, {JWB, 500000, 9}, {JWB, 4000000, 9}, {JWB, 5000000, 9},
    {JWB, 4000000, 9, true}, {JWB, 5000000, 9, true}, {JWB, 5000000, 9, true, true}, {JWB, 500000, 9, true, true},
    {JWB, 500000, 9, false, false, true}, {JWB, 5000000, 9, true, false, true}};
#endif
static constexpr uint16_t TODOS = (1u << ESCLAVOS) - 1, FANTASMA = 1u << ESCLAVOS;
static constexpr uint8_t NUM_CASOS = sizeof(CASOS) / sizeof(CASOS[0]);

static inline int posicion(uint16_t serie)
{
    for (uint8_t i = 0; i < ESCLAVOS; i++)
        if (SERIE[i] == serie) return i;
    return -1;
}
static inline uint8_t contar(uint16_t m)
{
    uint8_t n = 0;
    for (; m; m &= m - 1) n++;
    return n;
}
// Los 'maximo' esclavos presentes más lejanos del maestro.
static inline uint16_t elegir(uint16_t presentes, uint8_t maximo)
{
    uint16_t r = 0;
    for (int i = ESCLAVOS - 1; i >= 0 && contar(r) < maximo; i--)
        if (presentes & (1u << i)) r |= 1u << i;
    return r;
}
// Número de equipo del caso (0..n-1) del esclavo en 'pos'; 0xFF si no participa.
static inline uint8_t equipoDe(uint16_t participan, int pos)
{
    if (pos < 0 || !(participan & (1u << pos))) return 0xFF;
    return contar(participan & ((1u << pos) - 1));
}

static inline uint16_t crc16(const void *d, size_t n)
{
    const uint8_t *p = (const uint8_t *)d;
    uint16_t c = 0xFFFF;
    while (n--)
    {
        c ^= *p++;
        for (int b = 0; b < 8; b++) c = (c & 1) ? (uint16_t)((c >> 1) ^ 0xA001) : (uint16_t)(c >> 1);
    }
    return c;
}

// --------------------------- líneas «$contenido*CRC\n» ---------------------------
static constexpr size_t MAX_LINEA = 120;
static inline size_t cerrar(char *out, size_t cap, const char *cuerpo)
{
    return (size_t)snprintf(out, cap, "$%s*%04X\n", cuerpo, crc16(cuerpo, strlen(cuerpo)));
}
struct Lector
{
    char b[MAX_LINEA];
    size_t n = 0;
    bool dentro = false;
    bool feed(char c) // true: línea válida en b, sin el CRC
    {
        if (c == '$') { dentro = true; n = 0; return false; }
        if (!dentro) return false;
        if (c != '\n')
        {
            if (n + 1 >= sizeof(b)) dentro = false;
            else b[n++] = c;
            return false;
        }
        dentro = false;
        b[n] = 0;
        if (n < 6 || b[n - 5] != '*') return false;
        const uint16_t crc = (uint16_t)strtoul(&b[n - 4], nullptr, 16);
        n -= 5;
        b[n] = 0;
        return crc == crc16(b, n);
    }
};

// Contadores de un esclavo al terminar un caso.
struct Conteo
{
    uint32_t rx, tx, crc, desborde;
};
struct Respuesta
{
    unsigned serie, caso, programado, reinicio;
    char mac[13];
    Conteo c;
};
static inline bool leerRespuesta(const char *l, Respuesta &r)
{
    unsigned long a, b, c, d;
    const int k = sscanf(l, "R,%u,%12[0-9a-f],%u,%u,%u,%lu,%lu,%lu,%lu", &r.serie, r.mac, &r.caso, &r.programado, &r.reinicio,
                         &a, &b, &c, &d);
    r.c = {(uint32_t)a, (uint32_t)b, (uint32_t)c, (uint32_t)d};
    return k == 9;
}

// Orden de caso: «C,id,proto,baud,participan(hex),segundos,faltan_ms»
struct Orden
{
    unsigned id, proto, participan, seg, faltanMs;
    unsigned long baud;
};
static inline bool leerOrden(const char *l, Orden &o)
{
    return sscanf(l, "C,%u,%u,%lu,%x,%u,%u", &o.id, &o.proto, &o.baud, &o.participan, &o.seg, &o.faltanMs) == 6 &&
           o.proto <= 1 && o.baud >= 9600 && o.baud <= 5000000 && o.seg >= 1 && o.seg <= 600 && o.faltanMs <= 10000;
}

// --------------------------- esclavo en modo de órdenes ---------------------------
// Puerto: enviar(const char*, size_t). El sketch llama recibir(c, ms) con cada byte y paso(ms) en cada vuelta.
template <class Puerto> struct EsclavoOrdenes
{
    Puerto &p;
    uint16_t serie;
    const char *mac;
    unsigned ultimoCaso = 0, reinicio = 0;
    Conteo conteo = {0, 0, 0, 0};
    Lector lector;
    Orden orden = {};
    bool programado = false, debeResponder = false;
    uint32_t responderMs = 0, inicioMs = 0;
    uint32_t consultas = 0;
    EsclavoOrdenes(Puerto &puerto, uint16_t s, const char *m) : p(puerto), serie(s), mac(m) {}

    void recibir(char c, uint32_t ms)
    {
        if (!lector.feed(c)) return;
        unsigned s;
        if (sscanf(lector.b, "Q,%u", &s) == 1)
        {
            if (s != serie) return;
            consultas++;
            debeResponder = true;
            responderMs = ms;
            return;
        }
        Orden o;
        if (leerOrden(lector.b, o))
        {
            orden = o;
            programado = true;
            inicioMs = ms + o.faltanMs;
        }
    }
    bool paso(uint32_t ms) // true: reiniciar ahora para entrar al caso
    {
        if (debeResponder && (uint32_t)(ms - responderMs) >= 2)
        {
            debeResponder = false;
            char cuerpo[MAX_LINEA], l[MAX_LINEA];
            snprintf(cuerpo, sizeof(cuerpo), "R,%u,%s,%u,%u,%u,%lu,%lu,%lu,%lu", serie, mac, ultimoCaso, programado ? orden.id : 0,
                     reinicio, (unsigned long)conteo.rx, (unsigned long)conteo.tx, (unsigned long)conteo.crc,
                     (unsigned long)conteo.desborde);
            p.enviar(l, cerrar(l, sizeof(l), cuerpo));
        }
        return programado && (int32_t)(ms - inicioMs) >= 0;
    }
};

// --------------------------- maestro en modo de órdenes ---------------------------
// Consulta a los 9 en ronda; cuando están los que hacen falta, da la orden, comprueba que la tienen y avisa.
template <class Puerto> struct MaestroOrdenes
{
    Puerto &p;
    static constexpr uint32_t ESPERA_R_MS = 40, AVISO_MS = 4000, REPETIR_MS = 150;
    Lector lector;
    uint16_t presentes = 0;            // respondieron en la última ronda
    Respuesta resp[ESCLAVOS] = {};     // última respuesta de cada uno
    uint16_t conOrden = 0;
    uint8_t turno = 0;
    uint16_t rondaVistos = 0;
    uint32_t rondas = 0, tConsulta = 0, tInicio = 0, tOrden = 0;
    bool esperando = false, ordenando = false;
    Orden orden = {};
    explicit MaestroOrdenes(Puerto &puerto) : p(puerto) {}

    void mandar(const char *cuerpo)
    {
        char l[MAX_LINEA];
        p.enviar(l, cerrar(l, sizeof(l), cuerpo));
    }
    void recibir(char c)
    {
        if (!lector.feed(c)) return;
        Respuesta r;
        if (!leerRespuesta(lector.b, r)) return;
        const int i = posicion((uint16_t)r.serie);
        if (i < 0) return;
        resp[i] = r;
        rondaVistos |= 1u << i;
        presentes |= 1u << i;
        if (ordenando && r.programado == orden.id) conOrden |= 1u << i;
        if (esperando && i == turno) { esperando = false; turno++; }
    }
    void ordenar(const Orden &o, uint32_t ms)
    {
        orden = o;
        ordenando = true;
        conOrden = 0;
        tInicio = ms + AVISO_MS;
        tOrden = ms - REPETIR_MS;
    }
    void mandarOrden(uint32_t ms)
    {
        char c[MAX_LINEA];
        snprintf(c, sizeof(c), "C,%u,%u,%lu,%x,%u,%lu", orden.id, orden.proto, orden.baud, orden.participan, orden.seg,
                 (unsigned long)(tInicio - ms));
        mandar(c);
    }
    // true: llegó la hora de empezar el caso (todos reinician a la vez)
    bool paso(uint32_t ms)
    {
        if (esperando && (uint32_t)(ms - tConsulta) >= ESPERA_R_MS) { esperando = false; turno++; }
        if (esperando) return false;
        if (ordenando)
        {
            if ((int32_t)(ms - tInicio) >= 0) return true;
            // La orden se repite hasta que todos la confirman; después, silencio.
            const bool todos = (orden.participan & TODOS & ~conOrden) == 0;
            if (!todos && (uint32_t)(ms - tOrden) >= REPETIR_MS && (int32_t)(tInicio - ms) > 300)
            {
                tOrden = ms;
                mandarOrden(ms);
                tConsulta = ms;
                return false;
            }
            if (todos || (int32_t)(tInicio - ms) < 200 || (uint32_t)(ms - tOrden) < 10) return false;
            if (turno >= ESCLAVOS) turno = 0;
            while (turno < ESCLAVOS && ((conOrden >> turno) & 1 || !((orden.participan >> turno) & 1))) turno++;
            if (turno >= ESCLAVOS) { turno = 0; return false; }
        }
        else if (turno >= ESCLAVOS)
        {
            turno = 0;
            presentes = rondaVistos;
            rondaVistos = 0;
            rondas++;
        }
        char c[16];
        snprintf(c, sizeof(c), "Q,%u", SERIE[turno]);
        mandar(c);
        tConsulta = ms;
        esperando = true;
        return false;
    }
};
} // namespace red10
