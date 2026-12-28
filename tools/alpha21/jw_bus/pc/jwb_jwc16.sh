#!/usr/bin/env bash
# JWC16: el JWPLC como CLIENTE Modbus TCP (lo comparable con un LOGO! 8 cliente). Maestro con runtime completo y
# JW-Bus en tarea en el nucleo 0 (-DJWB_FULL_CLIENTE=1) sondea con FC03 de 125 registros a pc/jwb_tcp_servidor.py en
# esta PC, a ritmo fijo, en escalones de JWB_CLI_ESCALON_S s con los periodos JWB_CLI_PERIODOS (por defecto 100, 20,
# 10 y 5 ms x 55 s). La placa imprime una linea CLIENTE por escalon; el servidor, cada 10 s, lo que ve llegar.
# Requisitos: regla de firewall de entrada para python en TCP 502 (red Privada); IP de la PC por cable en JWB_PC_IP.
# Uso: JWB_PC_IP=192.168.0.4 jwb_jwc16.sh <prefijo>     (puertos: JWB_MASTER_PORT / JWB_SLAVE_PORT; un solo esclavo)
set -u
P="${1:-f}"; HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${JWB_OUT:-$PWD/jwb_resultados}"; mkdir -p "$OUT"; export JWB_OUT="$OUT" JWB_NUM_DEVICES=1; unset JWB_SLAVE2_PORT JWB_LIBRARIES
PCIP="${JWB_PC_IP:?falta JWB_PC_IP (IP de esta PC en la red de la placa)}"
PER="${JWB_CLI_PERIODOS:-100,20,10,5}"; ESC_S="${JWB_CLI_ESCALON_S:-55}"
N=$(awk -F, '{print NF}' <<<"$PER"); DUR=$((N * ESC_S + 2))
TAG="${P}1_cliente_tcp"
python -I "$HERE/jwb_tcp_servidor.py" --duracion $((DUR + 240)) --out "$OUT/$TAG.servidor.txt" > "$OUT/$TAG.servidor.log" 2>&1 &
SRV=$!
sleep 1
kill -0 "$SRV" 2>/dev/null || { echo "FALLO: el servidor de la PC no arranco"; cat "$OUT/$TAG.servidor.log"; exit 1; }
JWB="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=$DUR -DJWB_TAREA=2"
CLIF="-DJWB_FULL=1 -DJWB_FULL_ESPERA_TCP=1 -DJWB_FULL_CLIENTE=1 -DJWB_CLI_IP=${PCIP//./,} -DJWB_CLI_PERIODOS=$PER -DJWB_CLI_ESCALON_S=$ESC_S"
echo "servidor en la PC ($PCIP:502), escalones $PER ms x $ESC_S s"
bash "$HERE/jwb_run.sh" "$TAG" "$JWB $CLIF"
kill "$SRV" 2>/dev/null; wait "$SRV" 2>/dev/null
echo "### JWC16 TERMINADO"
