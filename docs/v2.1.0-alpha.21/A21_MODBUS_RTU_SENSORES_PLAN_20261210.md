# A21 · Sensores Modbus RTU desde OpenPLC: plan

Fecha: 10/12/2026 · Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/modbus-rtu-sensores` (platform y editor), creada desde
`v2.1.0-alpha.21/JWPLC-Sim/feature/integracion-tcp-hmi` (`78127cc6` platform, `178afb973` editor). No sale de
`…/main` porque esa rama todavía no tiene el HAL de A21 (configuración RTU de la placa, Serial2, pantalla de sistema)
y el editor no tiene `…/main` de alpha.21. Cuando `integracion-tcp-hmi` entre a `…/main`, se trae `…/main` a esta
rama con un merge.

```text
A21_RTU_SENSORES_PLAN=IN_PROGRESS      # este documento, esperando las decisiones de §8
A21_RTU_S0_EDITOR_MANIFEST=PASS       # sin cambios de código en el editor; UI vista por el usuario. Ver A21_RTU_S0_EDITOR_MANIFEST_20261210.md
A21_RTU_S1_LEER_REGISTROS=PASS_PHYSICAL # FC03 cada 500 ms y FC04 cada 1 s contra JW Modbus Tool (COM7, 9600 8N2), §9
A21_RTU_S2_ESCRIBIR_Y_BITS=PASS_PHYSICAL # FC16, FC02 y FC15 contra JW Modbus Tool junto a los bloques de S1 (11/12), §9
A21_RTU_S3_BUS_MIXTO_Y_FALLAS=IN_PROGRESS # T1-T5 PASS_PHYSICAL (11/12); faltan T6 (CRC) y medir el período corregido (T7), §9
A21_RTU_S4_EJEMPLO_Y_GUIA=PENDING      # proyecto de ejemplo, guía y VPP firmado
```

## 1. Objetivo

Que un programa de OpenPLC en el JWPLC Basic **lea y escriba equipos Modbus RTU cualquiera** (sensores de temperatura,
humedad, presión, medidores de energía, variadores) por el RS-485 (Serial2), configurándolos en el editor sin escribir
código, y que el programa los use como variables `%IW`/`%QW`/`%IX`/`%QX`.

Fuera de alcance de la v1: Modbus TCP maestro (lo trae upstream en 4.5.0, RTOP-410), bloques de función Modbus,
escalado en el VPP y el puerto USB como maestro.

## 2. Punto de partida

| Hecho | Fuente |
|---|---|
| OpenPLC no trae bloques de función Modbus. | `[visto]` librerías del editor |
| «Remote devices» de upstream genera `conf/modbus_master.json`, que solo usa OpenPLC Runtime v4 (Linux). El firmware Baremetal del JWPLC solo trae Modbus esclavo. | `[visto]` `openplc-editor/src/backend/shared/utils/modbus/generate-modbus-master-config.ts` |
| En el JWPLC «Remote devices» no aparece: el VPP declara `"modbusTcpRemote": false`. | `[visto]` `openplc-editor-installers/v4.2.7/vpp/manifest.json` |
| El Backplane del VPP (Alpha12) ya es un maestro RTU asíncrono en Serial2, con `JWPLC_ModbusRTU`, en round-robin por slot, timeout de 250 ms, fuera de línea tras fallos y fail-safe. Solo sabe atender el módulo «JWPLC Basic Remote I/O» (8 DI + 8 DO, mapa fijo). | `[visto]` `vpp/hal/jwplcbasic.cpp` (`jwplcLoadRemoteSlots`, `jwplcServiceRemoteRtu`, `hardwareInit`) |
| `JWPLC_ModbusRTU` ya hace de maestro completo: FC01–FC06, FC15, FC16, síncrono o asíncrono (`masterDone`, `masterSucceeded`). | `[visto]` `JWPLC/2.1.0/libraries/JWPLC_ModbusRTU/src/JWPLC_ModbusRTU.h` |
| Los módulos del Backplane se declaran solo en el manifest del VPP: imagen, canales (`addressMapping`) y pantalla de configuración con campos codificados en bytes (`encoding`: `byteOffset`, `size` 1 o 2). | `[visto]` `vpp/manifest.json`, `vpp/screens/jwplc-basic-remote-io.json`, `openplc-editor/src/backend/shared/utils/vpp/byte-encoder.ts` |
| El editor ya admite canales `%IW`/`%QW`/`%ID`/`%QD` en módulos y elegir el juego de canales con un campo (`formatFieldId` + `channelsByFormat`, como las tarjetas V/mA de SLM). | `[visto]` `openplc-editor/src/frontend/utils/vpp/resolve-module-channels.ts` |
| El editor dimensiona `MAX_ANALOG_INPUT`, `MAX_REAL_INPUT`, etc. según los canales que el proyecto declara. | `[visto]` `openplc.h` y `defines.h` de un build |
| `vpp_config.h` trae, por slot, el id del módulo (`VPP_MODULE_CONFIGURATION_SLOTS`), los bytes de su configuración (`VPP_MODULE_CONFIG_ENTRIES_<i>_BYTES`) y los valores con nombre (`VPP_MODULE_CONFIGURATION_SLOTSCONFIG_<slot>_<CAMPO>`). | `[visto]` `PruebasBlackplane/build/…/vpp_config.h` |
| El número de slots sale del manifest (`maxSlots: 8`, contando el controlador). | `[visto]` `module-slots-layout.tsx:249` |

## 3. Opciones y recomendación

| Opción | Qué es | A favor | En contra |
|---|---|---|---|
| **1. Módulo «Modbus RTU» genérico en el Backplane del VPP (recomendada)** | Módulos nuevos en el manifest; el HAL los atiende con el mismo maestro del Remote I/O. | Se configura igual que el Remote I/O; casi sin cambios en el editor; no toca upstream; reutiliza el maestro probado en Alpha12. | Un bloque de registros por slot; límite de slots del Backplane. |
| 2. Habilitar «Remote devices» de upstream | `modbusTcpRemote: true` y convertir `modbus_master.json` en tablas C++ para el HAL. | Usa la pantalla de upstream. | Toca el pipeline de compilación del editor y nos aleja de upstream justo antes de 4.5.0, que trae su propio maestro. |
| 3. Bloques de función propios | `MB_READ`/`MB_WRITE` con `Execute/Done/Error`. | Lo más flexible. | Librería del editor + enlace con C++ + documentación: lo más largo. |

**Se recomienda la opción 1.** Si upstream 4.5.0 trae «Remote devices» para Baremetal, se evalúa migrar la pantalla
manteniendo el mismo motor del HAL (§8, D7).

## 4. Diseño

### 4.1 Lo que ve el usuario

En **Device › Backplane** aparecen módulos nuevos junto al «JWPLC Basic Remote I/O». **Cada slot es un bloque de
lectura o escritura de un equipo**. Un sensor con dos zonas de registros usa dos slots con el mismo Slave ID.

| Módulo | Funciones | Canales que crea |
|---|---|---|
| Modbus RTU · Leer registros | FC03 (holding) o FC04 (input) | 1, 2, 4 u 8 × `%IW` (`UINT`) + 1 × `%IX` «comunicación OK» |
| Modbus RTU · Escribir registros | FC06 (uno) o FC16 (varios) | 1, 2, 4 u 8 × `%QW` (`UINT`) + 1 × `%IX` «comunicación OK» |
| Modbus RTU · Leer bits | FC01 (coils) o FC02 (discrete inputs) | 1, 2, 4 u 8 × `%IX` + 1 × `%IX` «comunicación OK» |
| Modbus RTU · Escribir bobinas | FC05 (una) o FC15 (varias) | 1, 2, 4 u 8 × `%QX` + 1 × `%IX` «comunicación OK» |

Campos de la pantalla de cada slot (configuración codificada en bytes para el HAL):

| Campo | Tipo | Bytes | Notas |
|---|---|---|---|
| Slave ID | número 1–247 | 1 | Puede repetirse entre bloques genéricos; no puede coincidir con un Remote I/O. |
| Función | lista | 1 | Según el módulo (p. ej. 3 o 4). |
| Dirección inicial | número 0–65535 | 2 | Dirección del protocolo (base 0). La guía explica la diferencia con «40001». |
| Cantidad | lista 1/2/4/8 | 1 | Elige el juego de canales (`channelsByFormat`). |
| Período (ms) | número 50–60000 | 2 | Cada cuánto se lee; en escritura, el refresco aunque no cambie. |
| Al perder comunicación | lista | 1 | Mantener el último valor (por defecto) o poner 0. |
| Escribir | lista | 1 | Solo en escritura: «al cambiar + período» (por defecto) o «siempre en cada período». |

La velocidad y el formato son los del bus (sección «RS-485 (Serial2) · Backplane» que ya existe): **todos los equipos
del bus deben tener la misma velocidad y el mismo formato**. Se agrega 8N2 (frecuente en equipos sin paridad) si el
UART y `JWPLC_ModbusRTU` lo aceptan (S0).

### 4.2 Firmware (HAL del VPP)

1. `jwplcLoadRemoteSlots()` pasa a mirar el id del módulo de cada slot (`VPP_MODULE_CONFIGURATION_SLOTS`): el Remote
   I/O sigue igual y los módulos `modbus-rtu-*` arman una tabla de bloques genéricos (función, Slave ID, dirección,
   cantidad, período, punteros a `int_input`/`int_output`/`bool_input`/`bool_output` resueltos desde las direcciones
   IEC del mapa de E/S, como ya se hace con `%IX`/`%QX`).
2. Un solo planificador para el bus: en cada servicio, si el maestro está libre, se elige el siguiente bloque «vencido»
   (período cumplido) en round-robin, mezclando Remote I/O y genéricos. Una transacción a la vez (motor `ASYNC`): el
   scan nunca espera al bus.
3. Coherencia con el scan: las lecturas se guardan en un buffer y se copian a `%IW`/`%IX` en `updateInputBuffers()`;
   las escrituras toman una foto de `%QW`/`%QX` en `updateOutputBuffers()` (igual que el Remote I/O con FC15).
4. Fallas: mismo criterio del Remote I/O (fallos seguidos → fuera de línea → sondeo espaciado), bit «comunicación
   OK» por bloque y contador de errores para la pantalla de sistema. Los bloques fuera de línea no frenan a los demás.
5. Validación al compilar (`static_assert`/`#error`): función válida para el módulo, cantidad ≤ 8 y dirección +
   cantidad ≤ 65536. Un Slave ID genérico igual al de un Remote I/O desactiva el bloque y lo informa.
