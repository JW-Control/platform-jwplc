"""Capacidad real del servidor Modbus TCP del maestro (JWC15, 15/12/2026).

Misma trama que pc/jwb_tcp_carga.py (FC03 de 125 holding registers desde 0, unidad 1; el maestro responde
0x1000 + i y cada respuesta se compara completa), pero SIN ritmo fijo: mide el techo.
Corre escalones "CxN": C conexiones simultaneas al puerto 502, cada una con N pedidos en vuelo (pipelining en la
misma conexion). Ojo: no son equivalentes. JWPLC_ModbusTCP atiende un socket a la vez y solo cede a otro tras
JWPLC_MODBUS_TCP_HANDOVER_IDLE_MS (10 ms) sin tramas: una conexion que no para puede dejar sin turno a las demas.

Escalones mixtos con ritmo (JWC15-b): grupos unidos por "+", cada uno "CxN" (sin pausa) o "Cx1@MS" (cada conexion
envia un pedido cada MS milisegundos, como un HMI o SCADA). Ej.: 4x1@100 ; 1x1+3x1@100 (uno sin pausa y tres HMI).

Uso: python jwb_tcp_capacidad.py --host 192.168.0.159 --escalones 1x1,1x2,1x4,1x8,2x1,3x1,4x1 --segundos 30
     [--pausa 2] [--timeout 2] [--out archivo.txt]
Por escalon imprime una linea ESCALON | ... con t0 (segundos desde la primera conexion, para cruzar con los PARCIAL
del maestro), req/s total, reparto por conexion, latencias y errores. Una conexion que espera mas de --timeout una
respuesta se marca "sin turno" y se cierra (las demas siguen).
"""
from __future__ import annotations

import argparse
import socket
import struct
import threading
import time

QUANTITY = 125


def expected_body() -> bytes:
    body = bytearray([0x03, QUANTITY * 2])
    for i in range(QUANTITY):
        body.extend(struct.pack(">H", 0x1000 + i))
    return bytes(body)


EXPECTED = expected_body()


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


class Conexion(threading.Thread):
    def __init__(self, host: str, inflight: int, start_evt: threading.Event, deadline: list, timeout: float,
                 period_ms: float = 0.0):
        super().__init__(daemon=True)
        self.host, self.inflight, self.start_evt, self.deadline, self.timeout = host, inflight, start_evt, deadline, timeout
        self.period = period_ms / 1000.0
        self.label = f"1@{period_ms:g}" if period_ms > 0 else f"{inflight}"
        self.ok = self.sent = self.timeouts = self.transport = self.protocol = 0
        self.lat: list[float] = []
        self.first_resp_s = -1.0
        self.sock: socket.socket | None = None
        self.error = ""

    def connect(self) -> None:
        self.sock = socket.create_connection((self.host, 502), timeout=3.0)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.sock.settimeout(self.timeout)

    def _send(self, pend: list) -> None:
        tid = (self.sent + 1) & 0xFFFF
        req = struct.pack(">HHHBBHH", tid, 0, 6, 1, 3, 0, QUANTITY)
        pend.append((tid, time.perf_counter_ns()))
        self.sock.sendall(req)
        self.sent += 1

    def run(self) -> None:
        self.start_evt.wait()
        t_start = time.perf_counter()
        pend: list = []
        pend_t_send = time.perf_counter()
        try:
            while len(pend) < self.inflight:
                self._send(pend)
            while pend:
                rx_tid, pid, length, unit = struct.unpack(">HHHB", recv_exact(self.sock, 7))
                body = recv_exact(self.sock, length - 1)
                tid, t0 = pend.pop(0)
                self.lat.append((time.perf_counter_ns() - t0) / 1000.0)
                if self.first_resp_s < 0:
                    self.first_resp_s = time.perf_counter() - t_start
                if rx_tid != tid or pid != 0 or unit != 1 or body != EXPECTED:
                    self.protocol += 1
                    self.error = "protocolo"
                    break
                self.ok += 1
                if self.period > 0:
                    nxt = pend_t_send + self.period
                    while True:
                        now = time.perf_counter()
                        if now >= nxt or now >= self.deadline[0]:
                            break
                        if nxt - now > 0.002:
                            time.sleep(nxt - now - 0.0015)
                if time.perf_counter() < self.deadline[0]:
                    pend_t_send = time.perf_counter()
                    self._send(pend)
        except socket.timeout:
            self.timeouts += 1
            self.error = "sin turno (timeout)"
        except (ConnectionError, OSError) as e:
            self.transport += 1
            self.error = f"transporte: {e}"
        finally:
            try:
                self.sock.close()
            except OSError:
                pass


