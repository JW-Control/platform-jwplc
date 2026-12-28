#!/usr/bin/env node
// Designer completo dentro de la pestaña de OpenPLC (contrato jwplc-hmi-host/1.5,
// desktop.html?host=openplc&view=editor). Simula el preload de openplc-editor y verifica que la vista
// compacta oculta marca, Nuevo/Abrir/Guardar, tema, versión y vista previa; que quedan Actualizar HMI,
// el menú del proyecto, Live y las herramientas de dibujo; que el panel inferior arranca contraído;
// que el diseño se edita (agregar y mover); que setTheme de OpenPLC cambia el tema sin guardarlo, y que
// la vista de enlaces (view=enlaces) no se activa aquí.
//
// Uso: node tools/jwplc-hmi-designer/tests/openplc-embedded-smoke.cjs [carpeta-salida]
'use strict';

const fs = require('fs');
const os = require('os');
const path = require('path');
const http = require('http');
const { execFileSync } = require('child_process');

const POC = path.resolve(__dirname, '..', 'poc');
const OUT = path.resolve(process.argv[2] || fs.mkdtempSync(path.join(os.tmpdir(), 'jwplc-hmi-embedded-')));

function loadPlaywright() {
  try { return require('playwright'); } catch (_) { /* global */ }
  const globalRoot = execFileSync(process.platform === 'win32' ? 'npm.cmd' : 'npm', ['root', '-g'], { shell: process.platform === 'win32' }).toString().trim();
  return require(path.join(globalRoot, 'playwright'));
}

function chromiumPath() {
  const base = process.env.PLAYWRIGHT_BROWSERS_PATH || '/opt/pw-browsers';
  const dir = fs.existsSync(base) ? fs.readdirSync(base).find((d) => /^chromium-\d+$/.test(d)) : null;
  const exe = dir ? path.join(base, dir, 'chrome-linux', 'chrome') : null;
  return exe && fs.existsSync(exe) ? exe : undefined;
}

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.css': 'text/css', '.svg': 'image/svg+xml', '.png': 'image/png', '.json': 'application/json', '.webmanifest': 'application/manifest+json' };

function serve() {
  const server = http.createServer((req, res) => {
    const rel = decodeURIComponent(new URL(req.url, 'http://x').pathname).replace(/^\/+/, '') || 'index.html';
    const file = path.join(POC, rel);
    if (!file.startsWith(POC) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) {
      res.writeHead(404); res.end(); return;
    }
    res.writeHead(200, { 'Content-Type': MIME[path.extname(file)] || 'application/octet-stream' });
    fs.createReadStream(file).pipe(res);
  });
  return new Promise((resolve) => server.listen(0, '127.0.0.1', () => resolve(server)));
}

const failures = [];
function check(condition, message) {
  if (condition) console.log(`  PASS ${message}`);
  else { console.log(`  FAIL ${message}`); failures.push(message); }
}

// Doble de preload/hmi-designer-preload.ts de openplc-editor.
function openplcMock() {
  const calls = [];
  window.__openplc = { calls };
  window.JWPLCHMINative = {
    isNative: true,
    getLinkedSketch: async () => ({ ok: true, name: 'HMIProbe', path: 'C:/OpenPLC/HMIProbe/hmi', headerExists: false, projectFile: 'JWPLC_HMI.jwhmi', projectExists: false }),
    selectSketchDirectory: async () => ({ ok: true }),
    readProject: async () => ({ ok: false, missing: true, fileName: 'JWPLC_HMI.jwhmi' }),
    writeGeneratedHeader: async () => ({ ok: true }),
    writeProject: async () => ({ ok: true, fileName: 'JWPLC_HMI.jwhmi' }),
    openSketchFolder: async () => ({ ok: true }),
    registerCloseGuard: () => calls.push('close-guard'),
    confirmClose: () => calls.push('close-confirmed'),
    registerSerialPortPicker: () => calls.push('serial-picker'),
    chooseSerialPort: () => {}
  };
  window.JWPLCHMIHost = {
    version: 1,
    mode: 'openplc',
    getContext: async () => ({ projectName: 'HMIProbe', device: 'JWPLC BASIC [2.0.0]', display: { width: 320, height: 170 } }),
    listVariables: async () => [
      { name: 'RELE', scope: 'program', pou: 'main', iecType: 'BOOL', address: '%QX0.0', hmiTypes: ['bool'], access: 'R' },
      { name: 'CONTADOR', scope: 'program', pou: 'main', iecType: 'INT', address: null, hmiTypes: ['float', 'int32_t'], access: 'RW' }
    ],
    loadProject: async () => null,
    onVariablesChanged: () => {},
    setDirty: (dirty) => calls.push(`dirty:${dirty}`),
    openEditor: async () => { calls.push('open-editor'); return { ok: true }; },
    onEditorWindow: (callback) => { window.__openplc.editorWindow = callback; }
  };
}

