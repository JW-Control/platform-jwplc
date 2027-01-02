"""Captura maestro y esclavo (por defecto COM3 y COM7) hasta la linea FINAL del maestro.

Uso: python -I jwb_capture.py <prefijo de logs> [puerto maestro] [puerto esclavo] [puerto esclavo 2] [...]
Requiere pyserial. Abre los puertos sin tocar DTR/RTS para no reiniciar las placas.
"""
import sys
import threading
import time

import serial

prefix = sys.argv[1]
MASTER_PORT = sys.argv[2] if len(sys.argv) > 2 else "COM3"
SLAVE_PORT = sys.argv[3] if len(sys.argv) > 3 else "COM7"
OTROS_ESCLAVOS = sys.argv[4:]  # segundo esclavo en adelante: .slave2.log, .slave3.log, ...
TIMEOUT_S = 360  # minimo; despues sigue mientras el maestro imprima (PARCIAL cada 10 s)
# Con JWB_QUIET=1 el maestro no imprime PARCIAL: jwb_run.sh pasa la duracion de la corrida en JWB_DURACION_S para
# no cortar antes de la linea FINAL (28/12, fin30 se corto a los 360 s).
import os
TIMEOUT_S = max(TIMEOUT_S, int(os.environ.get("JWB_DURACION_S", "0") or 0) + 180)
IDLE_S = 90  # sin lineas del maestro durante IDLE_S tras TIMEOUT_S -> se corta
MAX_S = 4 * 3600
last_master = [time.time()]
stop = threading.Event()
final_at = []  # instante de la linea FINAL del maestro
AFTER_FINAL_S = 4  # los esclavos imprimen su resumen tras 2 s de bus en silencio


def capture(port, path, is_master):
    s = serial.Serial()
    s.port = port
    s.baudrate = 115200
    s.timeout = 0.5
    s.dtr = False  # no resetear la placa al abrir
    s.rts = False
    s.open()
    with open(path, "w", encoding="utf-8") as f:
        while not stop.is_set():
            line = s.readline().decode("utf-8", "replace").rstrip()
            if not line:
                continue
            f.write(line + "\n")
            if is_master:
                last_master[0] = time.time()
            f.flush()
            if is_master and ("PARCIAL" in line or "FINAL" in line or "MASTER" in line or "FAIL" in line
                              or line.startswith(("DESGLOSE", "PICO", "MASTER-ISR", "SISTEMA", "RUNTIME", "GAP | tareas", "GAP | pantalla", "JWB_FULL", "PERIODO", "TAREA", "WIFI"))):
                print(line, flush=True)
            if is_master and line.startswith("FINAL"):
                final_at.append(time.time())
    s.close()


threads = [
    threading.Thread(target=capture, args=(MASTER_PORT, prefix + ".master.log", True)),
    threading.Thread(target=capture, args=(SLAVE_PORT, prefix + ".slave.log", False)),
]
for i, puerto in enumerate(OTROS_ESCLAVOS, start=2):
    threads.append(threading.Thread(target=capture, args=(puerto, "%s.slave%d.log" % (prefix, i), False)))
for t in threads:
    t.start()
t0 = time.time()
while time.time() - t0 < MAX_S and (time.time() - t0 < TIMEOUT_S or time.time() - last_master[0] < IDLE_S):
    if final_at and time.time() - final_at[0] >= AFTER_FINAL_S:
        break
    time.sleep(0.5)
if not final_at:
    print("SIN LINEA FINAL tras %d s" % (time.time() - t0), flush=True)
stop.set()
for t in threads:
    t.join()
try:
    with open(prefix + ".slave.log", encoding="utf-8") as f:
        tail = [l.rstrip() for l in f if l.startswith("SLAVE")][-1:]
    for l in tail:
        print("ultimo esclavo: " + l)
except Exception:
    pass
