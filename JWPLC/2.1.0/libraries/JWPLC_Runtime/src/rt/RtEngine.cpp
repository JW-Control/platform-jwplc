#include "RtEngine.h"

#include <stdlib.h>
#include <string.h>

// El package compila con -Os; aquí se corre una vez por ciclo y por bloque.
#pragma GCC optimize("O2")

namespace jwrt
{

bool Engine::begin(bool psram)
{
    if (_d == nullptr)
    {
        _d = (Data *)(psram ? bigAlloc(sizeof(Data)) : calloc(1, sizeof(Data)));
    }
    if (_p == nullptr)
    {
        _p = (Program *)bigAlloc(sizeof(Program));
    }
    return _d != nullptr && _p != nullptr;
}

bool Engine::load(const Program &p)
{
    if (!begin())
    {
        return false;
    }
    _count = 0; // la pantalla puede leer mientras se carga
    *_p = p;
    if (_p->count > MAX_BLOCKS)
    {
        _p->count = MAX_BLOCKS;
    }
    compile();
    _linkCount = 0;
    for (uint8_t i = 0; i < NUM_Q; i++)
    {
        addLink(i, p.q[i], p.qNeg >> i);
    }
    for (uint8_t i = 0; i < NUM_M; i++)
    {
        addLink(NUM_Q + i, p.m[i], p.mNeg >> i);
    }
    for (uint8_t i = 0; i < NUM_X * X_IO; i++)
    {
        addLink(NUM_Q + NUM_M + i, p.xq[i / X_IO][i % X_IO], p.xqNeg[i / X_IO] >> (i % X_IO));
    }
    reset();
    _count = _p->count;
    return true;
}

void Engine::addLink(uint8_t target, uint16_t src, uint8_t neg)
{
    if (src != SRC_OPEN && src < SRC_B + MAX_BLOCKS)
    {
        _links[_linkCount++] = {target, (uint16_t)(src * 2 + (neg & 1))};
    }
}

void Engine::reset()
{
    if (_d == nullptr || _p == nullptr)
    {
        return;
    }
    for (uint16_t s = 0; s < SRC_B + MAX_BLOCKS; s++)
    {
        put(s, false);
    }
    put(SRC_HI, true);
    spread(SRC_I, _in);
    for (uint8_t x = 0; x < NUM_X; x++)
    {
        spread(SRC_XI + x * X_IO, _xi[x]);
    }
    memset(_d->prevIn, 0, sizeof(_d->prevIn));
    memset(_d->t0, 0, sizeof(_d->t0));
    memset(_d->acc, 0, sizeof(_d->acc));
    memset(_d->cnt, 0, sizeof(_d->cnt));
    memset(_d->timing, 0, sizeof(_d->timing));
    _q = 0;
    _m = 0;
    memset(_xq, 0, sizeof(_xq));
    _alarmSeq++;
}

void Engine::setTimes(uint16_t b)
{
    const Block &blk = _p->blocks[b];
    const uint8_t base = (uint8_t)((blk.flags & BF_BASE_MASK) >> BF_BASE_SHIFT);
    _d->t1[b] = timeMs(blk.p1, base);
    _d->t2[b] = timeMs(blk.p2, base);
}

uint8_t Engine::makeOp(uint16_t b, Op &op) const
{
    const Block &blk = _p->blocks[b];
    op.b = b;
    const bool isAnd = blk.type == BT_AND || blk.type == BT_NAND;
    switch (blk.type)
    {
    case BT_AND:
    case BT_NAND:
    case BT_OR:
    case BT_NOR:
    {
        // Las entradas conectadas, juntas al inicio; las libres quedan en el neutro.
        uint8_t n = 0;
        for (uint8_t k = 0; k < MAX_PINS; k++)
        {
            op.in[k] = (isAnd ? SRC_HI : SRC_LO) * 2;
        }
        for (uint8_t k = 0; k < MAX_PINS; k++)
        {
            if (blk.in[k] != SRC_OPEN)
            {
                op.in[n++] = pinAt(blk, k, isAnd);
            }
        }
        if (n == 0)
        {
            op.in[0] = SRC_LO * 2; // AND sin entradas no conecta nada
        }
        static const uint8_t CODES[4][2] = {{OP_AND2, OP_AND4}, {OP_NAND2, OP_NAND4}, {OP_OR2, OP_OR4}, {OP_NOR2, OP_NOR4}};
        const uint8_t row = blk.type == BT_AND ? 0 : blk.type == BT_NAND ? 1 : blk.type == BT_OR ? 2 : 3;
        return CODES[row][n > 2];
    }
    case BT_XOR:
        op.in[0] = pinAt(blk, 0, false);
        op.in[1] = pinAt(blk, 1, false);
        return OP_XOR;
    case BT_NOT:
        op.in[0] = pinAt(blk, 0, false) ^ 1;
        return OP_COPY;
    case BT_SR:
        op.in[0] = pinAt(blk, 0, false);
        op.in[1] = pinAt(blk, 1, false);
        return (blk.flags & BF_RETAIN) ? OP_SR_RETAIN : OP_SR;
    case BT_TON:
        op.in[0] = pinAt(blk, 0, false);
        return OP_TON;
    default:
        return OP_OTHER;
    }
}

// Traduce el programa: columna de cada bloque, orden por columna y tipo, y grupos.
void Engine::compile()
{
    Data &d = *_d;
    const uint16_t n = _p->count;
    // Mientras se carga, las tablas de estado sirven de borrador; reset() las limpia después.
    uint16_t *order = (uint16_t *)d.t0;
    uint16_t *level = (uint16_t *)d.acc;
    uint32_t *key = (uint32_t *)d.cnt;
    evalOrder(*_p, order, d.prevIn);
    memset(d.prevIn, 0, n); // 1 = ya tiene columna
    for (uint16_t i = 0; i < n; i++)
    {
        const uint16_t b = order[i];
        uint16_t c = 0;
        for (uint8_t k = 0; k < MAX_PINS; k++)
        {
            const uint16_t s = _p->blocks[b].in[k];
            // Una fuente sin columna todavía cierra un lazo: queda en una columna posterior y se lee la vuelta anterior.
            if (srcIsBlock(s) && srcBlock(s) < n && d.prevIn[srcBlock(s)] && level[srcBlock(s)] + 1 > c)
            {
                c = (uint16_t)(level[srcBlock(s)] + 1);
            }
        }
        level[b] = c;
        d.prevIn[b] = 1;
        setTimes(b);
        Op op;
        key[i] = ((uint32_t)c << 16) | ((uint32_t)makeOp(b, op) << 12) | b; // b < 4096
    }
    // Ordenamiento por montículo: sin memoria extra y sin peor caso cuadrático.
    auto sift = [&](uint16_t root, uint16_t end) {
        for (uint16_t child; (child = (uint16_t)(root * 2 + 1)) < end; root = child)
        {
            if (child + 1 < end && key[child + 1] > key[child])
            {
                child++;
            }
            if (key[root] >= key[child])
            {
                return;
            }
            const uint32_t t = key[root];
            key[root] = key[child];
            key[child] = t;
        }
    };
    for (uint16_t i = n / 2; i > 0; i--)
    {
        sift((uint16_t)(i - 1), n);
    }
    for (uint16_t end = n; end > 1; end--)
    {
        const uint32_t t = key[0];
        key[0] = key[end - 1];
        key[end - 1] = t;
        sift(0, (uint16_t)(end - 1));
    }
    _runCount = 0;
    for (uint16_t i = 0; i < n; i++)
    {
        const uint8_t code = makeOp((uint16_t)(key[i] & 0xFFF), d.ops[i]);
        if (_runCount > 0 && d.runs[_runCount - 1].code == code)
        {
            d.runs[_runCount - 1].n++; // también une columnas seguidas: el orden no cambia
        }
        else
        {
            d.runs[_runCount++] = {code, 1};
        }
    }
}

bool Engine::pinValue(uint16_t b, uint8_t k) const
{
    if (b >= _count || k >= MAX_PINS)
    {
        return false;
    }
    const uint8_t t = _p->blocks[b].type;
    const bool neutral = (t == BT_AND || t == BT_NAND);
    return pin(_p->blocks[b], k, neutral);
}

// Bloques sin camino rápido.
void Engine::evalBlock(uint16_t b, uint32_t now, const ClockNow &clock)
{
    const Block &blk = _p->blocks[b];
    bool *_timing = _d->timing;
    uint8_t *_prevIn = _d->prevIn;
    uint32_t *_t0 = _d->t0;
    uint32_t *_acc = _d->acc;
    int32_t *_cnt = _d->cnt;
    const bool wasOut = _d->val[(SRC_B + b) * 2];
    bool out = wasOut;
    uint8_t cur = 0; // valor de la entrada con flanco en este scan

    switch (blk.type)
    {
    case BT_EDGE_UP:
    {
        const bool v = pin(blk, 0, false);
        cur = v;
        out = v && !(_prevIn[b] & 1);
        break;
    }
    case BT_EDGE_DN:
    {
        const bool v = pin(blk, 0, false);
        cur = v;
        out = !v && (_prevIn[b] & 1);
        break;
    }
    case BT_IMP:
    {
        const bool trg = pin(blk, 0, false);
        const bool s = pin(blk, 1, false);
        const bool r = pin(blk, 2, false);
        cur = trg;
        if (r)
        {
            out = false;
        }
        else if (s)
        {
            out = true;
        }
        else if (trg && !(_prevIn[b] & 1))
        {
            out = !out;
        }
        break;
    }
    case BT_TOF:
    {
        const uint32_t t = _d->t1[b];
        if (pin(blk, 1, false))
        {
            out = false;
            _timing[b] = false;
        }
        else if (pin(blk, 0, false))
        {
            out = true;
            _timing[b] = false;
        }
        else if (out)
        {
            if (!_timing[b])
            {
                _timing[b] = true;
                _t0[b] = now;
            }
            if (now - _t0[b] >= t)
            {
                _timing[b] = false;
                out = false;
            }
        }
        break;
    }
    case BT_TP:
    {
        const uint32_t t = _d->t1[b];
        const bool trg = pin(blk, 0, false);
        cur = trg;
        if (pin(blk, 1, false))
        {
            out = false;
            _timing[b] = false;
        }
        else
        {
            if (trg && !(_prevIn[b] & 1) && !_timing[b])
            {
                _timing[b] = true;
                _t0[b] = now;
                out = true;
            }
            if (_timing[b] && now - _t0[b] >= t)
            {
                _timing[b] = false;
                out = false;
            }
        }
        break;
    }
    case BT_TONR:
    {
        const uint32_t t = _d->t1[b];
        if (pin(blk, 1, false))
        {
            if (_acc[b] != 0 || out)
            {
                _retDirty |= (blk.flags & BF_RETAIN) != 0;
            }
            _acc[b] = 0;
            _timing[b] = false;
            out = false;
        }
        else if (pin(blk, 0, false))
        {
            if (_timing[b])
            {
                const uint32_t add = now - _t0[b];
                if (_acc[b] < t)
                {
                    _acc[b] = (_acc[b] + add > t) ? t : _acc[b] + add;
                    _retDirty |= (blk.flags & BF_RETAIN) != 0;
                }
            }
            _timing[b] = true;
            _t0[b] = now;
            out = _acc[b] >= t;
        }
        else
        {
            _timing[b] = false;
            out = _acc[b] >= t; // Q se mantiene hasta R
        }
        break;
    }
    case BT_GEN:
    {
        const bool en = pin(blk, 0, false);
        cur = en;
        if (!en)
        {
            out = false;
        }
        else
        {
            if (!(_prevIn[b] & 1))
            {
                out = true;
                _t0[b] = now;
            }
            const uint32_t th = _d->t1[b];
            const uint32_t tl = _d->t2[b];
            const uint32_t span = out ? th : tl;
            if (span > 0 && now - _t0[b] >= span)
            {
                out = !out;
                _t0[b] += span;
                if (now - _t0[b] >= span) // atraso grande: se resincroniza
                {
                    _t0[b] = now;
                }
            }
        }
        break;
    }
    case BT_CTUD:
    {
        const bool r = pin(blk, 0, false);
        const bool cnt = pin(blk, 1, false);
        const bool dir = pin(blk, 2, false);
        cur = cnt;
        if (r)
        {
            if (_cnt[b] != 0)
            {
                _retDirty |= (blk.flags & BF_RETAIN) != 0;
            }
            _cnt[b] = 0;
        }
        else if (cnt && !(_prevIn[b] & 1))
        {
            _cnt[b] += dir ? -1 : 1;
            if (_cnt[b] > 999999)
            {
                _cnt[b] = 999999;
            }
            if (_cnt[b] < -99999)
            {
                _cnt[b] = -99999;
            }
            _retDirty |= (blk.flags & BF_RETAIN) != 0;
        }
        out = _cnt[b] >= blk.p1;
        break;
    }
    case BT_WEEK:
    {
        out = false;
        if (clock.valid && blk.p1 != blk.p2)
        {
            const uint8_t today = clock.weekday;
            const uint8_t yesterday = (uint8_t)((today + 6) % 7);
            const bool dToday = (blk.aux >> today) & 1;
            const bool dYest = (blk.aux >> yesterday) & 1;
            const int32_t m = clock.minute;
            if (blk.p1 < blk.p2)
            {
                out = dToday && m >= blk.p1 && m < blk.p2;
            }
            else // pasa la medianoche
            {
                out = (dToday && m >= blk.p1) || (dYest && m < blk.p2);
            }
        }
        break;
    }
    case BT_ALARM:
        out = pin(blk, 0, false);
        _alarmSeq += out != wasOut;
        break;
    default:
        out = false;
        break;
    }

    if ((blk.flags & BF_RETAIN) && blk.type == BT_IMP && out != wasOut)
    {
        _retDirty = true;
    }
    _prevIn[b] = cur;
    put(SRC_B + b, out);
}

void Engine::scan(uint8_t inputs, uint32_t nowMs, const ClockNow &clock)
{
    if (_d == nullptr || _p == nullptr)
    {
        return;
    }
    if (inputs != _in)
    {
        _in = inputs;
        spread(SRC_I, inputs);
    }
    Data &d = *_d;
    const uint8_t *const v = d.val;
    uint16_t *const out = (uint16_t *)&d.val[SRC_B * 2];
    const Op *op = d.ops;
    // x es 0 o 1; se guarda el valor y su contrario de una vez.
#define JWRT_EACH(expr)                                  \
    do                                                   \
    {                                                    \
        const uint32_t x = (expr);                       \
        out[op->b] = (uint16_t)(0x100 - 0xFF * x);       \
        op++;                                            \
    } while (--n)
    for (uint16_t i = 0; i < _runCount; i++)
    {
        uint32_t n = d.runs[i].n;
        switch (d.runs[i].code)
        {
        case OP_AND2:
            JWRT_EACH(v[op->in[0]] & v[op->in[1]]);
            break;
        case OP_AND4:
            JWRT_EACH(v[op->in[0]] & v[op->in[1]] & v[op->in[2]] & v[op->in[3]]);
            break;
        case OP_NAND2:
            JWRT_EACH((v[op->in[0]] & v[op->in[1]]) ^ 1);
            break;
        case OP_NAND4:
            JWRT_EACH((v[op->in[0]] & v[op->in[1]] & v[op->in[2]] & v[op->in[3]]) ^ 1);
            break;
        case OP_OR2:
            JWRT_EACH(v[op->in[0]] | v[op->in[1]]);
            break;
        case OP_OR4:
            JWRT_EACH(v[op->in[0]] | v[op->in[1]] | v[op->in[2]] | v[op->in[3]]);
            break;
        case OP_NOR2:
            JWRT_EACH((v[op->in[0]] | v[op->in[1]]) ^ 1);
            break;
        case OP_NOR4:
            JWRT_EACH((v[op->in[0]] | v[op->in[1]] | v[op->in[2]] | v[op->in[3]]) ^ 1);
            break;
        case OP_XOR:
            JWRT_EACH(v[op->in[0]] ^ v[op->in[1]]);
            break;
        case OP_COPY:
            JWRT_EACH(v[op->in[0]]);
            break;
        case OP_SR: // R tiene prioridad
            JWRT_EACH((v[op->in[0]] | (out[op->b] & 1)) & (v[op->in[1]] ^ 1));
            break;
        case OP_SR_RETAIN:
            do
            {
                const uint32_t was = out[op->b] & 1;
                const uint32_t x = (v[op->in[0]] | was) & (v[op->in[1]] ^ 1);
                _retDirty |= x != was;
                out[op->b] = (uint16_t)(0x100 - 0xFF * x);
                op++;
            } while (--n);
            break;
        case OP_TON:
            do
            {
                const uint16_t b = op->b;
                if (!v[op->in[0]])
                {
                    d.timing[b] = false;
                    out[b] = 0x100;
                }
                else if (!(out[b] & 1))
                {
                    if (!d.timing[b])
                    {
                        d.timing[b] = true;
                        d.t0[b] = nowMs;
                    }
                    if (nowMs - d.t0[b] >= d.t1[b])
                    {
                        d.timing[b] = false;
                        out[b] = 0x001;
                    }
                }
                op++;
            } while (--n);
            break;
        default:
            do
            {
                evalBlock(op->b, nowMs, clock);
                op++;
            } while (--n);
            break;
        }
    }
#undef JWRT_EACH

    uint8_t bits[2 + NUM_X] = {0}; // Q, M y un byte por módulo
    for (uint8_t i = 0; i < _linkCount; i++)
    {
        const Link &link = _links[i];
        bits[link.target >> 3] |= (uint8_t)(d.val[link.at] << (link.target & 7));
    }
    if (bits[0] != _q)
    {
        _q = bits[0];
        spread(SRC_Q, _q);
    }
    if (bits[1] != _m)
    {
        _m = bits[1];
        spread(SRC_M, _m);
    }
    memcpy(_xq, bits + 2, NUM_X);
}

bool Engine::outputValue(uint8_t o) const
{
    if (o < NUM_Q)
    {
        return (_q >> o) & 1;
    }
    return o < NUM_OUT && ((_xq[(o - NUM_Q) / X_IO] >> ((o - NUM_Q) % X_IO)) & 1);
}

uint32_t Engine::elapsedMs(uint16_t b, uint32_t nowMs) const
{
    if (b >= _count)
    {
        return 0;
    }
    const Block &blk = _p->blocks[b];
    const uint32_t t = _d->t1[b];
    switch (blk.type)
    {
    case BT_TON:
        if (_d->val[(SRC_B + b) * 2])
        {
            return t;
        }
        return _d->timing[b] ? nowMs - _d->t0[b] : 0;
    case BT_TOF:
    case BT_TP:
        return _d->timing[b] ? nowMs - _d->t0[b] : 0;
    case BT_TONR:
        return _d->acc[b];
    case BT_GEN:
        return pinValue(b, 0) ? nowMs - _d->t0[b] : 0;
    default:
        return 0;
    }
}

uint32_t Engine::retained(uint16_t b) const
{
    if (b >= _count)
    {
        return 0;
    }
    switch (_p->blocks[b].type)
    {
    case BT_SR:
    case BT_IMP:
        return _d->val[(SRC_B + b) * 2] ? 1 : 0;
    case BT_TONR:
        return _d->acc[b];
    case BT_CTUD:
        return (uint32_t)_d->cnt[b];
    default:
        return 0;
    }
}

void Engine::setRetained(uint16_t b, uint32_t value)
{
    if (b >= _count || !(_p->blocks[b].flags & BF_RETAIN))
    {
        return;
    }
    switch (_p->blocks[b].type)
    {
    case BT_SR:
    case BT_IMP:
        put(SRC_B + b, value != 0);
        break;
    case BT_TONR:
        _d->acc[b] = value;
        break;
    case BT_CTUD:
        _d->cnt[b] = (int32_t)value;
        break;
    default:
        break;
    }
}

void Engine::setParam(uint16_t b, int32_t p1, int32_t p2, uint8_t aux)
{
    if (b >= _count)
    {
        return;
    }
    _p->blocks[b].p1 = p1;
    _p->blocks[b].p2 = p2;
    _p->blocks[b].aux = aux;
    setTimes(b);
}

} // namespace jwrt
