"""WiFi de la v2 y la v3 con la misma red, la misma PC y a la misma hora, una placa por vez (Prueba_WiFi_Pareja).

Uso: python -I wifi_pareja.py <COM v3> <COM v2> <archivo con la red y la clave> [vueltas=3] [segundos UDP=60]
El archivo es el prueba_wifi_cred.h que git ignora. La red y la clave se leen de ahí y no se imprimen ni se guardan.
Orden: v3 v2, v2 v3, v3 v2... Abre los puertos sin DTR/RTS para no reiniciar las placas.
"""
import re
import socket
import struct
import sys
import threading
import time

import serial

puertos = {"v3": sys.argv[1], "v2": sys.argv[2]}
texto = open(sys.argv[3], encoding="utf-8").read()
VUELTAS = int(sys.argv[4]) if len(sys.argv) > 4 else 3
SEG_UDP = float(sys.argv[5]) if len(sys.argv) > 5 else 60.0
SEG_TCP = 10.0


def dato(nombre):
    m = re.search(r'#define\s+%s\s+"((?:[^"\\]|\\.)*)"' % nombre, texto)
    if not m:
        sys.exit("No encuentro %s en el archivo" % nombre)
    return re.sub(r"\\(.)", r"\1", m.group(1))


RED, CLAVE = dato("PRUEBA_WIFI_RED"), dato("PRUEBA_WIFI_CLAVE")


def abrir(com):
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = com, 115200, 0.2
    s.dtr = s.rts = False
    s.open()
    return s


def pedir(s, orden, espera, plazo):
    """Manda una orden y espera su respuesta. Si no llega, manda una línea vacía: si entonces aparece, la placa sí
    cumplió la orden y la respuesta estaba retenida en el USB."""
    pendiente = s.read(s.in_waiting or 0).decode("utf-8", "replace").strip()
    if pendiente:
        print("!! LLEGO SIN PEDIR (%s):" % s.port, pendiente, flush=True)
    t0 = time.time()
    s.write((orden + "\n").encode("utf-8"))
    for intento in range(2):
        fin = time.time() + (plazo if intento == 0 else 3)
        while time.time() < fin:
            linea = s.readline().decode("utf-8", "replace").strip()
            if "Guru" in linea or "rst:" in linea:
                print("!! REINICIO (%s):" % s.port, linea, flush=True)
            if linea.startswith("PAREJA |") and any(e in linea for e in espera):
                if intento:
                    print("!! RESPUESTA RETENIDA (%s) %s: salio a los %.1f s, tras la linea vacia"
                          % (s.port, orden.split("\t")[0], time.time() - t0), flush=True)
                    time.sleep(0.3)
                    s.reset_input_buffer()
                return linea
        if intento == 0:
            s.write(b"\n")
    print("!! SIN RESPUESTA (%s) %s" % (s.port, orden.split("\t")[0]), flush=True)
    return None


def pct(v, p):
    v = sorted(v)
    return v[min(len(v) - 1, int(len(v) * p))] if v else 0.0


def udp(ip, seg, ritmo=200.0, largo=512):
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("", 0))
    sock.settimeout(0.2)
    ida, fin = [], [False]
    vistos = set()

    def recibir():
        while not fin[0]:
            try:
                d, _ = sock.recvfrom(2048)
            except socket.timeout:
                continue
            except OSError:
                continue
            seq, t = struct.unpack("<Id", d[:12])
            ms = (time.perf_counter() - t) * 1000.0
            if seq not in vistos and ms <= 1000.0:
                vistos.add(seq)
                ida.append(ms)

    h = threading.Thread(target=recibir, daemon=True)
    h.start()
    relleno, n = b"\x55" * (largo - 12), 0
    t0 = prox = time.perf_counter()
    while time.perf_counter() - t0 < seg:
        ahora = time.perf_counter()
        if ahora >= prox:
            sock.sendto(struct.pack("<Id", n, ahora) + relleno, (ip, 5005))
            n += 1
            prox += 1.0 / ritmo
            if prox < ahora - 1.0:
                prox = ahora
        time.sleep(0.001)
    time.sleep(1.2)
    fin[0] = True
    h.join()
    sock.close()
    return n, ida


