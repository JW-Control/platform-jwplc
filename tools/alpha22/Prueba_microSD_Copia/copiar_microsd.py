"""Copia a la PC toda la microSD de un JWPLC Basic v3 con el sketch Prueba_microSD_Copia.

Uso: python copiar_microsd.py COM19 <carpeta nueva>
Termina con «COPIA | OK» solo si cada archivo llego completo; cada trozo se comprueba con su CRC.
"""
import os
import sys
import time
import zlib

TROZO = 2048
INTENTOS = 5


def linea(p):
    return p.readline().decode("utf-8", "replace").rstrip("\r\n")


def listar(p):
    p.reset_input_buffer()
    p.write(b"L\n")
    carpetas, archivos, visto, tope = [], [], False, time.time() + 120
    while time.time() < tope:
        t = linea(p)
        if t.startswith("LISTO"):
            visto = True
            print(t)
            if "microSD=1" not in t:
                raise SystemExit("COPIA | FALLA | la microSD no esta lista")
        elif not visto:
            continue
        elif t.startswith("D | "):
            carpetas.append(t[4:])
        elif t.startswith("F | "):
            tam, ruta = t[4:].split(" | ", 1)
            archivos.append((ruta, int(tam)))
        elif t.startswith("E | "):
            print(t)
        elif t.startswith("FIN | "):
            cuantos, fallas = (int(x) for x in t[6:].split(" | "))
            if fallas or cuantos != len(carpetas) + len(archivos):
                raise SystemExit("COPIA | FALLA | la lista llego incompleta: " + t)
            return carpetas, archivos
    raise SystemExit("COPIA | FALLA | sin lista en 2 minutos")


def trozo(p, ruta, pos, largo):
    for _ in range(INTENTOS):
        p.reset_input_buffer()
        p.write(f"G {pos} {largo} {ruta}\n".encode("utf-8"))
        t = linea(p)
        partes = t.split(" | ")
        try:
            if partes[0] == "B":
                datos = bytes.fromhex(partes[3])
                if len(datos) == int(partes[1]) == largo and zlib.crc32(datos) == int(partes[2], 16):
                    return datos
        except (IndexError, ValueError):
            pass
        time.sleep(0.2)
    raise OSError(f"{ruta} en {pos}: {t[:60]}")


def local(destino, ruta):
    partes = [x for x in ruta.split("/") if x]
    if any(x in (".", "..") or "\\" in x or ":" in x for x in partes):
        raise OSError("nombre no permitido: " + ruta)
    return os.path.join(destino, *partes)


def main():
    import serial

    puerto, destino = sys.argv[1], sys.argv[2]
    os.makedirs(destino)  # falla si ya existe: nunca pisa una copia anterior
    with serial.Serial(puerto, 115200, timeout=3) as p:
        time.sleep(3)
        carpetas, archivos = listar(p)
        for c in carpetas:
            os.makedirs(local(destino, c), exist_ok=True)
        malos = 0
        for ruta, tam in archivos:
            try:
                with open(local(destino, ruta), "xb") as f:
                    for pos in range(0, tam, TROZO):
                        f.write(trozo(p, ruta, pos, min(TROZO, tam - pos)))
                print(f"BIEN | {tam} | {ruta}")
            except OSError as e:
                malos += 1
                print(f"MAL | {tam} | {ruta} | {e}")
    total = sum(t for _, t in archivos)
    print(f"COPIA | {'OK' if not malos else 'FALLA'} | archivos={len(archivos)} carpetas={len(carpetas)} bytes={total} malos={malos}")
    return 1 if malos else 0


if __name__ == "__main__":
    sys.exit(main())
