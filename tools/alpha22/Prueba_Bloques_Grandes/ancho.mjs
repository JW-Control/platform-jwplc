// Copia el motor del Runtime (JWPLC_Runtime/src/rt) y lo ensancha a 800 bloques SOLO para esta prueba: la fuente pasa de
// 1 a 2 bytes y el número de bloque también. La evaluación no cambia. El Runtime que se publica sigue en 64.
//   node ancho.mjs
import { readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
const aqui = dirname(fileURLToPath(import.meta.url));
const rt = join(aqui, "../../../JWPLC/2.1.0/libraries/JWPLC_Runtime/src/rt");
const cambiar = (archivo, salida, pares) => {
  let s = readFileSync(join(rt, archivo), "utf8");
  for (const [a, b] of [[/namespace jwrt\b/g, "namespace jwancho"], ...pares]) {
    if (!(a instanceof RegExp ? s.search(a) >= 0 : s.includes(a))) throw new Error(`${archivo}: no está ${a}`);
    s = s.replaceAll(a, b);
  }
  writeFileSync(join(aqui, salida), `// GENERADO por ancho.mjs desde JWPLC_Runtime/src/rt/${archivo}: no editar.\n${s}`);
};
cambiar("RtProgram.h", "AnchoProgram.h", [
  ["MAX_BLOCKS = 64;", "MAX_BLOCKS = 800;"],
  [/uint8_t (MAX_BLOCKS|SRC_\w+) =/g, "uint16_t $1 ="],
  [/\((uint8_t) s\)/g, "(uint16_t s)"],
  ["inline uint8_t srcBlock", "inline uint16_t srcBlock"],
  ["return (uint8_t)(s - SRC_B)", "return (uint16_t)(s - SRC_B)"],
  ["uint8_t in[MAX_PINS];", "uint16_t in[MAX_PINS];"],
  [/static_assert\(sizeof\(Block\).*\n/g, ""],
  ["uint8_t count;            // bloques", "uint16_t count;           // bloques"],
  ["uint8_t q[NUM_Q];", "uint16_t q[NUM_Q];"],
  ["uint8_t m[NUM_M];", "uint16_t m[NUM_M];"],
  ["uint8_t xq[NUM_X][X_IO];", "uint16_t xq[NUM_X][X_IO];"],
  ["inline uint8_t outSource", "inline uint16_t outSource"],
]);
const comunes = [[/uint8_t (b|src|s)\b(?= *[=,;){]| *\))/g, "uint16_t $1"]];
cambiar("RtEngine.h", "AnchoEngine.h", [
  ['#include "RtProgram.h"', '#include "AnchoProgram.h"'],
  ...comunes,
  ["uint8_t first", "uint16_t first"],
  ["uint8_t _order[MAX_BLOCKS];", "uint16_t _order[MAX_BLOCKS];"],
  ["uint8_t _orderCount", "uint16_t _orderCount"],
  ["uint8_t _val[256];", "uint8_t _val[SRC_B + MAX_BLOCKS];"],
]);
cambiar("RtEngine.cpp", "AnchoEngine.cpp", [
  ['#include "RtEngine.h"', '#include "AnchoEngine.h"'],
  ["uint8_t src, uint8_t neg", "uint16_t src, uint8_t neg"],
  ["uint8_t b, uint8_t state", "uint16_t b, uint8_t state"],
  [/uint8_t (b|src)\b(?=[,);]| = 0)/g, "uint16_t $1"],
  ["const uint8_t s = _p", "const uint16_t s = _p"],
  ["for (uint8_t i = 0; i < _orderCount", "for (uint16_t i = 0; i < _orderCount"],
  [/1ULL << b\b/g, "1ULL << (b & 63)"], // los avisos no se usan aquí
  ["{target, src, ", "{target, src, "],
]);
