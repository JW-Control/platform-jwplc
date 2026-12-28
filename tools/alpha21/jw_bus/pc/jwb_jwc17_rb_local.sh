#!/usr/bin/env bash
# JWC17: servidor Modbus TCP en tarea propia (JWPLC_ModbusTCP.beginTask, rama feature/modbus-tcp-tarea), pruebas
# de esfuerzo al estilo Alpha14 con el caso real (runtime completo + JW-Bus en tarea, nucleo 0, prioridad 3).
# JWPLC_ModbusTCP se compila DESDE EL REPO en modo fuente en TODOS los pasos (con y sin tarea): la comparacion es
# limpia aunque compilar desde fuente cambie un poco los tiempos frente al .a (JWC14-B b2).
#
# Pasos (120 s cada uno, salvo l):
#   a  tarea NO, FC03/125 a 1000 req/s                       (referencia: B4 d1 951 req/s, 1,046 ms)
#   b  tarea SI nucleo 0 prio 2, igual
#   c  tarea SI nucleo 1 prio 3, igual
#   d  tarea NO, loop() pesado (30 ms ocupado cada 200 ms), FC03/125 a 100 req/s (cliente cada 10 ms)
#   e  tarea SI nucleo 0, loop() pesado, igual
#   i  tarea SI nucleo 1 prio 3, loop() pesado como d (el «e» en el nucleo 1)
#   j  tarea SI nucleo 1 prio 2 (igual que la tarea del sistema), FC03/125 a 1000 req/s
#   q  tarea SI nucleo 1 prio 2, loop() pesado como d (el «i» con prioridad 2)
#   f  tarea SI nucleo 1 prio 3, coherencia SIN candado (JWB_COHERENCIA=2): FC16 + FC03 a 400 pares/s  (busca el riesgo)
#   g  tarea SI nucleo 1 prio 3, coherencia CON lockData() (JWB_COHERENCIA=1)                       (debe dar 0)
#   (b y e, en el nucleo 0, fallan con el JW-Bus continuo en ese nucleo: watchdog de IDLE0, JWC17 lote 1)
#   h  tarea NO, coherencia con lockData()                                                    (control, debe dar 0)
#   l  tarea SI (nucleo JWB_LARGO_NUCLEO, 1), FC03/125 a 1000 req/s durante JWB_LARGO_S (300 = 5 min; 1800 = 30 min como A14_3, solo al cierre)
#   s  barrido del mejor caso (tarea nucleo 1 prio 3): FC03/125 a cada ritmo de JWB_RITMOS (100 250 400 500 750 1000)
#      durante JWB_LARGO_S cada uno; con JWB_LIBS_TCP apuntando al .a local para medir la version precompilada
#   y  CLIENTE solo (como JWC16, con la libreria de esta rama): el JWPLC sondea a pc/jwb_tcp_servidor.py con FC03/125
#      cada JWB_CLI_PERIODOS ms (100,50,20,10,5), JWB_LARGO_S por escalon. Requiere JWB_PC_IP.
#   x  SERVIDOR + CLIENTE a la vez (-DJWB_FULL_CLIENTE=2), mejor caso (tarea nucleo 1 prio 3): la PC pide al JWPLC
#      a cada ritmo de JWB_RITMOS_MIXTO (100 500) y el JWPLC sondea a la PC cada JWB_CLI_MIXTO_MS (10). Requiere JWB_PC_IP.
#   m  varios clientes (como JWC15-b, ahora con tarea nucleo 1 prio 3): JWB_MULTI (4x1@100+1x1@10 = 4 HMI cada 100 ms
#      y un SCADA cada 10 ms, pc/jwb_tcp_capacidad.py) durante JWB_LARGO_S. Nadie debe quedar sin servicio.
#   Cierre (30 min como A14_3): JWB_PASOS=x JWB_RITMOS_MIXTO=500 JWB_LARGO_S=1800.
# Uso: jwb_jwc17.sh <prefijo>     (puertos: JWB_MASTER_PORT / JWB_SLAVE_PORT; un solo esclavo)
#   JWB_PASOS="a b c d e f g h" por defecto (l aparte: JWB_PASOS=l, 5 min). JWB_REPO=<raiz del repo> (por defecto, la de
#   este script). JWB_SEG=120. JWB_LIBS_TCP=<carpeta>: librerias fijas (ver abajo).
#   No editar este script mientras corre: bash lo lee a medida que avanza.
set -u
P="${1:-k}"; HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="${JWB_REPO:-$(cd "$HERE/../../../.." && pwd)}"
OUT="${JWB_OUT:-$PWD/jwb_resultados}"; mkdir -p "$OUT"; export JWB_OUT="$OUT"
# Un esclavo por defecto; con JWB_SLAVE2_PORT (28/12) corre con 2 esclavos fisicos (jwb_run.sh pasa NUM_DEVICES=2).
if [ -z "${JWB_SLAVE2_PORT:-}" ]; then export JWB_NUM_DEVICES=1; else unset JWB_NUM_DEVICES; fi
PASOS="${JWB_PASOS:-a b c d e f g h}"; SEG="${JWB_SEG:-120}"; LARGO="${JWB_LARGO_S:-300}"
RITMOS="${JWB_RITMOS:-100 250 400 500 750 1000}"
RITMOS_MIXTO="${JWB_RITMOS_MIXTO:-100 500}"; CLI_PER="${JWB_CLI_PERIODOS:-100,50,20,10,5}"; CLI_MIX="${JWB_CLI_MIXTO_MS:-10}"
MULTI="${JWB_MULTI:-4x1@100+1x1@10}"

