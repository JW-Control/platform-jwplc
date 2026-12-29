#!/usr/bin/env node
// A21 F0 (carga por Modbus TCP): la tabla programa + recuperación, boards.txt y el HAL del VPP
// cuentan lo mismo. Sin dependencias ni hardware: node tools/alpha21/particiones.test.cjs
'use strict';

const assert = require('assert');
const fs = require('fs');
const path = require('path');

const ROOT = path.resolve(__dirname, '..', '..');
const PKG = path.join(ROOT, 'JWPLC', '2.1.0');
const HAL = path.join(ROOT, 'openplc-editor-installers', 'v4.2.7', 'vpp', 'hal', 'jwplcbasic.cpp');
const FLASH_SIZE = 0x400000;

function readTable(name) {
  return fs.readFileSync(path.join(PKG, 'tools', 'partitions', `${name}.csv`), 'utf8')
    .split(/\r?\n/)
    .map((l) => l.trim())
    .filter((l) => l && !l.startsWith('#'))
    .map((l) => {
      const [label, type, subtype, offset, size] = l.split(',').map((c) => c.trim());
      return { label, type, subtype, offset: parseInt(offset, 16), size: parseInt(size, 16) };
    });
}

function boardsProp(key) {
  const re = new RegExp(`^${key.replace(/\./g, '\\.')}=(.*)$`, 'm');
  const m = fs.readFileSync(path.join(PKG, 'boards.txt'), 'utf8').match(re);
  return m ? m[1].trim() : undefined;
}

const tests = [];
const test = (name, fn) => tests.push([name, fn]);

const recovery = readTable('jwplc_app_recovery_4mb');
const maxApp = readTable('jwplc_max_app_4mb');
const byLabel = (table, label) => table.find((p) => p.label === label);

test('la tabla nueva cabe en 4 MB, sin solapes y con las apps alineadas a 64 KB', () => {
  const sorted = [...recovery].sort((a, b) => a.offset - b.offset);
  sorted.forEach((p, i) => {
    assert(p.offset >= 0x9000, `${p.label} pisa el bootloader o la tabla`);
    if (i > 0) assert(p.offset >= sorted[i - 1].offset + sorted[i - 1].size, `${p.label} se solapa con ${sorted[i - 1].label}`);
    if (p.type === 'app') assert.strictEqual(p.offset % 0x10000, 0, `${p.label} no está alineada a 64 KB`);
  });
  const last = sorted[sorted.length - 1];
  assert(last.offset + last.size <= FLASH_SIZE, 'la tabla pasa de 4 MB');
});

test('solo dos apps: app0 (ota_0) en 0x10000 con 3,5 MB y la factory mínima en 0x390000 con 448 KB', () => {
  assert.deepStrictEqual(byLabel(recovery, 'app0'), { label: 'app0', type: 'app', subtype: 'ota_0', offset: 0x10000, size: 0x380000 });
  const apps = recovery.filter((p) => p.type === 'app');
  assert.deepStrictEqual(apps.map((p) => p.subtype), ['ota_0', 'factory'], 'una sola app de programa y una factory');
  const factory = apps[1];
  assert.strictEqual(factory.offset, 0x390000);
  assert.strictEqual(factory.size, 0x70000);
  assert.strictEqual(factory.offset + factory.size, FLASH_SIZE, 'la factory llega al final de la flash');
});

test('solo nvs y otadata como datos, en las direcciones de antes (subir no borra la configuración)', () => {
  assert.deepStrictEqual(recovery.filter((p) => p.type === 'data').map((p) => p.label), ['nvs', 'otadata']);
  for (const label of ['nvs', 'otadata']) {
    assert.deepStrictEqual(byLabel(recovery, label), byLabel(maxApp, label), label);
  }
});

test('boards.txt: la subida USB graba la recuperación en la dirección de la factory', () => {
  const flags = boardsProp('jwplcbasic.menu.PartitionScheme.recovery.upload.extra_flags') || '';
  const m = flags.match(/^(0x[0-9A-Fa-f]+)\s+"\{runtime\.platform\.path\}\/firmware\/JWPLC_Recovery\.bin"$/);
  assert(m, `extra_flags inesperado: ${flags}`);
  assert.strictEqual(parseInt(m[1], 16), byLabel(recovery, 'factory').offset);
});

