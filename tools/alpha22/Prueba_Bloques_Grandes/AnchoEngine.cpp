// Motor anterior del Runtime (125f34b7), solo para comparar tiempos; viene de rt/RtEngine.cpp: no editar.
#include "AnchoEngine.h"

#include <string.h>

// El package compila con -Os; aquí se corre una vez por ciclo y por bloque.
#pragma GCC optimize("O2")

namespace jwancho
{

void Engine::load(const Program &p)
{
    _p = p;
    if (_p.count > MAX_BLOCKS)
    {
        _p.count = MAX_BLOCKS;
    }
    buildOrder();
    _linkCount = 0;
    for (uint8_t i = 0; i < NUM_Q; i++)
    {
        addLink(i, _p.q[i], _p.qNeg >> i);
    }
    for (uint8_t i = 0; i < NUM_M; i++)
    {
        addLink(NUM_Q + i, _p.m[i], _p.mNeg >> i);
    }
    for (uint8_t i = 0; i < NUM_X * X_IO; i++)
    {
        addLink(NUM_Q + NUM_M + i, _p.xq[i / X_IO][i % X_IO], _p.xqNeg[i / X_IO] >> (i % X_IO));
    }
    reset();
}

void Engine::addLink(uint8_t target, uint16_t src, uint8_t neg)
{
    if (src != SRC_OPEN)
    {
        _links[_linkCount++] = {target, src, (uint8_t)(neg & 1)};
    }
}

void Engine::reset()
{
    memset(_val, 0, sizeof(_val));
    _val[SRC_HI] = 1;
    spread(SRC_I, _in);
    for (uint8_t x = 0; x < NUM_X; x++)
    {
        spread(SRC_XI + x * X_IO, _xi[x]);
    }
    memset(_prevIn, 0, sizeof(_prevIn));
    memset(_t0, 0, sizeof(_t0));
    memset(_acc, 0, sizeof(_acc));
    memset(_cnt, 0, sizeof(_cnt));
    memset(_timing, 0, sizeof(_timing));
    _q = 0;
    _m = 0;
    memset(_xq, 0, sizeof(_xq));
    _alarms = 0;
}

// Recorrido en profundidad: cada bloque se evalúa después de sus fuentes.
// state: 0 = sin visitar, 1 = en curso (lazo), 2 = listo.
void Engine::visit(uint16_t b, uint8_t state[])
{
    if (state[b] != 0)
    {
        return; // listo, o lazo: esa entrada leerá el scan anterior
    }
    state[b] = 1;
    for (uint8_t k = 0; k < MAX_PINS; k++)
    {
        const uint16_t s = _p.blocks[b].in[k];
        if (srcIsBlock(s) && srcBlock(s) < _p.count)
        {
            visit(srcBlock(s), state);
        }
    }
    state[b] = 2;
    _order[_orderCount++] = b;
}

void Engine::buildOrder()
{
    uint8_t state[MAX_BLOCKS];
    memset(state, 0, sizeof(state));
    _orderCount = 0;
    for (uint16_t b = 0; b < _p.count; b++)
    {
        visit(b, state);
    }
}

bool Engine::sourceValue(uint16_t src) const
{
    return _val[src];
}

bool Engine::pinValue(uint16_t b, uint8_t k) const
{
    if (b >= _p.count || k >= MAX_PINS)
    {
        return false;
    }
    const uint8_t t = _p.blocks[b].type;
    const bool neutral = (t == BT_AND || t == BT_NAND);
    return pin(_p.blocks[b], k, neutral);
}

void Engine::evalBlock(uint16_t b, uint32_t now, const ClockNow &clock)
{
    const Block &blk = _p.blocks[b];
    const uint8_t base = (uint8_t)((blk.flags & BF_BASE_MASK) >> BF_BASE_SHIFT);
    const bool wasOut = _val[SRC_B + b];
    bool out = wasOut;
    uint8_t cur = 0; // valores de las entradas en este scan (para flancos)

    switch (blk.type)
    {
    case BT_AND:
    case BT_NAND:
    {
        bool v = true;
        bool any = false;
        for (uint8_t k = 0; k < MAX_PINS; k++)
        {
            if (blk.in[k] != SRC_OPEN)
            {
                any = true;
                v = v && pin(blk, k, true);
            }
        }
        if (!any)
        {
            v = false; // AND sin entradas no conecta nada
        }
        out = (blk.type == BT_AND) ? v : !v;
        break;
    }
    case BT_OR:
    case BT_NOR:
    {
        bool v = false;
        for (uint8_t k = 0; k < MAX_PINS; k++)
        {
            v = v || pin(blk, k, false);
        }
        out = (blk.type == BT_OR) ? v : !v;
        break;
    }
    case BT_XOR:
        out = pin(blk, 0, false) != pin(blk, 1, false);
        break;
    case BT_NOT:
        out = !pin(blk, 0, false);
        break;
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
    case BT_SR:
    {
        const bool s = pin(blk, 0, false);
        const bool r = pin(blk, 1, false);
        if (r)
        {
            out = false;
        }
        else if (s)
        {
            out = true;
        }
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
    case BT_TON:
    {
        const uint32_t t = timeMs(blk.p1, base);
        if (pin(blk, 0, false))
        {
            if (!_timing[b] && !out)
            {
                _timing[b] = true;
                _t0[b] = now;
            }
            if (_timing[b] && now - _t0[b] >= t)
            {
                _timing[b] = false;
                out = true;
            }
        }
        else
        {
            _timing[b] = false;
            out = false;
        }
        break;
    }
    case BT_TOF:
    {
        const uint32_t t = timeMs(blk.p1, base);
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
        const uint32_t t = timeMs(blk.p1, base);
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
        const uint32_t t = timeMs(blk.p1, base);
        if (pin(blk, 1, false))
        {
            if (_acc[b] != 0 || out)
            {
                _retDirty = true;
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
                    _retDirty = true;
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
            const uint32_t th = timeMs(blk.p1, base);
            const uint32_t tl = timeMs(blk.p2, base);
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
                _retDirty = true;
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
            _retDirty = true;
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
        if (out)
        {
            _alarms |= (1ULL << (b & 63));
        }
        else
        {
            _alarms &= ~(1ULL << (b & 63));
        }
        break;
    default:
        out = false;
        break;
    }

    if ((blk.flags & BF_RETAIN) && (blk.type == BT_SR || blk.type == BT_IMP) && out != wasOut)
    {
        _retDirty = true;
    }
    _prevIn[b] = cur;
    _val[SRC_B + b] = out;
}

void Engine::scan(uint8_t inputs, uint32_t nowMs, const ClockNow &clock)
{
    if (inputs != _in)
    {
        _in = inputs;
        spread(SRC_I, inputs);
    }
    for (uint16_t i = 0; i < _orderCount; i++)
    {
        evalBlock(_order[i], nowMs, clock);
    }

    uint8_t bits[2 + NUM_X] = {0}; // Q, M y un byte por módulo
    for (uint8_t i = 0; i < _linkCount; i++)
    {
        const Link &link = _links[i];
        bits[link.target >> 3] |= (uint8_t)((_val[link.src] ^ link.neg) << (link.target & 7));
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
    if (b >= _p.count)
    {
        return 0;
    }
    const Block &blk = _p.blocks[b];
    const uint8_t base = (uint8_t)((blk.flags & BF_BASE_MASK) >> BF_BASE_SHIFT);
    const uint32_t t = timeMs(blk.p1, base);
    switch (blk.type)
    {
    case BT_TON:
        if (_val[SRC_B + b])
        {
            return t;
        }
        return _timing[b] ? nowMs - _t0[b] : 0;
    case BT_TOF:
    case BT_TP:
        return _timing[b] ? nowMs - _t0[b] : 0;
    case BT_TONR:
        return _acc[b];
    case BT_GEN:
        return pinValue(b, 0) ? nowMs - _t0[b] : 0;
    default:
        return 0;
    }
}

uint32_t Engine::retained(uint16_t b) const
{
    if (b >= _p.count)
    {
        return 0;
    }
    switch (_p.blocks[b].type)
    {
    case BT_SR:
    case BT_IMP:
        return _val[SRC_B + b] ? 1 : 0;
    case BT_TONR:
        return _acc[b];
    case BT_CTUD:
        return (uint32_t)_cnt[b];
    default:
        return 0;
    }
}

void Engine::setRetained(uint16_t b, uint32_t value)
{
    if (b >= _p.count || !(_p.blocks[b].flags & BF_RETAIN))
    {
        return;
    }
    switch (_p.blocks[b].type)
    {
    case BT_SR:
    case BT_IMP:
        _val[SRC_B + b] = value != 0;
        break;
    case BT_TONR:
        _acc[b] = value;
        break;
    case BT_CTUD:
        _cnt[b] = (int32_t)value;
        break;
    default:
        break;
    }
}

void Engine::setParam(uint16_t b, int32_t p1, int32_t p2, uint8_t aux)
{
    if (b >= _p.count)
    {
        return;
    }
    _p.blocks[b].p1 = p1;
    _p.blocks[b].p2 = p2;
    _p.blocks[b].aux = aux;
}

} // namespace jwancho