6. Serial2 queda como maestro siempre que haya un módulo en el Backplane. La configuración RTU editada en la placa
   (ESC+OK › RTU, NVS `jwcfg`) no se aplica a Serial2 en ese caso, y la pantalla de sistema lo muestra («RS-485:
   maestro del Backplane»). `[visto]` en S0: `hardwareSerialConfig()` solo actúa si el servidor RTU del proyecto está en
   Serial2, cosa que ya se prohíbe con módulos en el Backplane; no hay choque.

### 4.3 Editor

- Objetivo: **cero cambios de código**; todo en el manifest y las pantallas del VPP. S0 lo comprueba: módulos de
  distinto tipo en el Backplane, `channelsByFormat` según «Cantidad», listas con `encoding`, canales `%IW`/`%QW` y
  dimensionado de los buffers.
- Si algo falta (por ejemplo `uniqueAcrossSlots` entre tipos de módulo distintos), se agrega en el editor en esta misma
  rama, con su test.

### 4.4 Tiempo de bus (orientativo)

Una lectura FC03 de 8 registros son ~8 bytes de pedido y ~21 de respuesta. A 9600 baudios (~1,04 ms por byte) son
~30 ms más los silencios; a 115200, ~3 ms. Con 7 bloques a 9600 cada ciclo completo ronda 250 ms: los períodos más
cortos que eso no se cumplen. La guía lo explica y la pantalla de sistema muestra el ciclo real (S3).

