#!/usr/bin/env bash
# Comparativo con Alpha14 R3 (16/12): mismo montaje que Alpha14 (1 esclavo con los 8 modulos logicos,
# RTU FAST desde fuente) y luego carga mayor. JW-Bus en su mejor configuracion a 500 kbps
# (CHAIN, trama v1, maestro y esclavo por interrupcion).
#   Alpha14: patron A 3DI+3DO+1AI+1AO 5,008 ms; patron B 2DI+2DO+2AI+2AO 5,160 ms (AI 4 canales, AO 2).
# Requiere JWB_LIBRARIES con JW_RS485/JWPLC_RS485/JW_ModbusRTU/JWPLC_ModbusRTU sin precompiled=full.
# ~25 min; no tocar las placas. Uso: JWB_LIBRARIES=<carpeta> jwb_alpha14.sh <prefijo>
P="${1:-q}"; R="$(cd "$(dirname "$0")" && pwd)/jwb_run.sh"
: "${JWB_LIBRARIES:?falta JWB_LIBRARIES (librerias RS-485/Modbus desde fuente, como Alpha14)}"
export JWB_NUM_DEVICES=1; unset JWB_SLAVE2_PORT
RTU="-DTEST_PROTOCOL=0"
JWB="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1"
A="-DTEST_PROFILE=3"; B="-DTEST_PROFILE=1"
bash "$R" ${P}1_rtu_patronA    "$RTU $A -DTEST_DURATION_S=120"
bash "$R" ${P}2_jwbus_patronA  "$JWB $A -DTEST_DURATION_S=120"
bash "$R" ${P}3_rtu_patronB    "$RTU $B -DTEST_DURATION_S=120"
bash "$R" ${P}4_jwbus_patronB  "$JWB $B -DTEST_DURATION_S=120"
bash "$R" ${P}5_rtu_patronB_ai8_ao8   "$RTU $B -DJWB_AI_CH=8 -DJWB_AO_CH=8 -DTEST_DURATION_S=60"
bash "$R" ${P}6_jwbus_patronB_ai8_ao8 "$JWB $B -DJWB_AI_CH=8 -DJWB_AO_CH=8 -DTEST_DURATION_S=60"
bash "$R" ${P}7_rtu_patronB_16mod     "$RTU $B -DJWB_NUM_SLOTS=16 -DTEST_DURATION_S=60"
bash "$R" ${P}8_jwbus_patronB_16mod   "$JWB $B -DJWB_NUM_SLOTS=16 -DTEST_DURATION_S=60"
echo "### ALPHA14 TERMINADO"
