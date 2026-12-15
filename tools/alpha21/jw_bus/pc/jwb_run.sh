#!/usr/bin/env bash
# Una corrida del banco JW-Bus desde la PC: sube el esclavo y el maestro con la
# misma configuracion y captura los dos monitores hasta la linea FINAL.
#
# Uso:   jwb_run.sh <etiqueta> "<defines>"
# Ej.:   jwb_run.sh g3_chain_expmix "-DTEST_PROTOCOL=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1"
#
# Variables (con su valor por defecto):
#   JWB_MASTER_PORT=COM3   JWB_SLAVE_PORT=COM7   JWB_NUM_DEVICES=1
#   JWB_FQBN=jwplc:esp32:jwplcbasic (package publicado; jwplc_local = repo)
#   JWB_CLI=arduino-cli del OpenPLC Editor JWPLC Edition instalado
#   JWB_OUT=./jwb_resultados (logs: <etiqueta>.master.log, .slave.log, *_build.log)
#   JWB_LIBRARIES=<carpeta> (opcional): librerías que reemplazan a las del package, p. ej. copias
#     de JW_RS485/JWPLC_RS485/JW_ModbusRTU/JWPLC_ModbusRTU sin precompiled=full, para compilarlas desde fuente
set -u
TAG="$1"; FLAGS="$2"
HERE="$(cd "$(dirname "$0")" && pwd)"
SKETCHES="$(cd "$HERE/.." && pwd)"
CLI="${JWB_CLI:-$LOCALAPPDATA/Programs/OpenPLC Editor - JWPLC Edition/resources/bin/arduino-cli.exe}"
FQBN="${JWB_FQBN:-jwplc:esp32:jwplcbasic}"
MPORT="${JWB_MASTER_PORT:-COM3}"; SPORT="${JWB_SLAVE_PORT:-COM7}"
OUT="${JWB_OUT:-$PWD/jwb_resultados}"; mkdir -p "$OUT"
BUILD="${TMPDIR:-/tmp}/jwb_build"
COMMON="-DNUM_DEVICES=${JWB_NUM_DEVICES:-1} $FLAGS"
LIBARGS=(); [ -n "${JWB_LIBRARIES:-}" ] && LIBARGS=(--libraries "$JWB_LIBRARIES")

echo "### $TAG | $COMMON"
"$CLI" compile -b "$FQBN" "${LIBARGS[@]}" --build-path "$BUILD/slave" \
  --build-property "compiler.cpp.extra_flags=$COMMON -DMY_DEVICE=0" \
  -u -p "$SPORT" "$SKETCHES/JWBusTest_Slave" > "$OUT/$TAG.slave_build.log" 2>&1 \
  || { echo "FALLO subida esclavo"; tail -20 "$OUT/$TAG.slave_build.log"; exit 1; }
echo "esclavo subido"
"$CLI" compile -b "$FQBN" "${LIBARGS[@]}" --build-path "$BUILD/master" \
  --build-property "compiler.cpp.extra_flags=$COMMON" \
  -u -p "$MPORT" "$SKETCHES/JWBusTest_Master" > "$OUT/$TAG.master_build.log" 2>&1 \
  || { echo "FALLO subida maestro"; tail -20 "$OUT/$TAG.master_build.log"; exit 1; }
echo "maestro subido"
python -I "$HERE/jwb_capture.py" "$OUT/$TAG" "$MPORT" "$SPORT"
