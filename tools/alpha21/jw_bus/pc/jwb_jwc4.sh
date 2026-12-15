#!/usr/bin/env bash
# JWC4: esclavos con interrupcion propia (JWB_ISR=1) contra las corridas de referencia del 15/12
# (h3 CHAIN EXPMIX 3,240 ms; h4 CHAIN DIDO 2,967 ms; e2 POLL EXPMIX 4,965 ms; h1 falla sin OUT 3,249 ms).
# Requiere 2 esclavos. ~15 min; no tocar las placas.
# Uso: JWB_SLAVE2_PORT=COM4 jwb_jwc4.sh <prefijo>
P="${1:-i}"; R="$(cd "$(dirname "$0")" && pwd)/jwb_run.sh"
: "${JWB_SLAVE2_PORT:?falta JWB_SLAVE2_PORT (segundo esclavo)}"
I="-DTEST_PROTOCOL=1 -DJWB_ISR=1"
bash "$R" ${P}1_isr_chain_expmix "$I -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=120"
bash "$R" ${P}2_isr_chain_dido   "$I -DJWBUS_MODE=1 -DTEST_PROFILE=2 -DTEST_DURATION_S=120"
bash "$R" ${P}3_isr_poll_expmix  "$I -DJWBUS_MODE=0 -DTEST_PROFILE=1 -DTEST_DURATION_S=60"
bash "$R" ${P}4_isr_falla_sin_out "$I -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=60 -DJWB_FALLA_CADA=500 -DJWB_FALLA_TIPO=1"
bash "$R" ${P}5_isr_chain_expmix_desglose "$I -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=60 -DJWB_DESGLOSE=1"
echo "### JWC4 TERMINADO"
