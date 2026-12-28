"""Carga WiFi para el banco JW-Bus + OpenPLC (JWB_WIFI=1): manda paquetes UDP al eco del maestro y mide
respuestas perdidas y tiempo de ida y vuelta.

Uso: python -I jwb_wifi_carga.py <IP del maestro> [segundos=300] [paquetes/s=200] [bytes=512] [prefijo]
La IP sale en la linea «WIFI | conectado IP=...» del maestro. Imprime un resumen cada 10 s y uno FINAL; con
<prefijo> lo guarda tambien en <prefijo>.wifi.log.
"""
import socket
import struct
import sys
import threading
import time

ip = sys.argv[1]
DURATION = float(sys.argv[2]) if len(sys.argv) > 2 else 300.0
RATE = float(sys.argv[3]) if len(sys.argv) > 3 else 200.0
SIZE = max(16, int(sys.argv[4])) if len(sys.argv) > 4 else 512
PREFIX = sys.argv[5] if len(sys.argv) > 5 else None
PORT = 5005
LATE_S = 1.0  # sin respuesta tras 1 s = perdido

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.bind(("", 0))
sock.settimeout(0.2)
sent_at = {}
lock = threading.Lock()
rtts = []  # ms, por ventana
tot_rtts = []
stop = False
log = open(PREFIX + ".wifi.log", "w", encoding="utf-8") if PREFIX else None


def out(line):
    print(line, flush=True)
    if log:
        log.write(line + "\n")
        log.flush()


def receiver():
    while not stop:
        try:
            data, _ = sock.recvfrom(2048)
        except socket.timeout:
            continue
        except OSError:
            break
        if len(data) < 12:
            continue
        seq, t = struct.unpack("<Id", data[:12])
        now = time.perf_counter()
        with lock:
            if sent_at.pop(seq, None) is not None:
                ms = (now - t) * 1000.0
                rtts.append(ms)
                tot_rtts.append(ms)


def pct(v, p):
    if not v:
        return 0.0
    v = sorted(v)
    return v[min(len(v) - 1, int(len(v) * p))]


def summary(tag, n_sent, n_lost, v):
    out(
        "WIFI-PC %s | enviados=%d respondidos=%d perdidos=%d (%.2f %%) | ida y vuelta p50=%.1f p95=%.1f p99=%.1f max=%.1f ms"
        % (tag, n_sent, len(v), n_lost, 100.0 * n_lost / n_sent if n_sent else 0.0, pct(v, 0.5), pct(v, 0.95),
           pct(v, 0.99), max(v) if v else 0.0)
    )


threading.Thread(target=receiver, daemon=True).start()
pad = b"\x55" * (SIZE - 12)
seq = 0
win_sent = win_lost = tot_sent = tot_lost = 0
t0 = time.perf_counter()
next_send = t0
next_print = t0 + 10.0
out("WIFI-PC | %s:%d | %.0f paquetes/s de %d bytes | %.0f s" % (ip, PORT, RATE, SIZE, DURATION))
while True:
    now = time.perf_counter()
    if now - t0 >= DURATION:
        break
    if now >= next_send:
        with lock:
            sent_at[seq] = now
        sock.sendto(struct.pack("<Id", seq, now) + pad, (ip, PORT))
        seq += 1
        win_sent += 1
        tot_sent += 1
        next_send += 1.0 / RATE
        if next_send < now - 1.0:  # la PC se atraso: no mandar en rafaga
            next_send = now
    with lock:
        old = [k for k, t in sent_at.items() if now - t > LATE_S]
        for k in old:
            del sent_at[k]
    win_lost += len(old)
    tot_lost += len(old)
    if now >= next_print:
        with lock:
            v, rtts[:] = list(rtts), []
        summary("PARCIAL", win_sent, win_lost, v)
        win_sent = win_lost = 0
        next_print += 10.0
    time.sleep(min(0.001, max(0.0, next_send - time.perf_counter())))

time.sleep(LATE_S + 0.2)
with lock:
    tot_lost += len(sent_at)
    sent_at.clear()
stop = True
summary("FINAL", tot_sent, tot_lost, tot_rtts)
