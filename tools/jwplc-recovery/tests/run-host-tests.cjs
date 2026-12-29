#!/usr/bin/env node
// Compila y corre las pruebas de host de JWPLC_Recovery con g++ (-Wall -Wextra -Werror, sanitizers si hay).
// Uso: node tools/jwplc-recovery/tests/run-host-tests.cjs
'use strict';

const { execFileSync } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');

const here = __dirname;
const src = path.join(here, '..', 'JWPLC_Recovery');
const out = path.join(os.tmpdir(), `jwrec-host-${process.pid}${process.platform === 'win32' ? '.exe' : ''}`);
const files = [
  path.join(here, 'rec_protocol_host_test.cpp'),
  path.join(src, 'rec_protocol.cpp'),
  path.join(src, 'rec_http.cpp'),
  path.join(src, 'rec_sha256.cpp'),
];
const base = ['-std=gnu++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-o', out, ...files];
// MinGW no trae los runtimes de ASan/UBSan: allí se compila sin ellos.
const sanitize = process.platform === 'win32' ? [] : ['-fsanitize=address,undefined', '-fno-omit-frame-pointer'];

const sysConfig = path.join(here, '..', '..', '..', 'JWPLC', '2.1.0', 'libraries', 'JWPLC_SysConfig', 'src');
const ota = ['-std=gnu++17', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-I', sysConfig, '-o', out,
  path.join(here, 'rec_ota_host_test.cpp'), path.join(src, 'rec_ota.cpp')];

try {
  for (const args of [base, ota]) {
    execFileSync('g++', [...sanitize, ...args], { stdio: 'inherit' });
    execFileSync(out, [], { stdio: 'inherit' });
  }
} catch (err) {
  process.exitCode = 1;
} finally {
  fs.rmSync(out, { force: true });
}
