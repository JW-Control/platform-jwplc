# A21 — JW-Bus: qué se logró, qué falta y cómo elegir el protocolo del puerto (15/12/2026)

Resumen para el jefe al cierre de la caracterización en banco. El detalle de cada medición está en el reporte
`A21_JW_BUS_REPORTE_JEFE_20261214.md` (§9.1 explica cómo leer los resultados) y en el plan
`A21_JW_BUS_BANCO_Y_PLAN_20261214.md` (§6).

## 1. ¿Está terminado JW-Bus?

**El protocolo, sí: está caracterizado y mejorado en el banco. El producto, no: todavía no está en OpenPLC ni en la
librería de los módulos de expansión.**

| Parte | Estado |
|---|---|
| Protocolo en banco (velocidad, fallas, rescates) | **Terminado** a 500 kbps |
| Robustez: módulo desconectado en marcha, ruido, cable largo (JWC6) | Parcial: fallas simuladas resueltas; falta desconectar un módulo de verdad |
| Costo con el runtime completo de OpenPLC en el maestro (JWC7) | Pendiente |
| Integración: librería del módulo, motor en el HAL, opción en el Backplane, banco con OpenPLC (JWB4–JWB7) | No empezada; espera las decisiones de §3 |

## 2. Qué se logró (14–15/12, banco de 1 maestro + 2 módulos, 500 kbps)

Tiempo de un ciclo completo de E/S de 8 módulos (escribir salidas y leer entradas de todos):

| Paso | Módulos mixtos | 8 módulos DI/DO |
|---|---|---|
| Modbus RTU (referencia) | 5,838 ms | 10,994 ms |
| JW-Bus como lo entregó el banco (CHAIN) | 3,199 ms (×1,82) | 2,986 ms (×3,68) |
| + módulo que responde desde la interrupción (JWC4) | 2,186 ms (×2,67) | 1,977 ms (×5,56) |
| + trama corta v1 (JWC3) | 1,475 ms (×3,96) | 1,226 ms (×8,97) |
| **+ maestro por interrupción (JWC9): hoy** | **1,359 ms (×4,30)** | **1,116 ms (×9,85)** |

- **Ciclos por segundo:** ~735 con módulos mixtos y ~896 con DI/DO (Modbus RTU: ~170 y ~90).
- **Comparativo con el montaje de Alpha14** (16/12, 1 placa con los 8 módulos): patrón A ×4,55, patrón B ×4,09; con
  AI/AO de 8 canales ×2,96; con 16 módulos ×4,22. Cada módulo cuesta ~0,15 ms en JW-Bus y ~0,66 ms en RTU: en el
  tiempo de RTU con 8 módulos, JW-Bus atendería ~34 (estimado). Detalle en el plan §6.2f.
- **Con el maestro haciendo todo** (16/12, JWC12, igual que Alpha14 R4–R6: Modbus TCP + FRAM + SD + pantalla + SPI):
  cada vuelta del programa tarda 1,525 ms sin TCP y ~2,37 ms con 500–1000 pedidos TCP/s, contra 7,5 y ~12,4 ms con
  RTU (×4,9 a ×5,2); sin errores. El tope de ~350–380 pedidos TCP/s, igual con los dos protocolos, venía del Wi-Fi
  de la PC del banco (ping ~2 ms), no de la placa. Detalle en el plan §6.2g.
- **Con la PC por cable** (15/12, JWC14): TCP sube a 752 pedidos/s con el bus en el núcleo 0, 795 a ritmo fijo de 2 ms
  (0 saltados) y 679 con RTU, contra ~350 por Wi-Fi; latencia ~1,3 ms. Alpha14 llegaba a 974 (~1,0 ms): faltan ~0,3 ms
  por pedido, igual con los dos protocolos (no es el bus). Con la PC afinada (energía y adaptador de red) sube a 852
  (1,17 ms). **Desde la PC de Alpha14 (JWC14-B4), sin afinar, llega a 951 pedidos/s (1,05 ms), el 98 % de
  Alpha14:** la diferencia era la laptop, no la placa ni el paquete. Plan §6.2j.
- **Capacidad del servidor TCP** (15/12, JWC15): hasta ~1280 pedidos/s con pedidos seguidos; varios HMI/SCADA a
  10–100 ms conviven bien; un cliente sin pausa en la misma placa deja sin turno a los demás (el servidor cambia de
  conexión tras 10 ms sin pedidos; arreglo de librería pendiente de permiso). Bus sin errores. Plan §6.2k.
- **Como cliente Modbus TCP** (15/12, JWC16): lee 125 registros de otro equipo cada 10 ms sin errores (5 ms
  informativo), con el runtime y el bus funcionando. Plan §6.2l.