async function open(browser, port, viewport) {
  const page = await browser.newPage({ viewport });
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  await page.addInitScript(openplcMock);
  await page.goto(`http://127.0.0.1:${port}/desktop.html?host=openplc&view=editor&theme=dark`);
  await page.waitForFunction(() => window.JWPLCHMIEditor && window.JWPLCHMIProject, null, { timeout: 20000 });
  await page.waitForTimeout(4500);
  return { page, errors };
}

const shownState = () => {
  const shown = (sel) => { const el = document.querySelector(sel); return Boolean(el && el.offsetParent); };
  return {
    brand: shown('.topbar .brand'), nuevo: shown('#newProjectButton'), abrir: shown('#openProjectButton'),
    guardar: shown('#saveProjectButton'), tema: shown('#themeToggleButton'), gate: shown('.gate'),
    preview: shown('#sidebarPreviewBlock'), bindingsBar: shown('.jwplc-bindings-bar'),
    actualizar: shown('#updateHmiButton'), live: shown('#liveConnectButton'), herramientas: shown('.canvas-toolbar'),
    objetos: shown('#objectsNavBlock'), proyecto: shown('#linkSketchButton') || shown('#responsiveOverflowButton'),
    contraido: document.body.classList.contains('bottom-collapsed')
  };
};

async function main() {
  fs.mkdirSync(OUT, { recursive: true });
  const server = await serve();
  const { chromium } = loadPlaywright();
  const browser = await chromium.launch({ executablePath: chromiumPath() });
  try {
    for (const viewport of [{ width: 1100, height: 700 }, { width: 1500, height: 860 }]) {
      const tag = `${viewport.width}x${viewport.height}`;
      console.log(`VISTA COMPACTA ${tag}`);
      const { page, errors } = await open(browser, server.address().port, viewport);
      const s = await page.evaluate(shownState);
      check(!s.brand && !s.nuevo && !s.abrir && !s.guardar && !s.tema && !s.gate && !s.preview && !s.bindingsBar,
        `sin marca, Nuevo/Abrir/Guardar, tema, versión, vista previa ni barra de enlaces (${JSON.stringify(s)})`);
      check(s.actualizar && s.live && s.herramientas && s.objetos && s.proyecto,
        'con Actualizar HMI, Conectar JWPLC, herramientas de dibujo, Objetos y menú del proyecto');
      check(s.contraido, 'el panel inferior arranca contraído');
      const rows = await page.evaluate(() => getComputedStyle(document.body).gridTemplateRows);
      check(!/^\S+ \S+ 0px$/.test(rows), `el panel inferior se puede abrir (no queda fijo en 0: ${rows})`);
      await page.screenshot({ path: path.join(OUT, `embebido_${tag}.png`) });

      if (viewport.width === 1100) {
        console.log('SE EDITA EL DISEÑO');
        const count = () => page.evaluate(() => window.JWPLCHMIEditor.getAllFields().length);
        const before = await count();
        await page.evaluate(() => window.JWPLCHMIEditor.addValueField());
        await page.waitForTimeout(400);
        check(await count() === before + 1, 'agregar un VALUE suma un objeto');
        const pos = () => page.evaluate(() => { const f = window.JWPLCHMIEditor.getSelectedField(); return f ? [f.x, f.y] : null; });
        const start = await pos();
        await page.locator('#displayCanvas').click({ position: { x: 1, y: 1 }, trial: true }).catch(() => {});
        await page.keyboard.press('ArrowRight');
        await page.waitForTimeout(300);
        const moved = await pos();
        check(start && moved && moved[0] !== start[0], `las flechas mueven el objeto (${JSON.stringify([start, moved])})`);

        console.log('TEMA DE OPENPLC');
        const theme = await page.evaluate(() => {
          window.JWPLCBindingsView.setTheme('light');
          const light = document.documentElement.classList.contains('theme-light');
          const stored = localStorage.getItem('jwplc_hmi_theme');
          window.JWPLCBindingsView.setTheme('dark');
          return { light, dark: !document.documentElement.classList.contains('theme-light'), stored };
        });
        check(theme.light && theme.dark && theme.stored !== 'light', `setTheme cambia el tema sin guardarlo (${JSON.stringify(theme)})`);
        await page.evaluate(() => window.JWPLCBindingsView.setTheme('light'));
        await page.waitForTimeout(300);
        await page.screenshot({ path: path.join(OUT, `embebido_${tag}_claro.png`) });
        check(!(await page.evaluate(() => document.documentElement.classList.contains('jwplc-view-bindings'))),
          'la vista de enlaces no se activa con view=editor');
      }
      check(errors.length === 0, `sin errores JS (${errors.join(' | ') || 'ninguno'})`);
      await page.close();
    }
  } finally {
    await browser.close();
    server.close();
  }
  console.log(`\nCapturas en ${OUT}`);
  if (failures.length) { console.log(`${failures.length} verificaciones fallaron.`); process.exit(1); }
  console.log('Todas las verificaciones pasaron.');
}

main().catch((e) => { console.error(e); process.exit(1); });
