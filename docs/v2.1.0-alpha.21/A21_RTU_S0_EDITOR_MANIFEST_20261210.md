# A21 · S0 sensores Modbus RTU: el editor con los módulos genéricos

Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/modbus-rtu-sensores` (platform y editor), creada desde
`v2.1.0-alpha.21/JWPLC-Sim/feature/integracion-tcp-hmi` (platform `78127cc6`, editor `178afb973`).
Plan: [A21_MODBUS_RTU_SENSORES_PLAN_20261210.md](A21_MODBUS_RTU_SENSORES_PLAN_20261210.md).

```text
A21_RTU_S0_EDITOR_MANIFEST=PASS          # lógica del editor + UI vista por el usuario con el VPP firmado
A21_RTU_S0_LOGICA_EDITOR=PASS            # asignación, validación, bytes y vpp_config.h con las funciones reales
A21_RTU_S0_HAL_ACTUAL_IGNORA=PASS        # [visto] el HAL de hoy descarta los slots genéricos sin romper nada
A21_RTU_S0_8N2=PASS                      # [visto] pantalla del bus + HAL + librerías
A21_RTU_S0_UI_EDITOR=PASS                # [ejecutado] por el usuario el 10/12: lista, pantallas, Cantidad -> canales, 8N2
```

## 1. Qué se agregó al VPP

| Archivo | Cambio |
|---|---|
| `vpp/manifest.json` | 4 módulos después de `jwplc-basic-remote-io`: `modbus-rtu-leer-registros`, `modbus-rtu-escribir-registros`, `modbus-rtu-leer-bits`, `modbus-rtu-escribir-bobinas`. Cada uno con `configScreen`, `exclusiveSerialPort: "Serial2"` y `addressMapping` por `channelsByFormat` según «Cantidad» (1, 2, 4 u 8 canales + `COM_OK`). |
| `vpp/screens/modbus-rtu-*.json` | Pantalla de 8 bytes por módulo (tabla abajo). |
| `vpp/screens/serial.json` | Opción `8N2` en «Formato serie» y textos de ayuda que nombran también a los equipos Modbus RTU. |
| `vpp/hal/jwplcbasic.cpp` | `jwplcBackplaneSerialConfig` acepta `"8N2"` → `SERIAL_8N2`; mensaje del `static_assert` actualizado. |
| `tools/alpha21/rtu_sensores/s0-editor-harness.ts` | Arnés de esta prueba (uso en la cabecera) y su salida `s0-editor-harness.out.txt`. |

Canales por módulo:

| Módulo | Datos | Estado |
|---|---|---|
| Leer registros (FC03/FC04) | `REG0..REGn` `%IW` INT | `COM_OK` `%IX` BOOL |
| Escribir registros (FC16/FC06) | `REG0..REGn` `%QW` INT | `COM_OK` `%IX` BOOL |
| Leer bits (FC02/FC01) | `BIT0..BITn` `%IX` BOOL | `COM_OK` `%IX` BOOL |
| Escribir bobinas (FC15/FC05) | `BIT0..BITn` `%QX` BOOL | `COM_OK` `%IX` BOOL |

Bytes de configuración (los mismos 8 en los 4 módulos; el HAL los recibe en `VPP_MODULE_CONFIG_ENTRIES_<i>_BYTES`):

| Byte | Campo | Valores |
|---|---|---|
| 0 | `deviceId` (Slave ID del equipo) | 1–247, defecto 1 |
| 1 | `function` | 3/4, 16/6, 2/1, 15/5 según el módulo |
| 2–3 | `startAddress` (big endian) | 0–65535 |
| 4 | `count` | 1, 2, 4, 8 |
| 5–6 | `periodMs` (big endian) | 50–60000, defecto 1000 |
| 7 | lectura: `onLoss` (0 mantener, 1 poner en 0); escritura: `writeMode` (0 al cambiar + período, 1 cada período) | defecto 0 |

## 2. Prueba de la lógica del editor `[ejecutado]`

El arnés carga el `manifest.json` y las pantallas reales y llama, sin copias, a las funciones que usa la compilación:
`allocateModuleSlots`, `validateModuleConfigValues`, `validateExclusiveSerialPorts`, `buildModuleConfigEntries` y
`generateVppConfigContent` (con `module-config` inyectado como en `compiler-module.ts`). Salida completa en
`tools/alpha21/rtu_sensores/s0-editor-harness.out.txt`.

| Caso | Resultado |
|---|---|
| A. Controlador + los 4 módulos + un segundo «Leer registros» de 8 | `%IW0..11`, `%QW0..1`, `%QX1.0` y los `COM_OK`/bits en `%IX1.0..2.4`, sin solapes con `I0_x`/`Q0_x` del controlador. Bytes como la tabla de §1 (ej. slot 6: `05 04 12 34 08 EA 60 01`). `vpp_config.h` trae `VPP_MODULE_CONFIG_ENTRIES_*` y `VPP_MODULE_CONFIGURATION_SLOTS` con el id de cada slot. |
| B. Sin tocar la configuración | Los bytes llevan los valores por defecto (`01 03 00 00 01 03 E8 00`; bobinas con función 15), aunque no se emiten macros `SLOTSCONFIG_*`. El HAL debe leer los **bytes**, no esas macros. |
| C. Slave ID 248, dirección 70000, período 10 ms | Tres errores; la compilación se detendría. |
| D. Dos módulos con el mismo Slave ID (leer y escribir del mismo equipo) | Aceptado, a propósito: `deviceId` no lleva `uniqueAcrossSlots`. |
| E. Servidor RTU del proyecto en Serial2 con un módulo genérico | Error de `validateExclusiveSerialPorts`, igual que con el Remote I/O. |

Además `[visto]`:

- Los buffers `MAX_ANALOG_INPUT`/`MAX_ANALOG_OUTPUT` salen del registro de direcciones, donde los slots VPP cuentan
  como productores (`compute-io-image.ts`): los `%IW`/`%QW` nuevos se dimensionan solos.
- `maxSlots` (8) sale del manifest y de `screens/backplane.json`; el editor no tiene otro tope. El HAL tiene
  `JWPLC_REMOTE_MAX_SLOTS = 7` para el Remote I/O. Subir a 16 (D2) es cambiar esos tres números y revisar RAM en S1.

**Cambios de código en el editor: ninguno.**

## 3. El HAL de hoy con los módulos nuevos `[visto]`

- `jwplcLoadRemoteSlots()` toma cada entrada de bytes como si fuera un Remote I/O, pero `jwplcBuildRemoteMappingForSlot()`
  exige 8 canales `I0_x` y 8 `Q0_x` en ese slot. Los genéricos (`REG*`, `BIT*`, `COM_OK`) dan `false` y el slot se
  descarta. Si no queda ningún Remote I/O, Serial2 no se abre. Un proyecto con estos módulos compila y corre sin
  leer nada, hasta S1.
- Un slot genérico descartado no marca su Slave ID como usado, así que no le quita el lugar a un Remote I/O.
- `hardwareSerialConfig()` (configuración RTU editada en la placa, NVS `jwcfg`) solo se llama cuando el **servidor**
  RTU del proyecto está en Serial2 (`Baremetal.ino`, `MBSERIAL_IFACE_IS_SERIAL2`). Con módulos en el Backplane eso ya
  está prohibido (editor + `#error` del HAL), así que el maestro siempre usa la pantalla «Bus serie» del VPP. No hay
  choque; falta solo que la pantalla de sistema muestre «RS-485: maestro del Backplane» (S3/S5).

