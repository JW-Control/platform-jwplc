# Guía: el JWPLC Basic como maestro Modbus (OpenPLC Editor, JWPLC Edition)

Esta guía explica cómo el JWPLC Basic lee y escribe equipos Modbus (sensores, variadores, medidores, otros PLC) desde el
OpenPLC Editor:

- por **RS-485** (Modbus RTU, puerto `Serial2`);
- por **Ethernet** (Modbus TCP).

Requisitos:

- OpenPLC Editor JWPLC Edition basado en OpenPLC 4.4.1.
- El paquete del JWPLC Basic (VPP) de la alpha.21 instalado.
- Para los bloques del §5: la librería `jw-modbus` 1.0.0.

## 1. Qué opción usar

| Necesito… | Uso | Programar |
|---|---|---|
| Leer o escribir un equipo **siempre**, cada cierto tiempo (temperatura, caudal, consigna) | **Dispositivo remoto** (§3 y §4) | No: se configura en una pantalla y los datos llegan a variables |
| Un pedido **puntual**: escribir una consigna al cambiar de receta, cambiar la dirección de un sensor, leer un dato una vez | Bloques **`JW_MB_READ` / `JW_MB_WRITE`** (§5) | Sí: un bloque en ST o Ladder, con `REQ`, `DONE`, `ERROR` |
| Seguir con un proyecto hecho con los módulos `modbus-rtu-*` del Backplane | Los módulos siguen disponibles | Igual que antes |

Las tres opciones conviven en el mismo RS-485: el JWPLC es el único maestro del bus y reparte los turnos entre el Remote I/O
del Backplane, los dispositivos remotos, los módulos `modbus-rtu-*` y los bloques. Ninguno frena a los demás.

## 2. Antes de empezar: el bus RS-485

- Todos los equipos del bus usan **la misma velocidad y el mismo formato** (por ejemplo, 9600 8N2). Si el proyecto tiene
  módulos en el Backplane, el formato lo fija la sección «RS-485 (Serial2) · Backplane» de la configuración de la placa.
  Configura cada dispositivo remoto con ese mismo formato.
- Cada equipo tiene su propio **Slave ID** (1–247). No repitas el del Remote I/O del Backplane ni el de otro equipo.
- El editor revisa las dos reglas al compilar:
  - un formato distinto del bus es un **error** y la compilación se detiene;
  - un Slave ID repetido es un **aviso**.

## 3. Sensor por RS-485 como dispositivo remoto

Ejemplo: un sensor con Slave ID 3, a 9600 8N2, del que se leen los registros HR0 y HR1 cada 500 ms y al que se escribe HR10.

1. En el proyecto, crea un elemento nuevo de tipo **Dispositivo remoto**, protocolo **Modbus**, y ponle un nombre
   (ej. `rtu_sensor`).
2. En la pantalla «Dispositivo remoto: rtu_sensor»:
   - **Transporte**: Modbus RTU.
   - **Puerto serie**: `Serial2`.
   - **Velocidad (baudios)**, **Paridad**, **Bits de datos**, **Bits de parada**: los mismos del bus (ej. 9600, ninguna, 8, 2).
   - **ID de esclavo**: el del sensor (ej. 3).
   - **Tiempo de espera (ms)**: 250 suele bastar a 9600. Súbelo si el equipo tarda en responder.
3. Agrega un **grupo de E/S** por cada pedido. En cada grupo indica:
   - **Nombre del grupo de E/S**;
   - **Código de función**: FC03 para leer registros, FC16 para escribirlos;
   - **Dirección** de inicio y **Longitud**;
   - **Tiempo de ciclo (ms)**: cada cuánto se repite el pedido;
   - **Manejo de errores**: qué pasa con las entradas si el equipo deja de responder (conservar el último valor o poner a cero).

   Ejemplo:

   | Grupo | Función | Dirección | Longitud | Ciclo |
   |---|---|---|---|---|
   | `leer_hr` | FC03 | 0 | 2 | 500 ms |
   | `escribir_hr` | FC16 | 10 | 1 | 500 ms |

4. En **Mapeo de tags de E/S**, dale un **alias** a cada punto (ej. `rtu_in0`, `rtu_in1`, `rtu_out`). El editor asigna las
   direcciones `%IW` / `%QW`.
