// A21 S0 (sensores Modbus RTU): ejecuta las funciones reales del editor sobre el manifest del VPP.
// Uso, desde la carpeta de openplc-editor (rama v2.1.0-alpha.21/JWPLC-Sim/feature/modbus-rtu-sensores):
//   TS_NODE_PROJECT=tsconfig.json TS_NODE_TRANSPILE_ONLY=1 TS_NODE_COMPILER_OPTIONS='{"module":"commonjs"}' \
//     npx ts-node -r tsconfig-paths/register <platform>/tools/alpha21/rtu_sensores/s0-editor-harness.ts \
//     <platform>/openplc-editor-installers/v4.2.7/vpp
// Resultado esperado: jwplc-dev-mcp (privado) knowledge/projects/platform-jwplc/banco/alpha.21/modbus-rtu-rs485/A21_RTU_S0_EDITOR_MANIFEST_20261210.md
import { readFileSync } from 'fs'
import { join } from 'path'

import { buildAddressPool } from '@root/middleware/shared/utils/iec-address'
import { RUNTIME_V4_CAPABILITIES } from '@root/middleware/shared/utils/target-capabilities'
import { allocateModuleSlots } from '@root/frontend/utils/vpp/allocate-module-slots'
import {
  buildModuleConfigEntries,
  validateExclusiveSerialPorts,
  validateModuleConfigValues,
} from '@root/backend/shared/utils/vpp/generate-vendor-plugin-config'
import { generateVppConfigContent } from '@root/backend/shared/compile/steps/generate-vpp-config'

const VPP = process.argv[2]
const manifest = JSON.parse(readFileSync(join(VPP, 'manifest.json'), 'utf-8'))

type Mod = { id: string; name: string; configScreen?: string; addressMapping?: unknown; exclusiveSerialPort?: string }
const devices: Array<{ moduleSystem?: { modules?: Mod[] } }> = manifest.devices ?? []
const rawModules: Mod[] = devices.flatMap((d) => d.moduleSystem?.modules ?? [])
const modules = rawModules.map((m) => ({
  ...m,
  configScreenDefinition: m.configScreen ? JSON.parse(readFileSync(join(VPP, m.configScreen), 'utf-8')) : undefined,
}))

function run(label: string, slots: Array<string | null>, slotsConfig: Record<string, Record<string, string | number>>, rtu?: string) {
  console.log(`\n===== ${label} =====`)
  const vendorScreenData: Record<string, unknown> = { 'module-configuration': { slots, slotsConfig } }
  const pool = buildAddressPool({}, RUNTIME_V4_CAPABILITIES)
  const { entries } = allocateModuleSlots({ slots, slotsConfig, modules, pool, previous: [] })
  for (const e of entries) console.log(`  slot ${e.slot} ${e.moduleId.padEnd(30)} ${e.channelName.padEnd(7)} ${e.dataType.padEnd(5)} ${e.iecAddress}`)
  const seen = new Map<string, string>()
  for (const e of entries) {
    const k = e.iecAddress
    if (seen.has(k)) console.log(`  !! SOLAPE ${k}: ${seen.get(k)} y slot ${e.slot} ${e.channelName}`)
    seen.set(k, `slot ${e.slot} ${e.channelName}`)
  }
  // Tipos de módulos: cast mínimo al tipo que exige la función real.
  const typed = modules as Parameters<typeof buildModuleConfigEntries>[1]
  const errors = [
    ...validateModuleConfigValues(vendorScreenData as Parameters<typeof buildModuleConfigEntries>[0], typed),
    ...validateExclusiveSerialPorts(vendorScreenData as Parameters<typeof buildModuleConfigEntries>[0], typed, rtu),
  ]
  console.log(`  errores: ${errors.length ? '\n    ' + errors.join('\n    ') : 'ninguno'}`)
  if (errors.length) return
  const cfg = buildModuleConfigEntries(vendorScreenData as Parameters<typeof buildModuleConfigEntries>[0], typed)
  for (const c of cfg) console.log(`  bytes slot ${c.slot}: [${c.bytes.map((b) => '0x' + b.toString(16).padStart(2, '0')).join(', ')}]`)
  const header = generateVppConfigContent({ vendorScreenData: { ...vendorScreenData, 'module-config': { entries: cfg } } })
  console.log(header.split('\n').filter((l) => l.startsWith('#define')).map((l) => '  ' + l).join('\n'))
}

const CTRL = rawModules.find((m) => m.id.includes('controller'))?.id ?? null
console.log('módulos en manifest:', rawModules.map((m) => m.id).join(', '))

run(
  'A: los cuatro módulos, valores típicos',
  [CTRL, 'modbus-rtu-leer-registros', 'modbus-rtu-escribir-registros', 'modbus-rtu-leer-bits', 'modbus-rtu-escribir-bobinas', 'modbus-rtu-leer-registros'],
  {
    '2': { deviceId: 1, function: '3', startAddress: 0, count: '4', periodMs: 1000, onLoss: '0' },
    '3': { deviceId: 2, function: '16', startAddress: 300, count: '2', periodMs: 500, writeMode: '0' },
    '4': { deviceId: 3, function: '2', startAddress: 10, count: '8', periodMs: 200, onLoss: '1' },
    '5': { deviceId: 4, function: '5', startAddress: 0, count: '1', periodMs: 100, writeMode: '1' },
    '6': { deviceId: 5, function: '4', startAddress: 0x1234, count: '8', periodMs: 60000, onLoss: '1' },
  },
)
run('B: valores por defecto (slotsConfig vacío)', [CTRL, 'modbus-rtu-leer-registros', 'modbus-rtu-escribir-bobinas'], {})
run(
  'C: fuera de rango',
  [CTRL, 'modbus-rtu-leer-registros'],
  { '2': { deviceId: 248, function: '3', startAddress: 70000, count: '1', periodMs: 10, onLoss: '0' } },
)
run(
  'D: mismo equipo en dos módulos (deviceId repetido)',
  [CTRL, 'modbus-rtu-leer-registros', 'modbus-rtu-escribir-registros'],
  { '2': { deviceId: 7, count: '2' }, '3': { deviceId: 7, count: '1' } },
)
run('E: servidor RTU del proyecto en Serial2', [CTRL, 'modbus-rtu-leer-bits'], { '2': { deviceId: 9 } }, 'Serial2')
