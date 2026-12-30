"""Maestro Modbus RTU para Prueba_RTU_Delay. Uso: python maestro_rtu.py COMx [segundos]. Necesita pyserial.

Lee HR0 y HR1 del esclavo 2 a 115200 8N1 cada 20 ms y resume cuántas consultas respondió y en cuánto tiempo.
"""
import sys
import time

import serial


def crc16(datos):
    crc = 0xFFFF
    for b in datos:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc.to_bytes(2, "little")


def main():
    puerto = sys.argv[1]
    duracion = float(sys.argv[2]) if len(sys.argv) > 2 else 60
    pedido = bytes([2, 3, 0, 0, 0, 2])
    pedido += crc16(pedido)
    tiempos, sin_respuesta, malas, vueltas = [], 0, 0, set()
    with serial.Serial(puerto, 115200, timeout=0.2) as s:
        fin = time.perf_counter() + duracion
        while time.perf_counter() < fin:
            s.reset_input_buffer()
            t0 = time.perf_counter()
            s.write(pedido)
            r = s.read(9)
            ms = (time.perf_counter() - t0) * 1000
            if len(r) == 9 and r[:3] == bytes([2, 3, 4]) and crc16(r[:7]) == r[7:]:
                tiempos.append(ms)
                vueltas.add(int.from_bytes(r[3:5], "big"))
            elif not r:
                sin_respuesta += 1
            else:
                malas += 1
            time.sleep(max(0, 0.02 - (time.perf_counter() - t0)))
    total = len(tiempos) + sin_respuesta + malas
    print(f"consultas={total} respondidas={len(tiempos)} sin_respuesta={sin_respuesta} malas={malas} vueltas_de_loop={len(vueltas)}")
    if tiempos:
        tiempos.sort()
        n = len(tiempos)
        print(f"ms min={tiempos[0]:.1f} prom={sum(tiempos) / n:.1f} p99={tiempos[int(n * 0.99)]:.1f} max={tiempos[-1]:.1f}")


if __name__ == "__main__":
    main()
