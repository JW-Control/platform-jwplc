# CLAUDE.md — tools/jwplc-hmi-designer

> **Editor congelado (24/12/2026).** El editor visual (`poc/`) se mudó a JWPLC IDE
> (`JW-Control/jwplc-ide`, `app/renderer/hmi/`) y desde ahí se desarrolla: es una
> función del IDE, no un programa aparte. Aquí quedan, sin cambios nuevos, la CLI
> `jwhmi`, el esquema, los ejemplos y la copia de `poc/` que usan la CLI, el
> OpenPLC Editor y el lanzador del Arduino IDE. No se publican nuevos instaladores
> del Designer suelto; la app Electron y sus workflows se retiran más adelante.

Contexto local del HMI Designer. Lee primero `/CLAUDE.md` (reglas globales) y
`docs/v2.1.0-alpha.15/ALPHA15_STATUS.md` (estado vivo).

## Qué es

Editor visual (HTML/JS sin framework ni bundler, empaquetado con Electron) que
diseña páginas para la TFT ST7789 320x170 del JWPLC Basic y genera
`JWPLC_HMI_Generated.h` contra `JWPLC_Display` / `JWPLC_UI` / `JWPLC_TFT`.

App de escritorio en Windows: `Generar-e-Instalar-App-Escritorio.cmd` (pipeline unificado de build Electron + instalador en `scripts/Install-DesktopApp.ps1`). `electron/main.js` y `preload.cjs` van dentro del .exe: un cambio ahí exige volver a
generarlo. `poc/` se sincroniza al abrir (`electron/bootstrap.js`).

Entrada real de la app: `poc/desktop.html` (Electron carga
`desktop.html?app=...`, ver `electron/main.js`). `desktop.html` hace `fetch`
de `index.html` e inyecta los scripts en orden.

## Orden de carga de módulos (importa)

```text
index.html:      designer-cp437 -> gfx-classic-font -> designer-fonts-data -> designer-fonts -> designer-value-format -> designer-codegen-core -> designer-icon-catalog -> designer-icons-core -> app -> ux-foundation -> designer-codegen
ux-foundation:   designer-color-editor -> designer-bool -> designer-bar -> designer-zone-indicator -> designer-field-inspector -> (designer-menu, designer-icons, designer-idle) -> designer-field-visibility -> designer-pages -> designer-flasher -> designer-live
field-visibility: designer-inspector-state, designer-pixelmap-compat -> designer-pixelmap -> designer-pixelmap-stability
desktop.html:    designer-project, designer-native-project, designer-project-integration-fix, designer-openplc-host -> designer-openplc-bindings -> designer-openplc-embedded (sólo modo OpenPLC),
                 designer-pixelmap-workbench/-optimizer/-codegen-guard, desktop-responsive,
                 designer-sketch-guide -> designer-sketch-menu
```

Varios módulos se "enganchan" a otros con `setInterval` hasta que existe la
API global y luego **envuelven** funciones (`original = ...`). El header C++
final se construye por capas de `.replace()`/`indexOf()` sobre texto y se lee
del DOM (`#codeOutput`) en `designer-project.js:generatedHeaderText`.
Cualquier cambio de un marcador de texto puede romper otra capa.

## APIs globales

