'use strict';
// Desglosa el .map de GNU ld de un programa ESP32 por origen: librería Arduino, archivo .a del IDF u objeto.
// Cuenta solo lo que ocupa la imagen en flash (texto, rodata, IRAM y datos inicializados).
//
// Uso:
//   arduino-cli compile -b jwplc_local:esp32:jwplcbasic --build-path <dir> tools/jwplc-recovery/JWPLC_Recovery
//   node tools/alpha21/factory_desglose/desglose-map.cjs <dir>/JWPLC_Recovery.ino.map [grupo|objeto] [filas]
//
// Nota: los textos fusionados (.rodata.str*) de todo el programa quedan a nombre del primer objeto que los
// trae (en la recuperación, JWPLC_Recovery.ino.cpp.o); por eso se mide por direcciones y no por el tamaño
// que el mapa anota antes de fusionar.
const fs = require('fs');

const file = process.argv[2];
if (!file) {
  console.error('Uso: node desglose-map.cjs <archivo.map> [grupo|objeto] [filas]');
  process.exit(2);
}
const modo = process.argv[3] || 'grupo';
const filas = Number(process.argv[4] || 60);
const lines = fs.readFileSync(file, 'utf8').split(/\r?\n/);

// Secciones de salida que van en la imagen (las .bss y .noinit no ocupan flash).
const EN_IMAGEN = /^\.(flash\.text|flash\.rodata|flash\.appdesc|iram0\.text|iram0\.vectors|dram0\.data|rtc\.text|rtc\.data|rtc\.force_fast|rtc\.force_slow|flash\.init_array)\b/;

function origen(path) {
  const p = path.replace(/\\/g, '/');
  const lib = p.match(/\/libraries\/([^/]+)\//);
  const arch = p.match(/([^/]+\.a)\(([^)]+)\)$/);
  if (modo === 'objeto') return arch ? `${arch[1]}(${arch[2]})` : p.split('/').slice(-2).join('/');
  if (lib && !arch) return `[lib Arduino] ${lib[1]}`;
  if (arch) {
    if (/\/libraries\//.test(p)) return `[lib Arduino .a] ${lib ? lib[1] : arch[1]}`;
    if (arch[1] === 'core.a') return `[core JWPLC] ${arch[2].replace(/\.(cpp|c|S)\.o$/, '')}`;
    return `[IDF] ${arch[1]}`;
  }
  if (/\/sketch\//.test(p)) return `[sketch] ${p.split('/').pop()}`;
  return `[otro] ${p.split('/').slice(-2).join('/')}`;
}

const start = lines.findIndex((l) => l.startsWith('Linker script and memory map'));
const entries = [];
let out = null;
let pendingName = null;

for (let i = start + 1; i < lines.length; i++) {
  const l = lines[i];
  const os = l.match(/^(\.[\w.]+)\s/) || l.match(/^(\.[\w.]+)$/);
  if (os) {
    out = os[1];
    pendingName = null;
    continue;
  }
  if (!out || !EN_IMAGEN.test(out)) continue;
  // " .text.foo  0xADDR  0xSIZE  ruta", o el nombre largo en una línea y el resto en la siguiente.
  let m = l.match(/^ (\S+)\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(.+)$/);
  if (!m && pendingName) {
    const m2 = l.match(/^\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(.+)$/);
    if (m2) m = [null, pendingName, m2[1], m2[2], m2[3]];
  }
  if (m) {
    pendingName = null;
    const size = parseInt(m[3], 16);
    if (!size || m[1].startsWith('*')) continue;
    entries.push({ out, addr: parseInt(m[2], 16), size, k: origen(m[4].trim()) });
    continue;
  }
  const n = l.match(/^ (\.\S+)$/);
  pendingName = n ? n[1] : null;
}

// Tamaño efectivo por direcciones: lo que se solapa (textos fusionados) se cuenta una vez.
const tot = new Map();
const porSalida = new Map();
for (const e of entries) {
  if (!porSalida.has(e.out)) porSalida.set(e.out, []);
  porSalida.get(e.out).push(e);
}
for (const list of porSalida.values()) {
  list.sort((a, b) => a.addr - b.addr || b.size - a.size);
  let fin = 0;
  for (const e of list) {
    const efectivo = Math.max(0, e.addr + e.size - Math.max(e.addr, fin));
    fin = Math.max(fin, e.addr + e.size);
    if (efectivo) tot.set(e.k, (tot.get(e.k) || 0) + efectivo);
  }
}

const arr = [...tot.entries()].sort((a, b) => b[1] - a[1]);
const total = arr.reduce((s, [, v]) => s + v, 0);
console.log(`TOTAL contado: ${total} B`);
for (const [k, v] of arr.slice(0, filas)) {
  console.log(`${String(v).padStart(8)}  ${((100 * v) / total).toFixed(1).padStart(5)}%  ${k}`);
}