# JWPLC_ModbusTCP del repo en modo fuente (el resto de librerias, del package instalado).
# JWB_LIBS_TCP=<carpeta> usa esa carpeta de librerias tal cual, sin rearmarla (p. ej. una copia con precompiled=full y
# un .a local de esta rama, solo para medir la brecha fuente/.a; ese .a no va al repo).
if [ -n "${JWB_LIBS_TCP:-}" ]; then
  LIBS="$JWB_LIBS_TCP"
  [ -d "$LIBS/JWPLC_ModbusTCP" ] || { echo "FALLO: $LIBS no tiene JWPLC_ModbusTCP"; exit 1; }
else
  LIBS="$OUT/${P}_libs_tcp_tarea"
  # Se rearma en cada corrida del script: siempre la libreria del commit actual (la carpeta es solo de este script).
  rm -rf "$LIBS"
  JWB_PKG="$REPO/JWPLC/2.1.0/libraries" bash "$HERE/jwb_libs_fuente.sh" "$LIBS" JWPLC_ModbusTCP || exit 1
fi
grep -q "beginTask" "$LIBS/JWPLC_ModbusTCP/src/JWPLC_ModbusTCP.h" || { echo "FALLO: $LIBS no trae beginTask (¿rama?)"; exit 1; }
export JWB_LIBRARIES="$LIBS"

# JWB_BUS_TAREA (2 = bus en el nucleo 0, 1 = en el del loop) y JWB_BUS_EXTRA (p. ej. "-DJWB_PERIODO_MS=2"): 24/12,
# matriz nucleo x WiFi; con WiFi el bus va en el nucleo 1 a ritmo fijo.
BASE="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DJWB_TAREA=${JWB_BUS_TAREA:-2} ${JWB_BUS_EXTRA:-}"
# WiFi activo durante la corrida (24/12, TCP en el nucleo 0 + WiFi): con JWB_WIFI_SSID / JWB_WIFI_PASS el maestro se
# conecta a esa red y la PC le manda la carga UDP de pc/jwb_wifi_carga.py (JWB_WIFI_CARGA="paquetes/s bytes", por
# defecto "200 512") mientras corre la carga TCP. La clave queda solo en JWBusTest_Master/jwb_wifi_cred.h (ignorado
# por git). La PC necesita llegar a las dos IP del maestro: cable a la red de la placa y la misma red WiFi.
if [ -n "${JWB_WIFI_SSID:-}" ]; then
  printf '#pragma once\n#define JWB_WIFI_SSID "%s"\n#define JWB_WIFI_PASS "%s"\n' "$JWB_WIFI_SSID" "${JWB_WIFI_PASS:-}" \
    > "$HERE/../JWBusTest_Master/jwb_wifi_cred.h"
  BASE="$BASE -DJWB_WIFI=1"
