#!/usr/bin/env bash
# Copia librerias del package JWPLC instalado en modo fuente (sin precompiled=full ni ldflags), para compilarlas
# desde el codigo con JWB_LIBRARIES=<destino>. Solo copia .h/.c/.cpp y library.properties filtrado; no borra nada.
# Uso: jwb_libs_fuente.sh <destino> <libreria>...
#   RTU como Alpha14 (JWC11-JWC13): jwb_libs_fuente.sh <dir> JW_RS485 JWPLC_RS485 JW_ModbusRTU JWPLC_ModbusRTU
#   pila TCP (t1):                  jwb_libs_fuente.sh <dir> JWPLC_Ethernet SPI JWPLC_ModbusTCP
# Variable: JWB_PKG=<carpeta libraries del package> (por defecto el 2.1.0-alpha.20 instalado por el OpenPLC Editor)
set -eu
D="$1"; shift
PKG="${JWB_PKG:-$LOCALAPPDATA/Arduino15/packages/jwplc/hardware/esp32/2.1.0-alpha.20/libraries}"
[ -d "$PKG" ] || { echo "no existe $PKG (fijar JWB_PKG)"; exit 1; }
[ -e "$D" ] && [ -n "$(ls -A "$D" 2>/dev/null)" ] && { echo "$D ya existe y no esta vacio: usar otra carpeta"; exit 1; }
for l in "$@"; do
  [ -d "$PKG/$l/src" ] || { echo "no existe $PKG/$l"; exit 1; }
  (cd "$PKG/$l/src" && find . -type f \( -name '*.h' -o -name '*.c' -o -name '*.cpp' \)) | while read -r f; do
    mkdir -p "$D/$l/src/$(dirname "$f")"; cp "$PKG/$l/src/$f" "$D/$l/src/$f"
  done
  grep -v '^precompiled\|^ldflags' "$PKG/$l/library.properties" > "$D/$l/library.properties"
  echo "$l -> $D/$l (fuente)"
done
