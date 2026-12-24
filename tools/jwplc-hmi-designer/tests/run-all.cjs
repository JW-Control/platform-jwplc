#!/usr/bin/env node
// Ejecuta todos los tests del HMI Designer y resume el resultado.
//
//   node tools/jwplc-hmi-designer/tests/run-all.cjs
//
// Sin g++ (p. ej. Windows sin MSYS2) se omiten los tests que compilan C++:
// codegen-smoke, menu-host-sim, icon-host-sim y bar-host-sim; menu-smoke, icon-smoke y codegen-core omiten sólo esos pasos.
'use strict';

const path = require('path');
const { spawnSync, execFileSync } = require('child_process');

function has(cmd, args) {
  try { execFileSync(cmd, args, { stdio: 'ignore' }); return true; } catch (_) { return false; }
}
const gpp = has('g++', ['--version']);
const python = has(process.platform === 'win32' ? 'python' : 'python3', ['--version']);

function hasPlaywright() {
  try { require('playwright'); return true; } catch (_) {}
  try {
    const globalRoot = execFileSync(process.platform === 'win32' ? 'npm.cmd' : 'npm', ['root', '-g'], { shell: process.platform === 'win32' }).toString().trim();
    require(path.join(globalRoot, 'playwright'));
    return true;
  } catch (_) {
    return false;
  }
}
const playwright = hasPlaywright();

