#!/usr/bin/env python3
"""Prueba el autocompletado que ve Arduino IDE 2 (clangd) sobre un sketch del JWPLC Basic.

Arduino IDE 2.3.x usa clangd 14.0.0 sobre el .ino.cpp que genera arduino-cli, con el
compile_commands.json del build. Este script abre ese .ino.cpp (con un texto de prueba
en lugar del original) y pide a clangd ayuda de firma, autocompletado y hover, además
de los errores que publicaría el editor.

Uso:
  arduino-cli compile -b jwplc_local:esp32:jwplcbasic --build-path BUILD SKETCH
  CLANGD=/ruta/clangd-14 QDRIVER=/ruta/xtensa-esp32-elf-g++ \\
    python3 probar_clangd.py BUILD/sketch/SKETCH.ino.cpp TEXTO.cpp \\
      '[["sig",12,15],["comp",14,16],["hover",12,4]]'

Cada consulta es [tipo, línea, columna] (desde 0) sobre TEXTO.cpp; ["espera", S, 0] espera S
segundos (la lista trae la documentación cuando clangd terminó de indexar el preámbulo). Con FILTRO=Q0 la
lista de autocompletado muestra solo las sugerencias que empiezan así y su posición;
con CRUDO=1 imprime además cada sugerencia tal como la manda clangd.
"""
import json, os, subprocess, sys, time

ino_cpp, texto, consultas = sys.argv[1], sys.argv[2], json.loads(sys.argv[3])
build = os.path.dirname(os.path.dirname(os.path.abspath(ino_cpp)))
p = subprocess.Popen([os.environ.get("CLANGD", "clangd"), f"--compile-commands-dir={build}",
                      f"--query-driver={os.environ.get('QDRIVER', '')}", "--log=error",
                      "--header-insertion=never", "--limit-results=40"],
                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
nid, errores = [0], set()

def enviar(metodo, params, aviso=False):
    msg = {"jsonrpc": "2.0", "method": metodo, "params": params}
    if not aviso:
        nid[0] += 1
        msg["id"] = nid[0]
    b = json.dumps(msg).encode()
    p.stdin.write(b"Content-Length: %d\r\n\r\n" % len(b) + b)
    p.stdin.flush()
    return nid[0]

def recibir():
    cab = {}
    while True:
        linea = p.stdout.readline().decode().strip()
        if not linea:
            break
        k, v = linea.split(":", 1)
        cab[k] = v
    return json.loads(p.stdout.read(int(cab["Content-Length"])))

def esperar(i):
    while True:
        m = recibir()
        if m.get("method") == "textDocument/publishDiagnostics":
            for d in m["params"]["diagnostics"]:
                errores.add((d["range"]["start"]["line"], d["message"].split("\n")[0][:120]))
        if m.get("id") == i and "method" not in m:
            return m.get("result")

def texto_doc(d):
    return (d.get("value", "") if isinstance(d, dict) else (d or "")).replace("\n", " | ")

uri = "file://" + os.path.abspath(ino_cpp)
esperar(enviar("initialize", {"processId": None, "rootUri": None, "capabilities": {"textDocument": {
    "completion": {"completionItem": {"documentationFormat": ["plaintext"]}},
    "signatureHelp": {"signatureInformation": {"documentationFormat": ["plaintext"]}},
    "hover": {"contentFormat": ["plaintext"]}}}}))
enviar("initialized", {}, True)
enviar("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp", "version": 1,
                                                 "text": open(texto).read()}}, True)
for tipo, l, c in consultas:
    pos = {"textDocument": {"uri": uri}, "position": {"line": l, "character": c}}
    if tipo == "sig":
        r = esperar(enviar("textDocument/signatureHelp", pos)) or {}
        print(f"== ayuda de firma {l}:{c}")
        for s in r.get("signatures", []):
            print("   ", s["label"])
            if s.get("documentation"):
                print("      ", texto_doc(s["documentation"])[:300])
    elif tipo == "comp":
        r = esperar(enviar("textDocument/completion", pos))
        items = r["items"] if isinstance(r, dict) else (r or [])
        filtro = os.environ.get("FILTRO")
        print(f"== autocompletado {l}:{c} ({len(items)} sugerencias)")
        for k, it in enumerate(items if os.environ.get("FILTRO") else items[:25]):
            nombre = it["label"].strip()
            if filtro and not nombre.startswith(filtro):
                continue
            print(json.dumps(it)[:300]) if os.environ.get("CRUDO") else None; print(f"    {k:2d} {nombre[:30]:30s} {(it.get('detail') or '')[:22]:22s} {texto_doc(it.get('documentation'))[:70]}")
    elif tipo == "espera":
        time.sleep(l)  # da tiempo a clangd para indexar el preámbulo (docs en la lista)
    elif tipo == "hover":
        r = esperar(enviar("textDocument/hover", pos)) or {}
        print(f"== hover {l}:{c}\n    ", texto_doc(r.get("contents", {}))[:400])
time.sleep(3)
esperar(enviar("textDocument/hover", {"textDocument": {"uri": uri}, "position": {"line": 0, "character": 0}}))
print("== errores publicados")
for e in sorted(errores):
    print("   ", e)
p.kill()