## 5. Fases y criterios de aceptación

| Fase | Qué | Pasa si |
|---|---|---|
| S0 | Manifest y pantallas de los 4 módulos; compilar un proyecto con ellos; revisar `vpp_config.h`. Verificar 8N2. | El editor muestra los módulos, asigna `%IW`/`%QW`/`%IX`/`%QX` sin solapes y genera los bytes esperados; sin cambios de código o con la lista exacta de lo que falta. |
| S1 | HAL: planificador genérico + «Leer registros» (FC03/FC04) + bit de estado. | Con un esclavo de prueba, `%IW` sigue a los registros, el bit OK cae al desconectar y vuelve al reconectar; el scan no cambia de duración. |
| S2 | «Escribir registros» (FC06/FC16), «Leer bits» (FC01/FC02), «Escribir bobinas» (FC05/FC15). | El esclavo recibe lo que el programa pone en `%QW`/`%QX`; solo se escribe al cambiar + el refresco. |
| S3 | Bus mixto: Remote I/O + genéricos; corte de cable, esclavo apagado, CRC, Slave ID inexistente; medición de ciclo. | El Remote I/O mantiene su fail-safe; ningún bloque caído frena a los demás; ciclo medido documentado. |
| S4 | Proyecto de ejemplo en OpenPLC (sensor de temperatura/humedad), guía de usuario, VPP firmado. | Un usuario configura un sensor siguiendo la guía, sin ayuda. |
| S5 (opcional) | Página «Modbus» en la pantalla de sistema (ESC+OK): estado y errores por bloque. | Se ve qué equipo no responde sin conectar la PC. |

