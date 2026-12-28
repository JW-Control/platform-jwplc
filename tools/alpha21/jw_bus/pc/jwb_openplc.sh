#!/usr/bin/env bash
# JWC7: maestro JW-Bus dentro del runtime de OpenPLC (solo banco, no es integracion de producto).
#
# Toma un proyecto ya compilado por el OpenPLC Editor JWPLC Edition (carpeta build/<placa>), le agrega el maestro
# del banco como sketch del runtime (ext/arduino_sketch.h + USE_ARDUINO_SKETCH), lo vuelve a compilar con el
# arduino-cli del editor, lo sube al maestro y captura hasta la linea FINAL.
#
# Uso (Git Bash, desde la carpeta donde se guardan los resultados, p. ej. Bus_JW):
#   jwb_openplc.sh <etiqueta> ["<defines extra>"]
#   Ej.: jwb_openplc.sh op1
#
# Requisitos:
#   - Proyecto del editor compilado una vez (boton Compilar), sin modulos en el Backplane y sin Modbus por Serial2.
#   - Esclavos ya cargados con JWBusTest_Slave (NUM_DEVICES=2, MY_DEVICE=0/1, mismo perfil), como en el cierre.
#
# Variables (con su valor por defecto):
#   JWB_OPENPLC_PROJ=$HOME/Documents/Bus_JW/openplc_jwbus   proyecto del editor
#   JWB_OPENPLC_BOARD="JWPLC BASIC [2.0.0]"                   subcarpeta de build/
#   JWB_MASTER_PORT=COM3   JWB_CLI=arduino-cli del editor   JWB_FQBN=jwplc:esp32:jwplcbasic
#   JWB_OUT=./jwb_resultados   JWB_WORK=./jwb_openplc_work (copia de trabajo, se rehace en cada corrida)
#   JWB_WIFI_SSID / JWB_WIFI_PASS (opcional): conecta el maestro a esa red y activa la carga WiFi (JWB_WIFI=1);
#     la clave solo se escribe en la copia de trabajo, nunca en el repo. La carga la manda pc/jwb_wifi_carga.py
#     (JWB_WIFI_CARGA="200 512" por defecto) cuando el maestro anuncia su IP WiFi.
#   JWB_TCP_RITMO=N (opcional, 24/12): activa el servidor Modbus TCP del producto en el maestro (-DJWB_OP_TCP=1,
#     motor ASYNC) y lo carga con pc/jwb_tcp_robustez.py a N req/s (FC03/125) cuando anuncia su IP Ethernet.
#     JWB_OP_DUR = duracion en s (300); se pasa como -DTEST_DURATION_S.
# Matriz nucleo x WiFi (24/12): sin defines = bus en el nucleo 0 continuo; "-DJWB_PERIODO_MS=2" = nucleo 0 a 2 ms;
#   "-DJWB_TAREA=1 -DJWB_PERIODO_MS=2" = bus (tarea e interrupcion) en el nucleo 1, el del scan, a 2 ms.
# Por defecto: CHAIN, trama v1, maestro por interrupcion, bus en tarea propia (nucleo 0), EXPMIX, 2 esclavos, 300 s.
set -u
TAG="${1:?uso: jwb_openplc.sh <etiqueta> [\"<defines extra>\"]}"; EXTRA="${2:-}"
HERE="$(cd "$(dirname "$0")" && pwd)"
SKETCHES="$(cd "$HERE/.." && pwd)"
CLI="${JWB_CLI:-$LOCALAPPDATA/Programs/open-plc-editor-jwplc/resources/bin/arduino-cli.exe}"
FQBN="${JWB_FQBN:-jwplc:esp32:jwplcbasic}"
MPORT="${JWB_MASTER_PORT:-COM3}"
PROJ="${JWB_OPENPLC_PROJ:-$HOME/Documents/Bus_JW/openplc_jwbus}"
BOARD="${JWB_OPENPLC_BOARD:-JWPLC BASIC [2.0.0]}"
OUT="${JWB_OUT:-$PWD/jwb_resultados}"; mkdir -p "$OUT"
WORK="${JWB_WORK:-$PWD/jwb_openplc_work}"
# arduino-cli.exe es de Windows: rutas en formato C:/... (Git Bash no convierte las que van dentro de -L...).
winpath() { if command -v cygpath > /dev/null; then cygpath -m "$1"; else echo "$1"; fi; }

