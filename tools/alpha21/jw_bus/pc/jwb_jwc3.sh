#!/usr/bin/env bash
# JWC3: trama v1 corta (JWB_TRAMA=1) con esclavos por interrupcion, contra JWC4 (v0):
# i1 CHAIN EXPMIX 2,186 ms; i2 CHAIN DIDO 1,977 ms; i4 falla sin OUT 2,193 ms.
# Requiere 2 esclavos. ~13 min; no tocar las placas.
# Uso: JWB_SLAVE2_PORT=COM4 jwb_jwc3.sh <prefijo>
P="${1:-k}"; R="$(cd "$(dirname "$0")" && pwd)/jwb_run.sh"
: "${JWB_SLAVE2_PORT:?falta JWB_SLAVE2_PORT (segundo esclavo)}"
V="-DTEST_PROTOCOL=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1"
bash "$R" ${P}1_v1_chain_expmix "$V -DTEST_PROFILE=1 -DTEST_DURATION_S=120"
bash "$R" ${P}2_v1_chain_dido   "$V -DTEST_PROFILE=2 -DTEST_DURATION_S=120"
bash "$R" ${P}3_v1_falla_sin_out "$V -DTEST_PROFILE=1 -DTEST_DURATION_S=60 -DJWB_FALLA_CADA=500 -DJWB_FALLA_TIPO=1"
bash "$R" ${P}4_v1_falla_crc     "$V -DTEST_PROFILE=1 -DTEST_DURATION_S=60 -DJWB_FALLA_CADA=500 -DJWB_FALLA_TIPO=2"
bash "$R" ${P}5_v1_chain_expmix_desglose "$V -DTEST_PROFILE=1 -DTEST_DURATION_S=60 -DJWB_DESGLOSE=1"
echo "### JWC3 TERMINADO"