## 6. Banco de pruebas

- Maestro: el JWPLC Basic de COM3 con un proyecto de OpenPLC.
- Esclavos: (a) **JW Modbus Tool**, simulador de esclavo, con un adaptador USB-RS485 (repo `JW-Modbus-Tool`); (b) un
  segundo JWPLC Basic como Remote I/O; (c) un sensor real si hay uno disponible (D8).
- Casos: lectura FC03/FC04 de 1/2/4/8 registros, escritura FC06/FC16, bits, Slave ID inexistente, cable cortado y
  reconectado, dos bloques del mismo equipo, bus mixto con Remote I/O, velocidades 9600 y 115200, y formatos 8N1, 8E1
  y 8N2.

## 7. Archivos que se tocan

| Repo | Archivo | Cambio |
|---|---|---|
| platform | `openplc-editor-installers/v4.2.7/vpp/manifest.json` | 4 módulos nuevos; quizás `maxSlots` (D2). |
| platform | `openplc-editor-installers/v4.2.7/vpp/screens/modbus-rtu-*.json` | Pantallas de configuración con `encoding`. |
| platform | `openplc-editor-installers/v4.2.7/vpp/screens/serial.json` | 8N2 (y quizás 4800) en el bus. |
| platform | `openplc-editor-installers/v4.2.7/vpp/hal/jwplcbasic.cpp` | Tabla de bloques, planificador común, buffers, estado. |
| platform | `JWPLC/2.1.0/libraries/JWPLC_SysScreen` | (S5) página «Modbus». |
| platform | `tools/alpha21/rtu_sensores/` | Banco: proyecto de prueba, script de medición. |
| editor | ninguno en principio | Solo si S0 encuentra un hueco. Al cambiar el VPP, actualizar `PLATFORM_VPP_SHA`. |

El VPP se vuelve a firmar con `jwcontrol-2026-private.pem` en S4; **se pide permiso antes de usar la clave**.

## 8. Decisiones pendientes

