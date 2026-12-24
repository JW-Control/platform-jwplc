#!/usr/bin/env node
// A21: compila la recuperación mínima (partición factory) y, con --install, la copia a
// JWPLC/2.1.0/firmware/JWPLC_Recovery.bin, que la subida USB graba en la factory.
//
//   node tools/jwplc-recovery/build-recovery.cjs [--install] [--serial-log] [--auto-ok]
//        [--build-path <dir>] [--cli <arduino-cli.exe>]
//
// El core del JWPLC Basic va precompilado (core.a) sin JWPLC_RECOVERY_BUILD; por eso se compila
// con la placa jwplcbasiccore (core desde las fuentes) y las mismas defines del JWPLC Basic más
// JWPLC_RECOVERY_BUILD, que deja fuera RTC, FRAM, RS485, Modbus, Display, TCA6424A/I2C y la
// tarea de sistema (solo queda Ethernet, microSD, TFT y botonera).
//   --serial-log  añade los mensajes por Serial (JWREC_SERIAL_LOG); ocupa más.
//   --auto-ok     JWREC_DEV_AUTO_OK: confirma sin pulsar OK (solo banco de pruebas, nunca --install).
'use strict';

const fs = require('fs');
const os = require('os');
const path = require('path');
const { spawnSync } = require('child_process');

const ROOT = path.resolve(__dirname, '..', '..');
const PKG = path.join(ROOT, 'JWPLC', '2.1.0');
const SKETCH = path.join(__dirname, 'JWPLC_Recovery');
const TABLE = path.join(PKG, 'tools', 'partitions', 'jwplc_app_recovery_4mb.csv');
const DEST = path.join(PKG, 'firmware', 'JWPLC_Recovery.bin');
const BASE_DEFINES = '-DJWPLC_BASIC -DHAVE_TCA6424A -DJWPLC_HAS_RTC=1 -DJWPLC_HAS_FRAM=1 -DJWPLC_HAS_SD=1 ' +
  '-DJWPLC_HAS_ETHERNET=1 -DJWPLC_FRAM_SIZE_BYTES=8192 -DJWPLC_RECOVERY_BUILD';

const args = process.argv.slice(2);
const flag = (name) => args.includes(name);
const option = (name) => {
  const i = args.indexOf(name);
  return i >= 0 ? args[i + 1] : undefined;
};

function findCli() {
  const given = option('--cli') || process.env.ARDUINO_CLI;
  if (given) return given;
  const local = process.env.LOCALAPPDATA &&
    path.join(process.env.LOCALAPPDATA, 'Programs', 'OpenPLC Editor - JWPLC Edition', 'resources', 'bin', 'arduino-cli.exe');
  if (local && fs.existsSync(local)) return local;
  return 'arduino-cli';
}

function factorySize() {
  const row = fs.readFileSync(TABLE, 'utf8').split(/\r?\n/)
    .map((l) => l.split(',').map((c) => c.trim()))
    .find((c) => c[0] === 'factory');
  if (!row) throw new Error(`no hay partición factory en ${TABLE}`);
  return parseInt(row[4], 16);
}

const install = flag('--install');
if (install && flag('--auto-ok')) {
  console.error('--auto-ok es solo para el banco: no se instala.');
  process.exit(2);
}

let defines = BASE_DEFINES;
if (flag('--serial-log')) defines += ' -DJWREC_SERIAL_LOG=1';
if (flag('--auto-ok')) defines += ' -DJWREC_DEV_AUTO_OK=1';

const buildPath = path.resolve(option('--build-path') || path.join(os.tmpdir(), 'jwplc-recovery-build'));
const cli = findCli();
const cliArgs = [
  'compile', '-b', 'jwplc_local:esp32:jwplcbasiccore',
  '--build-path', buildPath,
  '--build-property', `build.defines=${defines}`,
  '--build-property', 'build.partitions=jwplc_app_recovery_4mb',
  SKETCH,
];

console.log(`> ${cli} ${cliArgs.join(' ')}`);
const res = spawnSync(cli, cliArgs, { stdio: 'inherit' });
if (res.status !== 0) {
  console.error(`arduino-cli terminó con ${res.status ?? res.error}`);
  process.exit(1);
}

const bin = path.join(buildPath, 'JWPLC_Recovery.ino.bin');
const size = fs.statSync(bin).size;
const max = factorySize();
const pct = ((size / max) * 100).toFixed(1);
console.log(`\nJWPLC_Recovery.ino.bin: ${size} B de ${max} B de la factory (${pct} %, margen ${max - size} B)`);
if (size > max) {
  console.error('No cabe en la partición factory.');
  process.exit(1);
}

if (install) {
  fs.copyFileSync(bin, DEST);
  console.log(`Instalado en ${path.relative(ROOT, DEST)}`);
}
