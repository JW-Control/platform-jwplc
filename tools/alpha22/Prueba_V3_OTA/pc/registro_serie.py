#!/usr/bin/env python3
"""Registra el puerto serie con la hora de la PC y lo reabre solo cuando la placa se reinicia (USB nativo del S3).

  python -I registro_serie.py COM19 salida.log 300

Al final imprime los huecos de mas de 3 s entre dos lineas VIVO: tiempo con el programa detenido.
"""
import re
import sys
import time

import serial

port, path, dur = sys.argv[1], sys.argv[2], float(sys.argv[3])
t0 = time.time()
s, buf, last, gaps = None, b"", None, []
with open(path, "a", encoding="utf-8") as f:
    def note(text):
        line = "%s +%8.2f | %s" % (time.strftime("%H:%M:%S"), time.time() - t0, text)
        print(line, flush=True)
        f.write(line + "\n")
        f.flush()

    while time.time() - t0 < dur:
        try:
            if s is None:
                s = serial.Serial()
                s.port, s.baudrate, s.timeout = port, 115200, 0.2
                s.dtr = s.rts = False  # no reiniciar la placa al abrir
                s.open()
                note("PC | puerto abierto")
            buf += s.read(s.in_waiting or 1)
        except (serial.SerialException, OSError):
            if s is not None:
                note("PC | puerto cerrado (la placa se reinicio)")
                try:
                    s.close()
                except Exception:
                    pass
            s, buf = None, b""
            time.sleep(0.1)
            continue
        while b"\n" in buf:
            raw, buf = buf.split(b"\n", 1)
            line = raw.decode("utf-8", "replace").strip()
            if not line:
                continue
            m = re.match(r"VIVO \| version=(\S+)", line)
            if m:
                now = time.time()
                if last and now - last[0] > 3:
                    gaps.append((last[1], m.group(1), now - last[0]))
                last = (now, m.group(1))
            note(line)
    for a, b, g in gaps:
        note("PC | programa detenido %.1f s (%s -> %s)" % (g, a, b))
    note("PC | fin")
if s is not None:
    s.close()