| # | Pregunta | Propuesta |
|---|---|---|
| D1 | ¿Un slot = un bloque de registros (propuesto) o un slot = un equipo con varios bloques? | Un bloque por slot: cabe en el modelo del editor sin cambios. |
| D2 | ¿Alcanzan 8 slots (controlador + 7)? | Subir `maxSlots` a 16 si S0 muestra que el editor y el HAL lo aguantan. S0: el editor no tiene otro tope; son `maxSlots` en manifest y `backplane.json` y `JWPLC_REMOTE_MAX_SLOTS` en el HAL. |
| D3 | ¿Valores de 32 bits (REAL/DINT con orden de palabras) en la v1? | En la v2 (`%ID`, `channelsByFormat`); en la v1 se combinan dos `%IW` en el programa. |
| D4 | Al perder comunicación: ¿mantener el último valor o 0? | Elegible por bloque; por defecto mantener + bit «comunicación OK» en 0. |
| D5 | ¿Escalado (ganancia/offset) en el VPP? | No en la v1: se hace en el programa. |
| D6 | ¿Agregar 8N2 y 4800 baudios al bus? | 8N2 sí; 4800 solo si algún equipo lo pide. |
| D7 | Upstream 4.5.0 («Remote devices», RTOP-410) | Al publicarse, comparar y decidir si la pantalla migra; el motor del HAL se conserva. |
| D8 | ¿Qué sensores reales se usan para validar? | Uno de temperatura/humedad RS-485 (FC04, 9600 8N1) y un medidor si hay. |
| D9 | Slave ID de un equipo genérico igual al de un Remote I/O (el editor no lo detecta: compara por id de campo) | El HAL desactiva el bloque genérico, `COM_OK` en 0 y lo informa; cambio en el editor solo si se pide. |
| D10 | ¿Cuánto tarda en declararse caído un equipo? | **Decidido (usuario, 11/12):** se deja en 3 fallos seguidos con timeout de 250 ms; peor caso ~3–4 s con el bus cortado (§9, T4). |

## 9. Avance S1–S2 (10/12/2026)

**S1 `[ejecutado]` en la placa del usuario (COM3) con el VPP firmado `out/jwplc-basic-openplc-a21-rtu-s1.jwcontrol-signed.vpp`**
y Test435 (programa ST `sensores` junto al `main` en Ladder):

- Esclavo: JW Modbus Tool 0.2.0, simulador en COM7 (adaptador wch.cn), 9600 8N2, eco automático, Slave 1 Genérico.
- Slot 2 FC03 HR 0–3 cada 500 ms: `01 03 00 00 00 04 44 09` → `01 03 08 00 0B 00 16 00 21 00 2C 37 03` (11, 22, 33,
  44). Slot 3 FC04 IR 10–11 cada 1000 ms → 100 y 200. Tiempos medidos en el tráfico del simulador: 500/1000 ms.
- Con IR 100–101 (fuera de las 64 posiciones del simulador) cada FC04 dio excepción: 172 respondidas / 86 excepciones
  (2:1, lo esperado) y el indicador BUS de la pantalla alternaba verde/rojo («EXC»). Corregida la dirección, BUS verde.
- `[no verificado]` aún: caída de `COM_OK` al desconectar y tiempo de scan; pasan a S3.

Hallazgo para S3/S5: el indicador BUS muestra el resultado de la **última** transacción
(`JWPLC_Display.cpp`, `computeAutomaticBusDiagnosticCode`), así que un solo bloque con error lo hace alternar.
Propuesta: estado agregado (rojo fijo con el código si algún bloque o Remote I/O está fuera de línea).

**S2 `[ejecutado]` solo compilación:** el HAL atiende los 4 módulos. Escritura con foto de `%QW`/`%QX` al empezar el
ciclo; «al cambiar» solo con el equipo en línea y una escritura confirmada; FC06/FC05 recorren los puntos en
pedidos seguidos; un fallo corta el ciclo. Compilado con 6 bloques (FC03, FC16, FC06, FC02, FC15, FC05) + Remote I/O
(573 793 B, 269 KB de RAM libre) y con la configuración de S1 sin `%QW`.

