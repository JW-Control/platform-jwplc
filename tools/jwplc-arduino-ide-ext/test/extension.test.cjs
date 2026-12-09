// SPDX-FileCopyrightText: 2026 JW Control
// SPDX-License-Identifier: GPL-3.0-or-later
// Pruebas de la extensión con un «vscode» simulado: node --test test/extension.test.cjs
"use strict";
const assert = require("node:assert/strict");
const { test } = require("node:test");
const fs = require("node:fs");
const os = require("node:os");
const path = require("node:path");
const Module = require("node:module");

// --- vscode simulado (lo mínimo que usa extension.js) ---
class Position { constructor(line, character) { this.line = line; this.character = character; } }
class Range { constructor(start, end) { this.start = start; this.end = end; } }
class CompletionItem { constructor(label, kind) { this.label = label; this.kind = kind; } }
class MarkdownString { constructor(value) { this.value = value; } }
let registro = null;
let contexto = { fqbn: "jwplc:esp32:jwplcbasic" };
const vscode = {
  Position, Range, CompletionItem, MarkdownString,
  CompletionItemKind: { Constant: 20, Variable: 5, EnumMember: 19, Value: 11 },
  workspace: { textDocuments: [] },
  extensions: { getExtension: (id) => (id === "dankeboy36.vscode-arduino-api" ? { isActive: true, exports: contexto } : undefined) },
  languages: { registerCompletionItemProvider: (sel, prov, ...trig) => ((registro = { sel, prov, trig }), { dispose() {} }) },
};
const cargar = Module._load;
Module._load = function (req, ...r) { return req === "vscode" ? vscode : cargar.call(this, req, ...r); };
const ext = require("../extension.js");

function documento(texto, archivo) {
  const lineas = texto.split("\n");
  const off = (p) => lineas.slice(0, p.line).reduce((n, l) => n + l.length + 1, 0) + p.character;
  return {
    uri: { fsPath: archivo },
    getText: (r) => (r ? texto.slice(off(r.start), off(r.end)) : texto),
    getWordRangeAtPosition(p) {
      const l = lineas[p.line];
      let a = p.character;
      while (a > 0 && /\w/.test(l[a - 1])) a--;
      return a === p.character ? undefined : new Range(new Position(p.line, a), p);
    },
  };
}

function pedir(texto, extra = {}) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "jwext-"));
  for (const [f, t] of Object.entries(extra)) fs.writeFileSync(path.join(dir, f), t);
  const archivo = path.join(dir, "sketch.ino");
  fs.writeFileSync(archivo, texto.replace("|", ""));
  const i = texto.indexOf("|");
  const pre = texto.slice(0, i).split("\n");
  const doc = documento(texto.replace("|", ""), archivo);
  const r = registro.prov.provideCompletionItems(doc, new Position(pre.length - 1, pre[pre.length - 1].length));
  return r && r.map((x) => x.label);
}

test("se registra con disparadores ( , y espacio", async () => {
  await ext.activate({ subscriptions: [] });
  assert.deepEqual(registro.trig, ["(", ",", " "]);
});

test("digitalWrite: salidas, alias del sketch y luego HIGH/LOW", () => {
  assert.deepEqual(pedir("void loop() {\n  digitalWrite(|\n}"), ["Q0_0", "Q0_1", "Q0_2", "Q0_3", "Q0_4", "Q0_5", "Q0_6", "Q0_7"]);
  assert.deepEqual(pedir("#define BOMBA Q0_1\nvoid loop() {\n  digitalWrite(|\n}").slice(0, 2), ["BOMBA", "Q0_0"]);
  assert.deepEqual(pedir("void loop() {\n  digitalWrite(Q0_0, |\n}"), ["HIGH", "LOW"]);
  assert.deepEqual(pedir("void loop() {\n  digitalWrite(Q0_0, H|\n}"), ["HIGH", "LOW"]);
});

test("alias en otra pestaña del sketch", () => {
  assert.equal(pedir("void loop() {\n  if (digitalRead(|\n}", { "pines.h": "const uint16_t MARCHA = I0_2;\n" })[0], "MARCHA");
});

test("pinMode elige INPUT u OUTPUT según el pin", () => {
  assert.deepEqual(pedir("void setup() {\n  pinMode(Q0_3, |\n}"), ["OUTPUT"]);
  assert.deepEqual(pedir("void setup() {\n  pinMode(I0_3, |\n}"), ["INPUT"]);
});

test("botonera y JWPLC_IO", () => {
  assert.deepEqual(pedir("void loop() {\n  if (JWPLC_Buttons.pressed(|\n}"), ["BTN_LEFT", "BTN_UP", "BTN_RIGHT", "BTN_ESC", "BTN_OK", "BTN_DOWN"]);
  assert.equal(pedir("void loop() {\n  bool x = JWPLC_IO.output(|\n}").length, 8);
});

test("fuera de una regla, en comentarios, cadenas u otra placa: nada", () => {
  assert.equal(pedir("void loop() {\n  Serial.println(|\n}"), undefined);
  assert.equal(pedir("// digitalWrite(|"), undefined);
  assert.equal(pedir('void loop() {\n  Serial.print("digitalWrite(|'), undefined);
  contexto.fqbn = "esp32:esp32:esp32";
  assert.equal(pedir("void loop() {\n  digitalWrite(|\n}"), undefined);
  contexto.fqbn = "jwplc_local:esp32:jwplcbasic:PartitionScheme=default";
  assert.equal(pedir("void loop() {\n  digitalWrite(|\n}").length, 8);
});