def parse_spec(spec: str) -> list:
    """'1x1+3x1@100' -> [(1, 1, 0.0), (3, 1, 100.0)]"""
    grupos = []
    for g in spec.lower().split("+"):
        per = 0.0
        if "@" in g:
            g, p = g.split("@")
            per = float(p)
        c, n = (int(x) for x in g.split("x"))
        if per > 0 and n != 1:
            raise ValueError(f"con ritmo solo 1 en vuelo: {spec}")
        grupos.append((c, n, per))
    return grupos


def escalon(host: str, grupos: list, seconds: float, timeout: float) -> dict:
    start_evt = threading.Event()
    deadline = [0.0]
    hilos = [Conexion(host, n, start_evt, deadline, timeout, per) for c, n, per in grupos for _ in range(c)]
    conns = len(hilos)
    inflight = "+".join(f"{c}x{n}" + (f"@{per:g}" if per else "") for c, n, per in grupos)
    for h in hilos:
        h.connect()
    for h in hilos:
        h.start()
    t0 = time.perf_counter()
    deadline[0] = t0 + seconds
    start_evt.set()
    for h in hilos:
        h.join(seconds + timeout + 5.0)
    elapsed = max(time.perf_counter() - t0, 1e-9)
    lat = [x for h in hilos for x in h.lat]
    ok = sum(h.ok for h in hilos)
    return {
        "conns": conns, "inflight": inflight, "elapsed": elapsed, "ok": ok, "logrado": ok / elapsed,
        "timeouts": sum(h.timeouts for h in hilos), "transporte": sum(h.transport for h in hilos),
        "protocolo": sum(h.protocol for h in hilos),
        "prom": sum(lat) / len(lat) if lat else 0.0, "p50": percentile(lat, 0.50), "p95": percentile(lat, 0.95),
        "p99": percentile(lat, 0.99), "max": max(lat) if lat else 0.0,
        "por_conn": [h.ok / elapsed for h in hilos],
        "primera": [h.first_resp_s for h in hilos],
        "errores": [h.error for h in hilos],
        "detalle": [
            f"c{i + 1}[{h.label}] {h.ok / elapsed:.1f}/s prom={(sum(h.lat) / len(h.lat) if h.lat else 0) / 1000:.2f}"
            f" p99={percentile(h.lat, 0.99) / 1000:.2f} max={(max(h.lat) if h.lat else 0) / 1000:.1f}ms"
            f" >1s={sum(1 for x in h.lat if x > 1e6)} to={h.timeouts}"
            for i, h in enumerate(hilos)
        ],
    }


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", required=True)
    ap.add_argument("--escalones", default="1x1,1x2,1x4,1x8,2x1,3x1,4x1")
    ap.add_argument("--segundos", type=float, default=30.0)
    ap.add_argument("--pausa", type=float, default=2.0)
    ap.add_argument("--timeout", type=float, default=2.0)
    ap.add_argument("--connect-wait", type=float, default=20.0)
    ap.add_argument("--out")
    a = ap.parse_args()

    limite = time.monotonic() + a.connect_wait
    while True:  # espera a que el servidor acepte (la primera conexion arranca la medicion del maestro)
        try:
            socket.create_connection((a.host, 502), timeout=3.0).close()
            break
        except OSError:
            if time.monotonic() > limite:
                raise
            time.sleep(1.0)
    origen = time.perf_counter()
    time.sleep(a.pausa)

    lineas = []
    errores = 0
    for spec in a.escalones.split(","):
        grupos = parse_spec(spec)
        t_ini = time.perf_counter() - origen
        r = escalon(a.host, grupos, a.segundos, a.timeout)
        c, n = r["conns"], r["inflight"]
        reparto = "/".join(f"{x:.0f}" for x in r["por_conn"])
        primera = "/".join(f"{x * 1000:.0f}" if x >= 0 else "nunca" for x in r["primera"])
        err = "; ".join(f"c{i + 1}: {e}" for i, e in enumerate(r["errores"]) if e) or "-"
        linea = (
            f"ESCALON {spec} | t0={t_ini:.0f}s dur={r['elapsed']:.1f}s | conexiones={c} grupos={n}"
            f" | logrado={r['logrado']:.1f} req/s | por_conexion={reparto} | primera_resp_ms={primera}"
            f" | ok={r['ok']} timeouts={r['timeouts']} transporte={r['transporte']} protocolo={r['protocolo']}"
            f" | prom={r['prom']:.0f}us p50={r['p50']:.0f}us p95={r['p95']:.0f}us p99={r['p99']:.0f}us"
            f" max={r['max']:.0f}us | errores: {err}"
        )
        if any(per for _, _, per in grupos) or len(grupos) > 1:
            linea += "\n  POR_CONEXION | " + " ; ".join(r["detalle"])
        print(linea, flush=True)
        lineas.append(linea)
        errores += r["timeouts"] + r["transporte"] + r["protocolo"]
        time.sleep(a.pausa)
    if a.out:
        with open(a.out, "w", encoding="utf-8") as f:
            f.write("\n".join(lineas) + "\n")
    return 0 if errores == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
