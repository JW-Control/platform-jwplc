// A21: firma la carpeta del VPP con la clave jwcontrol-2026 (ed25519, formato canónico del editor) y arma el .vpp.
// La clave privada NO va en el repo: se pasa su ruta y solo se usa con permiso del propietario.
// Uso: node tools/alpha21/rtu_sensores/sign-vpp.mjs openplc-editor-installers/v4.2.7/vpp <clave.pem> openplc-editor-installers/v4.2.7/out/<nombre>.vpp
import { createHash, createPrivateKey, createPublicKey, sign, verify } from 'node:crypto'
import { mkdirSync, readdirSync, readFileSync, statSync, writeFileSync } from 'node:fs'
import { dirname, join, relative } from 'node:path'
import { execFileSync } from 'node:child_process'

const [vppDir, keyPath, outPath] = process.argv.slice(2)

function canonicalize(value) {
  if (value === null || typeof value !== 'object') return JSON.stringify(value)
  if (Array.isArray(value)) return `[${value.map((item) => canonicalize(item)).join(',')}]`
  return `{${Object.keys(value)
    .sort()
    .map((key) => `${JSON.stringify(key)}:${canonicalize(value[key])}`)
    .join(',')}}`
}

function walk(dir) {
  const out = []
  for (const name of readdirSync(dir)) {
    const full = join(dir, name)
    if (statSync(full).isDirectory()) out.push(...walk(full))
    else out.push(full)
  }
  return out
}

const files = {}
for (const full of walk(vppDir).sort()) {
  const rel = relative(vppDir, full).split('\\').join('/')
  if (rel === 'signature.json') continue
  files[rel] = createHash('sha256').update(readFileSync(full)).digest('hex')
}

const manifest = JSON.parse(readFileSync(join(vppDir, 'manifest.json'), 'utf8'))
const payload = {
  formatVersion: '1.0',
  alg: 'ed25519',
  keyId: 'jwcontrol-2026',
  packageId: manifest.package.id,
  version: manifest.package.version,
  signedAt: new Date().toISOString(),
  files,
}
const privateKey = createPrivateKey(readFileSync(keyPath))
const signed = Buffer.from(canonicalize(payload), 'utf8')
const signature = sign(null, signed, privateKey).toString('base64')
writeFileSync(join(vppDir, 'signature.json'), `${JSON.stringify({ ...payload, signature }, null, 2)}\n`)

const pub = createPublicKey(privateKey).export({ type: 'spki', format: 'pem' }).toString()
const ok = verify(null, signed, createPublicKey(pub), Buffer.from(signature, 'base64'))
console.log(`archivos firmados: ${Object.keys(files).length}; verificación local: ${ok ? 'OK' : 'FALLA'}`)
console.log('clave pública:\n' + pub.trim())

mkdirSync(dirname(outPath), { recursive: true })
execFileSync('python', ['-c', [
  'import sys,os,zipfile',
  'src,out=sys.argv[1],sys.argv[2]',
  'z=zipfile.ZipFile(out,"w",zipfile.ZIP_DEFLATED)',
  '[z.write(os.path.join(r,f),os.path.relpath(os.path.join(r,f),src).replace(os.sep,"/")) for r,_,fs in os.walk(src) for f in sorted(fs)]',
  'z.close()',
].join(';'), vppDir, outPath])
console.log(`VPP: ${outPath}`)
