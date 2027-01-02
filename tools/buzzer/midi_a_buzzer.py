#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
midi_a_buzzer.py · JW Control
Convierte un archivo MIDI en hasta 4 voces para JWPLC_Buzzer.play(v1, v2, v3, v4).

Solo usa Python 3 (sin librerías extra). Uso en Windows (PowerShell):

  python midi_a_buzzer.py cancion.mid
  python midi_a_buzzer.py cancion.mid --sketch          # además arma un sketch listo para subir
  python midi_a_buzzer.py cancion.mid --pistas          # lista pistas y canales para elegir
  python midi_a_buzzer.py cancion.mid --melodia 2 --quitar 4,5 --transponer 12 --wav

Cómo reparte las notas (en cada instante suenan como máximo 4):
  voz 1 = melodía: la nota más aguda (o la de la pista/canal de --melodia)
  voz 2 = bajo:    la nota más grave
  voces 3 y 4 =    las que quedan, por fuerza (velocity) y luego por altura
La batería (canal 10 del MIDI) se descarta siempre.

Salida: <nombre>.h con los 4 arreglos (const) y, con --sketch, una carpeta <nombre>/ con
<nombre>.ino que la toca en bucle (OK toca, DOWN cambia arpegio/mezcla, ESC detiene).
Con --wav escribe una vista previa <nombre>.wav (mezcla como la del JWPLC, sin el buzzer).
"""
import argparse
import math
import os
import re
import struct
import sys
import wave

VOCES = 4
NOMBRES_VOZ = ["MELODIA", "BAJO", "VOZ3", "VOZ4"]

# ------------------------------------------------------------------ lectura del MIDI


def _vlq(data, i):
    v = 0
    while True:
        b = data[i]
        i += 1
        v = (v << 7) | (b & 0x7F)
        if not b & 0x80:
            return v, i


def leer_midi(ruta):
    data = open(ruta, "rb").read()
    if data[:4] != b"MThd":
        raise SystemExit("No es un archivo MIDI (falta MThd).")
    hlen, fmt, ntr, div = struct.unpack(">IHHH", data[4:14])
    if div & 0x8000:
        raise SystemExit("MIDI con tiempo SMPTE: no soportado (pocas veces se usa).")
    i = 8 + hlen
    notas, tempos, nombres = [], [], {}
    for pista in range(ntr):
        while data[i:i + 4] != b"MTrk":  # saltar bloques desconocidos
            if i + 8 > len(data):
                break
            i += 8 + struct.unpack(">I", data[i + 4:i + 8])[0]
        if data[i:i + 4] != b"MTrk":
            break
        tlen = struct.unpack(">I", data[i + 4:i + 8])[0]
        j, fin = i + 8, i + 8 + tlen
        i = fin
        t, estado = 0, 0
        abiertas = {}  # (canal, nota) -> [(inicio, vel), ...]
        while j < fin:
            dt, j = _vlq(data, j)
            t += dt
            b = data[j]
            if b == 0xFF:  # meta
                tipo = data[j + 1]
                ln, k = _vlq(data, j + 2)
                cuerpo = data[k:k + ln]
                j = k + ln
                if tipo == 0x51 and ln == 3:
                    tempos.append((t, (cuerpo[0] << 16) | (cuerpo[1] << 8) | cuerpo[2]))
                elif tipo == 0x03:
                    nombres[pista] = cuerpo.decode("latin-1", "replace").strip()
                elif tipo == 0x2F:
                    break
                continue
            if b in (0xF0, 0xF7):  # sysex
                ln, k = _vlq(data, j + 1)
                j = k + ln
                continue
            if b & 0x80:
                estado = b
                j += 1
            ev, canal = estado & 0xF0, estado & 0x0F
            if ev in (0xC0, 0xD0):
                j += 1
                continue
            d1, d2 = data[j], data[j + 1]
            j += 2
            if ev == 0x90 and d2 > 0:
                abiertas.setdefault((canal, d1), []).append((t, d2))
            elif ev == 0x80 or (ev == 0x90 and d2 == 0):
                pila = abiertas.get((canal, d1))
                if pila:
                    t0, vel = pila.pop(0)
                    if t > t0:
                        notas.append(dict(ini=t0, fin=t, nota=d1, vel=vel, pista=pista, canal=canal + 1))
        for (canal, nota), pila in abiertas.items():  # notas sin apagar: hasta el fin de la pista
            for t0, vel in pila:
                if t > t0:
                    notas.append(dict(ini=t0, fin=t, nota=nota, vel=vel, pista=pista, canal=canal + 1))
    return notas, tempos, div, nombres


def ticks_a_ms(tempos, div):
    mapa = sorted(tempos) or [(0, 500000)]
    if mapa[0][0] != 0:
        mapa.insert(0, (0, 500000))
    tramos, ms = [], 0.0
    for k, (t, us) in enumerate(mapa):
        tramos.append((t, ms, us))
        if k + 1 < len(mapa):
            ms += (mapa[k + 1][0] - t) * us / div / 1000.0

    def conv(tick):
        lo = 0
        for k, tr in enumerate(tramos):
            if tr[0] <= tick:
                lo = k
        t, ms0, us = tramos[lo]
        return ms0 + (tick - t) * us / div / 1000.0

    return conv


# ------------------------------------------------------------------ reparto en voces


def frec(nota):
    return int(round(440.0 * 2 ** ((nota - 69) / 12.0)))


def repartir(notas, melodia=None, rejilla=10):
    """Devuelve 4 listas de (frecuencia, ms) que suman lo mismo."""
    if not notas:
        raise SystemExit("El MIDI no tiene notas (o se quitaron todas).")
    q = lambda ms: int(round(ms / rejilla)) * rejilla
    for k, n in enumerate(notas):
        n["id"] = k
        n["a"], n["b"] = q(n["ms_ini"]), q(n["ms_fin"])
        if n["b"] <= n["a"]:
            n["b"] = n["a"] + rejilla
    cortes = sorted({n["a"] for n in notas} | {n["b"] for n in notas})
    fin_total = cortes[-1]
    # por cada tramo: qué nota lleva cada voz (id o None)
    tramos = []
    previo = [None] * VOCES
    por_inicio = sorted(notas, key=lambda n: n["a"])
    p = 0
    sonando = []
    for k in range(len(cortes) - 1):
        a, b = cortes[k], cortes[k + 1]
        while p < len(por_inicio) and por_inicio[p]["a"] <= a:
            sonando.append(por_inicio[p])
            p += 1
        sonando = [n for n in sonando if n["b"] > a]
        # Misma nota dos veces (p. ej. tras --subir-graves): queda la más fuerte.
        unicas = {}
        for x in sonando:
            if x["nota"] not in unicas or x["vel"] > unicas[x["nota"]]["vel"] or (
                    x["vel"] == unicas[x["nota"]]["vel"] and x["id"] in previo):
                unicas[x["nota"]] = x
        activas = list(unicas.values())
        voz = [None] * VOCES
        if activas:
            es_mel = melodia if melodia else (lambda n: True)
            por_id = {n["id"]: n for n in activas}
            # 1) una nota que ya sonaba se queda en su voz (no se corta ni se repite)
            for s in range(VOCES):
                if previo[s] is not None and previo[s] in por_id:
                    voz[s] = por_id[previo[s]]
            usadas = {n["id"] for n in voz if n}
            nuevas = [n for n in activas if n["id"] not in usadas]
            # 2) voz 1: la nueva más aguda (de la melodía si se indicó)
            if voz[0] is None:
                cand = [n for n in nuevas if es_mel(n)]
                if cand:
                    mel = max(cand, key=lambda n: (n["nota"], n["vel"]))
                    voz[0] = mel
                    nuevas.remove(mel)
            # 3) voz 2: la nueva más grave
            if voz[1] is None and nuevas:
                bajo = min(nuevas, key=lambda n: (n["nota"], -n["vel"]))
                voz[1] = bajo
                nuevas.remove(bajo)
            # 4) voces 3 y 4: las demás por fuerza y altura; si sobran, se descartan
            nuevas.sort(key=lambda n: (-n["vel"], -n["nota"]))
            for s in (2, 3, 1):
                if voz[s] is None and nuevas:
                    voz[s] = nuevas.pop(0)
        ids = [n["id"] if n else None for n in voz]
        tramos.append((a, b, ids, [frec(n["nota"]) if n else 0 for n in voz]))
        previo = ids
    # Cada voz: unir tramos seguidos de la misma nota (mismo id); silencios juntos
    salida = []
    for s in range(VOCES):
        lista = []
        t = 0
        if cortes[0] > 0:
            lista.append([None, 0, cortes[0]])
        for a, b, ids, fr in tramos:
            ident = ids[s]
            if lista and lista[-1][0] == ident:
                lista[-1][2] += b - a
            else:
                lista.append([ident, fr[s], b - a])
        notas_voz = []
        for ident, f, ms in lista:
            if ident is None:
                f = 0
            while ms > 60000:  # durMs es de 16 bits
                notas_voz.append((f, 60000))
                ms -= 60000
            notas_voz.append((f, ms))
        # silencios seguidos (de notas distintas no pasa, pero por si acaso)
        limpia = []
        for f, ms in notas_voz:
            if limpia and f == 0 and limpia[-1][0] == 0 and limpia[-1][1] + ms <= 60000:
                limpia[-1] = (0, limpia[-1][1] + ms)
            else:
                limpia.append((f, ms))
        salida.append(limpia)
    return salida, fin_total


# ------------------------------------------------------------------ salidas


def ident_c(nombre):
    s = re.sub(r"[^A-Za-z0-9]+", "_", nombre).strip("_").upper()
    if not s or s[0].isdigit():
        s = "CANCION_" + s
    return s


def escribir_h(ruta, base, voces, origen, info):
    lineas = [
        "// %s.h: generado por midi_a_buzzer.py (JW Control) desde %s" % (base, os.path.basename(origen)),
        "// %s" % info,
        "// Uso: JWPLC_Buzzer.play(%s_MELODIA, %s_BAJO, %s_VOZ3, %s_VOZ4, true);" % ((ident_c(base),) * 4),
        "#pragma once",
        "",
    ]
    for s, v in enumerate(voces):
        nombre = "%s_%s" % (ident_c(base), NOMBRES_VOZ[s])
        items = ["{%d, %d}" % (f, ms) for f, ms in v]
        cuerpo = ""
        for k in range(0, len(items), 8):
            cuerpo += "    " + ", ".join(items[k:k + 8]) + ",\n"
        lineas.append("static const JWPLC_BuzzerNote %s[] = {\n%s};\n" % (nombre, cuerpo))
    open(ruta, "w", encoding="utf-8").write("\n".join(lineas))


SKETCH = """/*
  %(base)s: canción convertida con midi_a_buzzer.py desde %(origen)s.

  Botonera:
  - OK:   tocar en bucle (4 voces).
  - DOWN: cambiar de modo (arpegio / mezcla).
  - ESC:  detener.
  - LEFT / RIGHT: bajar / subir volumen.
*/
#include "%(base)s.h"

