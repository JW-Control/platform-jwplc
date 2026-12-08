# A21 · Pantalla «Configuración / Estado» en la placa (plan)

Fecha: 08/12/2026 · Pedido del jefe, conversado con el usuario · Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/carga-modbus-tcp`
(o una feature propia que salga de ella) · Relacionado: `A21_CARGA_MODBUS_TCP_PLAN_20261207.md`,
`A21_TCP_F3_EDITOR_SUBIDA_20261208.md` §7–§8.

```text
A21_CFG_PLACA_DISENO=PENDING      # pantalla en el HMI Designer
A21_CFG_PLACA_NVS=PENDING         # configuración del sistema en NVS + prioridad placa
A21_CFG_PLACA_MENU=PENDING        # árbol en la botonera, edición con PIN
A21_CFG_PLACA_PIN_RED=PENDING     # mismo PIN para el historial por red
```

## 1. Qué se pide

La pantalla de reposo (idle) actual está incompleta. Se crea **otra pantalla por defecto**, diseñada con el **HMI
Designer** (que se vea bien), que funcione como **configuración y estado** del JWPLC, en **árbol**:

| Rama | Contenido |
|---|---|
| Red TCP | DHCP sí/no. Con DHCP: muestra la IP asignada. Sin DHCP: IP, máscara, puerta de enlace y DNS editables. MAC del ESP32 (solo lectura). |
| Modbus RTU | Baudios, formato (8N1, 8E1, 8O1, 8N2…), número de esclavo. |
| Programas (microSD) | Entrar a la recuperación y abrir el historial para elegir una versión desde la placa. |
| Estado | Versión del programa, IP, RUN/STOP, uso de la microSD. |

## 2. Decisiones (08/12/2026)

1. **Dónde se guarda: NVS del ESP32** (lo que en Arduino es «EEPROM»; la librería `EEPROM` del ESP32 la emula sobre
   NVS). La partición `nvs` (0x9000, 20 KB) no se borra al cargar un programa por USB ni por red; la recuperación ya lee
   la red de ahí (`jwnet`). Editar la IP desde la placa o desde OpenPLC escribe en NVS y **no toca la FRAM**: la FRAM
   queda entera para el usuario. (Hoy la IP del proyecto va compilada en el programa y el HAL la copia a `jwnet`.)
2. **Manda la configuración de la placa.** Lo editado en la placa se respeta aunque se cargue un proyecto con otra red
   o otro Modbus RTU, hasta elegir «Usar la del proyecto» (en el menú o en el editor). Como TIA Portal: la IP es del
   equipo.
3. **PIN de administrador** (4–6 dígitos, en NVS). Ver el estado es libre; editar la configuración y entrar a
   «Programas» piden el PIN. **El mismo PIN** protege el acceso por la IP al historial de la microSD (editor o página),
   antes de listar, leer, restaurar o borrar. Limitación: Modbus TCP va en claro en la LAN; el PIN es una protección
   básica, no cifrado.

Zona protegida en la FRAM (`JW_FRAM`, reservar bytes para el sistema con una función solo para desarrolladores): **no
hace falta** con la configuración en NVS. Queda como opción si más adelante el sistema necesita guardar algo en la FRAM.

## 3. Diseño propuesto

- **NVS, espacio `jwcfg`:** `src` (0 = proyecto, 1 = placa), red (`dhcp`, `ip`, `mask`, `gw`, `dns`), Modbus RTU
  (`baud`, `fmt`, `slave`), `pin` (hash), versión del formato. `jwnet` sigue siendo lo que la recuperación lee: el HAL lo
  actualiza desde la configuración vigente.
- **HAL (`vpp/hal/jwplcbasic.cpp`):** al arrancar, si `src = placa`, levanta W5500 y Modbus RTU con `jwcfg` en vez de los
  valores compilados. Respetar el mutex SPI y no llamar al W5500 ni a la SD dentro de `jwplcUIUpdate()`.
- **Pantalla:** diseñada en el HMI Designer, MENU integrado con la botonera (↑↓ moverse, OK entrar/editar, ESC volver),
  edición de IP por octetos. Revisar qué ofrece hoy la pantalla idle y si la nueva la reemplaza o se abre con una tecla.
- **Programas:** «Abrir historial» pide el PIN y reinicia en la recuperación (`esp_ota_set_boot_partition(factory)`),
  que abre el menú del historial directamente (bandera en NVS).
- **Recuperación:** usa `jwcfg` (red de la placa) y exige el PIN en `HIST_*` cuando hay uno configurado (FC nuevo
  `AUTH` o PIN en la trama).
- **Editor:** en Configuration, indicador «Configuración de red: placa / proyecto» con «Usar la del proyecto»; pedir
  el PIN para el panel «Historial del JWPLC».

## 4. Pendiente antes de empezar

- Ver la pantalla idle actual (código y Designer) y qué widgets del Designer sirven para un árbol con edición.
- Confirmar con el jefe: formato del PIN y qué pasa si se olvida (reset por USB).
- Atajo de botonera para entrar a la recuperación sin PC (OK + ESC 3 s al encender) y el comando
  `jwrec.mjs recuperacion <ip>`: se pidieron el 08/12/2026; encajan en «Programas».
