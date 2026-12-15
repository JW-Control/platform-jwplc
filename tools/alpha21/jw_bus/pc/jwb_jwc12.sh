#!/usr/bin/env bash
# JWC1 (desglose del ciclo) y JWC2 (picos sin lineas PARCIAL), ~25 min. Plan A21 JW-Bus §6.
# Requiere 2 esclavos: JWB_SLAVE_PORT (equipo 0) y JWB_SLAVE2_PORT (equipo 1). No tocar las placas.
# Uso: JWB_SLAVE2_PORT=COM4 jwb_jwc12.sh <prefijo>
P="${1:-c}"; R="$(cd "$(dirname "$0")" && pwd)/jwb_run.sh"
: "${JWB_SLAVE2_PORT:?falta JWB_SLAVE2_PORT (segundo esclavo)}"
D="-DJWB_DESGLOSE=1 -DTEST_PROTOCOL=1"
bash "$R" ${P}1_chain_expmix_2dev "$D -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=120"
JWB_NUM_DEVICES=1 bash "$R" ${P}2_chain_expmix_1dev "$D -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=120" # el equipo 1 queda mudo
bash "$R" ${P}3_poll_expmix_2dev  "$D -DJWBUS_MODE=0 -DTEST_PROFILE=1 -DTEST_DURATION_S=60"
bash "$R" ${P}4_chain_dido_2dev   "$D -DJWBUS_MODE=1 -DTEST_PROFILE=2 -DTEST_DURATION_S=300"
bash "$R" ${P}5_chain_dido_2dev_quiet "$D -DJWB_QUIET=1 -DJWBUS_MODE=1 -DTEST_PROFILE=2 -DTEST_DURATION_S=300"
echo "### JWC1/JWC2 TERMINADO"