```text
window.JWPLCHMIEditor     app.js            modelo (fields, pages, selección, historial, render)
window.JWPLCHMICodegen    designer-codegen  validateIdentifiers, getPageSymbols, refresh
window.JWPLCHMIBar/Bool   designer-bar/bool inspectores y codegen por tipo
window.JWPLCHMIPages      designer-pages    pestañas, NAV_BAR, layout de navegación
window.JWPLCHMIPixelMaps  designer-pixelmap capas Pixel
window.JWPLCHMIProject    designer-project  serialize/apply/open/save/linkSketch/updateGeneratedHeader
window.JWPLCHMILive       designer-live     Live Preview WebSerial (JWH1/JWH2, 921600)
window.JWPLCHMIFlasher    designer-flasher  flasheo del Live Bridge en un clic (esptool-js de esptool-bundle.js + poc/firmware/)
window.JWPLCHMIIdle       designer-idle     Proyecto · Pantalla y arranque (IDLE) -> patchHeader en jwplcHMISetup
window.JWPLCHMISketchMenu designer-sketch-menu    «Escribir en sketch» (header + .jwhmi) y menú «Sketch: nombre ▾»
window.JWPLCZoneIndicator designer-zone-indicator indicador A1 de Apariencia (contorno + ▶ + regla; campos y MENU)
window.JWPLCColorEditor   designer-color-editor   editor de color fijo de Apariencia (campos, MENU, BAR); sin <input type=color>
window.JWPLCIconCatalog   designer-icon-catalog   catálogo de iconos GENERADO por icons/build-catalog.cjs (no editar a mano)
window.JWPLCIconsCore     designer-icons-core     ICON puro (decodificar 4 bpp, tamaños, assets C++, setter); también en node
window.JWPLCHMIIcons      designer-icons          panel «Iconos» (izquierda), inspector ICON, iconAssets del .jwhmi
window.JWPLCSketchGuide   designer-sketch-guide   JWPLC_HMI_LEEME.md: sketch base leído del header (puro, también en node)
window.JWPLCCp437         designer-cp437          Unicode <-> cp437 de la fuente GLCD (lienzo y literales C++); gemelo de utf8ToGlcd
window.JWPLCValueFormat   designer-value-format   formato de VALUE (número, miles, duración, fecha/hora); gemelo de JWPLC_UI_Format.cpp
```

## Flujo con el sketch (Alpha15)

- «Generar C++» está oculto (`#generateButton` sigue en el DOM: varios módulos cuelgan de su clic, y
  todos también de `#contractTab`). El panel «Código generado» muestra el header.
- «Escribir en sketch» (`#updateHmiButton`) escribe `JWPLC_HMI_Generated.h` y `<sketch>.jwhmi` con una
  sola confirmación, y además `JWPLC_HMI_LEEME.md` (guía con el sketch base; sólo reemplaza una guía que
  empiece con `GUIDE_MARK`). **El `.ino` del usuario nunca se escribe.** «Sketch: nombre ▾» abre el menú: Abrir HMI del sketch · Abrir en Arduino IDE ·
  Abrir carpeta · Cambiar sketch…; al vincular un sketch con `.jwhmi` pregunta si abrirlo.
- `designer-sketch-menu.js` toma esos clics en fase de captura en `document` (otros módulos clonan los
  botones). Escritorio: IPC `read-project`, `open-sketch-ino`, `open-sketch-folder`, `write-guide` en
  `electron/main.js` + `preload.cjs`. Navegador: `linkedFileExists/readLinkedFile/writeLinkedFile` de
  `designer-project.js`. Tests: `tests/sketch-menu-smoke.cjs` (simula `JWPLCHMINative`) y
  `tests/sketch-guide.test.cjs` (compila el sketch base de la guía contra cada golden). Una app generada
  antes de `write-guide` escribe header y `.jwhmi` y avisa que regenere la app para la guía.

- Apertura desde el Arduino IDE (extensión `arduino-ide-launcher` 0.1.8): pasa la carpeta del sketch activo
  por argumento o por `jwplc-hmi://open?sketch=…`. `electron/main.js` (`extractSketchPathFromArgv`, también en
  `second-instance`) vincula el sketch y `designer-native-project.js` carga su `.jwhmi`; si el diseño en
  pantalla tiene cambios sin guardar (`JWPLCHMIProject.isDirty()`), pregunta antes de reemplazarlo. Abrir la
  app sin sketch empieza sin vínculo. «Desvincular sketch»: IPC `unlink-sketch`.

## Modo OpenPLC (contrato `jwplc-hmi-host/1.1`, 24/10/2026)

- OpenPLC (openplc-editor `src/main/modules/hmi-designer/`) abre `poc/desktop.html?host=openplc` con
  `window.JWPLCHMIHost` (`mode: 'openplc'`, `listVariables`) y un `JWPLCHMINative` reducido: el «sketch» es la
  carpeta `hmi/` del proyecto. Contrato: `docs/v2.1.0-alpha.14/A14_F3_CONTRATO_HMI_OPENPLC_20261017.md` §7.
