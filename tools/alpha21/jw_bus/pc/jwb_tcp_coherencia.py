"""Prueba de valores a medias en Modbus TCP (JWC17, feature/modbus-tcp-tarea, 16/12/2026).

Con el servidor en su propia tarea, una peticion puede llegar en medio de loop(). Esta prueba lo busca:
  - FC16: escribe HR1000..1007 todos con el mismo valor k (k sube en cada vuelta). El maestro (JWB_COHERENCIA)
    revisa en cada loop() que los 8 sean iguales y cuenta los desgarros.
  - FC03: lee HR1008..1015, que loop() reescribe todos con el mismo valor registro por registro. Si llegan
    distintos, la lectura vio el bloque a medio escribir (desgarro visto por la PC).
Una peticion a la vez, al ritmo pedido (pares escritura + lectura por segundo).

Uso: python jwb_tcp_coherencia.py --host 192.168.0.31 --rate 400 --duration 125 [--out archivo.txt]
Imprime una linea COH | ... con pares, desgarros vistos por la PC, excepciones, errores y latencias.
"""
from __future__ import annotations

import argparse
import socket
import struct
import time

PC_ADDR = 1000
LOOP_ADDR = 1008
N = 8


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


def transact(sock: socket.socket, tid: int, pdu: bytes) -> bytes:
    """Envia un PDU y devuelve el PDU de respuesta (sin MBAP). Lanza ValueError si el MBAP no corresponde."""
    sock.sendall(struct.pack(">HHHB", tid, 0, len(pdu) + 1, 1) + pdu)
    rx_tid, pid, length, unit = struct.unpack(">HHHB", recv_exact(sock, 7))
    body = recv_exact(sock, length - 1)
    if rx_tid != tid or pid != 0 or unit != 1:
        raise ValueError("MBAP distinto")
    return body


def run(host: str, rate: float, duration: float, connect_wait: float) -> dict:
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

    r = {"pares": 0, "escrituras": 0, "lecturas": 0, "desgarros_pc": 0, "excepciones": 0, "timeouts": 0,
         "transporte": 0, "protocolo": 0}
    lat_w: list[float] = []
    lat_r: list[float] = []
    tid = 0
    k = 0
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
            k = (k % 0xFFFF) + 1
            try:
                tid = (tid + 1) & 0xFFFF
                pdu = struct.pack(">BHHB", 0x10, PC_ADDR, N, 2 * N) + struct.pack(">H", k) * N
                t0 = time.perf_counter_ns()
                body = transact(sock, tid, pdu)
                lat_w.append((time.perf_counter_ns() - t0) / 1000.0)
                if body[0] & 0x80:
                    r["excepciones"] += 1
                elif body != struct.pack(">BHH", 0x10, PC_ADDR, N):
                    r["protocolo"] += 1
                    break
                else:
                    r["escrituras"] += 1

                tid = (tid + 1) & 0xFFFF
                t0 = time.perf_counter_ns()
                body = transact(sock, tid, struct.pack(">BHH", 0x03, LOOP_ADDR, N))
                lat_r.append((time.perf_counter_ns() - t0) / 1000.0)
                if body[0] & 0x80:
                    r["excepciones"] += 1
                elif body[0] != 0x03 or body[1] != 2 * N or len(body) != 2 + 2 * N:
                    r["protocolo"] += 1
                    break
                else:
                    r["lecturas"] += 1
                    values = struct.unpack(f">{N}H", body[2:])
                    if len(set(values)) != 1:
                        r["desgarros_pc"] += 1
                r["pares"] += 1
            except socket.timeout:
                r["timeouts"] += 1
                break
            except ValueError:
                r["protocolo"] += 1
                break
            except (ConnectionError, OSError):
                r["transporte"] += 1
                break
            nxt += interval
    finally:
        elapsed = time.perf_counter() - start
        sock.close()
    lat = lat_w + lat_r
    r.update({
        "objetivo": rate,
        "logrado": r["pares"] / elapsed if elapsed > 0 else 0.0,
        "prom_us": sum(lat) / len(lat) if lat else 0.0,
        "p99_us": percentile(lat, 0.99),
        "max_us": max(lat) if lat else 0.0,
        "w_prom_us": sum(lat_w) / len(lat_w) if lat_w else 0.0,
        "r_prom_us": sum(lat_r) / len(lat_r) if lat_r else 0.0,
        "segundos": elapsed,
    })
    return r


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", required=True)
    ap.add_argument("--rate", type=float, default=400.0)
    ap.add_argument("--duration", type=float, required=True)
    ap.add_argument("--connect-wait", type=float, default=20.0)
    ap.add_argument("--out")
    a = ap.parse_args()
    r = run(a.host, a.rate, a.duration, a.connect_wait)
    line = (
        f"COH | objetivo={r['objetivo']:.0f} logrado={r['logrado']:.1f} pares/s | pares={r['pares']}"
        f" escrituras={r['escrituras']} lecturas={r['lecturas']} desgarros_pc={r['desgarros_pc']}"
        f" excepciones={r['excepciones']} timeouts={r['timeouts']} transporte={r['transporte']}"
        f" protocolo={r['protocolo']} | prom={r['prom_us']:.0f}us (FC16 {r['w_prom_us']:.0f}, FC03 {r['r_prom_us']:.0f})"
        f" p99={r['p99_us']:.0f}us max={r['max_us']:.0f}us | {r['segundos']:.1f} s"
    )
    print(line, flush=True)
    if a.out:
        with open(a.out, "w", encoding="utf-8") as f:
            f.write(line + "\n")
    errors = r["timeouts"] + r["transporte"] + r["protocolo"]
    return 0 if errors == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
