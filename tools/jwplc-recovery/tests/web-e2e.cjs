#!/usr/bin/env node
// Página de recuperación en Chromium contra el protocolo real compilado en la PC (rec_web_server.cpp). Linux y macOS.
// Uso: node tools/jwplc-recovery/tests/web-e2e.cjs [carpeta-de-capturas]
'use strict';
const { execFileSync, spawn } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { chromium } = require('playwright');

const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'recweb-'));
const shots = process.argv[2];
if (shots) fs.mkdirSync(shots, { recursive: true });
const src = path.join(__dirname, '..', 'JWPLC_Recovery');
const exe = path.join(dir, 'srv');
execFileSync('g++', ['-std=gnu++17', '-O1', '-o', exe, path.join(__dirname, 'rec_web_server.cpp'),
  ...['rec_http', 'rec_protocol', 'rec_sha256'].map((f) => path.join(src, `${f}.cpp`))], { stdio: 'inherit' });

// Imagen mínima con la cabecera que revisa la página.
function image(name, chip, size, desc = true) {
  const b = Buffer.alloc(size, 0x5a);
  b[0] = 0xe9;
  b.writeUInt16LE(chip, 12);
  if (desc) b.writeUInt32LE(0xabcd5432, 32);
  const f = path.join(dir, name);
  fs.writeFileSync(f, b);
  return f;
}

let bad = 0;
const check = (name, ok, extra = '') => {
  if (!ok) bad++;
  console.log(`${ok ? 'ok   ' : 'FALLA'} ${name}${ok ? '' : ' ' + extra}`);
};

async function scene(browser, port, args, fn, viewport = { width: 1180, height: 720 }) {
  const srv = spawn(exe, [String(port), ...args]);
  let out = '';
  srv.stdout.on('data', (d) => (out += d));
  while (!out.includes('listo')) await new Promise((r) => setTimeout(r, 20));
  const page = await (await browser.newContext({ viewport, deviceScaleFactor: 2 })).newPage();
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  page.setDefaultTimeout(45000);
  const title = (t) => page.waitForFunction((x) => document.getElementById('t').textContent === x, t);
  const shot = (n) => (shots ? page.screenshot({ path: path.join(shots, `${n}.png`) }) : null);
  try {
    await page.goto(`http://127.0.0.1:${port}/`);
    await fn({ page, title, shot, out: () => out, text: () => page.locator('#v').innerText() });
  } catch (e) {
    check(`escena ${port}`, false, e.message.split('\n')[0]);
    await shot(`falla-${port}`);
  }
  check(`escena ${port} sin errores de script`, errors.length === 0, errors.join('; '));
  srv.kill();
  await page.close();
}

