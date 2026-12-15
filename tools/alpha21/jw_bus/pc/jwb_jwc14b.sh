#!/usr/bin/env bash
# JWC14-B: busca los ~0,3 ms por pedido de Modbus TCP que faltan frente a Alpha14 R6 (974 req/s, 1,02 ms).
# Antes de correr: PC por cable, ping -n 30 <ip> < 1 ms; anotar plan de energia y ajustes del adaptador.
#   <p>1 = u1 de 60 s (JW-Bus en tarea, nucleo 0, runtime completo, TCP 1000)
#   <p>3 = firmware solo TCP (JWBusTest_TcpSolo: sin bus ni runtime), TCP 1000 durante 65 s
# Con JWB_LIBRARIES=<pila TCP desde fuente (jwb_libs_fuente.sh ... JWPLC_Ethernet SPI JWPLC_ModbusTCP)> se repite <p>1
# como <p>2. Resultado del 15/12 (laptop por cable): b1 852 req/s 1,168 ms; b2 720; b3 627 req/s 1,586 ms.
# Uso: jwb_jwc14b.sh <prefijo>     (puertos: JWB_MASTER_PORT / JWB_SLAVE_PORT; un solo esclavo)
set -u
P="${1:-b}"; HERE="$(cd "$(dirname "$0")" && pwd)"; SK="$(cd "$HERE/.." && pwd)"
OUT="${JWB_OUT:-$PWD/jwb_resultados}"; mkdir -p "$OUT"; export JWB_OUT="$OUT" JWB_NUM_DEVICES=1; unset JWB_SLAVE2_PORT
CLI="${JWB_CLI:-$LOCALAPPDATA/Programs/OpenPLC Editor - JWPLC Edition/resources/bin/arduino-cli.exe}"
MPORT="${JWB_MASTER_PORT:-COM3}"
JWB="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DTEST_DURATION_S=60 -DJWB_TAREA=2"
LIBS="${JWB_LIBRARIES:-}"; unset JWB_LIBRARIES
bash "$HERE/jwb_full.sh" ${P}1_u1_60s 1000 "$JWB"
if [ -n "$LIBS" ]; then JWB_LIBRARIES="$LIBS" bash "$HERE/jwb_full.sh" ${P}2_u1_60s_tcpfuente 1000 "$JWB"; fi
T="${P}3_tcp_solo"; echo "### $T"
"$CLI" compile -b "${JWB_FQBN:-jwplc:esp32:jwplcbasic}" --build-path "${TMPDIR:-/tmp}/jwb_build/tcpsolo" -u -p "$MPORT" \
  "$SK/JWBusTest_TcpSolo" > "$OUT/$T.master_build.log" 2>&1 || { echo "FALLO subida $T"; tail -20 "$OUT/$T.master_build.log"; exit 1; }
python -I "$HERE/jwb_ip_serial.py" "$MPORT" "$OUT/$T.master.log" 100 &
SP=$!
for _ in $(seq 1 60); do grep -q "listo IP=" "$OUT/$T.master.log" 2>/dev/null && break; sleep 1; done
IP=$(sed -n 's/.*listo IP=\([0-9.]*\).*/\1/p' "$OUT/$T.master.log" | head -1)
if [ -n "$IP" ]; then echo "carga TCP: 1000 req/s contra $IP durante 65 s"
  python -I "$HERE/jwb_tcp_carga.py" --host "$IP" --rate 1000 --duration 65 --out "$OUT/$T.tcp.txt"
else echo "FALLO: $T no anuncio su IP"; fi
wait $SP
echo "### JWC14-B TERMINADO"
