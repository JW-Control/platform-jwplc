# A20 — Ejemplos Modbus TCP, `clientConnected()` y Unit ID en OpenPLC (04/12/2026)

Pedido del propietario (04/12): mejorar los ejemplos de `JWPLC_ModbusTCP` y probarlos con JW Modbus Tool
(`feature/cierre-0.2-tcp`) y con OpenPLC Editor. Modbus TCP es solo por Ethernet (W5500).

## 1. Qué cambió

| Repo | PR | Merge | Contenido |
|---|---|---|---|
| platform-jwplc | #266 (`v2.1.0-alpha.20/JWPLC-Sim/feature/modbus-tcp-ejemplos`) | `9ccd55e` | ejemplos 01 y 03, `clientConnected()`, pin de jwplc-sim en CI |
| openplc-editor | #26 (`v2.1.0-alpha.20/JWPLC-Sim/feature/modbus-tcp-unit-id`) | `216ff62` | el firmware OpenPLC filtra el Unit ID por TCP |
| jwplc-sim | `feature/alpha20` (PR #73) | `a233d3b`, `871e00e` | pruebas de 01 y 03, `jwsim-net` con proyectos OpenPLC, paridad con `cores/esp32` |

### Ejemplos (`JWPLC_ModbusTCP/examples`)

- **01.ModbusTCP_Server** (reescrito): mapa ligado a las E/S del equipo.
  - Coils 0..7 (00001..00008) = órdenes de `Q0_0..Q0_7`; Discrete Inputs 0..7 (10001..10008) = `I0_0..I0_7`.
  - Input Registers 0..3 (30001..30004): segundos encendido, entradas, salidas y peticiones atendidas.
  - Holding Registers 0..7 (40001..40008) libres; el Monitor serie avisa cuando la PC escribe uno.
  - Seguridad: sin peticiones durante 5 s (`SIN_COMUNICACION_MS`) las salidas se apagan.
- **02.ModbusTCP_Client**: cabecera con cómo probarlo (Server 01, simulador de JW Modbus Tool o JWPLC Sim).
- **03.ModbusTCP_Client_Espejo_IO** (nuevo): dos JWPLC por Ethernet. En ciclo FC02 (entradas remotas → salidas
  locales), FC15 (entradas locales → Coils remotas) y FC04 (segundos del Server). Si una petición falla, apaga las
  salidas y la conexión se rehace sola.
- README de la librería: tabla de ejemplos, mapa con numeración clásica y pasos con JW Modbus Tool.

### `clientConnected()`

Seguía en `true` hasta 60 s después de que el Client cerraba (solo olvidaba al Client por inactividad). Ahora
`serviceServer()` revisa cada 250 ms, con el bus SPI ya tomado, el estado W5500 de los sockets conocidos y olvida
los que no están en `ESTABLISHED` ni `CLOSE_WAIT` (`forgetClosedPeersLocked`). Si el bus está ocupado, espera a la
siguiente vuelta. Sin cambios de API.

### OpenPLC: Unit ID por TCP

El firmware Baremetal respondía a cualquier Unit ID por TCP. Ahora (`modbus_tcp.cpp`, `mbtcp_unit_accepted()`) con
`MBTCP_SLAVE` definido atiende solo su Slave ID, 0 y 255, y las funciones del editor (0x41–0x4B) con cualquier id;
ignora el resto sin responder. `modbus-defines.ts` emite `MBTCP_SLAVE` con el Slave ID del servidor cuando TCP está
activo, y el campo Slave ID del servidor se puede editar también con solo TCP.

## 2. Pruebas

```text
A20_MBTCP_01_SERVER_SIM=PASS          # JW Modbus Tool contra el Sim: FC01/02/03/04/05/06/15/16, excepción 02 fuera del mapa, watchdog 5 s
A20_MBTCP_03_ESPEJO_SIM=PASS          # contra el simulador de la Tool (0xA5 → salidas, IR 1234) y contra un segundo PLC simulado (~4 ciclos/s)
A20_MBTCP_JWTEST=PASS                 # jwsim-cli test JWPLC_ModbusTCP 3/3 y Plantilla 1/1; gate JWSIM_G4_MODBUS_TCP_HOST
A20_MBTCP_CLIENTCONNECTED_SIM=PASS    # pasa a false 50–150 ms tras cerrar; sigue true si otro Client sigue abierto
A20_OPENPLC_UNIT_ID_SIM=PASS          # Slave ID 5: responde 5, 0 y 255; 1 y 7 sin respuesta. Por defecto (1): unit 2 sin respuesta
A20_OPENPLC_LECCION_17_SIM=PASS       # 100/100 lecturas desde la Tool
A20_OPENPLC_EDITOR_CI=PASS            # jest 93 + 222, tsc, eslint y prettier
A20_MBTCP_ESP32_COMPILE=PASS          # 01, 02 y 03 con el .a regenerado: 0 warnings (arduino-cli, nube)
A20_MBTCP_ABI=PASS                    # regenerate_precompiled.sh: 0 símbolos fuertes quitados, 7 añadidos
SIM_REGRESSION=PASS                   # matriz del package 147/147 y paridad (PR #266)
A20_MBTCP_PLACA=PENDING               # taller: JW Modbus Tool contra la placa, dos JWPLC con 01 y 03
A20_OPENPLC_TCP_WINDOWS=PENDING       # taller: Conectar y depurar por TCP desde OpenPLC Editor en Windows
```

Cómo se probó la Tool sin interfaz: `npm ci && npm run build:main` y los módulos
`dist-electron/main/modbus/{masterConnection,rtuMasterActions}.js` (maestro) y `rtuSlaveSimulator.js` con
`startTcp({host, port: 502})` (esclavo para el ejemplo 03). El Sim publica el puerto 502 del PLC en
`127.0.0.1:1502` (`node cli/jwsim-net.mjs <sketch o proyecto OpenPLC>`; el Client usa
`--host 192.168.0.100=127.0.0.1`).

## 3. Precompilada

`JWPLC_ModbusTCP` estuvo en modo fuente durante la feature y vuelve a `precompiled=full` en el cierre con el `.a`
regenerado (`tools/alpha16/regenerate_precompiled.sh build --install JWPLC_ModbusTCP`, 482 616 bytes).
