#!/usr/bin/env node
// Pruebas de publicar.mjs y del manifiesto que lee el JWPLC (g++). Uso: node tools/ota/pruebas.mjs
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { generateKeyPairSync, verify } from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { manifiesto, servidor } from './publicar.mjs';

const here = path.dirname(fileURLToPath(import.meta.url));
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'jwota-'));
try {
  const bin = Buffer.alloc(4096, 7);
  bin[0] = 0xe9;
  bin.writeUInt16LE(9, 12);
  const { publicKey, privateKey } = generateKeyPairSync('ec', { namedCurve: 'prime256v1' });
  const base = { bin, program: 'Bombeo', version: 'v1.2.0', date: 1767024000 };
  const m = manifiesto({ ...base, notes: 'Corrige la alternancia', key: privateKey.export({ type: 'pkcs8', format: 'pem' }) });
  assert.equal(m.file, 'Bombeo-1.2.0-v3.bin');
  const [body, sig] = m.text.split('sig=');
  assert.ok(verify('sha256', Buffer.from(body), publicKey, Buffer.from(sig.trim(), 'hex')));
  assert.throws(() => manifiesto({ ...base, version: 'beta' }));
  assert.throws(() => manifiesto({ ...base, program: 'a/../b' }));
  assert.throws(() => manifiesto({ ...base, bin: Buffer.alloc(4096) }));
  const other = Buffer.from(bin);
  other.writeUInt16LE(5, 12);
  assert.throws(() => manifiesto({ ...base, bin: other }));

  fs.mkdirSync(path.join(tmp, 'web'));
  fs.writeFileSync(path.join(tmp, 'web', 'a.bin'), bin);
  fs.writeFileSync(path.join(tmp, 'secreto'), 'x');
  const s = await servidor(path.join(tmp, 'web'), 0, '127.0.0.1');
  const url = `http://127.0.0.1:${s.address().port}`;
  assert.deepEqual(Buffer.from(await (await fetch(`${url}/a.bin`)).arrayBuffer()), bin);
  assert.equal((await fetch(`${url}/..%2Fsecreto`)).status, 404);
  assert.equal((await fetch(`${url}/`)).status, 404);
  s.close();

  const txt = path.join(tmp, 'manifest.txt');
  const exe = path.join(tmp, 'prueba.exe');
  fs.writeFileSync(txt, m.text);
  const san = process.platform === 'win32' ? [] : ['-fsanitize=address,undefined'];
  execFileSync('g++', ['-std=gnu++17', '-Wall', '-Wextra', '-Werror', ...san, path.join(here, 'ota_manifest_host_test.cpp'), '-o', exe], { stdio: 'inherit' });
  execFileSync(exe, [txt], { stdio: 'inherit' });
  console.log('publicar.mjs: OK');
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
