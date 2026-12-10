# A21 · Carga por Modbus TCP y configuración de la placa: pendientes al cierre (2026-12-10)

Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/carga-modbus-tcp` en platform-jwplc y en openplc-editor.
Planes: `A21_CARGA_MODBUS_TCP_PLAN_20261207.md` (F0–F5) y `A21_CONFIG_PLACA_PLAN_20261208.md` (C0–C5).

```text
A21_TCP_F0_PARTICIONES=IN_PROGRESS          # falta B2 del banco
A21_TCP_F1_RECUPERACION=PASS_PHYSICAL
A21_TCP_F2_ENTRADA_DESDE_PROGRAMA=PASS_PHYSICAL
A21_TCP_F3_EDITOR_SUBIDA=IN_PROGRESS        # falta MD5 tras subir y panel de historial
A21_TCP_F4_RED_Y_DESCUBRIMIENTO=PASS_PHYSICAL  # cambio de IP y búsqueda, usuario 10/12; «Asignar IP» online queda aparte
A21_TCP_F5_BANCO=PENDING
A21_CFG_PLACA_C0_C4=PASS_PHYSICAL
A21_CFG_PLACA_C5_EDITOR=PASS_PHYSICAL       # caja «Configuración de la placa» en npm run dev, usuario 10/12
```

## 1. Probado el 10/12/2026

- `[ejecutado]` Configuration › Ethernet › «Leer de la placa» en `npm run dev` contra el JWPLC del usuario: lee la red y
  el RTU en uso y muestra las diferencias con el proyecto (prueba del usuario).
- `[ejecutado]` Cambio de IP de la placa: el editor la detecta (prueba del usuario).
- `[visto]` Ajustes de la placa reordenados (editor `53e32caac`):
  - columna izquierda: dispositivo, package, interfaz de carga, puerto y Connect;
  - columna derecha: foto, especificaciones y HMI;
  - debajo, a todo el ancho y solo con Ethernet: el recuadro «Acceso por red», con la búsqueda y la IP a un lado y
    la configuración de la placa al otro.
- `[visto]` En Ethernet se oculta «Puerto de comunicación»: la carga va por TCP y el VPP no ofrece depurar por USB
  (`enabledWhen: false`). Connect ya no pide el COM en ese modo. `tsc` y `prettier` limpios; `eslint` sin errores.
  `[no verificado]` en la interfaz.

## 2. Pendientes de programación

| # | Qué | Dónde | Tamaño |
|---|---|---|---|
| P1 | Aviso antes de subir por Ethernet si la placa usa su propia red (la red del proyecto no se aplica) | Editor: leer 0x70 antes de la carga | Chico |
| P2 | Comparar el RTU de la placa con el servidor Modbus del proyecto (hoy solo se muestra el de la placa) | Editor: `board-config-view.ts` + caja | Chico |
| P3 | Verificar el MD5 del programa nuevo (`0x45`) tras subir por red; hoy solo se comprueba que responde | Editor: subida por red (F3) | Chico |
| P4 | Panel «Historial del JWPLC» en el editor, con PIN: lista, abrir proyecto, descargar, restaurar (`jwrec` ya lo hace por consola) | Editor | Grande |
| P5 | «Asignar IP» online sin cargar programa (como TIA Portal); hoy la IP cambia al cargar | Programa + recuperación + editor | Mediano, opcional |
| P6 | Designer: filas condicionales (`showIf`), nodos de sistema, PIN de 4–6 dígitos en la página del PIN, tarjetas en «Estado» | HMI Designer | Mediano |
| P7 | Quitar el comando serie `g` del banco `A21_C0_MenuNodos` | platform-jwplc | Chico |

## 3. Pruebas en placa que faltan

| # | Qué | Criterio |
|---|---|---|
| T1 | B2 de F0: subir con el editor y el VPP de la rama | La IP y las variables retenidas quedan intactas |
| T2 | Banco F5: 20 subidas seguidas por red | Ningún fallo |
| T3 | Banco F5: subir mientras un SCADA consulta por Modbus TCP | La subida termina y el SCADA se recupera |
| T4 | Interfaz reordenada | USB ↔ Ethernet; en Ethernet, Connect sin COM elegido conecta por TCP |
| T5 | Documento de gate F5 en `docs/v2.1.0-alpha.21/` | Con los resultados de T1–T3 |

## 4. Cierre de la feature

1. Regenerar el `.a` de `JWPLC_Display` (hoy en modo fuente), y de `JWPLC_SysConfig` / `JWPLC_SysScreen` si se
   precompilan. Después, el benchmark de compilación en la PC del jefe.
2. Versión del VPP (sigue en 2.1.0-alpha.17) y firma. La firma usa la clave privada de JW Control: se pide permiso antes
   de usarla.
3. Fijar `PLATFORM_VPP_SHA` (y `PLATFORM_DESIGNER_SHA` si cambió el Designer) en
   `.github/workflows/jwplc-edition-prerelease.yml` del editor, con un SHA alcanzable desde `…/main`.
4. Reescribir `ALPHA21_STATUS.md` con su sección «Para retomar».
5. Commits (como k23n0), push y PR de las dos ramas hacia `v2.1.0-alpha.21/JWPLC-Sim/main`.

## 5. Para decidir el jefe

| # | Decisión | Opciones y efecto |
|---|---|---|
| D1 | ¿Cada subida por USB graba también la recuperación? (`boards.txt`, `upload.extra_flags` en la opción `recovery`) | **Sí** (como está en la rama): la recuperación se repara sola y una sola subida por USB deja la placa lista para cargar por red; cada subida por USB tarda ~5,5 s más (12 → ~17,5 s). **No**: una acción aparte «Instalar recuperación» en el editor. |
| D2 | ¿El VPP sale con `package.version` nuevo? | Hoy dice 2.1.0-alpha.17. Una versión nueva permite saber qué VPP tiene instalado cada usuario. |
| D3 | Live Bridge del HMI Designer y `merged.bin` | Su firmware graba la tabla de particiones vieja y `merged.bin` borra la recuperación. Recompilarlos con la tabla nueva, o documentar que no se usen en placas con recuperación. |
| D4 | Seguridad en la red | Modbus TCP va en claro dentro de la LAN. Hoy el PIN protege el historial y la configuración, no la carga (decisión del 08/12: subir por red no pide nada). ¿Se mantiene así? |
| D5 | Depurar por USB en el JWPLC | El VPP tiene el canal USB de depuración apagado (`enabledWhen: false`): Connect solo depura por red. ¿Se habilita? |
| D6 | «Asignar IP» online (P5) | ¿Entra en esta alpha o se deja para después? |
| D7 | WiFi en la recuperación (plan §3.6) | Falta definir de dónde salen el SSID y la clave, y si la antena del JWPLC Basic está habilitada. Planteado para después de F5. |
| D8 | Tamaño de la `factory` | Decidido (10/12): solo dos particiones de programa. Hecho con la ruta 1 y sin `coredump`: `app0` 3,5 MB + `factory` 448 KB (recuperación de 427 056 B), probado en placa: caída a la `factory`, subida por red, restaurar de la microSD y rollback (con la corrección de otadata, §10.5). Detalle en `A21_TCP_FACTORY_MINIMA_20261210.md` §10; la ruta 2 (ESP-IDF, 256–320 KB) queda como opción. |

## 6. Integración con la mejora del HMI y ajustes (2026-12-10)

```text
A21_INTEGRACION_TCP_HMI=PASS                 # unión sin fallos nuevos; Designer y editor probados por el usuario
A21_HMI_AJUSTAR_LIENZO=PASS_PHYSICAL         # npm run dev, usuario 10/12
A21_SYSSCREEN_CONTRASTE=PASS_PHYSICAL        # placa del usuario (COM3) con el VPP firmado de hoy
```

**Rama nueva.** `v2.1.0-alpha.21/JWPLC-Sim/feature/integracion-tcp-hmi`, en los dos repos: sale de
`…/feature/carga-modbus-tcp` y une `…/feature/hmi-mejora-openplc` con un merge (`--no-ff`, sin rebase). Commits de la
unión: platform `79c9fc32` (padres `03cecaae` + `6d1e5936`), editor `178afb973` (padres `53e32caac` + `80cb98057`). Al
fusionar su PR se borran las dos ramas de origen. El editor aún no tiene `v2.1.0-alpha.21/JWPLC-Sim/main` en el remoto:
la crea el jefe antes del PR del editor.

- Conflictos (solo platform, Designer): `poc/service-worker.js` (`CACHE_NAME`) y `poc/desktop.html` (`?v=` de
  `designer-openplc-host.js`, que las dos ramas cambiaron). Se resolvieron con valores nuevos para que el navegador no
  use una copia vieja.
- `[ejecutado]` editor: `tsc --noEmit` limpio, `eslint` sin errores, Jest de HMI, pestañas y JWPLC 22 suites / 248
  pruebas.
- `[ejecutado]` Designer, `tests/run-all.cjs` en Windows (Chrome por Playwright, copia con finales LF) sobre la unión y
  sobre cada rama por separado: la unión tiene los mismos 8 FAIL que `carga-modbus-tcp` (`agent-cli`, `bar-host-sim`,
  `codegen-smoke`, `event-log-inspector`, `icon-host-sim`, `icon-smoke`, `inspector-smoke`, `value-format-parity`);
  ninguno nuevo. `menu-smoke` falla solo en `hmi-mejora-openplc` y pasa en la unión. Las pruebas del Designer en
  OpenPLC (`openplc-host`, `openplc-bindings`, `openplc-embedded`) pasan. Esos 8 fallos quedan por revisar aparte (al
  menos `nm` y los finales de línea son del entorno de esta PC).

**JW HMI: «Ajustar lienzo» se mantiene** (`poc/app.js`, `poc/styles.css`). Antes el zoom se calculaba solo al pulsar el
botón y al cambiar la ventana; al ocultar la barra lateral de OpenPLC o un panel del Designer el lienzo quedaba con el
zoom viejo. Ahora:

- «Ajustar lienzo» queda activo (botón en naranja) y un `ResizeObserver` sobre `#canvasViewport` vuelve a ajustar cuando
  cambia el tamaño del visor.
