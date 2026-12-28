#!/usr/bin/env bash
# JWC12: una corrida con el runtime completo en el maestro (JWB_FULL=1) y, si se pide, carga Modbus TCP desde la PC.
# Sube y captura con jwb_run.sh; cuando el maestro anuncia su IP, lanza pc/jwb_tcp_carga.py al ritmo pedido.
# Con carga TCP el maestro espera al cliente antes de medir (JWB_FULL_ESPERA_TCP=1): las dos ventanas coinciden.
#
# Uso: jwb_full.sh <etiqueta> <req/s TCP, 0 = sin carga> "<defines>"   (TEST_DURATION_S va en los defines)
# Requisitos: cable Ethernet en el maestro (red alcanzable desde la PC), microSD en el maestro.
set -u
TAG="$1"; RATE="$2"; FLAGS="$3"
HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${JWB_OUT:-$PWD/jwb_resultados}"; mkdir -p "$OUT"
DUR=$(sed -n 's/.*-DTEST_DURATION_S=\([0-9]*\).*/\1/p' <<<"$FLAGS"); DUR="${DUR:-300}"
if [ "$RATE" = "0" ]; then
  bash "$HERE/jwb_run.sh" "$TAG" "$FLAGS -DJWB_FULL=1"
  exit $?
fi
bash "$HERE/jwb_run.sh" "$TAG" "$FLAGS -DJWB_FULL=1 -DJWB_FULL_ESPERA_TCP=1" &
RUN=$!
LOG="$OUT/$TAG.master.log"; IP=""
for _ in $(seq 1 240); do  # hasta 4 min (subidas incluidas)
  [ -f "$LOG" ] && IP=$(sed -n 's/.*JWB_FULL listo IP=\([0-9.]*\).*/\1/p' "$LOG" | head -1)
  [ -n "$IP" ] && break
  kill -0 "$RUN" 2>/dev/null || break
  sleep 1
done
if [ -z "$IP" ]; then
  echo "FALLO: el maestro no anuncio su IP (¿cable Ethernet? ¿red?)"
  wait "$RUN"; exit 1
fi
echo "carga TCP: $RATE req/s contra $IP durante $((DUR + 5)) s"
python -I "$HERE/jwb_tcp_carga.py" --host "$IP" --rate "$RATE" --duration $((DUR + 5)) --out "$OUT/$TAG.tcp.txt"
wait "$RUN"
