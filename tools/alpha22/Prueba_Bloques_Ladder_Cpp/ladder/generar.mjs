// Genera los programas Ladder (.ld) de Prueba_Bloques_Ladder_Cpp con las mismas operaciones de peldaño del editor del
// JWPLC IDE, y los pasa por la cadena real del OpenPLC Editor (Ladder -> ST -> C++). Deja en ../src/ lo que se compila.
//   node generar.mjs <carpeta de jwplc-ide> [carpeta del proyecto OpenPLC]
//   node generar.mjs <carpeta de jwplc-ide> grandes      deja en ../../Prueba_Bloques_Grandes los de 32 a 800 bloques
import { cpSync, mkdirSync, readdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const ide = resolve(process.argv[2] ?? "../../../../jwplc-ide");
const grandes = process.argv[3] === "grandes";
const propia = dirname(fileURLToPath(import.meta.url));
const aqui = grandes ? join(propia, "../../Prueba_Bloques_Grandes/ladder") : propia;
const proy = resolve((!grandes && process.argv[3]) || join(aqui, "proyecto"));
const { createLadderEditor } = await import(pathToFileURL(join(ide, "app/lib/ladder-edit.mjs")));
const { generateOpenPlcSketch } = await import(pathToFileURL(join(ide, "cli/lib/openplc.mjs")));
const E = createLadderEditor();
const { blocks } = await E.op({ action: "blocks" });

const variable = (name, type, base = true) => ({
  name, class: "local", type: { definition: base ? "base-type" : "derived", value: type },
  location: "", initialValue: null, documentation: "", debug: false,
});

// Elementos: "X" contacto, "/X" contacto negado, ["A","/B"] contactos en paralelo, "(X)" bobina,
//            {fb:"TON", nombre, IN...} bloque; las patas que no van en el peldaño llevan su variable o constante.
let cuenta;
async function peldano(pou, elementos, vars) {
  let { rung } = await E.op({ action: "new-rung", pou });
  const lugares = async () => (await E.op({ action: "placeholders", rung })).placeholders;
  const poner = async (lugar, element, extra = {}) => {
    const r = await E.op({ action: "add", rung, placeholder: lugar.key, element, ...extra });
    if (r.error || !r.added) throw new Error(`${pou}: ${r.error}`);
    rung = r.rung;
    return rung.nodes.find((n) => n.id === r.added);
  };
  const alFinal = async () => (await lugares()).filter((p) => p.type === "placeholder" && String(p.related).startsWith("right-rail")).at(0);
  const nombrar = (nodo, texto) => {
    const neg = texto.startsWith("/");
    const nombre = neg ? texto.slice(1) : texto;
    vars.set(nombre, "BOOL");
    nodo.data = { ...nodo.data, variant: neg ? "negated" : "default", variable: variable(nombre, "BOOL") };
    cuenta++;
  };
  for (const e of elementos) {
    if (Array.isArray(e)) {
      let nodo = await poner(await alFinal(), "contact");
      nombrar(nodo, e[0]);
      for (const otro of e.slice(1)) {
        const l = (await lugares()).find((p) => p.type === "parallelPlaceholder" && p.related === nodo.id && p.key.includes("|bottom|"));
        nodo = await poner(l, "contact");
        nombrar(nodo, otro);
      }
    } else if (typeof e === "string" && e.startsWith("(")) {
      nombrar(await poner(await alFinal(), "coil"), e.slice(1, -1));
    } else if (typeof e === "string") {
      nombrar(await poner(await alFinal(), "contact"), e);
    } else {
      const b = blocks.find((x) => x.variant.name === e.fb);
      const nodo = await poner(await alFinal(), "block", { block: b.id });
      if (e.nombre) {
        vars.set(e.nombre, e.fb);
        nodo.data = { ...nodo.data, variable: variable(e.nombre, e.fb, false) };
      }
      // Las patas van en el nodo de la variable y en connectedVariables del bloque, como las guarda el editor.
      const patas = [];
      for (const n of rung.nodes) {
        if (n.type !== "variable" || n.data.block?.id !== nodo.id) continue;
        const pata = e[n.data.block.handleId];
        if (pata === undefined) continue;
        const esVar = /^[A-Za-z_]\w*$/.test(pata);
        const t = n.data.block.variableType.type.value;
        const tipo = t.startsWith("ANY") ? "REAL" : t; // las cuentas de «calculo» van con decimales
        if (esVar) vars.set(pata, tipo);
        const v = esVar ? variable(pata, tipo) : { name: pata };
        n.data = { ...n.data, variable: v };
        patas.push({ handleId: n.data.block.handleId, handleTableId: "", type: n.data.variant, variable: v });
      }
      nodo.data = { ...nodo.data, connectedVariables: patas };
      cuenta++;
    }
  }
  return rung;
}

const motores = [1, 2, 3].map((k) => [[`I${k}`, `Q${k}`], "/I4", `/I${k + 4}`, `(Q${k})`]);
const TODOS = {
  // I1..I3 marcha, I4 paro, I5..I7 termicos; Q1..Q3 motores, Q4 falla
  motores: [...motores, [["I5", "I6", "I7"], "(Q4)"]],
  // I1 marcha, I2 paro, I3 termico; Q1 linea, Q2 estrella, Q3 triangulo
  estrella: [
    [["I1", "Q1"], "/I2", "/I3", "(Q1)"],
    ["Q1", { fb: "TON", nombre: "T1", PT: "T#200ms" }, "(M1)"],
    ["Q1", "/M1", "/Q3", "(Q2)"],
    ["M1", { fb: "TON", nombre: "T2", PT: "T#50ms" }, "(M2)"],
    ["Q1", "M2", "/Q2", "(Q3)"],
  ],
  // I1 pide agua, I2 nivel muy bajo (las dos), I3/I4 termicos, I5 borra la cuenta; Q1/Q2 bombas, Q3 mantenimiento
  bombas: [
    ["I1", { fb: "R_TRIG", nombre: "F1" }, "(P1)"],
    [["P1", "TURNO"], ["/P1", "/TURNO"], "(TURNO)"],
    ["I1", ["TURNO", "I2", "I4"], "/I3", "(Q1)"],
    ["I1", ["/TURNO", "I2", "I3"], "/I4", "(Q2)"],
    ["I1", { fb: "CTU", nombre: "C1", R: "I5", PV: "10", CV: "CUENTA" }, "(Q3)"],
  ],
  // Cuatro canales analogicos a unidades (cuentas * escala + inicio) y su promedio: 12 operaciones con decimales
  calculo: [
    ...[1, 2, 3, 4].map((k) => [
      { fb: "MUL", IN1: `CTA${k}`, IN2: "0.0061", OUT: `V${k}` },
      { fb: "ADD", IN1: `V${k}`, IN2: "-20.0", OUT: `PV${k}` },
    ]),
    [{ fb: "ADD", IN1: "PV1", IN2: "PV2", OUT: "S1" }, { fb: "ADD", IN1: "PV3", IN2: "PV4", OUT: "S2" }],
    [{ fb: "ADD", IN1: "S1", IN2: "S2", OUT: "SUMA" }, { fb: "MUL", IN1: "SUMA", IN2: "0.25", OUT: "PROM" }],
  ],
  // 16 celdas de 4 bloques: AND -> TON 50 ms -> memoria S/R -> XOR
  grande: Array.from({ length: 16 }, (_, c) => [
    c ? ["I1", `X${c}`, `(A${c + 1})`] : ["I1", "(A1)"],
    [`A${c + 1}`, { fb: "TON", nombre: `T${c + 1}`, PT: "T#50ms" }, `(B${c + 1})`],
    [[`B${c + 1}`, `S${c + 1}`], "/I2", `(S${c + 1})`],
    [[`S${c + 1}`, "I3"], [`/S${c + 1}`, "/I3"], `(X${c + 1})`],
  ]).flat(),
};
// Los grandes: la misma celda, en grupos de 16. Cada grupo arranca con su propia entrada (I1, I4, I5, I6) y termina en una salida.
const TAMANOS = [32, 64, 128, 256, 400, 512, 800];
const grande = (bloques) => Array.from({ length: bloques / 4 }, (_, c) => {
  const n = c + 1, marcha = ["I1", "I4", "I5", "I6"][(c >> 4) % 4];
  return [
    c % 16 ? [marcha, `X${c}`, `(A${n})`] : [marcha, `(A${n})`],
    [`A${n}`, { fb: "TON", nombre: `T${n}`, PT: "T#50ms" }, `(B${n})`],
    [[`B${n}`, `S${n}`], "/I2", `(S${n})`],
    [[`S${n}`, "I3"], [`/S${n}`, "/I3"], `(X${n})`],
  ];
}).flat();
const PROGRAMAS = grandes ? Object.fromEntries(TAMANOS.map((n) => [`g${n}`, grande(n)])) : TODOS;

rmSync(proy, { recursive: true, force: true });
mkdirSync(join(proy, "pous/programs"), { recursive: true });
mkdirSync(join(proy, "devices"), { recursive: true });
for (const [nombre, peldanos] of Object.entries(PROGRAMAS)) {
  const vars = new Map();
  for (let i = 1; i <= 8; i++) vars.set(`I${i}`, "BOOL");
  cuenta = 0;
  const rungs = [];
  for (const p of peldanos) rungs.push(await peldano(nombre, p, vars));
  const cab = [...vars].map(([n, t]) => `    ${n} : ${t};`).join("\n");
  writeFileSync(join(proy, `pous/programs/${nombre}.ld`), `PROGRAM ${nombre}\n  VAR\n${cab}\n  END_VAR\n\n${JSON.stringify({ name: nombre, rungs }, null, 1)}\n\nEND_PROGRAM\n`);
  console.log(`${nombre}: ${rungs.length} peldaños, ${cuenta} elementos`);
}
const nombres = Object.keys(PROGRAMAS);
writeFileSync(join(proy, "project.json"), JSON.stringify({
  meta: { name: "comparacion", type: "plc-project" },
  data: { pous: [], dataTypes: [], libraries: [], configuration: { resource: {
    tasks: [{ name: "task0", triggering: "Cyclic", interval: "T#20ms", priority: 1 }],
    instances: nombres.map((n) => ({ name: `inst_${n}`, program: n, task: "task0" })), globalVariables: [] } } },
}, null, 2));
writeFileSync(join(proy, "devices/configuration.json"), JSON.stringify({ deviceBoard: "JWPLC BASIC [2.0.0]", vendorScreenData: {} }, null, 2));
writeFileSync(join(proy, "devices/pin-mapping.json"), "[]");

const tmp = join(tmpdir(), "comparacion-openplc");
const r = await generateOpenPlcSketch(proy, tmp, { log: (m) => /aviso|error/i.test(m) && console.log(m) });
writeFileSync(join(aqui, "programas.st"), r.programSt);
const src = join(aqui, "../src");
rmSync(src, { recursive: true, force: true });
mkdirSync(src);
for (const f of readdirSync(r.libDir)) if (/^(iec_.*|generated|debug_table)\.hpp$|^(configuration|pou_.*)\.cpp$/.test(f)) cpSync(join(r.libDir, f), join(src, f));
if (grandes) { // el de 400 corre desde la RAM interna si se compila con LADDER_400_EN_RAM (ver el .ino)
  const g400 = join(src, "pou_G400.cpp");
  writeFileSync(g400, readFileSync(g400, "utf8")
    .replace('#include "generated.hpp"', '#include "generated.hpp"\n#include "../en_ram.h"')
    .replace("void Program_G400::run()", "void LADDER_400_ATTR Program_G400::run()"));
}
console.log(`editor ${r.info.editor}, STruC++ ${r.info.strucpp}`);

if (grandes) {
  // Acceso a cada programa y a la última salida de cada grupo, para comparar.
  const casos = TAMANOS.map((n, i) => {
    const fines = [];
    for (let c = 1; c <= n / 4; c++) if (c % 16 === 0 || c === n / 4) fines.push(c);
    return `    case ${i}: { auto &x = g_plc.INST_G${n}; PASO(x); x.run(); if (fin) *fin = ${fines.map((c, k) => `(x.X${c} ? ${1 << k}u : 0u)`).join(" | ")}; break; }`;
  });
  const inicio = TAMANOS.map((n, i) => `    case ${i}: new (&g_plc.INST_G${n}) Program_G${n}(); break;`);
  writeFileSync(join(aqui, "../src/casos.inc"), `// Generado por generar.mjs\n#ifdef PASO\n${casos.join("\n")}\n#else\n${inicio.join("\n")}\n#endif\n`);
}