- Lo apaga solo el usuario: zoom (+/−, Ctrl+rueda, selector), desplazar el lienzo, ajustar a la selección.
- `desktop-responsive.js` cambia el zoom por código al pasar de medio a ancho (1290 px): ese cambio (`change` no
  `isTrusted`) ya no apaga el modo y el lienzo se vuelve a ajustar. Era lo que lo «trababa» en la primera prueba.
- `[ejecutado]` prueba en Chrome (9 casos, también `desktop.html` real cruzando de 1200 a 1900 px y de vuelta: zoom
  1,45× → 3,35× → 1,45×, modo activo); `openplc-embedded/bindings/host-smoke`, `menu-smoke` y `codegen-golden` pasan.
  `?v=` de `app.js` y `styles.css` y caché `v37`.

**Pantalla de sistema: fila seleccionada legible** (`JWPLC_SysScreen.cpp`). Con tarjetas y `selectOutlineOnly` la fila
elegida conserva el fondo oscuro y solo lleva el borde turquesa; su texto (`selectText`) era negro y no se leía. Pasa a
blanco. No se tocó `JWPLC_UI_Menu.cpp` (el Designer copia su pintor). `[ejecutado]` en la placa del usuario: se lee bien.

**VPP firmado de nuevo** (`vpp/signature.json`, clave `jwcontrol-2026`, con permiso del usuario; `package.version`
sigue en 2.1.0-alpha.17, ver D2). Salida en `openplc-editor-installers/v4.2.7/out/` (no se versiona).

> Lección: OpenPLC compila con el HAL del **VPP instalado** (`%APPDATA%\open-plc-editor-jwplc\packages\…\hal\`), no con
> el del repo. El VPP instalado era del 08/12 12:58, anterior a C2: un programa subido desde el editor no traía la
> pantalla de sistema ni las FC 0x70/0x71, aunque «Local Development» compile las librerías del repo. Cada cambio del
> HAL exige volver a firmar e instalar el VPP antes de probar desde el editor.
