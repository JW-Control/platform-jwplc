#!/usr/bin/env bash
# A21 U3: genera out/jw_modbus/jw-modbus.stlib (bloques JW_MB_READ / JW_MB_WRITE) con el STruC++ del editor.
# Uso (desde la raíz de platform-jwplc): tools/alpha21/jw_modbus/build-stlib.sh [ruta de openplc-editor]
set -eu
EDITOR="${1:-../openplc-editor}"
CLI="$EDITOR/node_modules/strucpp/dist/node/cli.js"
[ -f "$CLI" ] || { echo "No encuentro STruC++ en $CLI" >&2; exit 1; }
node "$CLI" --version
node "$CLI" --compile-lib tools/alpha21/jw_modbus/src -o out/jw_modbus \
  --lib-name jw-modbus --lib-version 1.0.0 --lib-namespace jw_modbus
sha256sum out/jw_modbus/jw-modbus.stlib