**S2 `[ejecutado]` en la placa (11/12/2026), mismo banco de S1 y el VPP `…-a21-rtu-s2.jwcontrol-signed.vpp`.** Test435
con 5 bloques en el bus, todos al Slave 1: slot 2 FC03 HR 0–3 (500 ms), slot 3 FC04 IR 10–11 (1 s), slot 4 FC16 HR
20–21, slot 5 FC02 DI 0–3, slot 6 FC15 coils 0–3 (los tres con 1 s, escritura «al cambiar + refresco»). Programa
`prueba_s2` (`instance2`): HR20 = contador por segundo, HR21 = contador × 10, coil0 = DI0, coil1 parpadeo,
coil2 = DI1 AND DI2, coil3 = `wr_ok`, Q0_5 = `wr_ok AND di_ok AND co_ok`.

- FC16 `01 10 00 14 00 02 04 02 BC 1B 58 …` (700 y 7000) → `01 10 00 14 00 02 01 CC`; el valor sube 1 por segundo y
  cada valor sale dos veces (al cambiar y en el refresco).
- FC02 con DI en 0: `01 02 01 00`; con DI0–DI2 en ON: `01 02 01 07`.
- FC15 antes: `01 0F 00 00 00 04 01 0A` / `08` (coil3 fija, coil1 parpadea); con DI0–DI2 en ON: coils 0, 2 y 3 en ON
  y coil 1 parpadeando (visto en la memoria del simulador).
- Todas las tramas «Respondida», sin excepciones. Q0_3, Q0_4 y Q0_5 encendidas: los 5 bloques en línea a la vez.
- Al arrancar el simulador con el PLC ya corriendo, las escrituras empezaron solas al volver el esclavo (adelanto de S3).
- Nota de banco: el slot agregado a mano solo en `vendorScreenData` no aparece; el editor carga
  `vendorScreenDataByBoard[deviceBoard]` primero (`migrateVendorScreenData`). Hay que editar las dos copias o usar la UI.

**S3 `[ejecutado]` solo compilación (11/12/2026).** Cambios:

- Indicador BUS agregado: `JWPLC_Display` consulta el gancho débil `jwplcBusAggregateError()` y, si existe, lo usa en
  lugar del error de la última transacción. El HAL lo define: con algún Remote I/O o bloque genérico fuera de línea,
  rojo fijo con el error de ese equipo (`TMO`, `CRC`, `EXC`…); con todos en línea, verde aunque falle una transacción
  suelta. Sin el gancho (sketch de Arduino) todo sigue como antes.
- Pantalla de sistema, «Estado» › «Bus»: `5/5 OK 30% 120ms` o `4/5 S4 30% 380ms` (en línea/total, primer slot caído,
  carga del bus en ventanas de 2 s, ronda = suma del último ciclo de cada equipo). Un período menor que la ronda no se
  cumple. API nueva `JWPLC_SysScreen.noteBus(...)`, que llama el HAL cada 500 ms.
- HAL: último error y duración del ciclo por slot Remote I/O y por bloque genérico (en FC06/FC05 se suman las
  transacciones del ciclo, sin contar el Remote I/O intercalado).
- `JWPLC_Display` y `JWPLC_SysScreen` están en modo fuente; el `.a` de `JWPLC_Display` se regenera al cierre (regla 4).
- Test435 con el HAL nuevo: 576 813 B, 262 KB de RAM libre; `jwplcBusAggregateError` enlazado como símbolo fuerte.

Banco S3 (por ejecutar). Remote I/O = un segundo JWPLC Basic con su firmware de Remote I/O o, si no hay, un dispositivo
virtual más en el JW Modbus Tool (ID 2: responde FC15/FC01/FC02/FC06 igual), en un slot del Backplane:

