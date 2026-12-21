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
class SnippetString { constructor(value) { this.value = value; } }
const TextEdit = { insert: (position, newText) => ({ position, newText }) };
const PKG = path.resolve(__dirname, "../../../JWPLC/2.1.0");
let respuestaClangd = [];
let registro = null;
let contexto = { fqbn: "jwplc:esp32:jwplcbasic", boardDetails: { buildProperties: { "runtime.platform.path": PKG } } };
const vscode = {
  Position, Range, CompletionItem, MarkdownString, SnippetString, TextEdit,
  CompletionItemKind: { Constant: 20, Variable: 5, EnumMember: 19, Value: 11, Method: 1, Module: 8 },
  commands: { executeCommand: async () => ({ items: respuestaClangd }) },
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
    lineAt: (l) => ({ text: lineas[l] }),
    getWordRangeAtPosition(p) {
      const l = lineas[p.line];
      let a = p.character;
      while (a > 0 && /\w/.test(l[a - 1])) a--;
      return a === p.character ? undefined : new Range(new Position(p.line, a), p);
    },
  };
}

async function pedirItems(texto, extra = {}, trigger) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), "jwext-"));
  for (const [f, t] of Object.entries(extra)) fs.writeFileSync(path.join(dir, f), t);
  const archivo = path.join(dir, "sketch.ino");
  fs.writeFileSync(archivo, texto.replace("|", ""));
  const i = texto.indexOf("|");
  const pre = texto.slice(0, i).split("\n");
  const doc = documento(texto.replace("|", ""), archivo);
  return registro.prov.provideCompletionItems(doc, new Position(pre.length - 1, pre[pre.length - 1].length), null, { triggerCharacter: trigger });
}
async function pedir(texto, extra = {}, trigger) {
  const r = await pedirItems(texto, extra, trigger);
  return r && r.map((x) => x.label);
}

test("se registra con disparadores ( , y espacio", async () => {
  await ext.activate({ subscriptions: [] });
  assert.deepEqual(registro.trig, ["(", ",", " ", "."]);
});

test("digitalWrite: salidas, alias del sketch y luego HIGH/LOW", async () => {
  assert.deepEqual(await pedir("void loop() {\n  digitalWrite(|\n}"), ["Q0_0", "Q0_1", "Q0_2", "Q0_3", "Q0_4", "Q0_5", "Q0_6", "Q0_7"]);
  assert.deepEqual((await pedir("#define BOMBA Q0_1\nvoid loop() {\n  digitalWrite(|\n}")).slice(0, 2), ["BOMBA", "Q0_0"]);
  assert.deepEqual(await pedir("void loop() {\n  digitalWrite(Q0_0, |\n}"), ["HIGH", "LOW"]);
  assert.deepEqual(await pedir("void loop() {\n  digitalWrite(Q0_0, H|\n}"), ["HIGH", "LOW"]);
});

test("alias en otra pestaña del sketch", async () => {
  assert.equal((await pedir("void loop() {\n  if (digitalRead(|\n}", { "pines.h": "const uint16_t MARCHA = I0_2;\n" }))[0], "MARCHA");
});

test("pinMode elige INPUT u OUTPUT según el pin", async () => {
  assert.deepEqual(await pedir("void setup() {\n  pinMode(Q0_3, |\n}"), ["OUTPUT"]);
  assert.deepEqual(await pedir("void setup() {\n  pinMode(I0_3, |\n}"), ["INPUT"]);
});

test("botonera y JWPLC_IO", async () => {
  assert.deepEqual(await pedir("void loop() {\n  if (JWPLC_Buttons.pressed(|\n}"), ["BTN_LEFT", "BTN_UP", "BTN_RIGHT", "BTN_ESC", "BTN_OK", "BTN_DOWN"]);
  assert.equal((await pedir("void loop() {\n  bool x = JWPLC_IO.output(|\n}")).length, 8);
});

test("fuera de una regla, en comentarios, cadenas u otra placa: nada", async () => {
  assert.equal(await pedir("void loop() {\n  Serial.println(|\n}"), undefined);
  assert.equal(await pedir("// digitalWrite(|"), undefined);
  assert.equal(await pedir('void loop() {\n  Serial.print("digitalWrite(|'), undefined);
  contexto.fqbn = "esp32:esp32:esp32";
  assert.equal(await pedir("void loop() {\n  digitalWrite(|\n}"), undefined);
  contexto.fqbn = "jwplc_local:esp32:jwplcbasic:PartitionScheme=default";
  assert.equal((await pedir("void loop() {\n  digitalWrite(|\n}")).length, 8);
});

test("objetos JWPLC_* y métodos sin esperar a clangd, con el #include que falte", async () => {
  respuestaClangd = [];
  const objetos = await pedirItems("void setup() {\n  JWPLC_Mo|\n}");
  const rtu = objetos.find((x) => x.label === "JWPLC_ModbusRTU");
  assert.ok(rtu && !rtu.additionalTextEdits, "ModbusRTU lo incluye el core: sin #include");
  const wifi = objetos.find((x) => x.label === "JWPLC_WiFi");
  assert.equal(wifi.additionalTextEdits[0].newText, "#include <JWPLC_WiFi.h>\n");
  const metodos = await pedirItems("void setup() {\n  JWPLC_ModbusRTU.|\n}", {}, ".");
  const begin = metodos.find((x) => x.label === "begin");
  assert.match(begin.detail, /bool begin\(uint8_t slaveId\)/);
  assert.match(begin.documentation.value, /Modbus RTU/);
  const conInclude = await pedirItems("#include <JWPLC_WiFi.h>\nvoid setup() {\n  JWPLC_WiFi.|\n}", {}, ".");
  assert.ok(!conInclude.find((x) => x.label === "connect").additionalTextEdits);
});

test("si clangd ya trae la lista, la extensión no la repite", async () => {
  respuestaClangd = [{ label: " begin(…)" }, { label: "task()" }];
  assert.equal(await pedir("void setup() {\n  JWPLC_ModbusRTU.|\n}", {}, "."), undefined);
  respuestaClangd = [];
});

test("clases finales declaradas en el sketch y sin métodos avanzados", async () => {
  respuestaClangd = [];
  const dwin = await pedir("#include <JW_DWIN.h>\nJW_DWIN dwin(transport);\nvoid loop() {\n  dwin.|\n}", {}, ".");
  assert.ok(dwin.includes("sendValue") && dwin.includes("setPage"));
  assert.ok(!dwin.includes("writeRegister") && !dwin.includes("withDebug"), "lo avanzado no aparece");
  const rtu = await pedir("void loop() {\n  JWPLC_ModbusRTU.|\n}", {}, ".");
  assert.ok(rtu.includes("readHoldingRegisters") && !rtu.includes("crc16") && !rtu.includes("setFrameGapUs"));
  const botones = await pedir("void loop() {\n  JWPLC_Buttons.|\n}", {}, ".");
  assert.ok(botones.includes("pressed") && !botones.includes("startTask") && !botones.includes("begin"));
  assert.equal(await pedir("void loop() {\n  otra.|\n}", {}, "."), undefined);
});
