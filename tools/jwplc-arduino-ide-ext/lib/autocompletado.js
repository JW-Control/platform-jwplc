// SPDX-FileCopyrightText: 2026 JW Control
// SPDX-License-Identifier: GPL-3.0-or-later
// Lógica del autocompletado JWPLC para Arduino IDE 2, sin dependencia de vscode
// (se prueba en node). Sigue a app/renderer/completion.js de jwplc-sim: clangd ya
// da métodos, firmas y documentación; aquí solo va lo que clangd no puede hacer,
// sugerir el valor correcto según la función y el argumento:
//
//   digitalRead(|               I0_0…I0_7 y los alias del sketch (#define MARCHA I0_0)
//   digitalWrite(|              Q0_0…Q0_7 y sus alias; segundo argumento HIGH/LOW
//   pinMode(|                   pines; segundo argumento INPUT u OUTPUT según el pin
//   JWPLC_Buttons.pressed(|     BTN_*
//   JWPLC_IO.input(|            0…7
"use strict";

const N = [0, 1, 2, 3, 4, 5, 6, 7];
const INPUTS = N.map((k) => ({ name: `I0_${k}`, detail: `Entrada digital ${k} (borne I0.${k})`, doc: `Entrada digital ${k} del JWPLC Basic: digitalRead(I0_${k}).` }));
const OUTPUTS = N.map((k) => ({ name: `Q0_${k}`, detail: `Salida a relé ${k} (borne Q0.${k})`, doc: `Salida a relé ${k} del JWPLC Basic: digitalWrite(Q0_${k}, HIGH).` }));
const BUTTONS = [
  ["BTN_LEFT", "izquierda"], ["BTN_UP", "arriba"], ["BTN_RIGHT", "derecha"],
  ["BTN_ESC", "ESC"], ["BTN_OK", "OK"], ["BTN_DOWN", "abajo"],
].map(([name, t]) => ({ name, detail: `Tecla ${t} de la botonera` }));
// Métodos de JWPLC_Buttons y en qué argumentos va una tecla.
const BUTTON_ARGS = { isDown: [0], pressed: [0], released: [0], setRepeatEnabled: [0], setVirtualDown: [0], virtualDown: [0], applyAxis: [3, 4] };