- **El bus en su propia tarea** (16/12, JWC13, con TCP 250 como el contrato de Alpha14): en el núcleo 0 el ciclo es
  1,319 ms y el peor 1,41 ms (×5,7 sobre Alpha14); a ritmo fijo de 10 ms y de 2 ms no saltó ningún periodo, aun con
  1000 pedidos TCP/s. En el mismo núcleo que el programa, con más prioridad, lo deja sin CPU. Al integrar, el motor va
  en el núcleo 0. Detalle en el plan §6.2h.
- **Fiabilidad:** en las corridas de 1 a 2 minutos todos los ciclos salieron buenos fuera del arranque de las placas.
- **Fallas provocadas:** con un módulo que pierde las salidas o manda una respuesta dañada cada 500 ciclos, el bus se
  recupera con **un solo rescate por falla** (~3 ms ese ciclo) y el promedio no cambia. Antes del 15/12 una falla
  arrastraba a los módulos siguientes («cascada») y un ciclo llegaba a 38 ms.
- **Picos:** los que quedan (hasta ~6 ms, aislados) vienen de la tarea del sistema del JWPLC (E/S, RTC, pantalla),
  que corre en el mismo núcleo que el bus. Con esa tarea detenida, 62 936 ciclos seguidos quedaron entre 1,339 y
  1,504 ms (JWC10). Al integrar, el bus va en su propia tarea o núcleo.
- **Velocidad:** a 1 Mbps el ciclo bajó a 0,724 ms sin errores, pero por su decisión **se queda en 500 kbps** (ficha
  del transceptor MAX13487E).
- Hallazgos aparte: Modbus RTU es hoy ~9 % más lento que en Alpha14 por las librerías precompiladas, y leer el RTC
  le cuesta al sistema 2,5 ms por segundo.

## 3. Lo que usted decidió y lo que falta decidir

**Decidido:**

| # | Decisión |
|---|---|
| JB-D1 | Modbus RTU se queda para sensores y equipos de terceros; JW-Bus es solo para nuestros módulos de expansión |
| JB-D2 | Modbus para descubrir y configurar los módulos; JW-Bus para el ciclo (ver JB-D9) |
| JB-D3 | Watchdog y valores seguros: los del Remote I/O v2 |
| JB-D4 | Modo CHAIN (cada módulo responde detrás del anterior) |
| JB-D5 | Más de 500 kbps solo con hardware nuevo |
| JWC5 | **500 kbps**, como la ficha del transceptor (15/12) |
| JB-D8 | **Un protocolo por puerto:** Modbus RTU o JW-Bus, nunca los dos a la vez en el mismo par (15/12). Se descarta la prueba con un sensor en el mismo par (JWC8) |

**Pendiente de su decisión:**

| # | Pregunta | Propuesta |
|---|---|---|
| JB-D6 | ¿Se adopta la trama corta v1? (`F8` salidas, `F9` respuesta, `FA` rescate; CRC Modbus) | Sí: es la que da ×3,96/×8,97. Sus primeros bytes son direcciones Modbus reservadas, así que un sensor conectado por error la ignora |
| JB-D9 | Con un protocolo por puerto, ¿cómo se configuran los módulos en un puerto JW-Bus? JB-D2 decía «con Modbus», en el mismo puerto | (a) **tramas de configuración propias de JW-Bus** al arrancar, a 500 kbps: el puerto no tiene nada de Modbus; o (b) Modbus solo al arrancar, dentro del motor JW-Bus y sin que el usuario lo vea. Recomendamos (a) por JB-D8 |
| JB-D10 | ¿Aprueba cómo se elige el protocolo del puerto (§4)? | Ver §4 |

## 4. Propuesta: cómo se elige Modbus RTU o JW-Bus

### 4.1 Cómo se abre hoy el RS-485 [visto en código]

- **Arduino:** cada librería abre el RS-485 (`Serial2`) por su cuenta:
  `JW_RS485` (envoltorio de `Serial2`) → `JWPLC_RS485` → `JWPLC_ModbusRTU` (y `JWPLC_Expansion`, que usa
  `JWPLC_ModbusRTU` en el módulo). Nada impide que dos librerías abran el mismo puerto: las dos «creerían» ser dueñas
  de la UART y el bus fallaría sin un aviso claro. JW-Bus todavía no tiene librería; en el banco usa la UART directo.
- **OpenPLC:** el HAL abre `Serial2` en un solo lugar (`jwplcBeginBusMaster()`, con `JWPLC_ModbusRTU`), con la
  velocidad y el formato de la sección «RS-485 (Serial2) · Backplane» de la pantalla del Backplane. Ya hay un
  antecedente de exclusividad: con módulos en el Backplane, el servidor Modbus RTU del proyecto no puede usar
  `Serial2`; el editor lo rechaza antes de compilar y el HAL corta la compilación con un `#error` si llega igual.

