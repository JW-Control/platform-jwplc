#!/usr/bin/env bash
# 30/12 (alpha.22): JW-Bus con varios JWPLC Basic v3 en el mismo par A/B (1 maestro + hasta 15 esclavos).
# Compara, con los MISMOS 16 módulos, cuántos equipos los reparten y a qué velocidad. Todas las placas quedan
# conectadas en todas las corridas: las que no participan escuchan sin transmitir, así la carga eléctrica no cambia.
# Se compila un solo esclavo por caso y el número de equipo se da por el puerto serie (jwb_asignar.py).
#
# Uso (Git Bash, raíz del repo):
#   JWB_MASTER_PORT=COM18 JWB_SLAVE_PORTS="COM19 COM20 ..." bash tools/alpha21/jw_bus/pc/jwb_varios.sh <prefijo>
#   JWB_EQUIPOS="1 2 4 9"   cuántos esclavos participan (por defecto: 1, la mitad y todos)
#   JWB_BAUDIOS="500000 4000000 5000000"   JWB_LARGO_S=60   JWB_BAUDIOS_EXTRA="<banderas>"
# Usar un prefijo nuevo en cada tanda. Terminación: 120 ohm solo en los dos extremos. GND común entre las placas.
set -u
P="${1:?prefijo}"; HERE="$(cd "$(dirname "$0")" && pwd)"; SK="$(cd "$HERE/.." && pwd)"
CLI="${JWB_CLI:-$LOCALAPPDATA/Programs/OpenPLC Editor - JWPLC Edition/resources/bin/arduino-cli.exe}"
FQBN="${JWB_BAUDIOS_FQBN:-jwplc_local:esp32:jwplcbasicv3}"
MPORT="${JWB_MASTER_PORT:?falta JWB_MASTER_PORT}"
read -r -a PUERTOS <<<"${JWB_SLAVE_PORTS:?falta JWB_SLAVE_PORTS}"
TOTAL=${#PUERTOS[@]}
[ "$TOTAL" -le 15 ] || { echo "como máximo 15 esclavos"; exit 1; }
MITAD=$(( TOTAL / 2 ))
if [ "$TOTAL" -eq 1 ]; then DEF="1"; elif [ "$MITAD" -le 1 ]; then DEF="1 $TOTAL"; else DEF="1 $MITAD $TOTAL"; fi
EQUIPOS="${JWB_EQUIPOS:-$DEF}"
for n in $EQUIPOS; do [ "$n" -ge 1 ] && [ "$n" -le "$TOTAL" ] || { echo "JWB_EQUIPOS: $n fuera de 1..$TOTAL"; exit 1; }; done
BAUDIOS="${JWB_BAUDIOS:-500000 4000000 5000000}"; LARGO="${JWB_LARGO_S:-60}"
OUT="${JWB_OUT:-$PWD/jwb_resultados}"; mkdir -p "$OUT"; BUILD="${TMPDIR:-/tmp}/jwb_build_varios"
TABLA="$OUT/${P}_tabla.txt"
[ ! -e "$TABLA" ] || { echo "ya existe $TABLA: usar otro prefijo"; exit 1; }
LIBARGS=(); [ -n "${JWB_LIBRARIES:-}" ] && LIBARGS=(--libraries "$JWB_LIBRARIES")
export JWB_DURACION_S="$LARGO"
BASE="-DTEST_PROTOCOL=1 -DJWB_MASTER_ISR=1 -DJWB_ISR=1 -DJWB_TRAMA=1 -DJWBUS_MODE=1 -DTEST_PROFILE=1 -DJWB_NUM_SLOTS=16"
BASE="$BASE -DJWB_TAREA=1 -DJWB_PERIODO_MS=${JWB_PERIODO_MS:-5} -DJWB_TAREA_PRIO=4 -DJWB_QUIET=1 -DTEST_DURATION_S=$LARGO"
BASE="$BASE -DJWB_DEV_SERIE=1 ${JWB_BAUDIOS_EXTRA:-}"

compilar() { # <carpeta> <sketch> <banderas>
  "$CLI" compile -b "$FQBN" "${LIBARGS[@]}" --build-path "$BUILD/$1" \
    --build-property "compiler.cpp.extra_flags=$3" "$SK/$2" > "$OUT/${P}_$1_build.log" 2>&1 \
    || { echo "FALLO al compilar $2"; tail -20 "$OUT/${P}_$1_build.log"; return 1; }
}
subir() { "$CLI" upload -b "$FQBN" -p "$1" --input-dir "$BUILD/$2" > "$OUT/${P}_subida_$1.log" 2>&1; }
v() { sed -n "s/.*[ |]$1=\([0-9]*\).*/\1/p" <<<"$2"; }

printf '%-9s %-8s %-11s %-8s %-8s %-15s %-5s %-8s %-9s %-10s %s\n' velocidad equipos ciclo_prom p99 max ok/ciclos crc \
  timeouts saltados crc_esclav nota > "$TABLA"
for b in $BAUDIOS; do
  for n in $EQUIPOS; do
    TAG="${P}_${b}_${n}eq"; F="$BASE -DNUM_DEVICES=$n -DJWB_BAUD=${b}UL"
    echo "### $TAG | $n de $TOTAL esclavos, $b baudios, $LARGO s"
    compilar slave JWBusTest_Slave "$F" & c1=$!; compilar master JWBusTest_Master "$F" & c2=$!
    wait $c1; r1=$?; wait $c2; r2=$?; [ $r1 -eq 0 ] && [ $r2 -eq 0 ] || exit 1
    pids=(); for p in "${PUERTOS[@]}"; do subir "$p" slave & pids+=($!); done
    mal=0; for i in "${!pids[@]}"; do wait "${pids[$i]}" || { echo "FALLO al subir a ${PUERTOS[$i]}"; mal=1; }; done
    [ $mal -eq 0 ] || exit 1
    python -I "$HERE/jwb_asignar.py" "${PUERTOS[@]}" || exit 1
    subir "$MPORT" master || { echo "FALLO al subir el maestro"; tail -5 "$OUT/${P}_subida_$MPORT.log"; exit 1; }
    python -I "$HERE/jwb_capture.py" "$OUT/$TAG" "$MPORT" "${PUERTOS[@]}"
    L="$(grep -h '^FINAL' "$OUT/$TAG.master.log" 2>/dev/null | tail -1)"
    PER="$(grep -h '^PERIODO' "$OUT/$TAG.master.log" 2>/dev/null | tail -1)"
    if [ -z "$L" ]; then printf '%-9s %-8s %s\n' "$b" "$n" "SIN FINAL" >> "$TABLA"; cat "$TABLA"; continue; fi
    avg=$(v avg "$L"); p99=$(v p99 "$L"); mx=$(v max "$L"); cyc=$(v cycles "$L"); ok=$(v ok "$L")
    crc=$(v crc "$L"); tmo=$(v timeouts "$L"); sal=$(v saltados "$PER")
    cesc=$(grep -h '^SLAVE-ISR' "$OUT/$TAG".slave*.log 2>/dev/null | sed -n 's/.*crcErr=\([0-9]*\).*/\1/p' | awk '{s+=$1} END{print s+0}')
    nota=""; { [ "$ok" != "$cyc" ] || [ "${crc:-0}" != 0 ] || [ "${tmo:-0}" != 0 ] || [ "$cesc" != 0 ]; } && nota="CON ERRORES"
    printf '%-9s %-8s %-11s %-8s %-8s %-15s %-5s %-8s %-9s %-10s %s\n' "$b" "$n" "${avg}us" "${p99}us" "${mx}us" "$ok/$cyc" \
      "$crc" "$tmo" "${sal:-?}" "$cesc" "$nota" >> "$TABLA"
    echo "=== TABLA ACUMULADA ($TABLA)"; cat "$TABLA"
  done
done
echo "### JWB VARIOS TERMINADO"