test('firmware/JWPLC_Recovery.bin cabe en la factory', () => {
  const bin = fs.statSync(path.join(PKG, 'firmware', 'JWPLC_Recovery.bin')).size;
  assert(bin <= byLabel(recovery, 'factory').size, `${bin} B > ${byLabel(recovery, 'factory').size} B`);
});

test('v3: app0 de 14,9 MB y factory de 1 MB al final de los 16 MB, con las mismas nvs y otadata que la v2', () => {
  const v3 = readTable('jwplc_v3_app_recovery_16mb');
  assert.deepStrictEqual(byLabel(v3, 'app0'), { label: 'app0', type: 'app', subtype: 'ota_0', offset: 0x10000, size: 0xEF0000 });
  assert.deepStrictEqual(byLabel(v3, 'factory'), { label: 'factory', type: 'app', subtype: 'factory', offset: 0xF00000, size: 0x100000 });
  for (const label of ['nvs', 'otadata']) assert.deepStrictEqual(byLabel(v3, label), byLabel(recovery, label), label);
});

test('v3: la subida USB graba JWPLC_Recovery_S3.bin en su factory, cabe y es una imagen de ESP32-S3', () => {
  const v3 = readTable('jwplc_v3_app_recovery_16mb');
  const flags = boardsProp('jwplcbasicv3.menu.PartitionScheme.recovery.upload.extra_flags') || '';
  const m = flags.match(/^(0x[0-9A-Fa-f]+)\s+"\{runtime\.platform\.path\}\/firmware\/JWPLC_Recovery_S3\.bin"$/);
  assert(m, `extra_flags inesperado: ${flags}`);
  assert.strictEqual(parseInt(m[1], 16), byLabel(v3, 'factory').offset);
  const chip = (file) => {
    const bin = fs.readFileSync(path.join(PKG, 'firmware', file));
    assert.strictEqual(bin[0], 0xE9, `${file} no es una imagen de ESP32`);
    return { size: bin.length, id: bin.readUInt16LE(12) };
  };
  const s3 = chip('JWPLC_Recovery_S3.bin');
  assert(s3.size <= byLabel(v3, 'factory').size, `${s3.size} B no caben en la factory`);
  assert.strictEqual(s3.id, 9, 'JWPLC_Recovery_S3.bin no es de ESP32-S3');
  assert.strictEqual(chip('JWPLC_Recovery.bin').id, 0, 'JWPLC_Recovery.bin no es de ESP32');
});

test('boards.txt: la tabla nueva es la predeterminada y el máximo es app0', () => {
  assert.strictEqual(boardsProp('jwplcbasic.build.partitions'), 'jwplc_app_recovery_4mb');
  assert.strictEqual(Number(boardsProp('jwplcbasic.upload.maximum_size')), byLabel(recovery, 'app0').size);
});

test('boards.txt: menú PartitionScheme, primera opción = la de OpenPLC (sin opciones en el FQBN)', () => {
  const text = fs.readFileSync(path.join(PKG, 'boards.txt'), 'utf8');
  const options = [...text.matchAll(/^jwplcbasic\.menu\.PartitionScheme\.([A-Za-z0-9_]+)=/gm)].map((m) => m[1]);
  assert.deepStrictEqual(options, ['recovery', 'maxapp']);
  assert.strictEqual(boardsProp('jwplcbasic.menu.PartitionScheme.recovery.build.partitions'), 'jwplc_app_recovery_4mb');
  assert.strictEqual(Number(boardsProp('jwplcbasic.menu.PartitionScheme.recovery.upload.maximum_size')), byLabel(recovery, 'app0').size);
  assert.strictEqual(boardsProp('jwplcbasic.menu.PartitionScheme.maxapp.build.partitions'), 'jwplc_max_app_4mb');
  assert.strictEqual(Number(boardsProp('jwplcbasic.menu.PartitionScheme.maxapp.upload.maximum_size')), byLabel(maxApp, 'app0').size);
  assert(/^menu\.PartitionScheme=/m.test(text), 'falta declarar menu.PartitionScheme');
});