- `designer-openplc-host.js`: selector «Variable PLC» y `plcBinding`. `designer-sketch-menu.js`,
  `designer-native-project.js`, `designer-project-integration-fix.js` y `desktop-responsive.js` miran
  `JWPLCHMIHost.mode`: «OpenPLC: <proyecto> ▾», «Actualizar HMI», sin guía `JWPLC_HMI_LEEME.md`, «Nuevo» no
  desvincula. Un texto nuevo del botón del sketch va en los cuatro con la misma regla (si no, parpadea).
- Desde 1.4 (27/10/2026) hay dos páginas: la **ventana** con el Designer completo (`?host=openplc`) y la **pestaña**
  «HMI Designer» de OpenPLC (`<webview>`, `?host=openplc&view=enlaces`), una vista recortada:
  `designer-openplc-bindings.js` oculta dibujo, «Nuevo/Abrir/Actualizar HMI», Live, código y las pestañas
  Diseño/Técnico; un clic sólo selecciona; «Abrir HMI Designer para diseñar» → `JWPLCHMIHost.openEditor()` (reabre la ventana tras cerrarla); con la ventana abierta
  (`onEditorWindow`) queda en sólo lectura. `designer-openplc-host.js` informa los cambios sin guardar (`setDirty`) y
  vuelve a pedir las variables con `onVariablesChanged`. Contrato §9–§10.
- Desde 1.5 (07/12/2026) la pestaña lleva el Designer **completo y compacto** (`?host=openplc&view=editor`,
  `designer-openplc-embedded.js`): sin marca, versión, «Nuevo/Abrir/Guardar», tema ni «Vista Previa»; OpenPLC ya no abre
  la ventana si el Designer trae ese archivo (si no, sigue la 1.4). Contrato §11.
- Tests: `tests/openplc-host-smoke.cjs` (ventana, simula el preload de OpenPLC), `tests/openplc-bindings-smoke.cjs`
  (vista de enlaces) y `tests/openplc-embedded-smoke.cjs` (Designer en la pestaña).

## Live Bridge: flasheo en un clic (André, 2026-10-20)

- Plan e informe: `PLAN_LIVE_BRIDGE_FLASHER.md`, `INFORME_CAMBIOS_FLASHER.md`.
- «Conectar JWPLC» envía `JWH?`; sin `JWHMI_LIVE_READY 1` en 2,5 s abre el modal de `designer-flasher.js`.
  El modal avisa que **el flasheo reemplaza el programa del PLC**. También está el botón
  «⚡ Flashear Live Bridge» del panel Diagnóstico.
- Firmware en el **formato de exportación del package** («Exportar binario compilado»):
  - `poc/firmware/jwplc.esp32.jwplcbasic/` con los nombres que deja el package (`JWPLC_HMI_Live_Bridge.ino.*.bin`
    y `boot_app0.bin`);
  - su `flash_args`, que es el manifiesto: `designer-flasher.js` (`parseFlashArgs`) graba esas partes en esas
    direcciones (0x1000/0x8000/0xE000/0x10000) con `flash-mode/freq/size keep`, igual que la subida del package;
  - partición `jwplc_max_app_4mb`; sin borrado de flash, así que la NVS queda intacta.

  No escribir un manifiesto a mano.
- Binarios desde la fuente: `tools/alpha15/build_live_bridge_firmware.sh [--install]` (compila el `.ino` de
  `firmware/JWPLC_HMI_Live_Bridge/` con `jwplc_local`, deja la misma carpeta y la compara con el repo). Un binario
  nuevo se prueba en la placa antes de publicarlo. Test: `tests/live-bridge-flasher.test.cjs`, que también
  verifica la tabla de particiones contra el `.csv` del package.

## Patrón de inspector objetivo (Propuesta 2 de BAR)

Reglas de UX/UI completas (Apariencia, botonera, capturas obligatorias): skill del repo
`.claude/skills/hmi-designer-ux/SKILL.md` (cualquier agente puede leerlo como guía).

Referencia: `poc/designer-bar.js`.

- Pestañas principales: **Diseño / Datos / Técnico**.
- Diseño en sub-pestañas: **Forma / Contenido / Apariencia / Ubicación**.
- Opciones como **tarjetas visuales clicables** (`bar-visual-btn`, `bar-card`),
  no como selects ni celdas numéricas cuando la opción es enumerable.
- Mostrar sólo los controles de la variante elegida.
- **No ofrecer en la UI una opción que el firmware no pueda dibujar.**