const TESTS = [
  { file: 'toolbar-dropdowns.test.cjs', what: 'menús de la barra de herramientas: exclusividad mutua (variables, texto, iconos)' },
  { file: 'layout-resizer.test.cjs', what: 'splitters interactivos: redimensionamiento de paneles y barra inferior' },
  { file: 'per-type-counter.test.cjs', what: 'contador secuencial de objetos independiente por tipo' },
  { file: 'fonts-resolver.test.cjs', what: 'resolución tipográfica de familias, variantes y cálculo de altura en px' },
  { file: 'icon-inspector.test.cjs', what: 'inspector ICON: estructura, paridad y optimización sin scroll' },
  { file: 'shapes-parity.test.cjs', what: 'figuras geométricas: elipses rotadas, paridad de snippet y handles exactos de líneas' },
  { file: 'codegen-core.test.cjs', what: 'codegen puro en node (núcleo + MENU)' },
  { file: 'icon-catalog.test.cjs', what: 'catálogo de iconos al día y dentro de los límites del firmware' },
  { file: 'trend-schema.test.cjs', what: 'especificación, esquema y validación del widget TREND' },
  { file: 'trend-core.test.cjs', what: 'motor de auto-escala (3 guías), geometría de ejes y diezmado' },
  { file: 'trend-codegen.test.cjs', what: 'codegen C++ para JWPLC_UITrendField y JWPLC_UITrendConfig' },
  { file: 'trend-inspector.test.cjs', what: 'inspector visual TREND: presets, muestreo configurable y estimación RAM' },
  { file: 'navbar-refactor.test.cjs', what: 'NAV_BAR: sub-pestañas Propuesta 2, presets limpios, fuente unificada y codegen' },
  { file: 'raw-text-inspector.test.cjs', what: 'RAW_TEXT: selector de fuentes unificado y tamaño/posición inicial centrada' },
  { file: 'qr-core.test.cjs', what: 'QR: codificador ISO/IEC 18004, presets Wi-Fi, geometría y validación' },
  { file: 'qr-smoke.cjs', what: 'QR en el Designer: menú T -> QR, inspector, codegen estático/dinámico y guardado', needs: playwright ? null : 'playwright' },
  { file: 'event-log-inspector.test.cjs', what: 'EVENT_LOG: apariencia con preview sin scroll y tipografía unificada', needs: playwright ? null : 'playwright' },
  { file: 'codegen-golden.cjs', what: 'headers generados == golden', needs: playwright ? null : 'playwright' },
  { file: 'value-format-parity.cjs', what: 'formato de VALUE: firmware real == Designer (sin g++ sólo casos fijos)' },
  { file: 'runtime-core.test.cjs', what: 'proyecto Runtime: símbolos rt_*, conversión del header y compilación contra JWPLC_Runtime.h', needs: null },
  { file: 'runtime-smoke.cjs', what: 'proyecto Runtime en el Designer: tipo de proyecto, Variable del Runtime, header y guardado', needs: playwright ? null : 'playwright' },
  { file: 'inspector-smoke.cjs', what: 'inspector TEXT/VALUE/BOOL/BAR + paridad BAR', needs: playwright ? null : 'playwright' },
  { file: 'menu-smoke.cjs', what: 'MENU en el Designer + paridad con el firmware', needs: playwright ? null : 'playwright' },
  { file: 'icon-smoke.cjs', what: 'ICON en el Designer (panel, inspector, guardar) + paridad con el firmware', needs: playwright ? null : 'playwright' },
  { file: 'sketch-menu-smoke.cjs', what: 'Escribir en sketch + menú del sketch (app de escritorio simulada)', needs: playwright ? null : 'playwright' },
  { file: 'sketch-guide.test.cjs', what: 'guía JWPLC_HMI_LEEME.md: contenido + sketch base compila (sin g++ sólo contenido)' },
  { file: 'agent-cli.test.cjs', what: 'CLI para agentes: spec == Designer, validación, paridad con golden, ejemplos, build', needs: playwright ? null : 'playwright' },
  { file: 'port-picker-smoke.cjs', what: 'selector de puertos serie propio (app de escritorio simulada)', needs: playwright ? null : 'playwright' },
  { file: 'openplc-host-smoke.cjs', what: 'Designer en OpenPLC (puente simulado): Actualizar HMI, Variable PLC en vivo, cambios sin guardar', needs: playwright ? null : 'playwright' },
  { file: 'openplc-bindings-smoke.cjs', what: 'vista de enlaces de la pestaña de OpenPLC: sin dibujo, sólo «Variable PLC», sólo lectura con la ventana abierta', needs: playwright ? null : 'playwright' },
  { file: 'openplc-embedded-smoke.cjs', what: 'Designer completo y compacto en la pestaña de OpenPLC (view=editor): sin marca ni Nuevo/Abrir/Guardar, se edita, tema de OpenPLC', needs: playwright ? null : 'playwright' },
  { file: 'live-bridge-flasher.test.cjs', what: 'flasheador Live Bridge (WebSerial + esptool-js + binarios ESP32)' },
  { file: 'live-bridge-host-sim.cjs', what: 'Live Bridge real en host (g++): TFT == lienzo, pushImage, protocolo v1/v2', needs: gpp ? null : 'g++' },
  { file: 'menu-host-sim.cjs', what: 'MENU: firmware real en host', needs: gpp ? null : 'g++' },
  { file: 'icon-host-sim.cjs', what: 'ICON: firmware real en host (estados, transparente, repintado parcial)', needs: gpp ? null : 'g++' },
  { file: 'bar-host-sim.cjs', what: 'BAR: firmware real en host (grosor, borde, esquinas, bloques, degradado)', needs: gpp ? null : 'g++' },
  { file: 'codegen-smoke.cjs', what: 'headers compilan contra el package', needs: gpp && python ? null : 'g++ y python3' }
];

const results = [];
for (const test of TESTS) {
  if (test.needs) {
    console.log(`\n=== ${test.file} — OMITIDO (requiere ${test.needs})`);
    results.push([test, 'SKIP']);
    continue;
  }
  console.log(`\n=== ${test.file} — ${test.what}`);
  const run = spawnSync(process.execPath, [path.join(__dirname, test.file)], { stdio: 'inherit' });
  results.push([test, run.status === 0 ? 'PASS' : 'FAIL']);
}

console.log('\n================ RESUMEN ================');
for (const [test, status] of results) console.log(`${status.padEnd(5)} ${test.file.padEnd(24)} ${test.what}`);
process.exit(results.some(([, s]) => s === 'FAIL') ? 1 : 0);
