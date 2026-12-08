#!/usr/bin/env node
// Compila y corre las pruebas en host de JWPLC_SysConfig (g++ C++17). Uso: node tools/alpha21/syscfg_host/run.cjs
'use strict';
const fs = require('fs');
const os = require('os');
const path = require('path');
const { execFileSync } = require('child_process');

const ROOT = path.resolve(__dirname, '..', '..', '..');
const SRC = path.join(ROOT, 'JWPLC', '2.1.0', 'libraries', 'JWPLC_SysConfig', 'src');
const out = path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'jwcfg-')), process.platform === 'win32' ? 'jwcfg_test.exe' : 'jwcfg_test');
execFileSync('g++', ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', SRC,
  path.join(__dirname, 'syscfg_host_test.cpp'), path.join(SRC, 'jwcfg_core.cpp'), path.join(SRC, 'jwcfg_sha256.cpp'), '-o', out],
{ stdio: 'inherit' });
try {
  execFileSync(out, [], { stdio: 'inherit' });
} catch (_) {
  process.exit(1);
}
