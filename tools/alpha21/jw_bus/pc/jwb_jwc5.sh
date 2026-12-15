#!/usr/bin/env bash
# JWC5: velocidad tope con el transceptor actual (MAX13487E, especificado a 500 kbps), informativo.
# Montaje de JWC9 (maestro y esclavos por interrupcion, trama v1, CHAIN), tarea del sistema normal.
# Base a 500 kbps: m1 EXPMIX 1,359 ms; m2 DIDO 1,116 ms.
# Requiere 2 esclavos. ~8 min; no tocar las placas.
# Uso: JWB_SLAVE2_PORT=COM4 jwb_jwc5.sh <prefijo>
P="${1:-p}"; R="$(cd "$(dirname "$0")" && pwd)/jwb_run.sh"
: "${JWB_SLAVE2_PORT:?falta JWB_SLAVE2_PORT (segundo esclavo)}"
V="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1 -DTEST_DURATION_S=60"
bash "$R" ${P}1_1mbps_chain_expmix "$V -DJWB_BAUD=1000000 -DTEST_PROFILE=1"
bash "$R" ${P}2_1mbps_chain_dido   "$V -DJWB_BAUD=1000000 -DTEST_PROFILE=2"
bash "$R" ${P}3_2mbps_chain_expmix "$V -DJWB_BAUD=2000000 -DTEST_PROFILE=1"
bash "$R" ${P}4_2mbps_chain_dido   "$V -DJWB_BAUD=2000000 -DTEST_PROFILE=2"
echo "### JWC5 TERMINADO"