5. En el programa, declara las variables con el alias como ubicación. Así no cambian aunque el editor reasigne las direcciones:

   ```iecst
   VAR
     rtu_in0 : INT AT rtu_in0;
     rtu_in1 : INT AT rtu_in1;
     rtu_out : INT AT rtu_out;
   END_VAR

   rtu_out := rtu_in0 + 2;
   ```

6. Compila y sube. Revisa la consola: si sale el error de formato o el aviso de Slave ID (§2), corrígelo antes de seguir.

## 4. Equipo por Ethernet (Modbus TCP)

Igual que el §3, con estas diferencias:

- **Transporte**: Modbus TCP.
- **Dirección IP** y **Puerto** del equipo (502 es el habitual).
- **ID de esclavo**: el Unit ID que pida el equipo (muchos aceptan 1).
- **Tiempo de espera (ms)**: 1000 es un buen comienzo en una red local.

El JWPLC necesita la red configurada (cable conectado e IP fija o DHCP). Si se corta el cable o el equipo se apaga, el JWPLC
reconecta solo al volver. El RS-485 y el ciclo del programa siguen normales durante el corte.

El JWPLC atiende hasta **3** conexiones TCP de maestro a la vez (una por IP y puerto distintos). Con más, el editor avisa al
compilar.

## 5. Pedidos puntuales: bloques `JW_MB_READ` y `JW_MB_WRITE`

### 5.1 Instalar la librería

La librería está en el repositorio `platform-jwplc`:

```text
openplc-editor-installers/v4.2.7/libraries/jw-modbus-1.0.0.stlib
openplc-editor-installers/v4.2.7/libraries/SHA256SUMS
```

1. Abre el **Gestor de librerías** y, en **Librerías del sistema**, usa **Instalar librería** y elige
   `jw-modbus-1.0.0.stlib`.
2. En **Librerías del proyecto**, agrega `jw-modbus` al proyecto.
3. Los bloques aparecen en la lista de bloques del editor (ST y Ladder).

Por ahora los bloques solo usan el RS-485 (`Serial2`); Modbus TCP vendrá en otra versión.

### 5.2 Entradas y salidas

| Pin | Tipo | Qué es |
|---|---|---|
| `REQ` | BOOL | Un **flanco de subida** pide la operación. Mantenerlo en TRUE no la repite |
| `UNIT` | USINT | Slave ID del equipo (por defecto 1) |
| `FC` | USINT | Función: lectura 1, 2, 3 o 4 (por defecto 3); escritura 5, 6, 15 o 16 (por defecto 16) |
| `ADDR` | UINT | Dirección de inicio (desde 0) |
| `QTY` | UINT | Cantidad de registros o de bits |
| `TIMEOUT_MS` | UINT | Tiempo de espera de la respuesta (por defecto 250) |
| `DATA` | `ARRAY[0..124] OF WORD` | Salida en `JW_MB_READ` (lo leído) y entrada en `JW_MB_WRITE` (lo que se escribe) |
| `DONE` | BOOL | TRUE durante **un ciclo** cuando terminó bien |
| `BUSY` | BOOL | TRUE mientras el pedido espera turno o respuesta |
| `ERROR` | BOOL | TRUE durante **un ciclo** cuando terminó mal |
| `STATUS` | WORD | Resultado del último pedido (§5.4) |

Cantidades máximas:

- FC3/FC4: 125 registros.
- FC16: 123 registros.
- FC1/FC2: 2000 bits.
- FC15: 1968 bits.

Registros: uno por elemento de `DATA`. Bits: el bit *i* va en `DATA[i / 16]`, bit `i MOD 16`.

Los pedidos van a una cola: si el bus está ocupado, el bloque espera su turno con `BUSY` en TRUE.

### 5.3 Ejemplos

Lectura continua de HR0..HR9 del equipo 3 y escritura de HR21 con cada pulso de `escribir` (ST):