(async () => {
  const browser = await chromium.launch();
  const v3 = image('Caldera.ino.bin', 9, 600001);
  await Promise.all([
    // PIN propio: PIN, lista, restaurar sin OK en la placa.
    scene(browser, 8801, ['pin=4321'], async ({ page, title, shot, out, text }) => {
      await title('Ingresar');
      await page.fill('input', '1111');
      await page.keyboard.press('Enter');
      await page.waitForSelector('text=PIN incorrecto');
      await shot('1-pin');
      await page.fill('input', '4321');
      await page.keyboard.press('Enter');
      await title('Programas');
      await shot('2-programas');
      await page.click('#m >> text=Estado');
      await title('Estado');
      await shot('2b-estado');
      await page.click('#m >> text=Programas');
      const t = await text();
      check('lista completa y nombre sin interpretar HTML', t.split('Restaurar').length === 4 && t.includes('Bombeo <b>azotea</b> · carga 1') && t.includes('Programa USB') && !t.includes('Programa USB · carga'), t);
      await page.click('tr:has-text("Caldera · carga 2") button');
      await title('¿Restaurar esta versión?');
      await shot('3-revisar');
      check('el foco queda en Volver', (await page.evaluate(() => document.activeElement.textContent)) === 'Volver');
      await page.click('.b >> text=Restaurar');
      await title('Restaurando');
      await page.waitForTimeout(700);
      await shot('4-restaurando');
      await title('Listo');
      check('restaurada la elegida', out().includes('reinicio 0 3'), out());
    }),
    // PIN de fábrica: subir pide OK en la placa; se pierde una respuesta a mitad de la carga.
    scene(browser, 8802, ['ok=1500', 'corta=20'], async ({ page, title, shot, out }) => {
      await title('Programas');
      await page.click('#m >> text=Cargar programa');
      await page.setInputFiles('input[type=file]', v3);
      await title('¿Cargar este programa?');
      await page.fill('input.t', 'Caldera año 2');
      await shot('5-archivo');
      await page.click('.b >> text=Cargar');
      await page.waitForSelector('text=Esperando OK en el equipo');
      await shot('6-espera-ok');
      await title('Listo');
      await shot('7-listo');
      check('llegó completo y con nombre', out().includes('reinicio 600001') && out().includes('"proyecto":"Caldera anio 2"'), out());
    }),
    // Archivos que no corresponden: se rechazan sin enviar nada.
    scene(browser, 8803, ['chip=0', 'sd=0', 'app=0'], async ({ page, title, shot, text }) => {
      await title('Programas');
      check('sin programa y sin microSD', (await text()).includes('no tiene programa') && (await text()).includes('No hay microSD') && !(await text()).includes('null'));
      await shot('8-sin-nada');
      await page.click('#m >> text=Cargar programa');
      await page.setInputFiles('input[type=file]', v3);
      await title('No se puede cargar');
      check('programa de la v3 en una v2', (await text()).includes('programa para JWPLC Basic v3'));
      await page.click('text=Elegir otro archivo');
      await page.setInputFiles('input[type=file]', image('x.merged.bin', 0, 5000, false));
      await title('No se puede cargar');
      check('imagen completa de la flash', (await text()).includes('merged'));
    }, { width: 390, height: 780 }),
    // El programa nuevo no arranca y el equipo vuelve a recuperación.
    scene(browser, 8804, ['pin=4321', 'vuelve=1'], async ({ page, title, shot, text }) => {
      await title('Ingresar');
      await page.fill('input', '4321');
      await page.keyboard.press('Enter');
      await title('Programas');
      await page.click('tr:has-text("Caldera · carga 2") button');
      await page.click('.b >> text=Restaurar');
      await title('El programa no arrancó');
      await shot('9-no-arranco');
      await page.click('text=Volver a Programas');
      await title('Ingresar');
      check('tras el reinicio vuelve a pedir el PIN', true);
      check('sin restos', !(await text()).includes('undefined'));
    }),
    // Volver al programa y que responda otra vez la recuperación sin que el programa haya fallado.
    ...[[8806, 2, 'Sigue en recuperación'], [8807, 3, 'El equipo no se reinició']].map(([port, how, want]) =>
      scene(browser, port, ['vuelve=' + how], async ({ page, title }) => {
        await title('Programas');
        await page.click('#go');
        await title('¿Arrancar el programa?');
        await page.click('.b >> text=Arrancar');
        await title(want);
      })),
    // El programa actual no arrancaba: intentarlo otra vez.
    scene(browser, 8805, ['app=2'], async ({ page, title, shot, out }) => {
      await title('Programas');
      await shot('10-no-arrancaba');
      await page.click('#go');
      await title('¿Arrancar el programa?');
      await page.click('.b >> text=Arrancar');
      await title('Listo');
      check('salir al programa', out().includes('reinicio 0'));
    }),
  ]);
  await browser.close();
  fs.rmSync(dir, { recursive: true, force: true });
  console.log(bad ? `${bad} fallas` : 'TODO OK');
  process.exit(bad ? 1 : 0);
})();
