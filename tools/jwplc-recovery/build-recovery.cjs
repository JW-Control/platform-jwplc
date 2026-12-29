#!/usr/bin/env node
// A21: compila la recuperación mínima (partición factory) y, con --install, la copia a
// JWPLC/2.1.0/firmware/ (JWPLC_Recovery.bin para la v2, JWPLC_Recovery_S3.bin para la v3), que la
// subida USB graba en la factory.
//
//   node tools/jwplc-recovery/build-recovery.cjs [--placa v2|v3] [--install] [--serial-log] [--auto-ok]
//        [--build-path <dir>] [--cli <arduino-cli.exe>] [--package jwplc_local] [--propiedad clave=valor]…
//
// El core del JWPLC Basic va precompilado (core.a) sin JWPLC_RECOVERY_BUILD; por eso se compila
// con la placa jwplcbasiccore (core desde las fuentes) y las mismas defines del JWPLC Basic más
// JWPLC_RECOVERY_BUILD, que deja fuera RTC, FRAM, RS485, Modbus, Display, TCA6424A/I2C y la
// tarea de sistema (solo queda Ethernet, microSD, TFT y botonera).
// La v3 ya compila su core desde las fuentes: usa su propia placa (jwplcbasicv3).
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
const BOARDS = {
  v2: {
    board: 'jwplcbasiccore',
    table: 'jwplc_app_recovery_4mb',
    bin: 'JWPLC_Recovery.bin',
    defines: '-DJWPLC_BASIC -DHAVE_TCA6424A -DJWPLC_HAS_RTC=1 -DJWPLC_HAS_FRAM=1 -DJWPLC_HAS_SD=1 ' +
      '-DJWPLC_HAS_ETHERNET=1 -DJWPLC_FRAM_SIZE_BYTES=8192',
  },
  v3: {
    board: 'jwplcbasicv3',
    table: 'jwplc_v3_app_recovery_16mb',
    bin: 'JWPLC_Recovery_S3.bin',
    defines: '-DJWPLC_BASIC -DJWPLC_BASIC_V3 -DBOARD_HAS_PSRAM -DHAVE_TCA6424A -DJWPLC_HAS_RTC=1 ' +
      '-DJWPLC_HAS_FRAM=1 -DJWPLC_HAS_SD=1 -DJWPLC_HAS_ETHERNET=1 -DJWPLC_FRAM_SIZE_BYTES=32768',
  },
};

const args = process.argv.slice(2);
const flag = (name) => args.includes(name);
const option = (name) => {
  const i = args.indexOf(name);
  return i >= 0 ? args[i + 1] : undefined;
};

const placa = option('--placa') || 'v2';
const target = BOARDS[placa];
if (!target) {
  console.error(`--placa ${placa}: use v2 o v3.`);
  process.exit(2);
}
const TABLE = path.join(PKG, 'tools', 'partitions', `${target.table}.csv`);
const DEST = path.join(PKG, 'firmware', target.bin);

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

let defines = `${target.defines} -DJWPLC_RECOVERY_BUILD`;
if (flag('--serial-log')) defines += ' -DJWREC_SERIAL_LOG=1';
if (flag('--auto-ok')) defines += ' -DJWREC_DEV_AUTO_OK=1';

const buildPath = path.resolve(option('--build-path') || path.join(os.tmpdir(), `jwplc-recovery-build-${placa}`));
const cli = findCli();
const cliArgs = [
  'compile', '-b', `${option('--package') || 'jwplc_local'}:esp32:${target.board}`,
  '--build-path', buildPath,
  '--build-property', `build.defines=${defines}`,
  '--build-property', `build.partitions=${target.table}`,
  ...args.flatMap((a, i) => (args[i - 1] === '--propiedad' ? ['--build-property', a] : [])),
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

// JWPLC_OTA busca esta marca en la recuperación grabada antes de pedirle que instale (JWPLC_OtaRecord.h).
if (!fs.readFileSync(bin).includes('JWREC-CAP-OTA1')) {
  console.error('Falta la marca JWREC-CAP-OTA1: JWPLC_OTA no reconocería esta recuperación.');
  process.exit(1);
}

if (install) {
  fs.copyFileSync(bin, DEST);
  console.log(`Instalado en ${path.relative(ROOT, DEST)}`);
}
