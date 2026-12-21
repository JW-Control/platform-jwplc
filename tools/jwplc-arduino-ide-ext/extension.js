// SPDX-FileCopyrightText: 2026 JW Control
// SPDX-License-Identifier: GPL-3.0-or-later
// Extensión «JWPLC Autocompletado» para Arduino IDE 2.x (se instala copiando el
// .vsix en ~/.arduinoIDE/plugins/). Suma al autocompletado de clangd los valores
// que corresponden a cada argumento: digitalWrite( → Q0_x, luego HIGH/LOW, etc.
// Solo actúa con la placa JWPLC Basic elegida (FQBN …:jwplcbasic).
"use strict";

const vscode = require("vscode");
const fs = require("fs");
const path = require("path");
const { sugerencias, sugerenciasApi, esJwplcBasic } = require("./lib/autocompletado.js");
const { buildApiCatalog } = require("./lib/catalogo.js");

const ARDUINO_API = "dankeboy36.vscode-arduino-api";
let contexto = null; // ArduinoContext de vscode-arduino-api (viene con Arduino IDE ≥ 2.2)

function placaActiva() {
  // Sin la API del IDE (otro editor o versión vieja) se deja activo: las reglas
  // solo saltan dentro de digitalWrite(, pinMode(, JWPLC_Buttons., etc.
  if (!contexto) return true;
  const fqbn = contexto.fqbn ?? contexto.boardDetails?.fqbn;
  return fqbn ? esJwplcBasic(fqbn) : true;
}

// --- Catálogo de la API (objetos JWPLC_* y métodos) leído del package de la placa elegida ---
let catalogo = null;
let catalogoDe = "";

function propiedad(props, clave) {
  if (!props) return undefined;
  if (Array.isArray(props)) {
    const l = props.find((x) => typeof x === "string" && x.startsWith(clave + "="));
    return l ? l.slice(clave.length + 1) : undefined;
  }
  return props[clave];
}

/** Carpeta JWPLC/2.1.0 del package de la placa elegida (publicado o jwplc_local). */
function carpetaPackage() {
  const p = propiedad(contexto?.boardDetails?.buildProperties, "runtime.platform.path");
  if (p && fs.existsSync(path.join(p, "libraries"))) return p;
  const fqbn = contexto?.fqbn || "";
  const vendors = fqbn ? [fqbn.split(":")[0]] : ["jwplc_local", "jwplc"];
  const datos = [contexto?.dataDirPath, process.env.LOCALAPPDATA && path.join(process.env.LOCALAPPDATA, "Arduino15"),
    process.env.HOME && path.join(process.env.HOME, ".arduino15")].filter(Boolean);
  for (const d of datos) {
    for (const v of vendors) {
      const base = path.join(d, "packages", v, "hardware", "esp32");
      try {
        const versiones = fs.readdirSync(base).sort().reverse();
        for (const ver of versiones) if (fs.existsSync(path.join(base, ver, "libraries"))) return path.join(base, ver);
      } catch (_) {
        // no instalado
      }
    }
  }
  return null;
}

function catalogoActual() {
  const dir = carpetaPackage();
  if (!dir) return null;
  if (dir !== catalogoDe) {
    catalogoDe = dir;
    try {
      catalogo = buildApiCatalog(dir);
    } catch (_) {
      catalogo = null;
    }
  }
  return catalogo;
}

