"""Muestra las tablas de calibración de las analógicas guardadas en una JWPLC Basic v3 (NVS «jwcal»), sin escribir nada.

Uso, con la partición ya leída (la lectura reinicia la placa):
  esptool --chip esp32s3 -p COMx read-flash 0x9000 0x5000 nvs.bin
  python -I leer_calibracion_ai.py nvs.bin
«fab» = calibración de fábrica y «ai» = la del usuario. real en mV (o µA) y raw en µV del borne sin corregir.
Solo muestra «jwcal»: el resto de la NVS no se imprime.
"""
import struct
import sys
import zlib

d = open(sys.argv[1], "rb").read()
esp, trozos, indices = {}, {}, {}
for p in range(0, len(d) - 4095, 4096):
    pag = d[p:p + 4096]
    estado = struct.unpack("<I", pag[:4])[0]
    if estado == 0xFFFFFFFF:
        continue
    i = 0
    while i < 126:
        if (pag[32 + i // 4] >> ((i % 4) * 2)) & 3 != 2:  # 2 = escrita
            i += 1
            continue
        e = pag[64 + 32 * i:96 + 32 * i]
        ns, tipo, largo, trozo = e[0], e[1], max(1, e[2]), e[3]
        clave = e[8:24].split(b"\0")[0].decode("latin1")
        if ns == 0 and tipo == 0x01:
            esp[e[24]] = clave
        elif tipo == 0x42:
            n, _, crc = struct.unpack("<HHI", e[24:32])
            datos = pag[96 + 32 * i:96 + 32 * i + n]
            trozos[(ns, clave, trozo)] = (datos, (zlib.crc32(datos, 0xFFFFFFFF) & 0xFFFFFFFF) == crc)
        elif tipo == 0x48:
            indices[(ns, clave)] = (struct.unpack("<I", e[24:28])[0], e[28], e[29])
        i += largo

hubo = False
for (ns, clave), (total, cuantos, desde) in sorted(indices.items()):
    if esp.get(ns) != "jwcal":
        continue
    hubo = True
    partes = [trozos.get((ns, clave, desde + k), (b"", False)) for k in range(cuantos)]
    b = b"".join(x[0] for x in partes)
    print("BLOB | %s | bytes=%d de %d | crc=%s | version=%d"
          % (clave, len(b), total, "bien" if all(x[1] for x in partes) else "MAL", struct.unpack("<I", b[:4])[0]))
    for c in range(4):
        for k in range(2):
            v = struct.unpack("<BBH6i6i", b[4 + (c * 2 + k) * 52:4 + (c * 2 + k + 1) * 52])
            if v[0] or v[1]:
                print("TABLA | %s | AI0_%d | %s | mask=0x%02X reserved=%d shunt=%d" % (clave, c, "mA" if k else "V", *v[:3]))
                for n in range(6):
                    if v[0] >> n & 1:
                        print("PUNTO | %s | AI0_%d | %d | real=%d | raw=%d" % (clave, c, n, v[3 + n], v[9 + n]))
print("LECTURA | %s" % ("bien" if hubo else "no hay calibraciones guardadas"))
