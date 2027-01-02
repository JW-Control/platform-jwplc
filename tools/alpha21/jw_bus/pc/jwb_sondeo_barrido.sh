#!/usr/bin/env bash
# Barrido del sondeo del servidor Modbus TCP (24/12): para cada valor de JWB_SONDEOS (us) corre el paso l de
# jwb_jwc17_rb_local.sh con la configuracion elegida (bus nucleo 1 prioridad 4 periodo 2 ms, TCP nucleo 1 prioridad 3)
# y JWB_GAP_DIAG, a la carga JWB_CARGA (1000 = satura: mide la tasa maxima). JWB_QUIET=1 quita las lineas PARCIAL del
# banco, que meten huecos de 20-50 ms que el producto no tiene. Al final imprime el CSV de pc/jwb_resumen_sondeo.py.
# Uso: jwb_sondeo_barrido.sh <prefijo>   (JWB_MASTER_PORT, JWB_SLAVE_PORT, JWB_WIFI_SSID/PASS como en jwb_jwc17*.sh)
#   JWB_SONDEOS="200 350 500 750 1000 1500 2000"  JWB_LARGO_S=180  JWB_CARGA=1000
set -u
P="${1:-sd}"; HERE="$(cd "$(dirname "$0")" && pwd)"
SONDEOS="${JWB_SONDEOS:-200 350 500 750 1000 1500 2000}"
OUT="${JWB_OUT:-$PWD/jwb_resultados}"
for us in $SONDEOS; do
  JWB_PASOS=l JWB_LARGO_NUCLEO=1 JWB_LARGO_S="${JWB_LARGO_S:-180}" JWB_BUS_TAREA=1 \
  JWB_BUS_EXTRA="-DJWB_PERIODO_MS=2 -DJWB_TAREA_PRIO=4 -DJWB_GAP_DIAG=1 -DJWB_QUIET=1 -DJWPLC_MODBUS_TCP_TASK_HOT_POLL_US=${us}UL ${JWB_EXTRA:-}" \
  JWB_RITMO_L="${JWB_CARGA:-1000}" bash "$HERE/jwb_jwc17_rb_local.sh" "${P}${us}"
done
"${JWB_PYTHON:-python}" -I "$HERE/jwb_resumen_sondeo.py" "$OUT" "$P" $SONDEOS
