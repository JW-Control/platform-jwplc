#!/usr/bin/env bash
# 28/12 (alpha.22): JWPLC Basic v3 (ESP32-S3) como MAESTRO del JW-Bus y un JWPLC v2 como esclavo, con la configuracion
# final de alpha.21 (bus en tarea nucleo 1 prio 4, periodo 2 ms, TX_DORMIR + RX_LOTE, trama v1, CHAIN, 8 modulos
# EXPMIX; Modbus TCP en tarea nucleo 1 prio 3, sondeo 1500 us). Mismas corridas que A21_JW_BUS_CAPACIDAD_MODULOS
# (md2, ce, cw, cx8 con 1 esclavo) para comparar v3 contra v2 como maestro.
#
# Uso (Git Bash, desde la raiz del repo en la rama de la v3):
#   JWB_MASTER_PORT=COMx JWB_SLAVE_PORT=COMy bash tools/alpha21/jw_bus/pc/jwb_v3_maestro.sh <prefijo> <pasos>
# Pasos (300 s cada uno, JWB_LARGO_S para cambiarlo):
#   b  solo bus (como md2)
#   e  bus + runtime completo + Modbus TCP a 1000 req/s por Ethernet (como ce)
#   w  bus + runtime + WiFi con carga UDP 200 paquetes/s (como cw; TCP testigo 1 req/s). Requiere JWB_WIFI_SSID/PASS
#      y antena en el v3.
#   JWB_EXTRA="-D..." agrega defines al maestro en e/w/x (p. ej. -DJWB_SISTEMA=1 = perfilador de la tarea del sistema).
#   x  bus + runtime + Ethernet 1000 req/s + WiFi (como cx8, con 1 esclavo). Requiere JWB_WIFI_SSID/PASS.
# Placas: el maestro compila con jwplc_local:esp32:jwplcbasicv3 y el esclavo con jwplc_local:esp32:jwplcbasic (package
# del repo, rama de la v3). JWB_CLI = arduino-cli (por defecto el del OpenPLC Editor JWPLC Edition).
# Jumpers RS-485: TERM en ON en los dos (extremos del bus); BIAS en ON solo en el maestro (v3).
set -u
P="${1:?prefijo}"; PASOS="${2:-b e}"; HERE="$(cd "$(dirname "$0")" && pwd)"
export JWB_FQBN="${JWB_FQBN:-jwplc_local:esp32:jwplcbasic}"
export JWB_MASTER_FQBN="${JWB_MASTER_FQBN:-jwplc_local:esp32:jwplcbasicv3}"
export JWB_NUM_DEVICES=1
LARGO="${JWB_LARGO_S:-300}"
BUS="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1"
BUS_TAREA="-DJWB_TAREA=1 -DJWB_PERIODO_MS=2 -DJWB_TAREA_PRIO=4"

for paso in $PASOS; do
  case "$paso" in
    b) bash "$HERE/jwb_run.sh" "${P}b_v3_solo_bus" "$BUS $BUS_TAREA -DTEST_DURATION_S=$LARGO -DJWB_QUIET=1"
       grep -h "FINAL\|PERIODO |" "${JWB_OUT:-$PWD/jwb_resultados}/${P}b_v3_solo_bus.master.log" | tail -3 ;;
    e) ( unset JWB_WIFI_SSID JWB_WIFI_PASS
         JWB_SONDEOS=1500 JWB_LARGO_S="$LARGO" JWB_CARGA=1000 bash "$HERE/jwb_sondeo_barrido.sh" "${P}e_v3_eth" ) ;;
    w) : "${JWB_WIFI_SSID:?falta JWB_WIFI_SSID}"
       JWB_SONDEOS=1500 JWB_LARGO_S="$LARGO" JWB_CARGA=1 bash "$HERE/jwb_sondeo_barrido.sh" "${P}w_v3_wifi" ;;
    x) : "${JWB_WIFI_SSID:?falta JWB_WIFI_SSID}"
       JWB_SONDEOS=1500 JWB_LARGO_S="$LARGO" JWB_CARGA=1000 bash "$HERE/jwb_sondeo_barrido.sh" "${P}x_v3_eth_wifi" ;;
    *) echo "paso desconocido: $paso" ;;
  esac
done
echo "### JWB v3 maestro TERMINADO"