Estado de adopción por tipo: ver `ALPHA15_STATUS.md` (§Inspector).

- TEXT/VALUE/BOOL: `designer-field-inspector.js`. Escribe en los inputs viejos (`#fieldX`,
  `#fieldLayout`…) y dispara `input`/`change`; no tocar el modelo directo (perdería historial).
- BAR: Apariencia con mini-modelo e indicador A1 (`#barAppMini`, `syncBarMini`); los controles de color
  anteriores quedan ocultos en `#barAppLegacyCard`. `applyFirmwareCaps()` en `designer-bar.js` normaliza el modelo a lo que dibuja
  `JWPLC_UIBarField`; al habilitar una variante en firmware, quitarla de ahí y de `closeBarInspector()`.
- Paridad BAR lienzo/TFT y comportamiento del inspector: `tests/inspector-smoke.cjs`.
- MENU: `designer-menu.js` (modelo, pintor, codegen puro `generate()`, inspector propio
  `#menuInspectorSection`). El pintor replica `JWPLC_UI_Menu.cpp` línea por línea: si cambias uno,
  cambia el otro y corre `tests/menu-smoke.cjs` (compara píxel a píxel con el firmware en host).
  `nodes`/`colors` se reemplazan (copy-on-write): el historial copia los campos de forma superficial.
- ICON (`JWPLC_UIIconField`, firmware `JWPLC_UI_HAS_ICON`): imagen por estado (BOOL 2 o `uint8_t` hasta 8),
  4 bpp con paleta de 16 RGB565 por estado, índice 0 transparente (toma el fondo del campo), etiqueta opcional.
  Cuenta en el límite de 32 campos. Iconos: `icons/library.cjs` (dibujo vectorial rasterizado) →
  `node icons/build-catalog.cjs` regenera `poc/designer-icon-catalog.js` e `icons/catalogo.png` (`--check` en CI).
  Biblioteca: botón «Iconos» de la barra del lienzo (`#iconToolBtn`, menú `#iconDropdownMenu`). «Sin fondo»
  (`transparentBackground`): no pinta lo transparente en todos los estados (`alwaysTransparentMask` == `iconAlwaysTransparent`).
  El `.jwhmi` guarda `iconAssets` (bitmaps usados) para abrir proyectos con iconos que ya no estén en el catálogo.
  Paridad lienzo/firmware: `tests/icon-smoke.cjs` (+ `tests/icon-host-sim.cjs` para el firmware solo).

## Sistema de temas y diseño visual (Tokens de diseño)

Documentación completa: `docs/v2.1.0-alpha.17/A17_HMI_TEMAS_DESIGN_TOKENS_20261103.md`.

- **Fuente de verdad:** Las primeras 53 líneas de `poc/styles.css` definen los tokens semánticos en `:root` (tema oscuro por defecto) y `html.theme-light, body.theme-light` (tema claro).
- **Lienzo TFT ST7789:** El lienzo de simulación (`#tftCanvas`, 320×170 px) permanece estrictamente en `#000000` en ambos temas para reflejar con fidelidad la pantalla de hardware.
- **Regla para nuevas características y componentes:**
  - **Prohibido** usar colores hexadecimales rígidos (`#dce9f1`, `#0d1820`, etc.) o estilos en línea `style="color:..."` en HTML/JS.
  - Usar siempre tokens semánticos: `var(--bg)`, `var(--panel)`, `var(--panel-2)`, `var(--panel-3)`, `var(--panel-inset)`, `var(--line)`, `var(--text)`, `var(--text-heading)`, `var(--muted)`, `var(--orange)`, `var(--orange-soft)`, `var(--cyan)`, etc.
  - Al usar estos tokens, cualquier nuevo componente hereda soporte automático e instantáneo para ambos temas sin necesidad de reglas de override adicionales en `designer-light-theme.css`.

## Reglas del codegen (A15-1..A15-3)

- Gráfica estática (figuras, RAW_TEXT, NAV_BAR) -> `jwplcUIPageEnter()`; `jwplcUIUpdate()`
  sólo setters. El runtime llama `jwplcUIPageEnter` con el bus tomado, tras `fillScreen` y
  antes de dibujar los campos.