fi
T0="-DJWB_TCP_TAREA=0"
T_N0="-DJWB_TCP_TAREA=1 -DJWB_TCP_TAREA_NUCLEO=0 -DJWB_TCP_TAREA_PRIO=2"
T_N1="-DJWB_TCP_TAREA=1 -DJWB_TCP_TAREA_NUCLEO=1 -DJWB_TCP_TAREA_PRIO=3"
T_N1P2="-DJWB_TCP_TAREA=1 -DJWB_TCP_TAREA_NUCLEO=1 -DJWB_TCP_TAREA_PRIO=2"
PESADO="-DJWB_LOOP_BLOQUEO_MS=30 -DJWB_LOOP_BLOQUEO_CADA_MS=200"

# Servidor Modbus TCP de la PC para los pasos con el JWPLC como cliente (y, x).
SRV=""
servidor_pc() {
  : "${JWB_PC_IP:?falta JWB_PC_IP (IP de esta PC en la red de la placa) para los pasos y/x}"
  python -I "$HERE/jwb_tcp_servidor.py" --duracion "$2" --out "$OUT/$1.servidor.txt" > "$OUT/$1.servidor.log" 2>&1 &
  SRV=$!; sleep 1
  kill -0 "$SRV" 2>/dev/null || { echo "FALLO: el servidor de la PC no arranco"; cat "$OUT/$1.servidor.log"; SRV=""; return 1; }
}
parar_servidor_pc() { [ -n "$SRV" ] && { kill "$SRV" 2>/dev/null; wait "$SRV" 2>/dev/null; }; SRV=""; }
cli_flags() { echo "-DJWB_CLI_IP=${JWB_PC_IP//./,} -DJWB_CLI_PERIODOS=$1 -DJWB_CLI_ESCALON_S=$2"; }

# corrida <etiqueta> <segundos> "<defines>" <cliente de la PC: carga|coherencia|ninguno> <ritmo>
corrida() {
  local tag="$1" dur="$2" flags="$3" cli="$4" rate="$5"
  # Log viejo de una corrida anterior con la misma etiqueta: la IP se leeria de ahi y la carga empezaria antes de subir.
  rm -f "$OUT/$tag.master.log"
  bash "$HERE/jwb_run.sh" "$tag" "$BASE -DTEST_DURATION_S=$dur $flags -DJWB_FULL=1 -DJWB_FULL_ESPERA_TCP=1" &
  local run=$! log="$OUT/$tag.master.log" ip=""
  for _ in $(seq 1 240); do
    [ -f "$log" ] && ip=$(sed -n 's/.*JWB_FULL listo IP=\([0-9.]*\).*/\1/p' "$log" | head -1)
    [ -n "$ip" ] && break
    kill -0 "$run" 2>/dev/null || break
    sleep 1
  done
  if [ -z "$ip" ]; then echo "FALLO: $tag no anuncio su IP"; wait "$run"; return 1; fi
  echo "$tag: $cli a $rate contra $ip durante $((dur + 5)) s"
  local wpid="" wip=""
  if [ -n "${JWB_WIFI_SSID:-}" ]; then
    for _ in $(seq 1 60); do
      wip=$(sed -n 's/.*WIFI | conectado IP=\([0-9.]*\).*/\1/p' "$log" | head -1)
      [ -n "$wip" ] && break
      sleep 1
    done
    if [ -n "$wip" ]; then
      python -I "$HERE/jwb_wifi_carga.py" "$wip" $((dur + 5)) ${JWB_WIFI_CARGA:-200 512} "$OUT/$tag" > /dev/null 2>&1 &
      wpid=$!
      echo "$tag: carga WiFi ${JWB_WIFI_CARGA:-200 512} contra $wip"
    else
      echo "AVISO: $tag sin IP WiFi en 60 s: corre sin carga WiFi"
    fi
  fi
  if [ "$cli" = "ninguno" ]; then
    :
  elif [ "$cli" = "capacidad" ]; then
    python -I "$HERE/jwb_tcp_capacidad.py" --host "$ip" --escalones "$rate" --segundos "$dur" --out "$OUT/$tag.tcp.txt"
  elif [ "$cli" = "coherencia" ]; then
    python -I "$HERE/jwb_tcp_coherencia.py" --host "$ip" --rate "$rate" --duration $((dur + 5)) --out "$OUT/$tag.tcp.txt"
  else
    python -I "$HERE/jwb_tcp_robustez.py" --host "$ip" --rate "$rate" --duration $((dur + 5)) --out "$OUT/$tag.tcp.txt"
  fi
  wait "$run"
  [ -n "$wpid" ] && wait "$wpid"
  [ -n "$wip" ] && grep -h "FINAL" "$OUT/$tag.wifi.log" | tail -2
  grep -h "WIFI" "$log" | tail -2
  grep -h "JWC17 |\|CLIENTE | periodo" "$log" | tail -6
}

