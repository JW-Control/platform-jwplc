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
const { sugerencias, esJwplcBasic } = require("./lib/autocompletado.js");

const ARDUINO_API = "dankeboy36.vscode-arduino-api";
let contexto = null; // ArduinoContext de vscode-arduino-api (viene con Arduino IDE ≥ 2.2)

function placaActiva() {
  // Sin la API del IDE (otro editor o versión vieja) se deja activo: las reglas
  // solo saltan dentro de digitalWrite(, pinMode(, JWPLC_Buttons., etc.
  if (!contexto) return true;
  const fqbn = contexto.fqbn ?? contexto.boardDetails?.fqbn;
  return fqbn ? esJwplcBasic(fqbn) : true;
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
  pin: vscode.CompletionItemKind.Constant,
  alias: vscode.CompletionItemKind.Variable,
  valor: vscode.CompletionItemKind.Constant,
  tecla: vscode.CompletionItemKind.EnumMember,
};

const proveedor = {
  provideCompletionItems(doc, pos) {
    if (!placaActiva()) return undefined;
    const palabra = doc.getWordRangeAtPosition(pos, /[A-Za-z_0-9]+/);
    const inicio = palabra ? palabra.start : pos;
    const desde = new vscode.Position(Math.max(0, pos.line - 40), 0);
    const antes = doc.getText(new vscode.Range(desde, inicio));
    const lista = sugerencias(antes, textosDelSketch(doc));
    if (!lista) return undefined;
    const rango = palabra ? new vscode.Range(palabra.start, pos) : undefined;
    return lista.map((s) => {
      const item = new vscode.CompletionItem(s.name, TIPO[s.kind] ?? vscode.CompletionItemKind.Value);
      item.detail = s.detail;
      if (s.doc) item.documentation = new vscode.MarkdownString(s.doc);
      // Primero lo del JWPLC: «!» ordena antes que las sugerencias de clangd.
      item.sortText = `!${String(s.orden).padStart(3, "0")}`;
      item.filterText = s.name;
      item.insertText = s.name;
      if (rango) item.range = rango;
      item.preselect = s.orden === 0;
      return item;
    });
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
  // Disparadores «(» «,» y espacio: clangd no los usa, así no se duplican listas.
  ctx.subscriptions.push(vscode.languages.registerCompletionItemProvider(selector, proveedor, "(", ",", " "));
}

function deactivate() {}

module.exports = { activate, deactivate, proveedor };
