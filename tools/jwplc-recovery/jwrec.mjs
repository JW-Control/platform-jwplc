#!/usr/bin/env node
// Cliente de prueba de JWPLC_Recovery (plan A21 §3.2/§3.8). Sin dependencias.
//
//   node jwrec.mjs buscar
//   node jwrec.mjs estado <ip>
//   node jwrec.mjs recuperacion <ip>        el programa que corre reinicia en la recuperación (FC 0x4C)
//   node jwrec.mjs config <ip>              configuración de red y Modbus RTU en uso (programa, FC 0x70)
//   node jwrec.mjs usar-proyecto <ip> <red|rtu|todo> [--pin <dígitos>]   vuelve a la del proyecto y reinicia (FC 0x71)
//   node jwrec.mjs subir <ip> <firmware.bin> [--proyecto <zip>] [--nombre <proyecto>] [--comentario <texto>] [--historial]
//   node jwrec.mjs arrancar <ip>            vuelve a arrancar el app0 que ya está
//   node jwrec.mjs cancelar <ip>
//   node jwrec.mjs historial <ip>
//   node jwrec.mjs leer <ip> <id> <meta|fw|proyecto> <archivo>
//   node jwrec.mjs restaurar <ip> <id>
//   node jwrec.mjs borrar <ip> <id>
//   Historial con PIN de la placa (si ya no es el de fábrica 0000): agregar --pin <dígitos>
import { createHash } from 'node:crypto'
import dgram from 'node:dgram'
import { readFileSync, writeFileSync } from 'node:fs'
import net from 'node:net'
import { basename } from 'node:path'

const FC = { BEGIN: 0x64, BLOCK: 0x65, END: 0x66, STATUS: 0x67, CANCEL: 0x68, LIST: 0x69, READ: 0x6a, RESTORE: 0x6b, DELETE: 0x6c, BOOT: 0x6d, AUTH: 0x6e }
const ST = ['OK', 'esperando OK en la placa', 'ocupado', 'rechazado en la placa', 'tamaño', 'formato', 'offset', 'SHA-256', 'flash', 'microSD', 'sin sesión', 'no existe', 'imagen inválida', 'falta el PIN', 'PIN equivocado', 'bloqueado por intentos']
const PHASE = ['libre', 'esperando OK', 'recibiendo', 'verificando', 'listo', 'error', 'restaurando', 'preparando']
const APP0 = ['vacío', 'válido', 'abortado']
const STREAM = { meta: 0, fw: 1, proyecto: 2 }
const MAX_BLOCK = 240

const sleep = (ms) => new Promise((r) => setTimeout(r, ms))
const stText = (s) => ST[s] ?? `estado ${s}`

class Client {
  constructor(ip) {
    this.ip = ip
    this.tid = 1
  }
  connect() {
    return new Promise((resolve, reject) => {
      this.sock = net.connect({ host: this.ip, port: 502 }, resolve)
      this.sock.setNoDelay(true)
      this.sock.once('error', reject)
      this.buf = Buffer.alloc(0)
      this.waiters = []
      this.sock.on('data', (d) => {
        this.buf = Buffer.concat([this.buf, d])
        while (this.buf.length >= 7) {
          const len = this.buf.readUInt16BE(4)
          if (this.buf.length < 6 + len) break
          const frame = this.buf.subarray(0, 6 + len)
          this.buf = this.buf.subarray(6 + len)
          const w = this.waiters.shift()
          if (w) w.resolve(frame.subarray(7))
        }
      })
      this.sock.on('close', () => this.waiters.splice(0).forEach((w) => w.reject(new Error('conexión cerrada'))))
    })
  }
  close() {
    this.sock?.destroy()
  }
  request(pdu, timeoutMs = 10000, unit = 1) {
    const tid = this.tid++ & 0xffff
    const mbap = Buffer.alloc(7)
    mbap.writeUInt16BE(tid, 0)
    mbap.writeUInt16BE(0, 2)
    mbap.writeUInt16BE(pdu.length + 1, 4)
    mbap[6] = unit
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => reject(new Error(`sin respuesta a 0x${pdu[0].toString(16)}`)), timeoutMs)
      this.waiters.push({
        resolve: (r) => {
          clearTimeout(timer)
          if (r[0] & 0x80)
            reject(
              new Error(
                `excepción Modbus ${r[1]}: el JWPLC está corriendo el programa, no la recuperación. ` +
                  'Primero: node tools/jwplc-recovery/jwrec.mjs recuperacion <ip>',
              ),
            )
          else resolve(r)
        },
        reject: (e) => {
          clearTimeout(timer)
          reject(e)
        },
      })
      this.sock.write(Buffer.concat([mbap, Buffer.from(pdu)]))
    })
  }
  // A21 C4: HIST_* con PIN. Si la placa contesta «falta el PIN», manda AUTH una vez y repite.
  async hist(pdu) {
    const r = await this.request(pdu)
    if (r[1] !== 13) return r
    if (!this.pin) throw new Error('la placa pide el PIN: agregar --pin <dígitos>')
    await this.auth()
    return this.request(pdu)
  }
  async auth() {
    const a = await this.request([FC.AUTH, this.pin.length, ...Buffer.from(this.pin, 'ascii')])
    if (a[1] === 15) throw new Error(`demasiados intentos: esperar ${a.readUInt16BE(2)} s`)
    if (a[1] !== 0) throw new Error(`AUTH: ${stText(a[1])}`)
  }
  async status(timeoutMs) {
    const r = await this.request([FC.STATUS], timeoutMs)
    return { phase: r[2], reason: r[3], done: r.readUInt32BE(4), total: r.readUInt32BE(8), mode: r[12], app0: r[13], proto: r[14] }
  }
}

