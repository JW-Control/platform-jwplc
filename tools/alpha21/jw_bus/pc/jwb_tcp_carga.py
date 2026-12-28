"""Carga Modbus TCP a ritmo fijo contra el maestro del banco JW-Bus (JWC12, 16/12/2026).

Misma carga que Alpha14 R4 (tools/modbus-tcp-benchmark/pc/a14_p5rtu_tcp_budget_frontier.py, run_paced_fc03):
FC03 de 125 holding registers desde la direccion 0, unidad 1, una peticion a la vez, al ritmo pedido.
El maestro (JWB_FULL=1) responde 0x1000 + i; cada respuesta se compara completa.

Uso: python jwb_tcp_carga.py --host 192.168.0.31 --rate 500 --duration 125 [--out archivo.txt]
Imprime una linea TCP | ... con lo logrado, errores y latencias (promedio, p95, p99, max).
"""
from __future__ import annotations

import argparse
import socket
import struct
import time

QUANTITY = 125


def expected_body() -> bytes:
    body = bytearray([0x03, QUANTITY * 2])
    for i in range(QUANTITY):
        body.extend(struct.pack(">H", 0x1000 + i))
    return bytes(body)


def recv_exact(sock: socket.socket, count: int) -> bytes:
    data = bytearray()
    while len(data) < count:
        chunk = sock.recv(count - len(data))
        if not chunk:
            raise ConnectionError(f"el maestro cerro la conexion en {len(data)}/{count}")
        data.extend(chunk)
    return bytes(data)


def percentile(values: list[float], q: float) -> float:
    if not values:
        return 0.0
    data = sorted(values)
    pos = (len(data) - 1) * q
    lo = int(pos)
    hi = min(lo + 1, len(data) - 1)
    return data[lo] * (1.0 - (pos - lo)) + data[hi] * (pos - lo)


def run(host: str, rate: float, duration: float, connect_wait: float) -> dict:
    expected = expected_body()
    interval = 1.0 / rate
    deadline_connect = time.monotonic() + connect_wait
    while True:
        try:
            sock = socket.create_connection((host, 502), timeout=3.0)
            break
        except OSError:
            if time.monotonic() > deadline_connect:
                raise
            time.sleep(1.0)
    sock.settimeout(1.0)
    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)

    sent = ok = timeouts = transport = protocol = 0
    lat: list[float] = []
    start = time.perf_counter()
    deadline = start + duration
    nxt = start
    try:
        while True:
            now = time.perf_counter()
            if now >= deadline:
                break
            if now < nxt:
                if nxt - now > 0.0015:
                    time.sleep(nxt - now - 0.0008)
                while time.perf_counter() < nxt:
                    pass
            tid = (sent + 1) & 0xFFFF
            req = struct.pack(">HHHBBHH", tid, 0, 6, 1, 3, 0, QUANTITY)
            t0 = time.perf_counter_ns()
            try:
                sock.sendall(req)
                sent += 1
                rx_tid, pid, length, unit = struct.unpack(">HHHB", recv_exact(sock, 7))
                body = recv_exact(sock, length - 1)
                lat.append((time.perf_counter_ns() - t0) / 1000.0)
                if rx_tid != tid or pid != 0 or unit != 1 or body != expected:
                    protocol += 1
                    break
                ok += 1
            except socket.timeout:
                timeouts += 1
                break
            except (ConnectionError, OSError):
                transport += 1
                break
            nxt += interval
    finally:
        elapsed = time.perf_counter() - start
        sock.close()
    return {
        "objetivo": rate,
        "logrado": ok / elapsed if elapsed > 0 else 0.0,
        "ok": ok,
        "enviadas": sent,
        "timeouts": timeouts,
        "transporte": transport,
        "protocolo": protocol,
        "prom_us": sum(lat) / len(lat) if lat else 0.0,
        "p95_us": percentile(lat, 0.95),
        "p99_us": percentile(lat, 0.99),
        "max_us": max(lat) if lat else 0.0,
        "segundos": elapsed,
    }


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", required=True)
    ap.add_argument("--rate", type=float, required=True)
    ap.add_argument("--duration", type=float, required=True)
    ap.add_argument("--connect-wait", type=float, default=20.0)
    ap.add_argument("--out")
    a = ap.parse_args()
    r = run(a.host, a.rate, a.duration, a.connect_wait)
    line = (
        f"TCP | objetivo={r['objetivo']:.0f} logrado={r['logrado']:.1f} req/s ({r['logrado'] / r['objetivo'] * 100:.2f} %)"
        f" | ok={r['ok']} enviadas={r['enviadas']} timeouts={r['timeouts']} transporte={r['transporte']}"
        f" protocolo={r['protocolo']} | prom={r['prom_us']:.0f}us p95={r['p95_us']:.0f}us p99={r['p99_us']:.0f}us"
        f" max={r['max_us']:.0f}us | {r['segundos']:.1f} s"
    )
    print(line, flush=True)
    if a.out:
        with open(a.out, "w", encoding="utf-8") as f:
            f.write(line + "\n")
    errors = r["timeouts"] + r["transporte"] + r["protocolo"]
    return 0 if errors == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
