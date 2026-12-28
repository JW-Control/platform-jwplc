#!/usr/bin/env bash
# JWC13: Modbus TCP a 250 req/s (la carga del contrato de Alpha14: TCP250 + RTU800 + UDP 1 Mbps, 600 s) con el runtime
# completo en el maestro (JWB_FULL), y el bus en loop() o en su propia tarea (JWB_TAREA). Montaje de JWC11/JWC12:
# 1 esclavo con los 8 modulos, patron B (2DI+2DO+2AI+2AO), 120 s por corrida. Sin UDP (el banco no lo tiene).
# Referencias: Alpha14 R4-R6 con TCP 250 = 7,569 ms por scan (RTU sin ritmo); contrato Alpha14 = RTU a 100 scans/s
# (10 ms) con 229 periodos saltados en 600 s.
#   fase a (por defecto): s2 JW-Bus en loop, s3 tarea nucleo 1, s4 tarea nucleo 0, s1 RTU en loop (referencia)
#   fase b: la mejor tarea (JWB_TAREA_MEJOR, 1 o 2; por defecto 2): a ritmo fijo con TCP 250, s5 cada 10 ms (como Alpha14)
#           y s6 cada 2 ms; subiendo TCP: s7 sin ritmo a 500, s8 sin ritmo a 1000, s9 cada 2 ms a 1000
# Requisitos: Ethernet y microSD en el maestro. Fase a ~13 min, fase b ~17 min; no tocar las placas.
# Uso: JWB_LIBRARIES=<librerias RS-485/Modbus desde fuente> jwb_jwc13.sh <prefijo> [a|b]
P="${1:-s}"; FASE="${2:-a}"; F="$(cd "$(dirname "$0")" && pwd)/jwb_full.sh"
: "${JWB_LIBRARIES:?falta JWB_LIBRARIES (librerias RS-485/Modbus desde fuente, como Alpha14)}"
export JWB_NUM_DEVICES=1; unset JWB_SLAVE2_PORT
RTU="-DTEST_PROTOCOL=0 -DTEST_PROFILE=1 -DTEST_DURATION_S=120"
JWB="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=120"
if [ "$FASE" = a ]; then
  bash "$F" ${P}2_jwbus_loop_tcp250    250 "$JWB"
  bash "$F" ${P}3_jwbus_tarea1_tcp250  250 "$JWB -DJWB_TAREA=1"
  bash "$F" ${P}4_jwbus_tarea0_tcp250  250 "$JWB -DJWB_TAREA=2"
  bash "$F" ${P}1_rtu_loop_tcp250      250 "$RTU"
else
  T="${JWB_TAREA_MEJOR:-2}"; N=$([ "$T" = 2 ] && echo 0 || echo 1) # JWB_TAREA=2 -> nucleo 0
  bash "$F" ${P}5_jwbus_tarea${N}_10ms_tcp250 250 "$JWB -DJWB_TAREA=$T -DJWB_PERIODO_MS=10"
  bash "$F" ${P}6_jwbus_tarea${N}_2ms_tcp250  250 "$JWB -DJWB_TAREA=$T -DJWB_PERIODO_MS=2"
  # la mejor configuracion subiendo la carga TCP: sin ritmo a 500 y 1000, y a 2 ms con 1000 (peor caso del ritmo fijo)
  bash "$F" ${P}7_jwbus_tarea${N}_tcp500      500  "$JWB -DJWB_TAREA=$T"
  bash "$F" ${P}8_jwbus_tarea${N}_tcp1000     1000 "$JWB -DJWB_TAREA=$T"
  bash "$F" ${P}9_jwbus_tarea${N}_2ms_tcp1000 1000 "$JWB -DJWB_TAREA=$T -DJWB_PERIODO_MS=2"
fi
echo "### JWC13 fase $FASE TERMINADO"