| # | Caso | Pasa si |
|---|---|---|
| T1 | Bus mixto: Remote I/O + los 5 bloques | Todo en línea; BUS verde; «Bus» `6/6 OK`; los períodos se cumplen en el tráfico |
| T2 | Slave ID inexistente (un bloque con ID 9) | Su `COM_OK` cae en ~3 s; BUS rojo fijo `TMO`; los demás siguen con su período; el Remote I/O recibe FC15 cada < 1 s |
| T3 | Esclavo apagado (borrar el ID 2 del simulador) | Las `%IX` del Remote I/O pasan a 0; los genéricos siguen; al volver, se recupera solo |
| T4 | Cable cortado y reconectado | Todos los `COM_OK` en 0, BUS rojo `TMO`; al reconectar vuelven todos y las escrituras se reanudan |
| T5 | Excepción permanente (dirección fuera del simulador) | BUS rojo fijo `EXC` (en S1 alternaba verde/rojo) |
| T6 | CRC (inyección de fallas del simulador) | Fallos sueltos no sacan de línea; fallos seguidos dan `CRC` |
| T7 | Ciclo | «Bus» muestra carga y ronda a 9600; se anotan y se comparan con los tiempos del tráfico |

Resultados S3 `[ejecutado]` (11/12/2026, VPP `…-a21-rtu-s3.jwcontrol-signed.vpp`, Remote I/O = dispositivo virtual
ID 2 del JW Modbus Tool en el slot 7, alias `rio_i0`/`rio_q0`; en `prueba_s2`: `rio_q0 := rio_i0`, Q0_6 := `rio_i0`):

- T1 PASS: Remote I/O FC0F → FC01 → FC02 (~20 ms cada una), un bloque genérico intercalado por ciclo del Remote I/O;
  FC0F al Remote I/O cada 64–100 ms (fail-safe del esclavo: 1000 ms). BUS verde; «Bus» `6/6 OK 90% 181–190ms`. La
  carga sale ~90 % porque el Remote I/O no tiene período y ocupa todo el tiempo libre: con Remote I/O, el dato útil
  es la ronda. Ida y vuelta DI0 del ID 2 → `rio_i0` → coil 0 del ID 2 y Q0_6: OK.
- T3 PASS: ID 2 borrado → BUS rojo, «Bus» `5/6 S7 42% 370ms` (la ronda suma el timeout de 250 ms del sondeo),
  `rio_i0`/Q0_6 a 0; los genéricos siguen. ID 2 recreado → vuelve solo, `6/6 OK`.
- Período real de los genéricos con Remote I/O: FC03 de 500 ms sale cada ~525–535 ms y los de 1000 ms cada
  ~1000–1060 ms. Cada inicio espera al siguiente comienzo de ciclo del Remote I/O (≤ ~65 ms) y el período se cuenta
  desde ese inicio, así que el atraso se acumula. Corregido en el HAL (sin firmar ni probar aún): un inicio por
  período cumplido cuenta desde el vencimiento (`lastStartMs += período`), uno «al cambiar» o atrasado más de un
  período, desde la hora real. Compila (576 897 B).
- T4 PASS: A/B desconectados en la placa → BUS rojo `TMO` a ~1 s, junto con Q0_6 (`rio_i0`, el Remote I/O cae
  primero porque se consulta sin parar); Q0_3, Q0_4 y Q0_5 (COM_OK de los genéricos) caen a los 3–4 s. Reconectado →
  todo vuelve solo y FC16/FC15 reanudan las escrituras (FC16 sigue contando: 0x043E, 0x043F, 0x0440…).
  Por qué 3–4 s: un equipo cae tras 3 fallos seguidos (`JWPLC_REMOTE_OFFLINE_FAILURES`) y cada fallo cuesta un timeout
  de 250 ms con el bus atendiendo un pedido a la vez; con el bus cortado los 5 genéricos se reparten el bus
  (~1,25 s por vuelta) y cada uno necesita 3 vueltas. Con un solo equipo caído y el resto sano tarda ≈ 3 × su período.