function sha256(buf) {
  return createHash('sha256').update(buf).digest()
}

async function waitPhase(c, wanted, label, timeoutMs = 70000) {
  const t0 = Date.now()
  let last = -1
  for (;;) {
    const s = await c.status(30000)
    if (s.phase !== last) {
      console.log(`  fase: ${PHASE[s.phase]}${s.phase === 5 ? ` (${stText(s.reason)})` : ''}`)
      last = s.phase
    }
    if (wanted.includes(s.phase)) return s
    if (s.phase === 5) throw new Error(`${label}: ${stText(s.reason)}`)
    if (Date.now() - t0 > timeoutMs) throw new Error(`${label}: tiempo agotado`)
    await sleep(400)
  }
}

async function sendStream(c, stream, data, onProgress) {
  let off = 0
  while (off < data.length) {
    const chunk = data.subarray(off, off + MAX_BLOCK)
    const pdu = Buffer.alloc(6 + chunk.length)
    pdu[0] = FC.BLOCK
    pdu[1] = stream
    pdu.writeUInt32BE(off, 2)
    chunk.copy(pdu, 6)
    const r = await c.request(pdu)
    const next = r.readUInt32BE(2)
    if (r[1] === 6) {
      off = next // el JWPLC pide desde otro offset: se reanuda desde ahí
      continue
    }
    if (r[1] !== 0) throw new Error(`bloque en ${off}: ${stText(r[1])}`)
    off = next
    onProgress?.(off)
  }
}

async function upload(ip, fwPath, opts) {
  const fw = readFileSync(fwPath)
  const proj = opts.proyecto ? readFileSync(opts.proyecto) : Buffer.alloc(0)
  const meta = Buffer.from(
    JSON.stringify({
      proyecto: opts.nombre ?? basename(opts.proyecto ?? fwPath).replace(/\.[^.]+$/, ''),
      comentario: opts.comentario ?? '',
      archivo: basename(fwPath),
      herramienta: 'jwrec.mjs',
      // Hora local en segundos "como si fuera UTC", igual que el RTC del JWPLC (plan A21 §3.8).
      fecha_pc_unix: Math.floor(Date.now() / 1000) - new Date().getTimezoneOffset() * 60,
      fecha_pc: new Date().toISOString(),
    }),
  )
  const c = new Client(ip)
  c.pin = PIN
  await c.connect()
  try {
    const s0 = await c.status()
    if (s0.mode !== 1) throw new Error('el JWPLC no está en modo recuperación')
    const pdu = Buffer.alloc(80)
    pdu[0] = FC.BEGIN
    pdu.write('JWR1', 1, 'ascii')
    pdu[5] = opts.historial ? 1 : 0
    pdu.writeUInt32BE(fw.length, 6)
    sha256(fw).copy(pdu, 10)
    pdu.writeUInt32BE(proj.length, 42)
    sha256(proj).copy(pdu, 46)
    pdu.writeUInt16BE(meta.length, 78)
    // Con --pin no hace falta OK en la placa. Con el PIN de fábrica, o sin darlo, se confirma en ella.
    if (PIN) await c.auth()
    const r = await c.request(pdu)
    if (r[1] === 1) console.log('Confirmá en la placa: OK = sí, ESC = no')
    else if (r[1] !== 0) throw new Error(`INICIO: ${stText(r[1])}`)
    await waitPhase(c, [2], 'esperando la placa')

    const t0 = Date.now()
    await sendStream(c, STREAM.meta, meta)
    if (proj.length) await sendStream(c, STREAM.proyecto, proj)
    let lastPct = -1
    await sendStream(c, STREAM.fw, fw, (off) => {
      const pct = Math.floor((off * 100) / fw.length)
      if (pct !== lastPct && pct % 5 === 0) {
        process.stdout.write(`\r  firmware: ${pct}%  ${(off / 1024).toFixed(0)}/${(fw.length / 1024).toFixed(0)} KB`)
        lastPct = pct
      }
    })
    const secs = (Date.now() - t0) / 1000
    console.log(`\n  enviado en ${secs.toFixed(1)} s (${(fw.length / 1024 / secs).toFixed(1)} KB/s)`)
    const e = await c.request([FC.END], 30000)
    if (e[1] !== 0) throw new Error(`FIN: ${stText(e[1])}`)
    console.log('Listo: el JWPLC reinicia con el programa nuevo.')
  } finally {
    c.close()
  }
}