## 4. Hallazgos que pasan a S1–S3

1. **El HAL debe elegir el tipo por el id del módulo** (`VPP_MODULE_CONFIGURATION_SLOTS`), no por la forma de los
   canales: el byte 0 de un genérico también parece un Slave ID de Remote I/O.
2. **Slave ID repetido entre Remote I/O y genérico.** El editor no lo detecta: `uniqueAcrossSlots` compara por id de
   campo (`slaveId` frente a `deviceId`). Propuesta (D9): el HAL desactiva el bloque genérico, deja `COM_OK` en 0 y lo
   informa; en el editor se agregaría solo si el jefe lo pide, con su test.
3. Los `COM_OK` quedan intercalados con los bits de los otros módulos en `%IX` (se asignan por orden de slot). Es
   correcto, pero la guía (S4) debe decir que se usen los alias y no direcciones fijas.

## 5. Lo que falta para cerrar S0

- Ver los 4 módulos en el editor real (lista del Backplane, pantalla con «Cantidad» que cambia los canales, mapa de
  E/S) y compilar un proyecto con ellos. El editor vuelve a verificar la firma del VPP al arrancar y al compilar,
  así que hace falta **firmarlo con `jwcontrol-2026-private.pem`: se pide permiso antes**. Alternativa sin clave:
  dejarlo para S4 y seguir con S1 usando el arnés y una compilación con `arduino-cli` del sketch generado.

## 6. Cierre (10/12/2026)

`[ejecutado]` por el usuario con el VPP firmado (`out/jwplc-basic-openplc-a21-rtu-sensores.jwcontrol-signed.vpp`, 16
archivos, clave `jwcontrol-2026` con su permiso): los 4 módulos aparecen en el Backplane, cada pantalla muestra sus
campos, «Cantidad» cambia los canales del mapa de E/S (`REG0..REG3` en `%IW0..3` + `COM_OK` en `%IX1.0`) y «Bus
serie» ofrece 8N2.