SRC="$PROJ/build/$BOARD"
[ -f "$SRC/examples/Baremetal/Baremetal.ino" ] || { echo "No encuentro $SRC/examples/Baremetal: compila el proyecto en el editor"; exit 1; }
# Editores viejos dejan el programa precompilado en precompile/libOpenPLCUserLib.a; los nuevos (24/12) lo compilan
# desde src/ (pou_*.cpp, configuration.cpp), que ya entra como --library.
USERLIB_A=0; [ -f "$SRC/precompile/libOpenPLCUserLib.a" ] && USERLIB_A=1

# Copia de trabajo: el proyecto del editor no se toca.
rm -rf "$WORK"; mkdir -p "$WORK/proj" "$WORK/OpenPLCUserLib/src/esp32"
cp -r "$SRC/src" "$SRC/examples" "$WORK/proj/"
rm -rf "$WORK/proj/examples/Baremetal/build"
E="$WORK/proj/examples/Baremetal/ext"; mkdir -p "$E"
cp "$SKETCHES/JWBusTest_OpenPLC/arduino_sketch.h" "$E/"
cp "$SKETCHES/JWBusTest_Master/JWBusTest_Master.ino" "$E/jwbus_master_main.h"
cp "$SKETCHES"/JWBusTest_Master/*.h "$E/"
# Programa Ladder ya compilado por el editor, como libreria precompilada (igual que hace el editor).
O="$WORK/OpenPLCUserLib"
USERLIB=()
if [ "$USERLIB_A" = 1 ]; then
cp "$SRC/src/OpenPLCUserLib.h" "$O/src/"; cp "$SRC/precompile/libOpenPLCUserLib.a" "$O/src/esp32/"
printf 'name=OpenPLCUserLib\nversion=1.0.0\nauthor=OpenPLC\nmaintainer=OpenPLC\nsentence=Programa del proyecto\nparagraph=-\ncategory=Other\nurl=-\narchitectures=*\nprecompiled=true\n' > "$O/library.properties"
USERLIB=(--library "$(winpath "$O")" --build-property "compiler.libraries.ldflags=-L$(winpath "$O/src/esp32") -lOpenPLCUserLib")
fi

DUR="${JWB_OP_DUR:-300}"
FLAGS="-DUSE_ARDUINO_SKETCH -DTEST_DURATION_S=$DUR $EXTRA"
TCPLIB=()
if [ -n "${JWB_TCP_RITMO:-}" ]; then
  FLAGS="$FLAGS -DJWB_OP_TCP=1 -DJWB_OP_TCP_PORT=${JWB_OP_TCP_PORT:-1502}"
  # JWPLC_ModbusTCP del repo en modo fuente (el package publicado del editor no trae motor()/holding() ni el sondeo
  # de 1500 us). El resto de librerias sigue siendo el del package.
  REPO="${JWB_REPO:-$(cd "$HERE/../../../.." && pwd)}"
  JWB_PKG="$REPO/JWPLC/2.1.0/libraries" bash "$HERE/jwb_libs_fuente.sh" "$WORK/libs_tcp" JWPLC_ModbusTCP || exit 1
  TCPLIB=(--library "$(winpath "$WORK/libs_tcp/JWPLC_ModbusTCP")")
fi
if [ -n "${JWB_WIFI_SSID:-}" ]; then
  printf '#pragma once\n#define JWB_WIFI_SSID "%s"\n#define JWB_WIFI_PASS "%s"\n' "$JWB_WIFI_SSID" "${JWB_WIFI_PASS:-}" > "$E/jwb_wifi_cred.h"
  FLAGS="$FLAGS -DJWB_WIFI=1"
fi
echo "### $TAG | OpenPLC + JW-Bus | $FLAGS"
"$CLI" compile -b "$FQBN" --build-path "$(winpath "$WORK/build")" \
  --library "$(winpath "$WORK/proj/src")" "${USERLIB[@]}" "${TCPLIB[@]}" \
  --build-property "compiler.cpp.extra_flags=$FLAGS" \
  -u -p "$MPORT" "$(winpath "$WORK/proj/examples/Baremetal")" > "$OUT/$TAG.master_build.log" 2>&1 \
  || { echo "FALLO compilacion/subida del maestro (ver $OUT/$TAG.master_build.log)"; tail -20 "$OUT/$TAG.master_build.log"; exit 1; }
echo "maestro subido (OpenPLC + JW-Bus)"

# En Git Bash «python» es un alias interactivo (winpty); dentro de un script hay que llamar a python.exe.
PY="${JWB_PYTHON:-python.exe}"
"$PY" -I "$HERE/jwb_capture.py" "$OUT/$TAG" "$MPORT" "${JWB_SLAVE_PORT:-COM99}" ${JWB_SLAVE2_PORT:+"$JWB_SLAVE2_PORT"} &
CAP=$!
LOG="$OUT/$TAG.master.log"
# espera_ip <patron sed> : IP que anuncia el maestro en su log (60 s como mucho)
espera_ip() {
  local ip=""
  for _ in $(seq 1 60); do
    [ -f "$LOG" ] && ip=$(sed -n "s/.*$1\([0-9.]*\).*/\1/p" "$LOG" | head -1)
    [ -n "$ip" ] && break
    kill -0 "$CAP" 2>/dev/null || break
    sleep 1
  done
  echo "$ip"
}
WPID=""; TPID=""
if [ -n "${JWB_WIFI_SSID:-}" ]; then
  WIP=$(espera_ip "WIFI | conectado IP=")
  if [ -n "$WIP" ]; then
    "$PY" -I "$HERE/jwb_wifi_carga.py" "$WIP" $((DUR + 5)) ${JWB_WIFI_CARGA:-200 512} "$OUT/$TAG" > /dev/null 2>&1 &
    WPID=$!; echo "$TAG: carga WiFi ${JWB_WIFI_CARGA:-200 512} contra $WIP"
  else
    echo "AVISO: $TAG sin IP WiFi en 60 s: corre sin carga WiFi"
  fi