async function withClient(ip, fn) {
  const c = new Client(ip)
  c.pin = PIN
  await c.connect()
  try {
    return await fn(c)
  } finally {
    c.close()
  }
}

async function history(ip) {
  await withClient(ip, async (c) => {
    let from = 0
    let total = 1
    const rows = []
    while (from < total) {
      const r = await c.hist([FC.LIST, from])
      if (r[1] !== 0) throw new Error(`HIST_LISTA: ${stText(r[1])}`)
      total = r[2]
      const n = r[3]
      let p = 4
      for (let i = 0; i < n; i++) {
        const nameLen = r[p + 17]
        rows.push({
          id: r.readUInt16BE(p),
          fecha: r.readUInt32BE(p + 2) ? new Date(r.readUInt32BE(p + 2) * 1000).toISOString().replace('.000Z', '') : '?',
          fw: r.readUInt32BE(p + 6),
          proyecto: r.readUInt32BE(p + 10),
          version: r.readUInt16BE(p + 14),
          flags: r[p + 16],
          nombre: r.subarray(p + 18, p + 18 + nameLen).toString('utf8'),
        })
        p += 18 + nameLen
      }
      if (n === 0) break
      from += n
    }
    if (!rows.length) console.log('Historial vacío.')
    for (const x of rows)
      console.log(
        `${x.flags & 4 ? '*' : ' '} ${String(x.id).padStart(5)}  ${x.nombre} v${x.version}  ${x.fecha}  fw ${(x.fw / 1024).toFixed(0)} KB` +
          `${x.flags & 1 ? `  proyecto ${(x.proyecto / 1024).toFixed(1)} KB` : ''}${x.flags & 2 ? '  (respaldo USB)' : ''}`,
      )
    console.log('(* = el que está en el PLC)')
  })
}

async function readEntry(ip, id, what, out) {
  await withClient(ip, async (c) => {
    const chunks = []
    let off = 0
    let total = 1
    while (off < total) {
      const pdu = Buffer.alloc(9)
      pdu[0] = FC.READ
      pdu.writeUInt16BE(id, 1)
      pdu[3] = STREAM[what]
      pdu.writeUInt32BE(off, 4)
      pdu[8] = MAX_BLOCK
      const r = await c.hist(pdu)
      if (r[1] !== 0) throw new Error(`HIST_LEER: ${stText(r[1])}`)
      total = r.readUInt32BE(2)
      const data = r.subarray(6)
      if (!data.length) break
      chunks.push(data)
      off += data.length
    }
    writeFileSync(out, Buffer.concat(chunks))
    console.log(`${out}: ${off} bytes`)
  })
}

async function simple(ip, pdu, label, wait) {
  await withClient(ip, async (c) => {
    const r = await c.hist(pdu)
    console.log(`${label}: ${stText(r[1])}`)
    if (wait && r[1] <= 1) {
      if (r[1] === 1) console.log('Confirmá en la placa: OK = sí, ESC = no')
      await waitPhase(c, [4], label, 180000)
      console.log('Listo: el JWPLC reinicia.')
    }
  })
}

function discover() {
  return new Promise((resolve) => {
    const s = dgram.createSocket('udp4')
    s.on('message', (m, rinfo) => console.log(`${rinfo.address}  ${m.toString()}`))
    s.bind(() => {
      s.setBroadcast(true)
      s.send('JWPLC_DISCOVER_V1', 54880, '255.255.255.255')
    })
    setTimeout(() => {
      s.close()
      resolve()
    }, 2500)
  })
}

