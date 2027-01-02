#!/usr/bin/env python3
"""Marcos de pila grandes de un .elf de la v3. Sale con 1 si una función pasa del límite.

Uso: python3 tools/alpha22/marcos_pila.py programa.ino.elf [limite]   (límite de fábrica: 2048 B)
El objdump sale de JWPLC_OBJDUMP o de las herramientas esp-x32 de Arduino.
"""
import glob
import os
import re
import subprocess
import sys

elf = sys.argv[1]
limit = int(sys.argv[2]) if len(sys.argv) > 2 else 2048
base = os.environ.get("LOCALAPPDATA")
root = os.path.join(base, "Arduino15") if base else os.path.expanduser("~/.arduino15")
found = glob.glob(os.path.join(root, "packages/*/tools/esp-x32/*/bin/xtensa-esp32s3-elf-objdump*"))
objdump = os.environ.get("JWPLC_OBJDUMP") or (found[0] if found else sys.exit("falta objdump: defina JWPLC_OBJDUMP"))

frames = {}
name = ""
for line in subprocess.run([objdump, "-d", "-C", elf], capture_output=True, text=True, check=True).stdout.splitlines():
    head = re.match(r"^[0-9a-f]+ <(.*)>:", line)
    if head:
        name = head[1]
        continue
    if "-0x" in name:  # datos entre funciones: no son instrucciones
        continue
    entry = re.search(r"\tentry\ta1, (0x[0-9a-f]+|\d+)", line)
    if entry:
        frames[name] = max(frames.get(name, 0), int(entry[1], 0))

if not frames:
    sys.exit("no se leyó ninguna función")
top = sorted(frames.items(), key=lambda f: -f[1])
for fn, size in top[:12]:
    print(f"{size:6d} B  {fn[:110]}")
bad = [f for f in top if f[1] > limit]
print(f"MARCOS_PILA={'FAIL' if bad else 'PASS'} (límite {limit} B)")
sys.exit(1 if bad else 0)
