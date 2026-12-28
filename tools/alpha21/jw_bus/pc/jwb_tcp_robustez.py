"""Cliente Modbus TCP FC03/125 a ritmo fijo que RECONECTA solo (pruebas de robustez: cable, energia).

A diferencia de jwb_tcp_carga.py, un timeout o un corte no termina la prueba: se cierra el socket, se marca el
inicio de un corte y se reintenta conectar cada 0,5 s hasta que vuelve a responder. Al final lista cada corte
(inicio, duracion hasta la primera respuesta buena) y las estadisticas de latencia fuera de los cortes.

Uso: python -I jwb_tcp_robustez.py --host 192.168.0.159 --rate 100 --duration 420 [--out archivo.txt]
"""
import argparse
import socket
import struct
import time

QTY = 125


def expected_body() -> bytes:
    return bytes([3, QTY * 2]) + b"".join(struct.pack(">H", (0x1000 + i) & 0xFFFF) for i in range(QTY))


def recv_exact(sock, count):
    data = b""
    while len(data) < count:
        chunk = sock.recv(count - len(data))
        if not chunk:
            raise ConnectionError("conexion cerrada")
        data += chunk
    return data


def pct(v, q):
    if not v:
        return 0.0
    s = sorted(v)
    return s[min(len(s) - 1, int(q * (len(s) - 1)))]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", required=True)
    ap.add_argument("--port", type=int, default=502)
    ap.add_argument("--rate", type=float, default=100.0)
    ap.add_argument("--duration", type=float, default=420.0)
    ap.add_argument("--out")
    a = ap.parse_args()
    body = expected_body()
    interval = 1.0 / a.rate
    t0 = time.perf_counter()
    end = t0 + a.duration
    sock = None
    tid = 0
    sent = ok = timeouts = transport = protocol = connects = 0
    lat = []
    cortes = []  # [inicio_s, fin_s or None, motivo]
    corte = None
    nxt = time.perf_counter()
    last_print = 0.0

    def log(msg):
        print("[%7.1f s] %s" % (time.perf_counter() - t0, msg), flush=True)

    while time.perf_counter() < end:
        if sock is None:
            try:
                sock = socket.create_connection((a.host, a.port), timeout=1.0)
                sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                sock.settimeout(1.0)
                connects += 1
                log("conectado (#%d)" % connects)
                nxt = time.perf_counter()
            except OSError:
                time.sleep(0.5)
                continue
        now = time.perf_counter()
        if now < nxt:
            time.sleep(nxt - now)
        tid = (tid + 1) & 0xFFFF
        req = struct.pack(">HHHBBHH", tid, 0, 6, 1, 3, 0, QTY)
        sent += 1
        t1 = time.perf_counter_ns()
        motivo = None
        try:
            sock.sendall(req)
            hdr = recv_exact(sock, 7)
            rtid, pid, length, unit = struct.unpack(">HHHB", hdr)
            data = recv_exact(sock, length - 1)
            if rtid != tid or pid != 0 or unit != 1 or data != body:
                protocol += 1
                motivo = "protocolo"
            else:
                ok += 1
                if corte is not None:
                    corte[1] = time.perf_counter() - t0
                    log("RECUPERADO tras %.2f s (%s)" % (corte[1] - corte[0], corte[2]))
                    cortes.append(corte)
                    corte = None
                else:
                    lat.append((time.perf_counter_ns() - t1) / 1000.0)
        except socket.timeout:
            timeouts += 1
            motivo = "timeout"
        except (ConnectionError, OSError) as e:
            transport += 1
            motivo = "transporte: %s" % e.__class__.__name__
        if motivo:
            if corte is None:
                corte = [time.perf_counter() - t0, None, motivo]
                log("CORTE (%s)" % motivo)
            try:
                sock.close()
            except OSError:
                pass
            sock = None
            continue
        nxt += interval
        if time.perf_counter() - last_print >= 10:
            last_print = time.perf_counter()
            log("ok=%d enviados=%d cortes=%d" % (ok, sent, len(cortes) + (1 if corte else 0)))
    if sock:
        sock.close()
    if corte is not None:
        cortes.append(corte)
    el = time.perf_counter() - t0
    lines = [
        "ROBUSTEZ | objetivo=%.0f req/s | %.1f s | enviados=%d ok=%d timeouts=%d transporte=%d protocolo=%d conexiones=%d"
        % (a.rate, el, sent, ok, timeouts, transport, protocol, connects),
        "  LATENCIA fuera de cortes | prom=%.0fus p95=%.0fus p99=%.0fus max=%.0fus"
        % (sum(lat) / len(lat) if lat else 0, pct(lat, 0.95), pct(lat, 0.99), max(lat) if lat else 0),
    ]
    for i, (ini, fin, mot) in enumerate(cortes, 1):
        lines.append("  CORTE %d | inicio=%.1f s | %s | %s"
                     % (i, ini, ("recuperado en %.2f s" % (fin - ini)) if fin else "SIN RECUPERAR al final", mot))
    for l in lines:
        print(l, flush=True)
    if a.out:
        with open(a.out, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
