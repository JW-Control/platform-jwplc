#!/usr/bin/env bash
# JWC10: cuanto le quita al maestro la tarea del sistema JWPLC (mismo nucleo, prioridad 2).
# Base: m1 (JWC9, CHAIN EXPMIX, maestro por interrupcion) 1,359 ms; espera del envio max 1,4-3,4 ms.
#   n1: igual que m1 + perfilador H3E0B (duracion de E/S, RTC, Ethernet, DataLog y pantalla)
#   n2: igual que m1 con la tarea del sistema detenida (prioridad 0)
# Requiere 2 esclavos. ~5 min; no tocar las placas.
# Uso: JWB_SLAVE2_PORT=COM4 jwb_jwc10.sh <prefijo>
P="${1:-n}"; R="$(cd "$(dirname "$0")" && pwd)/jwb_run.sh"
: "${JWB_SLAVE2_PORT:?falta JWB_SLAVE2_PORT (segundo esclavo)}"
V="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=90"
bash "$R" ${P}1_sistema_perfilado "$V -DJWB_SISTEMA=1"
bash "$R" ${P}2_sistema_detenido  "$V -DJWB_SISTEMA=2"
echo "### JWC10 TERMINADO"
