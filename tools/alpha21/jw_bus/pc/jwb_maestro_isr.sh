#!/usr/bin/env bash
# JWC9: maestro por interrupcion (JWB_MASTER_ISR=1) con esclavos por interrupcion y trama v1,
# contra JWC3 (maestro con driver): k1 CHAIN EXPMIX 1,475 ms; k2 DIDO 1,226 ms;
# k3 falla sin OUT 1,481 ms; k5 desglose 1,605 ms (peor ciclo 5,6 ms en write()+flush()).
# Requiere 2 esclavos. ~8 min; no tocar las placas.
# Uso: JWB_SLAVE2_PORT=COM4 jwb_maestro_isr.sh <prefijo>
P="${1:-m}"; R="$(cd "$(dirname "$0")" && pwd)/jwb_run.sh"
: "${JWB_SLAVE2_PORT:?falta JWB_SLAVE2_PORT (segundo esclavo)}"
V="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1"
bash "$R" ${P}1_misr_chain_expmix "$V -DTEST_PROFILE=1 -DTEST_DURATION_S=120"
bash "$R" ${P}2_misr_chain_dido   "$V -DTEST_PROFILE=2 -DTEST_DURATION_S=90"
bash "$R" ${P}3_misr_falla_sin_out "$V -DTEST_PROFILE=1 -DTEST_DURATION_S=60 -DJWB_FALLA_CADA=500 -DJWB_FALLA_TIPO=1"
bash "$R" ${P}4_misr_chain_expmix_desglose "$V -DTEST_PROFILE=1 -DTEST_DURATION_S=60 -DJWB_DESGLOSE=1"
echo "### MAESTRO ISR TERMINADO"
