#!/usr/bin/env node
// Genera JWPLC_Recovery/rec_page.h a partir de web/recuperacion.html (gzip).
// Uso: node tools/jwplc-recovery/web/generar_pagina.cjs [--check]
'use strict';
const fs = require('fs');
const path = require('path');
const zlib = require('zlib');

const html = fs.readFileSync(path.join(__dirname, 'recuperacion.html'), 'utf8').replace(/\r\n/g, '\n');
// Sin sangría ni líneas que solo tienen un comentario: menos bytes en la factory.
const min = html.split('\n').map((l) => l.trim()).filter((l) => l && !l.startsWith('//')).join('\n');
const gz = zlib.gzipSync(Buffer.from(min), { level: 9 });
gz.fill(0, 4, 8); // sin fecha
gz[9] = 255; // sin sistema operativo: mismos bytes en Windows y Linux
const lines = [];
for (let i = 0; i < gz.length; i += 24) {
  lines.push('    ' + [...gz.subarray(i, i + 24)].map((b) => '0x' + b.toString(16).padStart(2, '0')).join(','));
}
const out = `// Generado por web/generar_pagina.cjs a partir de web/recuperacion.html: no editar a mano.
#pragma once

#include <stdint.h>

// ${html.length} caracteres, ${gz.length} bytes con gzip.
static const uint8_t REC_PAGE_GZ[] = {
${lines.join(',\n')}
};
`;
const dest = path.join(__dirname, '..', 'JWPLC_Recovery', 'rec_page.h');
if (process.argv.includes('--check')) {
  // El contenido, no los bytes: otra versión de zlib puede comprimir distinto.
  const now = fs.existsSync(dest) ? fs.readFileSync(dest, 'utf8') : '';
  const bytes = Buffer.from((now.match(/0x[0-9a-f]{2}/g) || []).map((x) => parseInt(x, 16)));
  const same = bytes.length > 0 && zlib.gunzipSync(bytes).toString() === min;
  console.log(same ? 'rec_page.h al día' : 'rec_page.h desactualizado: correr web/generar_pagina.cjs');
  process.exit(same ? 0 : 1);
}
fs.writeFileSync(dest, out);
console.log(`recuperacion.html: ${html.length} -> ${gz.length} B`);
