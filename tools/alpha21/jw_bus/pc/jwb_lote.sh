#!/usr/bin/env bash
# Las 6 corridas de 300 s del README, una tras otra (~40 min). No tocar las placas mientras corre.
# Uso: jwb_lote.sh <prefijo>   (ej. g -> g1_rtu_expmix ... g6_chain_dido)
P="${1:-r}"; R="$(cd "$(dirname "$0")" && pwd)/jwb_run.sh"
bash "$R" ${P}1_rtu_expmix   "-DTEST_PROTOCOL=0 -DTEST_PROFILE=1"
bash "$R" ${P}2_poll_expmix  "-DTEST_PROTOCOL=1 -DJWBUS_MODE=0 -DTEST_PROFILE=1"
bash "$R" ${P}3_chain_expmix "-DTEST_PROTOCOL=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1"
bash "$R" ${P}4_rtu_dido     "-DTEST_PROTOCOL=0 -DTEST_PROFILE=2"
bash "$R" ${P}5_poll_dido    "-DTEST_PROTOCOL=1 -DJWBUS_MODE=0 -DTEST_PROFILE=2"
bash "$R" ${P}6_chain_dido   "-DTEST_PROTOCOL=1 -DJWBUS_MODE=1 -DTEST_PROFILE=2"
echo "### LOTE TERMINADO"
