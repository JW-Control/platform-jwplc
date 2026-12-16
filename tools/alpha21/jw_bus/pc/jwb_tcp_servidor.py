"""Servidor Modbus TCP minimo en la PC para JWC16 (el JWPLC como CLIENTE, 15/12/2026).

Responde FC03 (holding registers 0..999 = 0x1000 + i) a cualquier unidad; otras funciones -> excepcion 01.
Mide del lado de la PC el tiempo entre pedidos que llegan (para cruzar con el periodo que mide la placa) y su propio
tiempo de servicio. Cada --cada segundos imprime una linea SERVIDOR | ... y al final un resumen.

Uso: python jwb_tcp_servidor.py [--puerto 502] [--duracion 400] [--cada 10] [--out archivo.txt]
Requiere una regla de firewall de entrada para este python en el puerto (red Privada).
"""
from __future__ import annotations

import argparse
import socket
import struct
import threading
import time

REGS = [0x1000 + i for i in range(1000)]
lock = threading.Lock()
win = {"n": 0, "gap_max": 0.0, "gap_sum": 0.0, "srv_max": 0.0}
tot = {"n": 0, "conexiones": 0, "excepciones": 0}
last_arrival = [0.0]


def recv_exact(c: socket.socket, n: int) -> bytes:
    d = bytearray()
    while len(d) < n:
        ch = c.recv(n - len(d))
        if not ch:
            raise ConnectionError
        d.extend(ch)
    return bytes(d)


def atender(c: socket.socket) -> None:
    c.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    try:
        while True:
            hdr = recv_exact(c, 7)
            t_rx = time.perf_counter()
            tid, pid, length, unit = struct.unpack(">HHHB", hdr)
            pdu = recv_exact(c, length - 1)
            fc = pdu[0]
            if fc == 3 and len(pdu) >= 5:
                start, qty = struct.unpack(">HH", pdu[1:5])
                if 1 <= qty <= 125 and start + qty <= len(REGS):
                    body = bytes([3, qty * 2]) + struct.pack(f">{qty}H", *REGS[start:start + qty])
                else:
                    body = bytes([0x83, 2])
            else:
                body = bytes([fc | 0x80, 1])
            c.sendall(struct.pack(">HHHB", tid, 0, len(body) + 1, unit) + body)
            srv = time.perf_counter() - t_rx
            with lock:
                if body[0] & 0x80:
                    tot["excepciones"] += 1
                tot["n"] += 1
                win["n"] += 1
                if last_arrival[0]:
                    g = t_rx - last_arrival[0]
                    win["gap_sum"] += g
                    win["gap_max"] = max(win["gap_max"], g)
                win["srv_max"] = max(win["srv_max"], srv)
                last_arrival[0] = t_rx
    except (ConnectionError, OSError):
        pass
    finally:
        c.close()


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--puerto", type=int, default=502)
    ap.add_argument("--duracion", type=float, default=400.0)
    ap.add_argument("--cada", type=float, default=10.0)
    ap.add_argument("--out")
    a = ap.parse_args()
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("0.0.0.0", a.puerto))
    srv.listen(8)
    srv.settimeout(0.5)
    lineas = []

    def out(line: str) -> None:
        print(line, flush=True)
        lineas.append(line)

    out(f"SERVIDOR | escuchando en 0.0.0.0:{a.puerto} durante {a.duracion:.0f} s")
    t0 = time.perf_counter()
    nxt = t0 + a.cada
    while time.perf_counter() - t0 < a.duracion:
        try:
            c, addr = srv.accept()
            with lock:
                tot["conexiones"] += 1
            out(f"SERVIDOR | conexion de {addr[0]}:{addr[1]} a los {time.perf_counter() - t0:.1f} s")
            threading.Thread(target=atender, args=(c,), daemon=True).start()
        except socket.timeout:
            pass
        now = time.perf_counter()
        if now >= nxt:
            with lock:
                n = win["n"]
                prom = win["gap_sum"] / (n - 1) * 1000 if n > 1 else 0.0
                out(f"SERVIDOR | t={now - t0:.0f}s | pedidos={n} ({n / a.cada:.1f}/s) | entre_llegadas prom={prom:.2f}ms"
                    f" max={win['gap_max'] * 1000:.2f}ms | servicio_max={win['srv_max'] * 1000:.3f}ms")
                win.update(n=0, gap_max=0.0, gap_sum=0.0, srv_max=0.0)
            nxt += a.cada
    out(f"SERVIDOR | FIN | pedidos={tot['n']} conexiones={tot['conexiones']} excepciones={tot['excepciones']}")
    if a.out:
        with open(a.out, "w", encoding="utf-8") as f:
            f.write("\n".join(lineas) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