fi
if [ -n "${JWB_TCP_RITMO:-}" ]; then
  TIP=$(espera_ip "JWB_OP_TCP listo IP=")
  if [ -n "$TIP" ]; then
    "$PY" -I "$HERE/jwb_tcp_robustez.py" --host "$TIP" --port "${JWB_OP_TCP_PORT:-1502}" --rate "$JWB_TCP_RITMO" --duration $((DUR + 5)) \
      --out "$OUT/$TAG.tcp.txt" > "$OUT/$TAG.tcp.log" 2>&1 &
    TPID=$!; echo "$TAG: Modbus TCP a $JWB_TCP_RITMO req/s contra $TIP"
  else
    echo "AVISO: $TAG sin IP Ethernet en 60 s: corre sin carga TCP"
  fi
fi
wait "$CAP"
[ -n "$TPID" ] && wait "$TPID"
[ -n "$WPID" ] && wait "$WPID"
grep -h "OPENPLC FINAL\|OPENPLC TCP\|^FINAL\|WIFI FINAL\|JWB_OP_TCP |" "$LOG" | tail -6
[ -n "$TPID" ] && grep -h "ROBUSTEZ\|LATENCIA" "$OUT/$TAG.tcp.txt" "$OUT/$TAG.tcp.log" 2>/dev/null | tail -2
[ -n "$WPID" ] && grep -h "FINAL" "$OUT/$TAG.wifi.log" 2>/dev/null | tail -1