void setup()
{
    Serial.begin(115200);
    JWPLC_Buzzer.setVolume(32);
    JWPLC_Buttons.clearPendingInput();
    Serial.println("%(base)s: OK para tocar");
}

void loop()
{
    if (JWPLC_Buttons.pressed(BTN_OK))
        JWPLC_Buzzer.play(%(id)s_MELODIA, %(id)s_BAJO, %(id)s_VOZ3, %(id)s_VOZ4, true);

    if (JWPLC_Buttons.pressed(BTN_DOWN))
    {
        const bool mezcla = JWPLC_Buzzer.mode() == JWPLC_BUZZER_MIX;
        JWPLC_Buzzer.setMode(mezcla ? JWPLC_BUZZER_ARPEGGIO : JWPLC_BUZZER_MIX);
        Serial.println(mezcla ? "Modo: arpegio" : "Modo: mezcla");
    }

    if (JWPLC_Buttons.pressed(BTN_ESC))
        JWPLC_Buzzer.stop();

    int delta = 0;
    if (JWPLC_Buttons.pressed(BTN_LEFT))
        delta -= 16;
    if (JWPLC_Buttons.pressed(BTN_RIGHT))
        delta += 16;
    if (delta != 0)
    {
        const int v = (int)JWPLC_Buzzer.volume() + delta;
        JWPLC_Buzzer.setVolume((uint8_t)constrain(v, 0, 255));
        Serial.printf("Volumen: %%u\\n", JWPLC_Buzzer.volume());
    }
}
"""


def escribir_wav(ruta, voces, fs=16000):
    """Vista previa: la misma mezcla que hace el JWPLC (cuadradas sumadas a 16 kHz)."""
    total = sum(ms for _, ms in voces[0])
    n = int(total * fs / 1000) + 1
    buf = [0.0] * n
    for v in voces:
        t = 0
        for f, ms in v:
            if f > 0:
                i0 = int(t * fs / 1000)
                i1 = int((t + ms * 0.9) * fs / 1000)  # 90 % suena, 10 % corte
                per = fs / float(f)
                for i in range(i0, min(i1, n)):
                    if ((i - i0) % per) < per / 2:
                        buf[i] += 1.0
            t += ms
    out = bytearray()
    for x in buf:  # quitar la continua con un pasa altos simple
        out += struct.pack("<h", 0)
    prev_x = prev_y = 0.0
    k = 0.995
    for i, x in enumerate(buf):
        y = x - prev_x + k * prev_y
        prev_x, prev_y = x, y
        struct.pack_into("<h", out, 2 * i, max(-32767, min(32767, int(y * 6000))))
    with wave.open(ruta, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(fs)
        w.writeframes(bytes(out))


# ------------------------------------------------------------------ main


def lista_num(s):
    return {int(x) for x in s.split(",") if x.strip()} if s else set()


def main():
    ap = argparse.ArgumentParser(description="Convierte un MIDI en 4 voces para JWPLC_Buzzer.")
    ap.add_argument("midi")
    ap.add_argument("--nombre", help="nombre de la canción (por defecto, el del archivo)")
    ap.add_argument("--pistas", action="store_true", help="solo listar pistas y canales")
    ap.add_argument("--melodia", help="pistas (n.º) cuya nota más aguda es la melodía, p. ej. 2 o 2,3")
    ap.add_argument("--canal-melodia", help="igual, por canal MIDI (1..16)")
    ap.add_argument("--quitar", help="pistas a ignorar, p. ej. 4,5")
    ap.add_argument("--quitar-canal", help="canales a ignorar (el 10, batería, siempre se ignora)")
    ap.add_argument("--transponer", type=int, default=0, help="semitonos (+12 = una octava arriba)")
    ap.add_argument("--subir-graves", type=int, default=0, metavar="HZ",
                    help="sube de octava las notas por debajo de HZ (el buzzer casi no suena bajo 150-200 Hz)")
    ap.add_argument("--vel-min", type=int, default=0, help="ignora notas más suaves que esto (1..127)")
    ap.add_argument("--velocidad", type=float, default=100, help="%% de velocidad (120 = más rápido)")
    ap.add_argument("--desde", type=float, default=0, help="segundo donde empieza (para recortar)")
    ap.add_argument("--hasta", type=float, default=0, help="segundo donde termina (0 = hasta el final)")
    ap.add_argument("--recortar-solapes", type=int, default=0, metavar="MS",
                    help="en una misma pista, corta la nota anterior si la siguiente empieza hasta MS ms antes de que acabe")
    ap.add_argument("--rejilla", type=int, default=10, help="ms a los que se redondean los tiempos (10)")
    ap.add_argument("--sketch", action="store_true", help="arma también una carpeta con el .ino listo")
    ap.add_argument("--wav", action="store_true", help="vista previa en WAV")
    ap.add_argument("--salida", default=".", help="carpeta de salida")
    a = ap.parse_args()

    notas, tempos, div, nombres = leer_midi(a.midi)
    if a.pistas:
        resumen = {}
        for n in notas:
            r = resumen.setdefault((n["pista"], n["canal"]), [0, 127, 0])
            r[0] += 1
            r[1] = min(r[1], n["nota"])
            r[2] = max(r[2], n["nota"])
        print("pista  canal  notas  rango        nombre")
        for (p, c), (cnt, lo, hi) in sorted(resumen.items()):
            print("%5d  %5d  %5d  %4d-%-4d Hz  %s%s" % (p, c, cnt, frec(lo), frec(hi), nombres.get(p, ""),
                                                      "  (batería: se ignora)" if c == 10 else ""))
        return

    conv = ticks_a_ms(tempos, div)
    quitar, quitar_c = lista_num(a.quitar), lista_num(a.quitar_canal) | {10}
    escala = 100.0 / (a.velocidad or 100)
    sel = []
    for n in notas:
        if n["pista"] in quitar or n["canal"] in quitar_c:
            continue
        ini, fin = conv(n["ini"]), conv(n["fin"])
        if a.desde and fin <= a.desde * 1000:
            continue
        if a.hasta and ini >= a.hasta * 1000:
            continue
        ini = max(ini, a.desde * 1000) - a.desde * 1000
        if a.hasta:
            fin = min(fin, a.hasta * 1000)
        fin -= a.desde * 1000
        if n["vel"] < a.vel_min:
            continue
        nota = n["nota"] + a.transponer
        while a.subir_graves and frec(nota) < a.subir_graves:
            nota += 12  # el buzzer casi no suena abajo de ~150-200 Hz: se sube de octava
        n = dict(n, nota=nota, ms_ini=ini * escala, ms_fin=fin * escala)
        sel.append(n)

    if a.recortar_solapes:
        # Solapes cortos dentro de una misma pista (al editar a mano una nota empieza antes de
        # que acabe la anterior): se corta la anterior donde empieza la siguiente.
        grupos = {}
        for n in sel:
            grupos.setdefault((n["pista"], n["canal"]), []).append(n)
        for g in grupos.values():
            g.sort(key=lambda n: n["ms_ini"])
            for k in range(len(g) - 1):
                sol = g[k]["ms_fin"] - g[k + 1]["ms_ini"]
                if 0 < sol <= a.recortar_solapes and g[k + 1]["ms_ini"] > g[k]["ms_ini"]:
                    g[k]["ms_fin"] = g[k + 1]["ms_ini"]

    melodia = None
    mp, mc = lista_num(a.melodia), lista_num(a.canal_melodia)
    if mp or mc:
        melodia = lambda n: (n["pista"] in mp) or (n["canal"] in mc)

    voces, total = repartir(sel, melodia, a.rejilla)
    base = a.nombre or os.path.splitext(os.path.basename(a.midi))[0]
    base = re.sub(r"[^A-Za-z0-9_]+", "_", base).strip("_") or "Cancion"
    os.makedirs(a.salida, exist_ok=True)
    fs_todas = [f for v in voces for f, _ in v if f > 0]
    info = "%d notas del MIDI -> %s notas por voz, %.1f s; %d a %d Hz" % (
        len(sel), "/".join(str(len(v)) for v in voces), total / 1000.0, min(fs_todas), max(fs_todas))
    ruta_h = os.path.join(a.salida, base + ".h")
    escribir_h(ruta_h, base, voces, a.midi, info)
    print("Listo: %s (%s)" % (ruta_h, info))
    flash = sum(len(v) for v in voces) * 4
    print("Ocupa %d bytes de flash." % flash)
    if min(fs_todas) < 150:
        print("Aviso: hay notas por debajo de 150 Hz; el buzzer casi no las suena. Prueba --transponer 12.")
    if a.sketch:
        carpeta = os.path.join(a.salida, base)
        os.makedirs(carpeta, exist_ok=True)
        escribir_h(os.path.join(carpeta, base + ".h"), base, voces, a.midi, info)
        open(os.path.join(carpeta, base + ".ino"), "w", encoding="utf-8").write(
            SKETCH % dict(base=base, origen=os.path.basename(a.midi), id=ident_c(base)))
        print("Sketch: %s" % os.path.join(carpeta, base + ".ino"))
    if a.wav:
        ruta_w = os.path.join(a.salida, base + ".wav")
        escribir_wav(ruta_w, voces)
        print("Vista previa: %s" % ruta_w)


if __name__ == "__main__":
    main()