- Acceso TFT: `JWPLC_TFTClass &tft = JWPLC_Display.tft();` (no existe `getTFT()`).
- Elipse/triángulo: helpers `jwplcHMI*` (STATIC_HELPERS) que usan los métodos nativos de
  `JWPLC_TFT` >= 0.2.0 y un respaldo para 0.1.0 (`JWPLC_HMI_TFT_NATIVE_SHAPES`).
- Fuentes: GLCD + FreeFonts vía `JWPLC_TFT` 0.3.0 (`setFont/drawString`), siempre dentro de
  `#if JWPLC_HMI_TFT_FONTS` con respaldo GLCD.
- BAR lineal: horizontal o vertical, sólida o por bloques, con degradado, radio, borde y grosor (`JWPLC_UIBarConfig`). `colorEnd` 0 significa sólido: el negro final se emite como `0x0001`. BAR circular: `JWPLC_UICircularField`, sin degradado.
- Ids de página siempre contiguos `0..N-1` (`deletePage` renumera; abrir normaliza).
- NAV con pestañas (todos los estilos salvo «Contador»), pestaña de la página actual en tres estados:
  no posicionada (estilo inactivo) · posicionada (selector, fondo de acento; una página blanca va en
  gris) · seleccionada (OK, fondo blanco + doble marco hacia adentro de 1 + 1 + 1 px, si mide ≥ 9 px).
  `paintNavBar(painter, layout, cfg, state)` marca cada pestaña con `painter.mark`; el codegen separa la
  activa en `jwplcDrawPageNavTab(page, selecting)` y emite `jwplcUIPageModeChanged()`, que el firmware
  llama al pasar del selector al contenido y al volver. El lienzo sigue `JWPLCHMIPages` `navigationMode`
  (tarjeta «Pestaña de la página actual» del inspector). Color de cada pestaña: editor fijo bajo la lista de «Páginas»
  (`setPageMetadata(page, {color}, {commit:false})` en vivo, `{commit:true}` al soltar).
- NAV_BAR existe sólo si hay un objeto NAV_BAR visible. Estilo `counter`: no se dibuja barra; el
  firmware pinta el NN/TT (`setPageIndicator(true, x, y)`). Barra con pestañas: `setPageIndicator(false)`.
- Márgenes de campo: arriba/izquierda 3 fijo; derecha/abajo `max(3, escala + 1)` (celda 6×8 + marco),
  igual en `JWPLC_UI.cpp`, `app.js` y `designer-bar.js`; `tests/inspector-smoke.cjs` "MARCO" lo vigila.
- Formato de VALUE (Alpha15 I1): `poc/designer-value-format.js` y `JWPLC_Display/src/JWPLC_UI_Format.cpp`
  producen el mismo texto (muestra, desborde, valor); si cambias uno, cambia el otro y corre
  `tests/value-format-parity.cjs`. Duración y contadores con miles declaran `uint32_t`/`int32_t`.
- VALUE de fecha/hora (I2, `valueKind: 'DATETIME'` → `JWPLC_UIDateTimeFormat`): sin variable ni setter
  (`JWPLCHMICodegenCore.isClockField`); el firmware lo llena desde el RTC en `pollClockFields()`.
- BOOL «Piloto» (`boolStyle: 'PILOT'` → `JWPLC_UIBoolPilot`): círculo de 7 × escala con `fillCircle`
  de TFT_eSPI (`app.js:fillBufferCircle`, misma rutina).
- Texto en la TFT (Alpha15 I3): todo literal C++ de texto pasa por `JWPLCCp437.cppEscape` (octal, nunca
  `\xNN`); el lienzo dibuja con `glyphFor(Unicode)`. TFT_eSPI usa `cp437(false)`: glifo > 176 se envía como
  byte − 1 (`°` → 0xF7). Variables TEXT: `2 × capacidad + 1` bytes (UTF-8).
- Capas: `layerOrder` menor = más al frente; la estática se emite en orden descendente. El lienzo
  (`composeFramebuffer`, BAR en `render`) dibuja ordenando por `layerOrder`, nunca por el orden del arreglo
  (los objetos nuevos se agregan al final con el `layerOrder` más bajo).
