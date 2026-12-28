#!/usr/bin/env bash
# Una corrida del banco JW-Bus desde la PC: sube el esclavo y el maestro con la
# misma configuracion y captura los dos monitores hasta la linea FINAL.
#
# Uso:   jwb_run.sh <etiqueta> "<defines>"
# Ej.:   jwb_run.sh g3_chain_expmix "-DTEST_PROTOCOL=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1"
#
# Variables (con su valor por defecto):
#   JWB_MASTER_PORT=COM3   JWB_SLAVE_PORT=COM7   JWB_NUM_DEVICES=1
#   JWB_SLAVE2_PORT=<puerto> (opcional): segundo esclavo con MY_DEVICE=1; con él, JWB_NUM_DEVICES pasa a 2
#   JWB_FQBN=jwplc:esp32:jwplcbasic (package publicado; jwplc_local = repo)
#   JWB_MASTER_FQBN=<fqbn> (opcional, 28/12): placa del maestro si no es la de los esclavos,
#     p. ej. jwplc_local:esp32:jwplcbasicv3 (maestro v3 con esclavos v2)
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
MFQBN="${JWB_MASTER_FQBN:-$FQBN}"
MPORT="${JWB_MASTER_PORT:-COM3}"; SPORT="${JWB_SLAVE_PORT:-COM7}"
OUT="${JWB_OUT:-$PWD/jwb_resultados}"; mkdir -p "$OUT"
BUILD="${TMPDIR:-/tmp}/jwb_build"
S2PORT="${JWB_SLAVE2_PORT:-}"
NDEV="${JWB_NUM_DEVICES:-1}"; [ -n "$S2PORT" ] && NDEV="${JWB_NUM_DEVICES:-2}"
COMMON="-DNUM_DEVICES=$NDEV $FLAGS"
# Duracion de la corrida para jwb_capture.py (con JWB_QUIET el maestro calla hasta el FINAL).
export JWB_DURACION_S="$(sed -n 's/.*-DTEST_DURATION_S=\([0-9]*\).*/\1/p' <<<"$COMMON" | tail -1)"
LIBARGS=(); [ -n "${JWB_LIBRARIES:-}" ] && LIBARGS=(--libraries "$JWB_LIBRARIES")

echo "### $TAG | $COMMON"
"$CLI" compile -b "$FQBN" "${LIBARGS[@]}" --build-path "$BUILD/slave" \
  --build-property "compiler.cpp.extra_flags=$COMMON -DMY_DEVICE=0" \
  -u -p "$SPORT" "$SKETCHES/JWBusTest_Slave" > "$OUT/$TAG.slave_build.log" 2>&1 \
  || { echo "FALLO subida esclavo"; tail -20 "$OUT/$TAG.slave_build.log"; exit 1; }
echo "esclavo subido"
if [ -n "$S2PORT" ]; then
  "$CLI" compile -b "$FQBN" "${LIBARGS[@]}" --build-path "$BUILD/slave2" \
    --build-property "compiler.cpp.extra_flags=$COMMON -DMY_DEVICE=1" \
    -u -p "$S2PORT" "$SKETCHES/JWBusTest_Slave" > "$OUT/$TAG.slave2_build.log" 2>&1 \
    || { echo "FALLO subida esclavo 2"; tail -20 "$OUT/$TAG.slave2_build.log"; exit 1; }
  echo "esclavo 2 subido"
fi
"$CLI" compile -b "$MFQBN" "${LIBARGS[@]}" --build-path "$BUILD/master" \
  --build-property "compiler.cpp.extra_flags=$COMMON" \
  -u -p "$MPORT" "$SKETCHES/JWBusTest_Master" > "$OUT/$TAG.master_build.log" 2>&1 \
  || { echo "FALLO subida maestro"; tail -20 "$OUT/$TAG.master_build.log"; exit 1; }
echo "maestro subido"
python -I "$HERE/jwb_capture.py" "$OUT/$TAG" "$MPORT" "$SPORT" $S2PORT
