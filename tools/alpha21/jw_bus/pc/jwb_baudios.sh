#!/usr/bin/env bash
# 28/12 (alpha.22): velocidad del JW-Bus entre dos JWPLC Basic v3 (transceptor THVD1426, auto-dirección). Corre el
# solo bus con la configuración final de alpha.21 (tarea núcleo 1 prio 4, periodo 2 ms, TX_DORMIR + RX_LOTE, trama
# v1, CHAIN, 8 módulos EXPMIX) a cada velocidad de JWB_BAUDIOS y, al terminar CADA una, imprime la tabla acumulada
# comparada con la primera (500 kbps), sin esperar a que acabe todo.
# La v2 (MAX13487E) está especificada a 500 kbps: este script es para v3 con v3.
#
# Uso (Git Bash, raíz del repo):
#   JWB_MASTER_PORT=COMx JWB_SLAVE_PORT=COMy bash tools/alpha21/jw_bus/pc/jwb_baudios.sh <prefijo>
#   JWB_BAUDIOS="500000 1000000 2000000 4000000 5000000"  JWB_LARGO_S=120
# 1, 2, 4 y 5 Mbps son divisores exactos del reloj de 80 MHz de la UART.
set -u
P="${1:?prefijo}"; HERE="$(cd "$(dirname "$0")" && pwd)"
# Siempre v3 en los dos (ignora un JWB_FQBN=...jwplcbasic exportado para las pruebas con esclavo v2).
export JWB_FQBN="${JWB_BAUDIOS_FQBN:-jwplc_local:esp32:jwplcbasicv3}"
export JWB_MASTER_FQBN="$JWB_FQBN"
export JWB_NUM_DEVICES=1
OUT="${JWB_OUT:-$PWD/jwb_resultados}"; mkdir -p "$OUT"
LARGO="${JWB_LARGO_S:-120}"
BAUDIOS="${JWB_BAUDIOS:-500000 1000000 2000000 4000000 5000000}"
BASE="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1"
BASE="$BASE -DJWB_TAREA=1 -DJWB_PERIODO_MS=2 -DJWB_TAREA_PRIO=4 -DJWB_QUIET=1 -DTEST_DURATION_S=$LARGO"
# JWB_BAUDIOS_EXTRA: banderas extra para maestro y esclavo (p. ej. -DJWB_BUS_FASES=1 para repartir el ciclo en fases)
[ -n "${JWB_BAUDIOS_EXTRA:-}" ] && BASE="$BASE $JWB_BAUDIOS_EXTRA"
TABLA="$OUT/${P}_tabla.txt"
printf '%-9s %-11s %-9s %-9s %-9s %-15s %-5s %-8s %-9s %s\n' velocidad ciclo_prom p99 max vs_500k ok/ciclos crc timeouts saltados nota > "$TABLA"
REF=""
for b in $BAUDIOS; do
  TAG="${P}_${b}"
  echo "### $TAG ($b baudios, $LARGO s)"
  bash "$HERE/jwb_run.sh" "$TAG" "$BASE -DJWB_BAUD=${b}UL"
  F="$(grep -h '^FINAL' "$OUT/$TAG.master.log" 2>/dev/null | tail -1)"
  PER="$(grep -h '^PERIODO' "$OUT/$TAG.master.log" 2>/dev/null | tail -1)"
  if [ -z "$F" ]; then
    printf '%-9s %s\n' "$b" "SIN FINAL (ver $TAG.master.log / *_build.log)" >> "$TABLA"
  else
    avg=$(sed -n 's/.*avg=\([0-9]*\)us.*/\1/p' <<<"$F"); p99=$(sed -n 's/.*p99=\([0-9]*\)us.*/\1/p' <<<"$F")
    mx=$(sed -n 's/.*max=\([0-9]*\)us.*/\1/p' <<<"$F")
    cyc=$(sed -n 's/.*cycles=\([0-9]*\).*/\1/p' <<<"$F"); ok=$(sed -n 's/.* ok=\([0-9]*\).*/\1/p' <<<"$F")
    crc=$(sed -n 's/.*crc=\([0-9]*\).*/\1/p' <<<"$F"); tmo=$(sed -n 's/.*timeouts=\([0-9]*\).*/\1/p' <<<"$F")
    sal=$(sed -n 's/.*saltados=\([0-9]*\).*/\1/p' <<<"$PER")
    [ -z "$REF" ] && REF="$avg"
    vs=$(awk -v a="$avg" -v r="$REF" 'BEGIN{ if (a>0) printf "x%.2f", r/a; else print "-" }')
    nota=""; [ "$ok" != "$cyc" ] || [ "${crc:-0}" != "0" ] || [ "${tmo:-0}" != "0" ] && nota="CON ERRORES"
    printf '%-9s %-11s %-9s %-9s %-9s %-15s %-5s %-8s %-9s %s\n' "$b" "${avg}us" "${p99}us" "${mx}us" "$vs" "$ok/$cyc" \
      "$crc" "$tmo" "${sal:-?}" "$nota" >> "$TABLA"
  fi
  echo "=== TABLA ACUMULADA ($TABLA)"; cat "$TABLA"
  grep -h '^ultimo esclavo' "$OUT/$TAG.master.log" 2>/dev/null | tail -1
  grep -h '^BUS-FASES' "$OUT/$TAG.master.log" 2>/dev/null | tee -a "$OUT/${P}_fases.txt"
  grep -h '^SLAVE-FASES' "$OUT/$TAG.slave.log" 2>/dev/null | tail -1 | tee -a "$OUT/${P}_fases.txt"
done
echo "### JWB BAUDIOS TERMINADO"
