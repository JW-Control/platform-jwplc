#!/usr/bin/env python3
"""Anota cuándo aparece y desaparece el USB de una JWPLC Basic v3 (A22-16). No abre el puerto ni reinicia la placa.

Uso: python usb_visible.py --mac 44:BD:8D:E8:AC:D0 --segundos 900 [--log archivo.txt]

Cada línea da la hora, el estado y cuánto duró el estado anterior. La precisión es la de una consulta a Windows: el
programa informa al final la más larga que hizo.
"""
import argparse
import sys
import time
from datetime import datetime

from serial.tools import list_ports


def buscar(mac):
    for p in list_ports.comports():
        if p.vid == 0x303A and (p.serial_number or "").upper().replace("-", ":") == mac:
            return p.device
    return None


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--mac", required=True)
    a.add_argument("--segundos", type=float, default=900)
    a.add_argument("--log")
    o = a.parse_args()
    mac = o.mac.upper().replace("-", ":")
    salida = open(o.log, "a", encoding="utf-8") if o.log else None

    def decir(texto):
        linea = f"{datetime.now():%H:%M:%S.%f}"[:-3] + " | " + texto
        print(linea, flush=True)
        if salida:
            salida.write(linea + "\n")
            salida.flush()

    inicio = cambio = time.perf_counter()
    estado = buscar(mac)
    decir(f"INICIO | {estado or 'sin puerto'}")
    peor = 0.0
    veces = 0
    try:
        while time.perf_counter() - inicio < o.segundos:
            t = time.perf_counter()
            ahora = buscar(mac)
            fin = time.perf_counter()
            peor = max(peor, fin - t)
            if ahora != estado:
                veces += 1
                decir(f"{'APARECE ' + ahora if ahora else 'DESAPARECE'} | antes: {estado or 'sin puerto'} durante {fin - cambio:.3f} s")
                estado, cambio = ahora, fin
            time.sleep(0.005)
    except KeyboardInterrupt:
        pass
    decir(f"FIN | {estado or 'sin puerto'} | cambios={veces} | consulta mas larga={peor * 1000:.0f} ms")
    return 0


if __name__ == "__main__":
    sys.exit(main())
