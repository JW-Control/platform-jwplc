# v2.1.0-alpha.20 — Modbus TCP listo para un SCADA y entre dos JWPLC

**Canal:** PreRelease de desarrollo (índice dev). No sustituye a `v2.0.0` estable.
**Origen:** línea `JWPLC-Sim`, rama `v2.1.0-alpha.20/JWPLC-Sim/main`. Se publica sobre la 2.1.0-alpha.19.

## Qué trae

- **Ejemplos de Modbus TCP ligados a las E/S** (PR #266):
  - `01.ModbusTCP_Server`: el JWPLC Basic como Server para un SCADA, una HMI o JW Modbus Tool. Las Coils 0..7
    mueven `Q0_0..Q0_7`, las Discrete Inputs 0..7 leen `I0_0..I0_7`, cuatro Input Registers dan el estado y ocho
    Holding Registers quedan libres. Si nadie consulta durante 5 s, las salidas se apagan solas.
  - `03.ModbusTCP_Client_Espejo_IO` (nuevo): dos JWPLC unidos por Ethernet. Las entradas de cada uno mueven las
    salidas del otro.
  - El README de `JWPLC_ModbusTCP` explica el mapa con la numeración clásica (00001, 10001, 30001, 40001) y cómo
    probarlo con JW Modbus Tool.
- **`JWPLC_ModbusTCP.clientConnected()` corregida:** pasa a `false` en menos de un segundo cuando el SCADA o la PC
  cierran la conexión (antes tardaba hasta 60 s). Sin cambios de API.
- **ESP Board en la Release automática:** el workflow de publicación arma y sube `jwesp-esp32-<versión>.zip` y su
  entrada en el índice (en alpha.19 se armó a mano).

## OpenPLC Editor

El firmware de OpenPLC ahora respeta el **Slave ID por Modbus TCP**: responde solo a su Slave ID, a 0 y a 255 (antes
respondía a cualquiera), y el campo Slave ID del servidor se puede editar también con solo TCP. Conectar y depurar
desde el editor sigue funcionando con cualquier id. El cambio (openplc-editor PR #26) llega con la próxima JWPLC
Edition, que publica Kenyi. Quien tenga un SCADA que consulta con un Unit ID distinto al Slave ID del proyecto debe
igualarlos.

## Instalación

1. Package: en Arduino IDE, con el índice dev (ver README), actualizar **JWPLC** a 2.1.0-alpha.20. Opcional:
   **ESP Board** 2.1.0-alpha.20 para un ESP32 genérico.
2. OpenPLC Editor – JWPLC Edition: la versión con el arreglo del Slave ID la publica Kenyi. El HMI Designer y el VPP
   no cambian en esta alpha.
3. JWPLC Sim: lo cierra y publica Kenyi. Ya corre los ejemplos 01 y 03 y proyectos de OpenPLC en red
   (`jwsim-net`).

## Verificación

Detalle en [A20_MODBUS_TCP_EJEMPLOS_20261204.md](A20_MODBUS_TCP_EJEMPLOS_20261204.md) y gates en
[ALPHA20_STATUS.md](ALPHA20_STATUS.md) §3. Resumen:

- **JWPLC Sim + JW Modbus Tool:** las ocho funciones (FC01/02/03/04/05/06/15/16) contra el ejemplo 01, la excepción
  fuera del mapa y el apagado por falta de comunicación; el ejemplo 03 contra el simulador de la Tool y contra un
  segundo PLC simulado.
- **OpenPLC en el Sim:** Slave ID 5 responde a 5, 0 y 255 y no a otros; lección 17 con 100 de 100 lecturas.
- **Compilación ESP32 real** de los tres ejemplos con el `.a` regenerado, sin warnings; ABI compatible.
- **SIM_REGRESSION** en verde: 147 de 147 ejemplos del package.
- Pendiente en taller: JW Modbus Tool contra la placa, dos JWPLC con 01 y 03, y Conectar/depurar por TCP desde
  OpenPLC Editor en Windows.
