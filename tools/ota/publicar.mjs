#!/usr/bin/env node
// Publica una versión para JWPLC_OTA: arma la carpeta que se copia al servidor web del cliente.
//
//   node tools/ota/publicar.mjs --bin Bombeo.ino.bin --program Bombeo --version 1.2.0 --out salida
//        [--notes "Corrige la alternancia"] [--key privada.pem] [--downgrade-from 1.3.0]
//   node tools/ota/publicar.mjs --claves carpeta      crea el par de claves para firmar
//   node tools/ota/publicar.mjs --servir salida [--port 8080]   servidor de prueba en la PC
//
// La placa (v2 o v3) se lee de la imagen. Escribe <programa>-<versión>-<placa>.bin y manifest-<placa>.txt. El .bin se
// copia primero al servidor y el manifiesto al final: así ningún equipo ve un manifiesto sin su archivo.
import { createHash, createPrivateKey, generateKeyPairSync, sign } from 'node:crypto';
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const CHIPS = { 0: 'v2', 9: 'v3' }; // ESP32, ESP32-S3 (bytes 12 y 13 de la imagen)
const MAX = { v2: 0x380000, v3: 0xef0000 };

// Hora de esta PC, sin zona: la convención del historial de la recuperación.
const ahora = () => Math.floor(Date.now() / 1000) - new Date().getTimezoneOffset() * 60;

export function manifiesto({ bin, program, version, notes, downgradeFrom, key, date = ahora() }) {
  if (!/^[A-Za-z0-9 _.-]{1,23}$/.test(program ?? '')) throw new Error('--program: de 1 a 23 letras, números, espacio, _ . -');
  if (!/^v?\d{1,5}(\.\d{1,5}){0,3}$/.test(version ?? '')) throw new Error('--version debe ser como 1.2.0');
  if (bin.length < 1024 || bin[0] !== 0xe9) throw new Error('El archivo no es un programa del JWPLC (use el .bin de Exportar binario, no el .merged.bin)');
  const board = CHIPS[bin.readUInt16LE(12)];
  if (!board) throw new Error(`Programa para un chip que no es del JWPLC Basic (${bin.readUInt16LE(12)})`);
  if (bin.length > MAX[board]) throw new Error(`No cabe en el JWPLC Basic ${board}: ${bin.length} B de ${MAX[board]}`);
  const v = version.replace(/^v/, '');
  const file = `${program.replace(/ /g, '_')}-${v}-${board}.bin`;
  let text = `format=jwplc-ota-3\nprogram=${program}\nversion=${v}\nboard=${board}\ndate=${date}\nsize=${bin.length}\n` +
    `sha256=${createHash('sha256').update(bin).digest('hex')}\nurl=${file}\n`;
  if (notes) text += `notes=${notes.replace(/[\r\n]+/g, ' ')}\n`;
  if (downgradeFrom) text += `downgrade_from=${downgradeFrom.replace(/^v/, '')}\n`;
  if (key) {
    const k = createPrivateKey(key);
    if (k.asymmetricKeyDetails?.namedCurve !== 'prime256v1') throw new Error('La clave debe ser ECDSA P-256');
    text += `sig=${sign('sha256', Buffer.from(text), k).toString('hex')}\n`;
  }
  if (Buffer.byteLength(text) > 2048) throw new Error('Manifiesto demasiado largo: acorte las notas');
  return { board, file, text };
}

export function servidor(dir, port, host = '0.0.0.0') {
  const root = path.resolve(dir);
  const s = http.createServer((req, res) => {
    const name = decodeURIComponent(req.url.split('?')[0]);
    const file = path.join(root, path.normalize(name));
    if (!file.startsWith(root + path.sep) || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
      res.writeHead(404, { 'Content-Length': 0 }).end();
      return;
    }
    console.log(`${req.socket.remoteAddress} ${name}`);
    res.writeHead(200, { 'Content-Length': fs.statSync(file).size, 'Content-Type': 'application/octet-stream' });
    fs.createReadStream(file).pipe(res);
  });
  return new Promise((ok) => s.listen(port, host, () => ok(s)));
}

async function main() {
  const args = process.argv.slice(2);
  const opt = (n) => { const i = args.indexOf(`--${n}`); return i >= 0 ? args[i + 1] : undefined; };
  if (opt('claves')) {
    const dir = opt('claves');
    fs.mkdirSync(dir, { recursive: true });
    const { publicKey, privateKey } = generateKeyPairSync('ec', { namedCurve: 'prime256v1' });
    fs.writeFileSync(path.join(dir, 'ota_privada.pem'), privateKey.export({ type: 'pkcs8', format: 'pem' }), { flag: 'wx', mode: 0o600 });
    fs.writeFileSync(path.join(dir, 'ota_publica.pem'), publicKey.export({ type: 'spki', format: 'pem' }), { flag: 'wx' });
    console.log(`Claves en ${dir}. La privada no se sube al servidor ni al repositorio: quien la tenga puede cambiar el programa de los equipos.`);
    console.log('En el sketch: const char CLAVE[] = R"(<contenido de ota_publica.pem>)"; JWPLC_OTA.setPublicKey(CLAVE);');
    return;
  }
  if (opt('servir')) {
    const port = Number(opt('port') ?? 8080);
    await servidor(opt('servir'), port);
    console.log(`Sirviendo ${opt('servir')} en el puerto ${port}. Ctrl+C para terminar.`);
    return;
  }
  if (!opt('bin') || !opt('out')) throw new Error('Faltan --bin y --out (ver el comienzo de este archivo)');
  const bin = fs.readFileSync(opt('bin'));
  const m = manifiesto({ bin, program: opt('program'), version: opt('version'), notes: opt('notes'),
    downgradeFrom: opt('downgrade-from'), key: opt('key') && fs.readFileSync(opt('key')) });
  fs.mkdirSync(opt('out'), { recursive: true });
  fs.writeFileSync(path.join(opt('out'), m.file), bin);
  fs.writeFileSync(path.join(opt('out'), `manifest-${m.board}.txt`), m.text);
  console.log(m.text + `\nListo en ${opt('out')}: ${m.file} y manifest-${m.board}.txt`);
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url))
  main().catch((e) => { console.error(`Error: ${e.message}`); process.exitCode = 1; });