const [cmd, ip, ...rest] = process.argv.slice(2)
const opt = (name) => {
  const i = rest.indexOf(`--${name}`)
  return i >= 0 ? rest[i + 1] : undefined
}
const PIN = opt('pin')
try {
  switch (cmd) {
    case 'buscar':
      await discover()
      break
    case 'config':
      await withClient(ip, async (c) => {
        const r = await c.request([0x70], 5000, 0)
        if (r[1] !== 0) throw new Error(`CFG_LEER: estado ${r[1]}`)
        const f = r[3]
        const ipOf = (o) => [...r.subarray(o, o + 4)].join('.')
        const fmt = ['8N1', '8E1', '8O1', '8N2', '8E2', '8O2'][r[24]] ?? `formato ${r[24]}`
        console.log(`Red:  ${f & 1 ? 'placa' : 'proyecto'}  ${f & 8 ? 'DHCP' : 'fija'}  ${f & 32 ? 'lista' : 'sin enlace'}`)
        console.log(`      IP ${ipOf(4)}  máscara ${ipOf(8)}  puerta ${ipOf(12)}  DNS ${ipOf(16)}`)
        console.log(`      MAC ${[...r.subarray(26, 32)].map((b) => b.toString(16).padStart(2, '0')).join(':').toUpperCase()}`)
        if (f & 16) console.log(`RTU:  ${f & 2 ? 'placa' : 'proyecto'}  ${r.readUInt32BE(20)} ${fmt}  ID ${r[25]}`)
        else console.log('RTU:  no se usa en el RS-485')
        console.log(`PIN:  ${f & 4 ? 'cambiado' : 'de fábrica (0000)'}`)
      })
      break
    case 'usar-proyecto': {
      const what = { red: 1, rtu: 2, todo: 3 }[rest[0]]
      if (!what) throw new Error('usar-proyecto <ip> <red|rtu|todo> [--pin <dígitos>]')
      const pin = Buffer.from(PIN ?? '', 'ascii')
      await withClient(ip, async (c) => {
        const r = await c.request([0x71, what, pin.length, ...pin], 5000, 0)
        if (r[1] === 15) throw new Error(`demasiados intentos: esperar ${r.readUInt16BE(2)} s`)
        if (r[1] === 14) throw new Error(PIN ? 'PIN equivocado' : 'la placa pide el PIN: agregar --pin <dígitos>')
        if (r[1] !== 0) throw new Error(`CFG_PROYECTO: estado ${r[1]}`)
        console.log('Listo: la placa vuelve a la configuración del proyecto y reinicia.')
      })
      break
    }
    case 'recuperacion':
      await withClient(ip, async (c) => {
        // Upstream 0x4C + palabra mágica, en la unidad 0 (la del editor); el HAL reinicia en la recuperación.
        const r = await c.request([0x4c, 0xb0, 0x07, 0x10, 0xad], 5000, 0)
        if (r[1] === 0x6c) throw new Error('el JWPLC tiene el bloqueo de programación activo')
        if (r[1] !== 0x7e) throw new Error(`el JWPLC no aceptó (estado 0x${r[1].toString(16)})`)
        console.log('Reiniciando en la recuperación: esperar unos 3 s.')
      })
      break
    case 'estado':
      await withClient(ip, async (c) => {
        const s = await c.status()
        console.log(`modo: ${s.mode === 1 ? 'recuperación' : s.mode}  fase: ${PHASE[s.phase]}  motivo: ${stText(s.reason)}`)
        console.log(`app0: ${APP0[s.app0]}  firmware: ${s.done}/${s.total}  protocolo: ${s.proto}`)
      })
      break
    case 'subir':
      await upload(ip, rest[0], { proyecto: opt('proyecto'), nombre: opt('nombre'), comentario: opt('comentario'), historial: rest.includes('--historial') })
      break
    case 'arrancar':
      await simple(ip, [FC.BOOT], 'ARRANCAR')
      break
    case 'cancelar':
      await simple(ip, [FC.CANCEL], 'CANCELAR')
      break
    case 'historial':
      await history(ip)
      break
    case 'leer':
      await readEntry(ip, Number(rest[0]), rest[1], rest[2])
      break
    case 'restaurar':
      await simple(ip, [FC.RESTORE, Number(rest[0]) >> 8, Number(rest[0]) & 255], 'RESTAURAR', true)
      break
    case 'borrar':
      await simple(ip, [FC.DELETE, Number(rest[0]) >> 8, Number(rest[0]) & 255], 'BORRAR')
      break
    default:
      console.log(readFileSync(new URL(import.meta.url), 'utf8').split('\n').slice(1, 17).join('\n'))
  }
} catch (err) {
  console.error(`ERROR: ${err.message}`)
  process.exitCode = 1
}
