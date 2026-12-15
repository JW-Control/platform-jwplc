#!/usr/bin/env bash
# JWC6: costo de una trama perdida en CHAIN EXPMIX con 2 esclavos (fallas simuladas en el equipo 1).
# Tipo 1 = el equipo 1 no recibe el OUT; tipo 2 = su primera IN del ciclo sale con CRC malo. Cada 500 ciclos.
# Uso: JWB_SLAVE2_PORT=COM4 jwb_cascada.sh <prefijo>     (~10 min; no tocar las placas)
P="${1:-g}"; R="$(cd "$(dirname "$0")" && pwd)/jwb_run.sh"
: "${JWB_SLAVE2_PORT:?falta JWB_SLAVE2_PORT (segundo esclavo)}"
B="-DTEST_PROTOCOL=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=60 -DJWB_FALLA_CADA=500"
bash "$R" ${P}1_falla_sin_out "$B -DJWB_FALLA_TIPO=1"
bash "$R" ${P}2_falla_crc     "$B -DJWB_FALLA_TIPO=2"
echo "### CASCADA TERMINADO"
