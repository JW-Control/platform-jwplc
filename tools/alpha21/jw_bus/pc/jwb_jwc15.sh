#!/usr/bin/env bash
# JWC15: capacidad real del servidor Modbus TCP con el caso real (runtime completo + JW-Bus en tarea, nucleo 0).
# Sube esclavo y maestro (JWB_FULL=1, espera al cliente TCP, TEST_DURATION_S=240) y corre pc/jwb_tcp_capacidad.py
# en escalones de 30 s sin ritmo fijo: 1 conexion con 1, 2, 4 y 8 pedidos en vuelo; 2, 3 y 4 conexiones con 1.
# Los PARCIAL del maestro (cada 10 s) se cruzan con el t0 de cada escalon. W5500 a 26 MHz (sin tocar).
# Uso: jwb_jwc15.sh <prefijo>     (puertos: JWB_MASTER_PORT / JWB_SLAVE_PORT; un solo esclavo)
#   JWB_ESCALONES (por defecto 1x1,1x2,1x4,1x8,2x1,3x1,4x1), JWB_SEG_ESCALON (30)
set -u
P="${1:-c}"; HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${JWB_OUT:-$PWD/jwb_resultados}"; mkdir -p "$OUT"; export JWB_OUT="$OUT" JWB_NUM_DEVICES=1; unset JWB_SLAVE2_PORT JWB_LIBRARIES
ESC="${JWB_ESCALONES:-1x1,1x2,1x4,1x8,2x1,3x1,4x1}"; SEG="${JWB_SEG_ESCALON:-30}"
TAG="${P}1_capacidad_runtime"
JWB="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=240 -DJWB_TAREA=2"
bash "$HERE/jwb_run.sh" "$TAG" "$JWB -DJWB_FULL=1 -DJWB_FULL_ESPERA_TCP=1" &
RUN=$!
LOG="$OUT/$TAG.master.log"; IP=""
for _ in $(seq 1 240); do
  [ -f "$LOG" ] && IP=$(sed -n 's/.*JWB_FULL listo IP=\([0-9.]*\).*/\1/p' "$LOG" | head -1)
  [ -n "$IP" ] && break
  kill -0 "$RUN" 2>/dev/null || break
  sleep 1
done
if [ -z "$IP" ]; then echo "FALLO: el maestro no anuncio su IP"; wait "$RUN"; exit 1; fi
echo "escalones $ESC de $SEG s contra $IP"
python -I "$HERE/jwb_tcp_capacidad.py" --host "$IP" --escalones "$ESC" --segundos "$SEG" --out "$OUT/$TAG.tcp.txt"
wait "$RUN"
echo "### JWC15 TERMINADO"