def tcp(ip, modo, seg):
    c = socket.create_connection((ip, 5006), timeout=5)
    c.settimeout(3)
    c.sendall(modo)
    total, bloque = 0, b"\x55" * 1460
    t0 = time.perf_counter()
    try:
        while time.perf_counter() - t0 < seg:
            total += c.send(bloque) if modo == b"R" else len(c.recv(16384))
    except OSError as e:
        print("TCP cortado:", type(e).__name__, flush=True)
    dt = time.perf_counter() - t0
    c.close()
    time.sleep(3.5)
    return total * 8 / dt / 1e6


placas = {k: abrir(v) for k, v in puertos.items()}
time.sleep(3)
for k, s in placas.items():
    pedir(s, "APAGAR", ["APAGADO"], 5)
    if not pedir(s, "ESTADO", ["ESTADO"], 5):
        sys.exit("La placa %s no responde" % k)
    time.sleep(10)
    print("BASE sin WiFi |", k, "|", pedir(s, "ESTADO", ["ESTADO"], 5), flush=True)
suma = {k: {"env": 0, "ida": [], "sube": [], "baja": []} for k in placas}
for v in range(VUELTAS):
    for k in (["v3", "v2"] if v % 2 == 0 else ["v2", "v3"]):
        s = placas[k]
        r = pedir(s, "CONECTAR\t%s\t%s" % (RED, CLAVE), ["CONECTADO", "SIN_RED"], 33)
        print("RED |", v + 1, "|", k, "|", r, flush=True)
        if not r or "ip=" not in r:
            pedir(s, "APAGAR", ["APAGADO"], 5)
            continue
        ip = re.search(r"ip=([\d.]+)", r).group(1)
        time.sleep(3)
        try:
            udp(ip, 2)  # calienta ARP; no cuenta
            pedir(s, "ESTADO", ["ESTADO"], 5)
            n, ida = udp(ip, SEG_UDP)
            print("UDP | %d | %s | enviados=%d | perdidos=%.2f %% | p50=%.1f | p95=%.1f | p99=%.1f | max=%.1f ms"
                  % (v + 1, k, n, 100.0 * (n - len(ida)) / n, pct(ida, .5), pct(ida, .95), pct(ida, .99),
                     max(ida or [0])), flush=True)
            print("LOOP_UDP |", v + 1, "|", k, "|", pedir(s, "ESTADO", ["ESTADO"], 5), flush=True)
            suma[k]["env"] += n
            suma[k]["ida"] += ida
            for modo, nombre in ((b"R", "baja"), (b"S", "sube")):  # baja: PC a la placa; sube: placa a la PC
                m = tcp(ip, modo, SEG_TCP)
                suma[k][nombre].append(m)
                print("TCP | %d | %s | %s=%.2f Mbit/s" % (v + 1, k, nombre, m), flush=True)
                print("LOOP_TCP |", v + 1, "|", k, "|", nombre, "|", pedir(s, "ESTADO", ["ESTADO"], 5), flush=True)
        except OSError as e:
            print("FALLA |", v + 1, "|", k, "|", type(e).__name__, flush=True)
        pedir(s, "APAGAR", ["APAGADO"], 5)
        time.sleep(2)
for k, d in suma.items():
    if d["env"]:
        print("TOTAL | %s | enviados=%d | perdidos=%.2f %% | p50=%.1f | p99=%.1f ms | baja=%s | sube=%s Mbit/s"
              % (k, d["env"], 100.0 * (d["env"] - len(d["ida"])) / d["env"], pct(d["ida"], .5), pct(d["ida"], .99),
                 " ".join("%.1f" % x for x in d["baja"]), " ".join("%.1f" % x for x in d["sube"])), flush=True)
print("PAREJA | FIN", flush=True)
