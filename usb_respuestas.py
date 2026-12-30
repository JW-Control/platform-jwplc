"""Cuenta las respuestas que se quedan retenidas en el USB de la v3 (Prueba_V3_USB_Respuestas).

Uso: python -I usb_respuestas.py <COM> [ordenes=6000]
La primera mitad son respuestas simples; en la segunda, 1 de cada 20 escribe antes en la NVS. Abre el puerto sin DTR/RTS.
"""
import random
import sys
import time

import serial

N = int(sys.argv[2]) if len(sys.argv) > 2 else 6000
PLAZO = 0.5
s = serial.Serial()
s.port, s.baudrate, s.timeout = sys.argv[1], 115200, 0.02
s.dtr = s.rts = False
s.open()
time.sleep(1.5)
s.reset_input_buffer()


def esperar(texto, plazo):
    fin = time.perf_counter() + plazo
    while time.perf_counter() < fin:
        if s.readline().decode("utf-8", "replace").strip() == texto:
            return True
    return False


s.write(b"Z\n")
if not esperar("Z", 2):
    s.write(b"Z\n")
    if not esperar("Z", 2):
        sys.exit("La placa no responde")
random.seed(1)
for mitad, nombre in enumerate(("SIMPLE", "CON NVS")):
    bien = retenidas = perdidas = 0
    peor = 0.0
    t0 = time.perf_counter()
    for i in range(N // 2):
        time.sleep(random.random() * 0.004)
        n = mitad * (N // 2) + i
        letra = "N" if mitad and i % 20 == 0 else "P"
        t = time.perf_counter()
        s.write(("%s%d\n" % (letra, n)).encode())
        if esperar("R%d" % n, PLAZO):
            bien += 1
            peor = max(peor, (time.perf_counter() - t) * 1000)
            continue
        s.write(b"Z\n")
        if esperar("R%d" % n, 1):
            retenidas += 1
        else:
            perdidas += 1
        esperar("Z", 0.3)
    print("USB | %s | ordenes=%d | bien=%d | RETENIDAS=%d | perdidas=%d | peor=%.0f ms | %.0f s"
          % (nombre, N // 2, bien, retenidas, perdidas, peor, time.perf_counter() - t0), flush=True)
s.write(b"CUENTAS\n")
fin = time.perf_counter() + 2
while time.perf_counter() < fin:
    linea = s.readline().decode("utf-8", "replace").strip()
    if linea.startswith("CUENTAS"):
        print(linea, "(avisos | cortes recuperados)")
        break
s.close()
