"""Resumen CSV del barrido de sondeo TCP (pc/jwb_sondeo_barrido.sh): una fila por valor de sondeo.

Uso: python -I jwb_resumen_sondeo.py <carpeta de resultados> <prefijo> <sondeo_us> [<sondeo_us> ...]
"""
import os
import re
import sys

carpeta, pref = sys.argv[1], sys.argv[2]
cols = ["sondeo_us", "req_s", "lat_prom_ms", "lat_p95_ms", "lat_p99_ms", "timeouts", "loop_prom_us", "vueltas_loop",
        "loop_gap_max_ms", "huecos_5ms", "huecos_10ms", "huecos_20ms", "huecos_50ms", "fram_max_ms", "sd_max_ms",
        "spi_espera_max_ms", "bus_prom_us", "bus_max_us", "bus_saltados", "bus_errores", "wifi_perdida_pct",
        "wifi_p50_ms", "wifi_p99_ms"]
print(",".join(cols))


def leer(p):
    try:
        with open(p, encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def num(rx, txt, f=float, d=""):
    m = re.search(rx, txt)
    return f(m.group(1)) if m else d


for us in sys.argv[3:]:
    base = os.path.join(carpeta, "%s%sl_tarea_n1_largo" % (pref, us))
    m, t, w = leer(base + ".master.log"), leer(base + ".tcp.txt"), leer(base + ".wifi.log")
    dur = num(r"ROBUSTEZ \|[^|]*\| ([\d.]+) s", t)
    ok = num(r"ROBUSTEZ .* ok=(\d+)", t, int)
    h = re.search(r"GAP \| vueltas=(\d+) \| huecos >5ms=(\d+) >10ms=(\d+) >20ms=(\d+) >50ms=(\d+)", m)
    seg = num(r"FINAL \| .*\| t=(\d+)s", m, int, 0)
    vueltas = int(h.group(1)) if h else 0
    fin = re.search(r"^FINAL \|.*avg=(\d+)us.*max=(\d+)us.*timeouts=(\d+) verify=(\d+) seq=(\d+).*crc=(\d+)", m, re.M)
    fila = [us,
            "%.0f" % (ok / dur) if dur and ok != "" else "",
            "%.2f" % (num(r"prom=(\d+)us", t) / 1000) if "prom=" in t else "",
            "%.2f" % (num(r"p95=(\d+)us", t) / 1000) if "p95=" in t else "",
            "%.2f" % (num(r"p99=(\d+)us", t) / 1000) if "p99=" in t else "",
            num(r"ROBUSTEZ .* timeouts=(\d+)", t, int),
            "%.0f" % (seg * 1e6 / vueltas) if seg and vueltas else "",
            vueltas or "",
            "%.1f" % (num(r"loop_gap_max=(\d+)us", m) / 1000) if "loop_gap_max=" in m else "",
            *(h.groups()[1:] if h else [""] * 4),
            "%.1f" % (num(r"fram ciclos=\d+ fallas=\d+ max=(\d+)us", m) / 1000) if "fram ciclos" in m else "",
            "%.1f" % (num(r"sd registros=\d+ fallas=\d+ max=(\d+)us", m) / 1000) if "sd registros" in m else "",
            "%.1f" % (num(r"espera_max=(\d+)us", m) / 1000) if "espera_max=" in m else "",
            fin.group(1) if fin else "", fin.group(2) if fin else "",
            num(r"saltados=(\d+)", m, int),
            sum(int(x) for x in fin.groups()[2:]) if fin else "",
            num(r"WIFI-PC FINAL .*\(([\d.]+) %\)", w),
            num(r"WIFI-PC FINAL .*p50=([\d.]+)", w),
            num(r"WIFI-PC FINAL .*p99=([\d.]+)", w)]
    print(",".join(str(x) for x in fila))