test('platform.txt define ARDUINO_PARTITION_<tabla> en C y C++ (lo usa el HAL)', () => {
  const platform = fs.readFileSync(path.join(PKG, 'platform.txt'), 'utf8');
  for (const recipe of ['c', 'cpp']) {
    const line = platform.match(new RegExp(`^recipe\\.${recipe}\\.o\\.pattern=(.*)$`, 'm'));
    assert(line && line[1].includes('-DARDUINO_PARTITION_{build.partitions}'), `recipe.${recipe}.o.pattern`);
  }
});

test('HAL: verifyRollbackLater() fuerte y validación sólo con la tabla de recuperación', () => {
  const hal = fs.readFileSync(HAL, 'utf8');
  const guard = hal.indexOf('#if defined(ARDUINO_PARTITION_jwplc_app_recovery_4mb)');
  const strong = hal.indexOf('extern "C" bool verifyRollbackLater()');
  const orElse = hal.indexOf('#define JWPLC_APP_ROLLBACK 0');
  assert(guard >= 0 && strong > guard && orElse > strong, 'verifyRollbackLater debe quedar dentro del #if de la tabla');
  assert(/state == ESP_OTA_IMG_PENDING_VERIFY\)\s*\{\s*esp_ota_mark_app_valid_cancel_rollback\(\);/.test(hal),
    'sólo se valida un programa pendiente');
  const service = hal.slice(hal.indexOf('void hardwareService()'));
  assert(/^\{\s*jwplcAppValidateTick\(\);/.test(service.slice(service.indexOf('{'))), 'hardwareService valida antes de salir');
  const output = hal.slice(hal.indexOf('void updateOutputBuffers()'));
  assert(output.includes('jwplcAppValidateTick();'), 'updateOutputBuffers es el respaldo');
});

test('HAL (F1): guarda la red en NVS "jwnet" para la recuperación, con las mismas claves que lee', () => {
  const hal = fs.readFileSync(HAL, 'utf8');
  const rec = fs.readFileSync(path.join(ROOT, 'tools/jwplc-recovery/JWPLC_Recovery/JWPLC_Recovery.ino'), 'utf8');
  const guard = hal.indexOf('#if JWPLC_APP_ROLLBACK && defined(MBTCP_ETHERNET)');
  assert(guard >= 0 && hal.indexOf('static void jwplcNetSaveTick()') > guard, 'sólo con la tabla de recuperación y Ethernet');
  // Preferences sin __has_include: detrás de él arduino-cli no descubre la librería y el bloque no se compila.
  assert(!/__has_include\(<Preferences\.h>\)/.test(hal), 'Preferences sin __has_include');
  assert(hal.includes('nvs.begin("jwnet", false)') && rec.includes('nvs.begin("jwnet", true)'), 'mismo namespace');
  for (const key of ['mode', 'ip', 'mask', 'gw', 'dns', 'mac'])
    assert(hal.includes(`"${key}"`) && rec.includes(`"${key}"`), `clave ${key} en los dos lados`);
  const service = hal.slice(hal.indexOf('void hardwareService()'));
  assert(/^\{\s*jwplcAppValidateTick\(\);\s*jwplcNetSaveTick\(\);/.test(service.slice(service.indexOf('{'))),
    'hardwareService guarda la red');
});

test('el core trae verifyRollbackLater débil y la validación en initArduino()', () => {
  const misc = fs.readFileSync(path.join(PKG, 'cores', 'esp32', 'esp32-hal-misc.c'), 'utf8');
  assert(/bool verifyRollbackLater\(\) __attribute__\(\(weak\)\);/.test(misc));
  assert(/if \(!verifyRollbackLater\(\)\)/.test(misc));
});

let failed = 0;
for (const [name, fn] of tests) {
  try {
    fn();
    console.log(`ok   ${name}`);
  } catch (err) {
    failed++;
    console.log(`FAIL ${name}\n     ${err.message}`);
  }
}
console.log(`\n${tests.length - failed}/${tests.length} OK`);
process.exit(failed ? 1 : 0);