- Definición C++ de cada campo: `poc/designer-codegen-core.js` (puro, también en node). `app.js`
  emite TEXT/VALUE; BOOL/BAR salen como `JWPLC_UITextField` provisional que reemplazan sus capas.
- Tras tocar el codegen: `node tests/codegen-golden.cjs` (salida byte a byte) y
  `node tests/codegen-smoke.cjs`. Un cambio intencional: `--update` y revisar el diff.
- Tras tocar JS/CSS: subir el `?v=` del archivo tocado (hoy 1793801300; `designer-codegen` y `designer-sketch-guide` 1793801800; `designer-icons-core` 1793801900; `ux-foundation` y `designer-icons` 1793802000; `designer-native-project`, `designer-project-integration-fix` y `designer-sketch-menu` 1793802100; `designer-openplc-host` 1793802500; `designer-openplc-bindings` 1793802600; `app`, `designer-bar`, `designer-bool`, `designer-field-visibility`, `designer-pages`, `designer-pixelmap-optimizer` y `desktop-responsive` 1793802300; `styles.css`, `designer-fonts`, `designer-field-inspector`, `designer-menu` 1793803100) en
  `index.html`/`desktop.html`/`ux-foundation.js`/`designer-field-visibility.js` y `CACHE_NAME` en
  `service-worker.js` (hoy `jwplc-hmi-designer-a17-v2`).
- Versión visible: `2.1.0-alpha.17` (título, `.brand-badge`, `.gate` de la barra de estado, panel «Estado»,
  `electron/package.json`). El comentario `// API pública JWPLC_UI · Alpha11 A11-4` del header generado es un
  marcador interno de las capas del codegen: no cambiarlo.

## Proyectos por JSON (agentes, sin UI)

- CLI `cli/jwhmi.cjs` (`validate`, `preview`, `check`, `build --sketch`, `icons`): normaliza la forma corta, valida,
  y genera el header con el Designer real en Chromium headless (byte a byte igual que «Escribir en sketch»).
  Guía: `agent/GUIA_AGENTES.md`; ejemplos: `examples/`; skill del repo `hmi-designer-proyectos`.
- `cli/lib/spec.cjs` es la fuente del formato (esquema `schema/jwhmi.schema.json` y `agent/REFERENCIA_JWHMI.md`
  se generan con `node cli/jwhmi.cjs schema`). Una propiedad o enumerado nuevo del Designer va también ahí;
  `tests/agent-cli.test.cjs` compara la spec con lo que crea el Designer.

## Probar sin hardware

```bash
for f in poc/*.js; do node --check "$f" || echo "FAIL $f"; done
node tests/codegen-smoke.cjs            # genera headers y los compila contra el package
node tests/fonts-resolver.test.cjs      # familias tipográficas, variantes contextuales y alturas px
node tests/value-format-parity.cjs      # formato de VALUE: JWPLC_UI_Format.cpp real vs Designer
node tests/inspector-smoke.cjs          # inspector TEXT/VALUE/BOOL/BAR + paridad BAR
node tests/menu-host-sim.cjs            # MENU: JWPLC_UI_Menu.cpp real en host (g++)
node tests/menu-smoke.cjs               # MENU: Designer + paridad lienzo/firmware + header
node tests/icon-catalog.test.cjs        # catálogo de iconos al día y dentro de los límites
node tests/icon-host-sim.cjs            # ICON: JWPLC_UI.cpp real en host (g++)
node tests/icon-smoke.cjs               # ICON: Designer + paridad lienzo/firmware + header
node tests/sketch-menu-smoke.cjs        # Escribir en sketch + menú del sketch
node tests/sketch-guide.test.cjs        # guía JWPLC_HMI_LEEME.md + su sketch base compila
node tests/openplc-host-smoke.cjs       # Designer dentro de OpenPLC (puente 1.1 simulado)
node tests/live-bridge-flasher.test.cjs # flasheador Live Bridge: manifiesto, binarios ESP32, integración
node tests/agent-cli.test.cjs           # CLI para agentes: spec, validación, golden, ejemplos, build
cd poc && python3 -m http.server 8765 --bind 127.0.0.1   # abrir /desktop.html
```

En Playwright: `window.JWPLCHMIProject.serialize()/apply()` para cargar un
proyecto; para leer el header, clic en `#contractTab` y leer `#codeOutput`
sin selección activa.