// clangd ya da la API cuando terminó de leer los headers (puede tardar un minuto al abrir un
// sketch). Para no repetir la lista, se le pregunta primero; si ya trae esos nombres, se calla.
let consultando = false;
async function clangdYaLosTiene(doc, pos, nombres, disparador) {
  consultando = true;
  try {
    const espera = new Promise((r) => setTimeout(() => r(null), 1500));
    const r = await Promise.race([vscode.commands.executeCommand("vscode.executeCompletionItemProvider", doc.uri, pos, disparador), espera]);
    const items = (r && (r.items || r)) || [];
    const vistos = new Set(items.map((i) => String(typeof i.label === "string" ? i.label : i.label?.label || "").trim().replace(/\(.*$/, "")));
    return nombres.some((n) => vistos.has(n));
  } catch (_) {
    return false;
  } finally {
    consultando = false;
  }
}

/** Texto de los archivos del sketch (para los alias #define MARCHA I0_0). */
function textosDelSketch(doc) {
  const textos = [doc.getText()];
  const dir = path.dirname(doc.uri.fsPath);
  const abiertos = new Map(vscode.workspace.textDocuments.map((d) => [d.uri.fsPath, d]));
  try {
    for (const f of fs.readdirSync(dir)) {
      if (!/\.(ino|h|hpp|cpp)$/i.test(f)) continue;
      const ruta = path.join(dir, f);
      if (ruta === doc.uri.fsPath) continue;
      const abierto = abiertos.get(ruta);
      textos.push(abierto ? abierto.getText() : fs.readFileSync(ruta, "utf8"));
    }
  } catch (_) {
    // carpeta no legible: basta el archivo actual
  }
  return textos;
}

const TIPO = {
  metodo: vscode.CompletionItemKind.Method,
  objeto: vscode.CompletionItemKind.Module,
  clase: vscode.CompletionItemKind.Class,
  pin: vscode.CompletionItemKind.Constant,
  alias: vscode.CompletionItemKind.Variable,
  valor: vscode.CompletionItemKind.Constant,
  tecla: vscode.CompletionItemKind.EnumMember,
};

function itemDe(s, rango, parentesisDespues) {
  const item = new vscode.CompletionItem(s.name, TIPO[s.kind] ?? vscode.CompletionItemKind.Value);
  item.detail = s.detail;
  if (s.doc) item.documentation = new vscode.MarkdownString(s.doc);
  // Primero lo del JWPLC: «!» ordena antes que las sugerencias de clangd.
  item.sortText = `!${String(s.orden).padStart(3, "0")}`;
  item.filterText = s.name;
  item.insertText = s.name;
  if (s.kind === "metodo" && !parentesisDespues) {
    item.insertText = s.sinArgumentos ? `${s.name}()` : new vscode.SnippetString(`${s.name}($0)`);
    if (!s.sinArgumentos) item.command = { command: "editor.action.triggerParameterHints", title: "" };
  }
  if (s.include) item.additionalTextEdits = [vscode.TextEdit.insert(new vscode.Position(0, 0), `#include <${s.include}>\n`)];
  if (rango) item.range = rango;
  item.preselect = s.orden === 0 && !["metodo", "objeto", "clase"].includes(s.kind);
  return item;
}

const proveedor = {
  async provideCompletionItems(doc, pos, _token, ctx) {
    if (consultando || !placaActiva()) return undefined;
    const palabra = doc.getWordRangeAtPosition(pos, /[A-Za-z_0-9]+/);
    const inicio = palabra ? palabra.start : pos;
    const rango = palabra ? new vscode.Range(palabra.start, pos) : undefined;
    const desde = new vscode.Position(Math.max(0, pos.line - 40), 0);
    const antes = doc.getText(new vscode.Range(desde, inicio));
    const textos = textosDelSketch(doc);

    // 1) Valor del argumento: digitalWrite( → Q0_x, etc. (clangd no lo hace).
    if (!ctx || ctx.triggerCharacter !== ".") {
      const lista = sugerencias(antes, textos);
      if (lista) return lista.map((s) => itemDe(s, rango));
    }

    // 2) Objetos JWPLC_* y sus métodos, aunque clangd no esté listo o falte el #include.
    const linea = doc.lineAt(pos.line).text;
    const api = sugerenciasApi(linea.slice(0, pos.character), catalogoActual(), textos);
    if (!api) return undefined;
    const nombres = api.items.map((x) => x.name);
    if (await clangdYaLosTiene(doc, pos, nombres, ctx && ctx.triggerCharacter)) return undefined;
    const parentesisDespues = /^\s*\(/.test(linea.slice(palabra ? palabra.end.character : pos.character));
    return api.items.map((s) => itemDe(s, rango, parentesisDespues));
  },
};

async function activate(ctx) {
  try {
    const ext = vscode.extensions.getExtension(ARDUINO_API);
    if (ext) contexto = ext.isActive ? ext.exports : await ext.activate();
  } catch (_) {
    contexto = null;
  }
  const selector = [
    { language: "cpp", scheme: "file" },
    { language: "c", scheme: "file" },
    { language: "arduino", scheme: "file" },
    { pattern: "**/*.ino" },
  ];
  // Disparador «.» también: si clangd ya responde, la extensión se calla (clangdYaLosTiene).
  ctx.subscriptions.push(vscode.languages.registerCompletionItemProvider(selector, proveedor, "(", ",", " ", "."));
  // Al cambiar de placa se vuelve a leer el catálogo del package que corresponda.
  try {
    if (contexto && typeof contexto.onDidChange === "function") {
      const d = contexto.onDidChange("fqbn", () => (catalogoDe = ""));
      if (d) ctx.subscriptions.push(d);
    }
  } catch (_) {
    // versión de la API sin onDidChange
  }
}

function deactivate() {}

module.exports = { activate, deactivate, proveedor };