- T2 + T5 PASS (VPP `…-a21-rtu-s3b…`, con la corrección del período; slot 3 con Slave ID 9 y slot 2 con dirección
  100): FC03 `01 03 00 64 00 04` → `01 83 02` (excepción 02) y FC04 al ID 9 sin respuesta (timeout, sondeo cada 1 s).
  Q0_3 y Q0_4 (COM_OK de los slots 2 y 3) se apagan; Q0_5 y Q0_6 siguen. BUS rojo **fijo** `EXC` (el primer slot
  caído es el 2; en S1 alternaba). «Bus» `4/6 S2 92% 401ms` (la ronda incluye el timeout de 250 ms). FC0F al Remote I/O:
  hueco máximo 316 ms (un ciclo + un timeout), lejos del fail-safe de 1000 ms; los slots 4–6 siguen respondiendo.
  Vueltos los slots a lo normal: Q0_3 y Q0_4 encendidas, BUS verde, «Bus» `6/6 OK`.
- T7 parcial: ronda medida a 9600 con los 6 equipos en línea `181–190 ms` (cuadra con el tráfico: Remote I/O ~65 ms +
  5 genéricos ~110 ms + silencios); con un equipo caído suma su timeout (`370–401 ms`). Falta comprobar en el tráfico
  que, con la corrección, FC03 (500 ms) y FC10 (1000 ms) del ID 1 promedian su período.
- T6 (CRC con la inyección de fallas del simulador): pendiente, a pedido del usuario.

**D10 (decidido por el usuario, 11/12/2026): la detección de caída se deja como está** (3 fallos seguidos, timeout
250 ms; peor caso ~3–4 s con todo el bus cortado). Evita caídas falsas por una trama con ruido, como el Remote I/O. La
guía (S4) explica: «el aviso de equipo caído tarda como máximo unas 3 veces su período, o 3 vueltas del bus si caen
todos». Alternativa descartada: reintentar de inmediato tras el primer fallo (detecta en ~1 s pero llena el bus de
reintentos cuando hay ruido).

## 10. Para retomar

Estado al 11/12/2026, rama `v2.1.0-alpha.21/JWPLC-Sim/feature/modbus-rtu-sensores` (platform; el editor no cambió).

- Hecho: S0 PASS; S1 y S2 PASS_PHYSICAL; S3 T1–T5 PASS_PHYSICAL (§9): bus mixto con Remote I/O, esclavo apagado, cable
  cortado, Slave ID inexistente y excepción permanente. D10 decidida (detección de caída sin cambios).
- Código de S3 (sin commit al escribir esto): indicador BUS agregado (gancho débil `jwplcBusAggregateError` en
  `JWPLC_Display`, definido en el HAL), «Estado» › «Bus» en `JWPLC_SysScreen` (`noteBus`), duración de ciclo y último
  error por equipo en el HAL, y período de los genéricos contado desde el vencimiento. `JWPLC_Display` en modo fuente:
  su `.a` se regenera al cierre.
- VPP instalado: `openplc-editor-installers/v4.2.7/out/jwplc-basic-openplc-a21-rtu-s3b.jwcontrol-signed.vpp` (`out/`
  no se versiona; rehacer con `tools/alpha21/rtu_sensores/sign-vpp.mjs`, **con permiso** para la clave).
- Banco: Test435 (`C:\Users\User\Documents\Trabajos\OpenPlc\Test435`) con 5 bloques genéricos (slots 2–6) y un
  Remote I/O (slot 7, Slave ID 2, alias `rio_i0`/`rio_q0`); programas `main`, `sensores` y `prueba_s2` (este con
  `rio_q0 := rio_i0` y Q0_6 := `rio_i0`). JW Modbus Tool en COM7, 9600 8N2: «slave s2» (ID 1) y «REMOTE IO» (ID 2),
  64 posiciones cada uno. Respaldo de la edición a mano: `devices/configuration.json.bak-20261211-s2`.
- Siguiente: medir en el tráfico el período corregido (FC03/FC10 del ID 1), T6 (CRC), luego S4 (ejemplo + guía +
  VPP firmado) y decisiones D1–D9.