/** Quita comentarios y cadenas sin mover posiciones de línea. */
function sinComentarios(texto) {
  return texto.replace(/\/\*[\s\S]*?\*\//g, (m) => m.replace(/[^\n]/g, " ")).replace(/\/\/[^\n]*/g, "");
}

/** Alias de pines del sketch: #define MARCHA I0_0 o const uint16_t BOMBA = Q0_1. */
function aliasDelSketch(textos) {
  const alias = { input: [], output: [] };
  const vistos = new Set();
  const agregar = (name, pin) => {
    if (vistos.has(name)) return;
    vistos.add(name);
    alias[pin[0] === "I" ? "input" : "output"].push({ name, pin });
  };
  for (const t of textos) {
    const s = sinComentarios(t);
    for (const x of s.matchAll(/#define\s+([A-Za-z_]\w*)\s+(I0_[0-7]|Q0_[0-7])\s*$/gm)) agregar(x[1], x[2]);
    for (const x of s.matchAll(/\b([A-Za-z_]\w*)\s*=\s*(I0_[0-7]|Q0_[0-7])\s*[;,]/g)) agregar(x[1], x[2]);
  }
  return alias;
}

/** Llamada abierta más interna antes del cursor: { callee, arg, args } o null. */
function llamadaAbierta(antes) {
  let depth = 0;
  let comas = [];
  let fin = antes.length;
  for (let i = antes.length - 1; i >= 0; i--) {
    const ch = antes[i];
    if (ch === '"' || ch === "'") {
      const q = ch;
      i--;
      while (i >= 0 && !(antes[i] === q && antes[i - 1] !== "\\")) i--;
      continue;
    }
    if (ch === ")" || ch === "]" || ch === "}") {
      if (ch === "}" && depth === 0) return null;
      depth++;
    } else if (ch === "(" || ch === "[" || ch === "{") {
      if (depth === 0) {
        if (ch !== "(") return null;
        const m = antes.slice(0, i).match(/([A-Za-z_]\w*(?:\s*(?:\.|->)\s*[A-Za-z_]\w*)?)\s*$/);
        if (!m) return null;
        // Texto de cada argumento ya escrito (para pinMode(pin, …)).
        const cortes = [i, ...comas.reverse()];
        const args = cortes.map((c, k) => antes.slice(c + 1, k + 1 < cortes.length ? cortes[k + 1] : fin).trim());
        return { callee: m[1].replace(/\s+/g, "").replace("->", "."), arg: comas.length, args };
      }
      depth--;
    } else if (ch === "," && depth === 0) comas.push(i);
    else if (ch === ";" && depth === 0) return null;
  }
  return null;
}

const it = (name, kind, detail, doc, orden) => ({ name, kind, detail, doc, orden });

function pines(cual, alias) {
  const lista = cual === "input" ? INPUTS : OUTPUTS;
  return [
    ...alias[cual].map((a) => it(a.name, "alias", `→ ${a.pin}`, `Alias del sketch de ${a.pin}.`)),
    ...lista.map((p) => it(p.name, "pin", p.detail, p.doc)),
  ];
}

/**
 * Sugerencias para el argumento en el que está el cursor, o null si no hay regla.
 * antes: texto del sketch hasta el cursor (bastan unas 40 líneas); textos: archivos del sketch.
 */
function sugerencias(antes, textos) {
  const linea = antes.slice(antes.lastIndexOf("\n") + 1);
  if (/\/\/[^\n]*$/.test(linea) || (linea.split('"').length - 1) % 2 === 1) return null;
  const call = llamadaAbierta(antes);
  if (!call) return null;
  const alias = aliasDelSketch(textos);
  const c = call.callee;
  let out = null;
  if (c === "digitalRead" && call.arg === 0) out = pines("input", alias);
  else if (c === "digitalWrite" && call.arg === 0) out = pines("output", alias);
  else if (c === "digitalWrite" && call.arg === 1) {
    out = [it("HIGH", "valor", "Relé cerrado (salida activa)", "Activa la salida: digitalWrite(Q0_0, HIGH)."), it("LOW", "valor", "Relé abierto (salida apagada)", "Apaga la salida: digitalWrite(Q0_0, LOW).")];
  } else if (c === "pinMode" && call.arg === 0) out = [...pines("output", alias), ...pines("input", alias)];
  else if (c === "pinMode" && call.arg === 1) {
    const pin = call.args[0] || "";
    const a = [...alias.input, ...alias.output].find((x) => x.name === pin);
    const real = a ? a.pin : pin;
    const salida = it("OUTPUT", "valor", "Salida (Q0_x)", "Las salidas a relé Q0_0…Q0_7 se configuran como OUTPUT.");
    const entrada = it("INPUT", "valor", "Entrada (I0_x)", "Las entradas I0_0…I0_7 se configuran como INPUT.");
    out = /^Q0_/.test(real) ? [salida] : /^I0_/.test(real) ? [entrada] : [salida, entrada];
  } else {
    const [obj, metodo] = c.split(".");
    if (obj === "JWPLC_Buttons" && metodo && (BUTTON_ARGS[metodo] || []).includes(call.arg)) {
      out = BUTTONS.map((b) => it(b.name, "tecla", b.detail));
    } else if (obj === "JWPLC_IO" && /^(input|output)$/.test(metodo || "") && call.arg === 0) {
      out = N.map((k) => it(String(k), "valor", metodo === "input" ? `I0_${k}` : `Q0_${k}`, metodo === "input" ? `Entrada I0_${k}` : `Salida Q0_${k}`));
    }
  }
  if (!out) return null;
  return out.map((x, i) => ({ ...x, orden: i }));
}

const escapar = (t) => t.replace(/[.*+?^${}()|[\]\\]/g, "\\$&");

/** true si el sketch todavía no incluye el header del objeto (y el core no lo incluye solo). */
function faltaInclude(g, textos) {
  if (!g || g.auto || !g.header) return false;
  const re = new RegExp(`#\\s*include\\s*[<"]${escapar(g.header)}[>"]`);
  return !textos.some((t) => re.test(sinComentarios(t)));
}

/** Clase final del catálogo con la que el sketch declaró la variable nombre (JW_DWIN dwin(...);). */
function claseDeVariable(nombre, textos, catalogo) {
  for (const c of catalogo.classes || []) {
    const re = new RegExp(`\\b${escapar(c.name)}\\s*[&*]?\\s+(?:[A-Za-z_]\\w*\\s*(?:\\[[^\\]]*\\])?\\s*(?:\\([^;]*\\)|\\{[^;]*\\}|=[^,;]*)?\\s*,\\s*)*${escapar(nombre)}\\b`);
    if (textos.some((t) => re.test(sinComentarios(t)))) return c;
  }
  return null;
}

/**
 * API del package (objetos JWPLC_* y sus métodos) desde el catálogo, sin esperar a clangd.
 * lineaAntes: la línea hasta el cursor. Devuelve { tipo, objeto?, items } o null.
 */
function sugerenciasApi(lineaAntes, catalogo, textos) {
  if (!catalogo) return null;
  if (/\/\/[^\n]*$/.test(lineaAntes) || (lineaAntes.split('"').length - 1) % 2 === 1) return null;
  const mem = lineaAntes.match(/\b([A-Za-z_]\w*)\s*\.\s*(\w*)$/);
  if (mem) {
    // Objeto global del package (JWPLC_ModbusRTU.) o variable del sketch de una clase final (dwin.).
    let g = catalogo.globals.find((x) => x.name === mem[1]);
    if (!g) {
      const cls = claseDeVariable(mem[1], textos, catalogo);
      if (!cls) return null;
      g = { ...cls, auto: true }; // si la variable está declarada, su #include ya está
    }
    const include = faltaInclude(g, textos) ? g.header : null;
    return {
      tipo: "miembro",
      objeto: g.name,
      items: g.members.filter((m) => !m.avanzado).map((m, i) => ({
        name: m.name, kind: "metodo", detail: m.signatures.join("\n"), doc: m.doc, orden: i, include,
        sinArgumentos: m.signatures.length === 1 && m.params.length === 0,
      })),
    };
  }
  const pal = lineaAntes.match(/(?:^|[^\w.>:])(JW\w*)$/);
  if (pal) {
    return {
      tipo: "global",
      items: [
        ...catalogo.globals.map((g) => ({
          name: g.name, kind: "objeto", detail: g.cls,
          doc: faltaInclude(g, textos) ? `Objeto global del package. Al elegirlo se agrega #include <${g.header}>.` : "Objeto global del package: no se declara otro.",
          include: faltaInclude(g, textos) ? g.header : null,
        })),
        ...(catalogo.classes || []).map((c) => ({
          name: c.name, kind: "clase", detail: "clase (se declara en el sketch)",
          doc: faltaInclude(c, textos) ? `Clase del package. Al elegirla se agrega #include <${c.header}>.` : "Clase del package.",
          include: faltaInclude(c, textos) ? c.header : null,
        })),
      ].map((x, i) => ({ ...x, orden: i })),
    };
  }
  return null;
}

/** true si el FQBN es del JWPLC Basic (paquete publicado jwplc: o local jwplc_local:). */
function esJwplcBasic(fqbn) {
  return typeof fqbn === "string" && /:jwplcbasic(:|$)/.test(fqbn);
}

module.exports = { sugerencias, sugerenciasApi, faltaInclude, llamadaAbierta, aliasDelSketch, esJwplcBasic, INPUTS, OUTPUTS, BUTTONS };
