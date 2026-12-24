#!/usr/bin/env bash
# JWC14: techo de Modbus TCP con la PC por CABLE Ethernet (en JWC12/JWC13 la PC iba por Wi-Fi: ping ~2 ms y techo
# ~350 req/s con un pedido en vuelo). Antes de correr: ping -n 30 <ip de la placa> debe dar < 1 ms.
# Montaje de JWC13 (1 esclavo, patron B, runtime completo, 120 s). Referencia Alpha14 R6 (RTU, TCP 1000):
# 974 req/s, latencia ~1,0 ms, 11,322 ms por scan.
#   u1 JW-Bus en tarea en el nucleo 0, TCP 1000 (en Wi-Fi, s8: 346 req/s, 2,88 ms)
#   u2 JW-Bus nucleo 0 a ritmo de 2 ms, TCP 1000 (en Wi-Fi, s9: 347 req/s, 0 saltados)
#   u3 RTU en loop, TCP 1000 (referencia del mismo dia, como Alpha14 R6)
# Uso: JWB_LIBRARIES=<RTU desde fuente, ver jwb_libs_fuente.sh> jwb_jwc14.sh <prefijo>
P="${1:-u}"; F="$(cd "$(dirname "$0")" && pwd)/jwb_full.sh"
: "${JWB_LIBRARIES:?falta JWB_LIBRARIES (RTU desde fuente, ver jwb_libs_fuente.sh)}"
export JWB_NUM_DEVICES=1; unset JWB_SLAVE2_PORT
RTU="-DTEST_PROTOCOL=0 -DTEST_PROFILE=1 -DTEST_DURATION_S=120"
JWB="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=120 -DJWB_TAREA=2"
bash "$F" ${P}1_jwbus_tarea0_tcp1000_cable     1000 "$JWB"
bash "$F" ${P}2_jwbus_tarea0_2ms_tcp1000_cable 1000 "$JWB -DJWB_PERIODO_MS=2"
bash "$F" ${P}3_rtu_loop_tcp1000_cable         1000 "$RTU"
echo "### JWC14 TERMINADO"
