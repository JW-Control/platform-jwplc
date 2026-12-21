// SPDX-FileCopyrightText: 2026 JW Control
// SPDX-License-Identifier: GPL-3.0-or-later
// Catálogo de la API del JWPLC Basic leído de los headers del package instalado.
// Copia de cli/lib/api-catalog.mjs de jwplc-sim (mismo parser), con dos cambios
// para Arduino IDE: se ofrecen todos los métodos públicos (el sketch llama
// begin(), task()…) y cada objeto global lleva el header que hay que incluir.
"use strict";
const { existsSync, readdirSync, readFileSync } = require("fs");
const { join, basename } = require("path");

// Solo se ocultan los métodos marcados como internos en su nombre.
const HIDDEN_METHOD = /Internal$|^(bool|int|void|char|float|double|explicit)$/;
// Métodos que no son del programa final: la documentación /// del package empieza con
// «Uso interno» o «Avanzado», o dice que los genera el HMI Designer. Van marcados con
// avanzado: true y la lista inmediata del editor no los muestra.
const AVANZADO = /^(Uso interno|Avanzado)|\(l[oa]s? genera/i;
// Clases que el sketch declara él mismo y que son de uso final (decisión de JW Control,
// 20/12/2026): pantallas DWIN, HTTPS propio y archivos de la microSD.
const CLASES_FINALES = new Set(["JW_DWIN", "JWPLC_TLSClient", "JWPLCFile", "JWPLCDataLog"]);
// JWPLC_LogicRuntime(_UI) es un proyecto aparte y pausado (CLAUDE.md de
// platform-jwplc): no se ofrece.
const HIDDEN_GLOBAL = /LogicRuntime/;

function headersOf(dir, out = []) {
  if (!existsSync(dir)) return out;
  for (const e of readdirSync(dir, { withFileTypes: true })) {
    const p = join(dir, e.name);
    if (e.isDirectory()) {
      if (!["examples", "extras", "test", "tests", "esp32"].includes(e.name)) headersOf(p, out);
    } else if (/\.(h|hpp)$/.test(e.name)) out.push(p);
  }
  return out;
}

// Quita los comentarios, pero deja el último comentario antes de cada
// declaración como documentación (@@doc …@@).
// Los headers del package documentan con /// (lo que muestra clangd en Arduino IDE):
// las líneas /// seguidas se unen en una sola y los ///< (van detrás de lo que
// describen) se quitan para que no pasen a la declaración siguiente.
function stripComments(src) {
  return src
    .replace(/\/\*[\s\S]*?\*\//g, " ")
    // Líneas del preprocesador (#if defined(ESP32)…): no son declaraciones.
    .replace(/^[ \t]*#[^\n]*$/gm, "")
    .replace(/\/\/\/<[^\n]*/g, "")
    .replace(/(?:^[ \t]*\/\/\/[^\n]*\n)+/gm, (b) =>
      `// ${b.split("\n").map((l) => l.replace(/^[ \t]*\/\/\/\s?/, "").trim()).filter(Boolean).join(" ")}\n`)
    .replace(/\/\/([^\n]*)/g, (_m, c) => {
      const t = c.trim().replace(/^[-=\s]+$/, "");
      // Codificado: un ";", "{" o "(" del texto no debe cortar la declaración.
      return t ? `@@doc ${encodeURIComponent(t).replace(/[()!'*]/g, (x) => "%" + x.charCodeAt(0).toString(16))}@@` : "";
    });
}

// Parámetros "uint8_t id, bool on = false" → [{ type, name, def }].
function parseParams(text) {
  const t = text.trim();
  if (!t || t === "void") return [];
  const out = [];
  let depth = 0;
  let cur = "";
  for (const ch of t) {
    if (ch === "<" || ch === "(") depth++;
    if (ch === ">" || ch === ")") depth--;
    if (ch === "," && depth === 0) {
      out.push(cur);
      cur = "";
    } else cur += ch;
  }
  out.push(cur);
  return out.map((p) => {
    const [decl, def] = p.split("=").map((s) => s.trim());
    const m = decl.match(/^(.*?)([A-Za-z_]\w*)\s*(\[\s*\])?$/);
    return m ? { type: (m[1] + (m[3] ?? "")).replace(/\s+/g, " ").trim(), name: m[2], ...(def !== undefined ? { def } : {}) } : { type: decl, name: "" };
  });
}

// Declaraciones de funciones públicas del cuerpo de una clase.
function publicMethods(body, className) {
  const out = [];
  let access = "private";
  let depth = 0;
  let stmt = "";
  let doc = "";
  let lastDoc = "";
  const flush = (end) => {
    const s = stmt.replace(/@@doc ([^@]*)@@/g, (_m, d) => ((lastDoc = decodeURIComponent(d.trim())), " ")).replace(/\s+/g, " ").trim();
    stmt = "";
    const acc = s.match(/^(public|private|protected)\s*:\s*(.*)$/);
    let rest = s;
    if (acc) {
      access = acc[1];
      rest = acc[2];
    }
    if (access !== "public" || !rest) return;
    if (/^(enum|struct|class|typedef|using|friend|static_assert)\b/.test(rest)) return;
    const m = rest.match(/^(?:(?:virtual|static|inline|explicit|constexpr)\s+)*(.+?)\s*\b([A-Za-z_]\w*)\s*\((.*)\)\s*(const)?\s*(?:override|noexcept)?\s*$/);
    if (!m || m[2] === className || m[2].startsWith("operator") || /^[A-Z_]+$/.test(m[2])) return;
    const ret = m[1].trim();
    if (!ret || /[=(]/.test(ret)) return;
    const d = doc || lastDoc;
    out.push({ name: m[2], ret, params: parseParams(m[3]), ...(d ? { doc: d } : {}), ...(d && AVANZADO.test(d) ? { avanzado: true } : {}) });
    doc = "";
    lastDoc = end === "{" ? "" : lastDoc;
  };
  for (let i = 0; i < body.length; i++) {
    const ch = body[i];
    if (depth === 0) {
      if (ch === ";") {
        flush(";");
        lastDoc = "";
        continue;
      }
      if (ch === "{") {
        flush("{");
        depth = 1;
        continue;
      }
      if (ch === ":" && /\b(public|private|protected)\s*$/.test(stmt) && body[i + 1] !== ":") {
        access = stmt.match(/\b(public|private|protected)\s*$/)[1];
        stmt = "";
        continue;
      }
      stmt += ch;
    } else {
      if (ch === "{") depth++;
      if (ch === "}") depth--;
      if (depth === 0) {
        stmt = "";
        // fin de un bloque (cuerpo inline, enum, struct): lo que sigue hasta ';' se descarta
        const semi = body.indexOf(";", i);
        const brace = body.indexOf("\n", i);
        if (semi >= 0 && (brace < 0 || semi < brace)) i = semi;
      }
    }
  }
  return out;
}

function classBody(src, className) {
  const re = new RegExp(`\\b(?:class|struct)\\s+${className}\\b[^;{]*\\{`, "g");
  const m = re.exec(src);
  if (!m) return null;
  let depth = 1;
  let i = m.index + m[0].length;
  const start = i;
  for (; i < src.length && depth; i++) {
    if (src[i] === "{") depth++;
    else if (src[i] === "}") depth--;
  }
  const body = src.slice(start, i - 1);
  // En un struct todo es público.
  return /^\s*struct/.test(m[0]) || m[0].startsWith("struct") ? `public: ${body}` : body;
}

const sig = (name, f) => `${f.ret} ${name}(${f.params.map((p) => `${p.type} ${p.name}${p.def !== undefined ? ` = ${p.def}` : ""}`.trim()).join(", ")})`;

/** Catálogo de la API a partir del árbol JWPLC/2.1.0 del package. */
function buildApiCatalog(pkgTree) {
  const files = [...headersOf(join(pkgTree, "cores", "jwcontrol")), ...headersOf(join(pkgTree, "libraries")), join(pkgTree, "variants", "jwplcbasic", "pins_is.h")];
  const sources = files.filter(existsSync).map((f) => ({ file: f, src: stripComments(readFileSync(f, "utf8")) }));
  const all = sources.map((s) => s.src).join("\n");

  // Headers que el core incluye solo (Arduino.h → *_Auto.h → …): sus objetos no piden #include.
  const porNombre = new Map(files.map((f) => [basename(f), f]));
  const autoHeaders = new Set();
  const visitar = (f) => {
    if (!f || autoHeaders.has(f) || !existsSync(f)) return;
    autoHeaders.add(f);
    for (const m of readFileSync(f, "utf8").matchAll(/^\s*#\s*include\s*[<"]([^>"]+)[>"]/gm)) visitar(porNombre.get(basename(m[1])));
  };
  for (const f of files) if (/_Auto\.h$/.test(f)) visitar(f);

  const pinsSrc = readFileSync(join(pkgTree, "variants", "jwplcbasic", "pins_is.h"), "utf8");
  const pins = {
    inputs: [...pinsSrc.matchAll(/\b(I0_\d+)\s*=/g)].map((m) => m[1]),
    outputs: [...pinsSrc.matchAll(/\b(Q0_\d+)\s*=/g)].map((m) => m[1]),
  };

  const btnEnum = all.match(/enum\s+JWPLCButtonId[^{]*\{([^}]*)\}/);
  const buttons = btnEnum ? [...btnEnum[1].matchAll(/\b(BTN_[A-Z]+)\b/g)].map((m) => m[1]).filter((b) => b !== "BTN_COUNT") : [];

  const globals = [];
  const seen = new Set();
  for (const m of all.matchAll(/\bextern\s+([A-Za-z_]\w*)\s+(JWPLC_\w+)\s*;/g)) {
    const [, cls, name] = m;
    if (seen.has(name) || HIDDEN_GLOBAL.test(name)) continue;
    seen.add(name);
    const body = sources.map((s) => classBody(s.src, cls)).find(Boolean);
    if (!body) continue;
    const members = publicMethods(body, cls)
      .filter((f) => !HIDDEN_METHOD.test(f.name))
      .map((f) => ({ ...f, signature: sig(f.name, f) }));
    // Sobrecargas: una entrada por nombre, con todas las firmas.
    const byName = new Map();
    for (const f of members) {
      if (!byName.has(f.name)) byName.set(f.name, { ...f, signatures: [] });
      byName.get(f.name).signatures.push(f.signature);
    }
    const decl = sources.find((s) => new RegExp(`\\bextern\\s+${cls}\\s+${name}\\s*;`).test(s.src));
    const header = decl ? basename(decl.file) : null;
    globals.push({ name, cls, header, auto: !!decl && autoHeaders.has(decl.file), members: [...byName.values()].sort((a, b) => a.name.localeCompare(b.name)) });
  }

  const functions = [];
  for (const { src } of sources) {
    // Funciones libres: JWPLC_ seguido de minúscula (las clases y tipos van en mayúscula).
    for (const m of src.matchAll(/^\s*((?:const\s+)?[A-Za-z_][\w:]*\s*\*?)\s+(JWPLC_[a-z]\w*)\s*\(([^)]*)\)\s*;/gm)) {
      const f = { name: m[2], ret: m[1].trim(), params: parseParams(m[3]) };
      if (!functions.some((x) => x.name === f.name)) functions.push({ ...f, signature: sig(f.name, f) });
    }
  }
  const ns = all.match(/namespace\s+JWPLCButtons\s*\{([^}]*)\}/);
  if (ns) {
    for (const m of ns[1].matchAll(/([A-Za-z_][\w:]*\s*\*?)\s+([A-Za-z_]\w*)\s*\(([^)]*)\)\s*;/g)) {
      if (HIDDEN_METHOD.test(m[2])) continue;
      const f = { name: `JWPLCButtons::${m[2]}`, ret: m[1].trim(), params: parseParams(m[3]) };
      functions.push({ ...f, signature: sig(f.name, f) });
    }
  }
  functions.sort((a, b) => a.name.localeCompare(b.name));
  // Clases que el sketch declara él mismo (JW_DWIN pantalla(...);, JWPLC_UIList lista;…):
  // el editor reconoce la variable y ofrece los métodos de su clase.
  const classes = [];
  const clasesVistas = new Set();
  for (const s of sources) {
    for (const m of s.src.matchAll(/\b(?:class|struct)\s+((?:JW|DWIN_)\w*)\b[^;{]*\{/g)) {
      const cls = m[1];
      if (clasesVistas.has(cls) || !CLASES_FINALES.has(cls)) continue;
      const body = classBody(s.src, cls);
      if (!body) continue;
      const members = publicMethods(body, cls)
        .filter((f) => !HIDDEN_METHOD.test(f.name))
        .map((f) => ({ ...f, signature: sig(f.name, f) }));
      if (!members.length) continue;
      clasesVistas.add(cls);
      const byName = new Map();
      for (const f of members) {
        if (!byName.has(f.name)) byName.set(f.name, { ...f, signatures: [] });
        byName.get(f.name).signatures.push(f.signature);
      }
      classes.push({ name: cls, header: basename(s.file), auto: autoHeaders.has(s.file), members: [...byName.values()].sort((a, b) => a.name.localeCompare(b.name)) });
    }
  }
  classes.sort((a, b) => a.name.localeCompare(b.name));

  return { pins, buttons, globals: globals.sort((a, b) => a.name.localeCompare(b.name)), classes, functions };
}

module.exports = { buildApiCatalog };