for paso in $PASOS; do
  case "$paso" in
    a) corrida "${P}a_sin_tarea" "$SEG" "$T0" carga 1000 ;;
    b) corrida "${P}b_tarea_n0" "$SEG" "$T_N0" carga 1000 ;;
    c) corrida "${P}c_tarea_n1" "$SEG" "$T_N1" carga 1000 ;;
    d) corrida "${P}d_sin_tarea_pesado" "$SEG" "$T0 $PESADO" carga 100 ;;
    e) corrida "${P}e_tarea_n0_pesado" "$SEG" "$T_N0 $PESADO" carga 100 ;;
    i) corrida "${P}i_tarea_n1_pesado" "$SEG" "$T_N1 $PESADO" carga 100 ;;
    j) corrida "${P}j_tarea_n1_p2" "$SEG" "$T_N1P2" carga 1000 ;;
    q) corrida "${P}q_tarea_n1_p2_pesado" "$SEG" "$T_N1P2 $PESADO" carga 100 ;;
    f) corrida "${P}f_tarea_n1_coh_sin_candado" "$SEG" "$T_N1 -DJWB_COHERENCIA=2" coherencia 400 ;;
    g) corrida "${P}g_tarea_n1_coh_candado" "$SEG" "$T_N1 -DJWB_COHERENCIA=1" coherencia 400 ;;
    h) corrida "${P}h_sin_tarea_coh_candado" "$SEG" "$T0 -DJWB_COHERENCIA=1" coherencia 400 ;;
    l) N="${JWB_LARGO_NUCLEO:-1}"; [ "$N" = "1" ] && TL="$T_N1" || TL="$T_N0"
       corrida "${P}l_tarea_n${N}_largo" "$LARGO" "$TL" carga "${JWB_RITMO_L:-1000}" ;;
    s) for r in $RITMOS; do corrida "${P}s${r}_tarea_n1" "$LARGO" "$T_N1" carga "$r"; done ;;
    y) n=$(awk -F, '{print NF}' <<<"$CLI_PER"); d=$((n * LARGO + 2))
       servidor_pc "${P}y_cliente" $((d + 240)) || continue
       corrida "${P}y_cliente" "$d" "-DJWB_FULL_CLIENTE=1 $(cli_flags "$CLI_PER" "$LARGO")" ninguno 0
       parar_servidor_pc ;;
    m) corrida "${P}m_varios_clientes" "$LARGO" "$T_N1" capacidad "$MULTI" ;;
    x) for r in $RITMOS_MIXTO; do
         servidor_pc "${P}x${r}_mixto" $((LARGO + 240)) || continue
         corrida "${P}x${r}_mixto" "$LARGO" "$T_N1 -DJWB_FULL_CLIENTE=2 $(cli_flags "$CLI_MIX" "$LARGO")" carga "$r"
         parar_servidor_pc
       done ;;
    *) echo "paso desconocido: $paso" ;;
  esac
done
echo "### JWC17 TERMINADO"
