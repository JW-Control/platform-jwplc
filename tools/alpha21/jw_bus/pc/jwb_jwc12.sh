#!/usr/bin/env bash
# JWC12: rendimiento real con el runtime completo en el maestro (Modbus TCP, pantalla, FRAM, microSD, sonda SPI;
# RTC, E/S y botonera por la tarea del sistema), como Alpha14 R4-R6. Montaje de Alpha14: 1 esclavo con los 8 modulos,
# patron B (2DI+2DO+2AI+2AO), RTU FAST desde fuente; JW-Bus CHAIN + trama v1 + maestro y esclavo por interrupcion.
# Referencia Alpha14 R4-R6 (RTU, 300 s): TCP off 6,236 ms; 500 req/s 8,889 ms; 1000 req/s 11,322 ms (logro 974).
# Requisitos: cable Ethernet y microSD en el maestro. ~20 min; no tocar las placas.
# Uso: JWB_LIBRARIES=<librerias RS-485/Modbus desde fuente> jwb_jwc12.sh <prefijo>
P="${1:-r}"; F="$(cd "$(dirname "$0")" && pwd)/jwb_full.sh"
: "${JWB_LIBRARIES:?falta JWB_LIBRARIES (librerias RS-485/Modbus desde fuente, como Alpha14)}"
export JWB_NUM_DEVICES=1; unset JWB_SLAVE2_PORT
RTU="-DTEST_PROTOCOL=0 -DTEST_PROFILE=1 -DTEST_DURATION_S=120"
JWB="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=120"
# JW-Bus primero; RTU despues como referencia del mismo dia.
bash "$F" ${P}2_jwbus_full_tcp0    0    "$JWB"
bash "$F" ${P}4_jwbus_full_tcp500  500  "$JWB"
bash "$F" ${P}6_jwbus_full_tcp1000 1000 "$JWB"
bash "$F" ${P}1_rtu_full_tcp0      0    "$RTU"
bash "$F" ${P}3_rtu_full_tcp500    500  "$RTU"
bash "$F" ${P}5_rtu_full_tcp1000   1000 "$RTU"
echo "### JWC12 TERMINADO"