### 4.2 Arduino: cada librería, y error al compilar si se mezclan

- JW-Bus tendrá su propia librería (nombre propuesto `JWPLC_JWBus`), igual que Modbus RTU tiene `JWPLC_ModbusRTU`.
  El sketch incluye una u otra.
- **Si un sketch incluye las dos, no compila**, y el error sale en la consola del Arduino IDE (o de `arduino-cli`) al
  verificar o subir; la placa no se toca. Mensaje propuesto:

  ```text
  #error "JWPLC: el RS-485 (Serial2) trabaja en Modbus RTU o en JW-Bus, no en los dos. Este sketch incluye
          JWPLC_JWBus.h junto con JWPLC_ModbusRTU.h o JWPLC_RS485.h: deja solo uno."
  ```

- Cómo [propuesta técnica]:
  1. **Al compilar el sketch:** `JWPLC_JWBus.h` revisa si ya se incluyó `JWPLC_RS485.h` (`JWPLC_ModbusRTU.h` lo
     incluye, así que cubre a las dos) y `JWPLC_RS485.h` revisa si ya se incluyó `JWPLC_JWBus.h`. Así el error sale en cualquier
     orden de los `#include`.
  2. **Respaldo al enlazar:** si alguien las mete en archivos `.cpp` separados, las dos librerías definen el mismo
     símbolo con nombre de mensaje (`JWPLC_RS485_ES_MODBUS_RTU_O_JWBUS_NO_LOS_DOS`) y el enlazador corta con
     «multiple definition of …».
  3. Cambiar `JWPLC_RS485.h` (precompilada) solo agrega la revisión del paso 1, sin cambiar el binario. El paso 2
     sí exige regenerar su `.a`: se hace en la ventana de cierre de la alpha, como pide la regla de precompiladas.

### 4.3 OpenPLC: opción «Protocolo del bus» en el Backplane

- En la sección «RS-485 (Serial2) · Backplane» se agrega un campo **Protocolo del bus: Modbus RTU | JW-Bus**
  (Modbus RTU por defecto, así los proyectos existentes no cambian).
- **Modbus RTU:** todo como hoy (velocidad 9600–115200, formato, Remote I/O, sensores, Remote Devices, `JW_MB_*`).
- **JW-Bus:** el bus va a 500 kbps 8N1 fijos (los campos de velocidad y formato no se usan) y el HAL abre el puerto
  con el motor JW-Bus en lugar de `JWPLC_ModbusRTU`. En ese puerto quedan bloqueados los sensores y bloques Modbus
  genéricos del Backplane, los Remote Devices Modbus RTU y los bloques `JW_MB_*`:
  - el editor avisa antes de compilar, como hoy con el servidor Modbus en `Serial2`;
  - el HAL corta la compilación con un `#error` si llega igual;
  - un `JW_MB_*` en ejecución devuelve «sin bus», como hoy cuando el puerto está ocupado.
- Detalle técnico: el editor pasa cada campo de la pantalla al HAL como `VPP_BACKPLANE_RTU_<CAMPO>`, sin cambiar su
  código. Un texto llega entre comillas y el preprocesador no puede compararlo, así que el valor del campo debe llegar
  como número (`0` = Modbus RTU, `1` = JW-Bus) para que el HAL incluya una librería u otra [a verificar en JWB6; si el
  selector no guarda números, una casilla «Usar JW-Bus» da `0/1`].
- Toca la pantalla y el HAL del VPP (se firma con su permiso) y el editor solo para los avisos (misma rama en los dos
  repos, JWB6).

## 5. Lo que falta, en orden

1. Sus decisiones JB-D6, JB-D9 y JB-D10.
2. **JWC6:** desconectar un módulo en marcha y sacar del ciclo un módulo muerto (hoy cada slot sin respuesta cuesta
   ~6 ms por ciclo, 3 ms de silencio y 3 ms del rescate, hasta que vuelve).
3. **JWC7:** medir JW-Bus con el runtime completo de OpenPLC en el maestro.
4. Verificar terminación de 120 Ω y polarización del par en el banco y en el producto.
5. Integración: JWB4 (librería del módulo de expansión), JWB5 (motor en el HAL, en su propia tarea o núcleo), JWB6
   (opción del Backplane y avisos del editor), JWB7 (banco con un programa de OpenPLC, guía y manual).
6. Aparte de JW-Bus: Modbus RTU más lento por las precompiladas (probar funciones críticas en IRAM) y la lectura de
   2,5 ms del RTC.

Archivos: banco en `tools/alpha21/jw_bus/` (copia en `OpenPlc/Bus_JW/`), logs en `OpenPlc/Bus_JW/resultados_*`,
rama `v2.1.0-alpha.21/JWPLC-Sim/feature/jw-bus`.
