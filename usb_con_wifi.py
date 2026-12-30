"""Respuestas retenidas en el USB de la v3 con la red cargada (sketch Prueba_WiFi_Pareja). Dura unos 2 minutos.

Uso: python -I usb_con_wifi.py <COM v3> <archivo con la red y la clave>
Pide ESTADO (una línea de unos 170 bytes: varios paquetes USB) sin WiFi y con WiFi y 200 paquetes UDP por segundo; seguido y
tras pausas de 3 s. Si no responde en 1 s manda una línea vacía. La clave no se imprime ni se guarda.
"""
import random
import re
import socket
import sys
import threading
import time

import serial

texto = open(sys.argv[2], encoding="utf-8").read()


def dato(nombre):
    m = re.search(r'#define\s+%s\s+"((?:[^"\\]|\\.)*)"' % nombre, texto)
    if not m:
        sys.exit("No encuentro %s en el archivo" % nombre)
    return re.sub(r"\\(.)", r"\1", m.group(1))


red, clave = dato("PRUEBA_WIFI_RED"), dato("PRUEBA_WIFI_CLAVE")
s = serial.Serial()
s.port, s.baudrate, s.timeout = sys.argv[1], 115200, 0.02
s.dtr = s.rts = False
s.open()
time.sleep(3)


def esperar(texto_ok, plazo):
    fin = time.perf_counter() + plazo
    acumulado = b""
    while time.perf_counter() < fin:
        acumulado += s.read(s.in_waiting or 1)
        while b"\n" in acumulado:
            linea, acumulado = acumulado.split(b"\n", 1)
            linea = linea.decode("utf-8", "replace").strip()
            if any(t in linea for t in texto_ok):
                return linea, len(acumulado)
    return None, len(acumulado)


def fase(nombre, seg, pausa):
    bien = retenidas = perdidas = 0
    peor, trozos = 0.0, []
    fin = time.perf_counter() + seg
    while time.perf_counter() < fin:
        time.sleep(pausa())
        s.reset_input_buffer()
        t = time.perf_counter()
        s.write(b"ESTADO\n")
        linea, sobra = esperar(("| ESTADO",), 1.0)
        if linea:
            bien += 1
            peor = max(peor, (time.perf_counter() - t) * 1000)
            continue
        trozos.append(sobra)  # bytes que sí llegaron de la línea incompleta
        s.write(b"\n")
        fin2, hay = time.perf_counter() + 1.5, b""
        while time.perf_counter() < fin2:
            hay += s.read(s.in_waiting or 1)
        if b"ram=" in hay or b"ESTADO" in hay:
            retenidas += 1
        else:
            perdidas += 1
    print("USB | %s | bien=%d | RETENIDAS=%d | perdidas=%d | peor=%.0f ms | bytes llegados al fallar=%s"
          % (nombre, bien, retenidas, perdidas, peor, trozos[:12]), flush=True)


random.seed(2)
rapido, lento = (lambda: random.random() * 0.03), (lambda: 3.0)
fase("SIN WIFI, SEGUIDO", 15, rapido)
fase("SIN WIFI, PAUSAS", 15, lento)
s.reset_input_buffer()
s.write(("CONECTAR\t%s\t%s\n" % (red, clave)).encode("utf-8"))
r, _ = esperar(("CONECTADO", "SIN_RED"), 20)
if not r:
    print("!! CONECTAR sin respuesta en 20 s", flush=True)
    s.write(b"\n")
    r, _ = esperar(("CONECTADO", "SIN_RED"), 3)
print("RED |", r, flush=True)
if r and "ip=" in r:
    ip = re.search(r"ip=([\d.]+)", r).group(1)
    parar = threading.Event()

    def carga():
        u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        while not parar.is_set():
            u.sendto(b"\x55" * 512, (ip, 5005))
            time.sleep(0.005)
        u.close()

    h = threading.Thread(target=carga, daemon=True)
    h.start()
    fase("CON WIFI, SEGUIDO", 30, rapido)
    fase("CON WIFI, PAUSAS", 45, lento)
    parar.set()
    h.join()
s.write(b"APAGAR\n")
esperar(("APAGADO",), 5)
s.close()
print("USB | FIN", flush=True)