```iecst
VAR
  lectura : JW_MB_READ;
  escritura : JW_MB_WRITE;
  escribir : BOOL;
  hr0 : WORD;
  lecturas_ok : UDINT;
  lecturas_mal : UDINT;
END_VAR

lectura(REQ := NOT lectura.BUSY, UNIT := 3, FC := 3, ADDR := 0, QTY := 10);
IF lectura.DONE THEN
  hr0 := lectura.DATA[0];
  lecturas_ok := lecturas_ok + 1;
END_IF;
IF lectura.ERROR THEN
  lecturas_mal := lecturas_mal + 1;
END_IF;

(* WORD no admite sumas en IEC: se pasa a INT y se vuelve a WORD *)
escritura.DATA[0] := INT_TO_WORD(WORD_TO_INT(hr0) + 100);
escritura(REQ := escribir, UNIT := 3, FC := 16, ADDR := 21, QTY := 1);
```

En **Ladder** es lo mismo:

- Pon el bloque en un rung con un contacto en `REQ`; para leer sin parar, el contacto negado `ld_rd.BUSY`.
- Conecta los pines a constantes o variables, y `DATA` a una variable `ARRAY[0..124] OF WORD`.
- Usa un elemento del array (`ld_rd_data[0]`) en la celda de otro bloque, por ejemplo `MOVE`.
- Para contar lecturas, conecta un `CTU` a `DONE` o a `ERROR`.

### 5.4 Códigos de `STATUS`

| `STATUS` | Significa | Qué revisar |
|---|---|---|
| 0 | OK | — |
| 5 | Sin respuesta (timeout) | Cableado, Slave ID, velocidad y formato, que el equipo esté encendido; subir `TIMEOUT_MS` |
| 6 | CRC incorrecto | Ruido o formato distinto en el bus, terminación del RS-485 |
| 7 | Excepción del esclavo | El equipo rechazó el pedido: dirección o cantidad fuera de su mapa, función no soportada |
| 8 | Respuesta inválida | El equipo respondió algo que no corresponde al pedido |
| 128 | Parámetros inválidos | `FC` no válida para el bloque o `QTY` fuera de los máximos del §5.2 |
| 129 | RS-485 no disponible | `Serial2` está ocupado por el servidor Modbus RTU del proyecto |
| 130 | Sin soporte en este equipo | El programa corre fuera del JWPLC Basic (por ejemplo, en el simulador del editor) |
| 132 | Resultado perdido | El resultado no se recogió a tiempo (más de 10 s) |

Es normal ver unos pocos `5` justo después de encender el JWPLC o mientras un equipo está apagado. Si en funcionamiento normal
siguen apareciendo, revisa el cableado y el tiempo de espera.

## 6. Cómo saber si la comunicación va bien

- **LED BUS de la pantalla:**
  - verde: todos los equipos del RS-485 responden;
  - rojo `TMO`: algún equipo no responde;
  - rojo `SER`: un dispositivo remoto tiene otro formato que el bus;
  - rojo `EXC`: un equipo responde con excepciones.
- **Línea «Bus»** de la pantalla de sistema, por ejemplo `7/7 OK 88% 220ms`:
  - equipos que responden sobre el total;
  - el primer caído: `ID3` es un dispositivo remoto, `S7 ID2` es el slot 7 del Backplane con Slave ID 2;
  - ocupación del bus;
  - tiempo de una ronda completa.
- **Depurador del editor:** mira las variables de los alias, o el `STATUS` y los contadores de los bloques.

Los equipos Modbus TCP no entran en el LED BUS: se revisan en el depurador.

## 7. Problemas frecuentes

| Síntoma | Causa probable |
|---|---|
| Error al compilar: «…usa 9600 8N1 en Serial2, pero el bus del Backplane en ese puerto está en 9600 8N2…» | El dispositivo remoto no tiene el formato del bus: iguálalo (§2) |
| Aviso: «…usa el Slave ID 2 en Serial2, el mismo que el slot 7 del Backplane…» | Dos equipos con el mismo ID: cambia uno |
| LED BUS rojo `TMO` y «Bus» `6/7 ID3` | El equipo 3 no responde: alimentación, cableado A/B, ID |
| El ciclo de lectura es más lento que lo configurado | El bus está cargado: cada equipo que no responde consume su tiempo de espera en cada ronda |
| `JW_MB_WRITE` no escribe de nuevo | `REQ` necesita un flanco de subida: vuelve a FALSE y luego a TRUE |
