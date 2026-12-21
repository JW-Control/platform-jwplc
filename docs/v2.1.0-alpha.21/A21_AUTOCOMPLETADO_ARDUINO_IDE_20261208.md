# A21 · Autocompletado del JWPLC Basic en Arduino IDE 2 (08/12/2026)

Rama: `v2.1.0-alpha.21/JWPLC-Sim/feature/autocompletado-arduino-ide` → `v2.1.0-alpha.21/JWPLC-Sim/main`.

```text
A21_AUTOCOMPLETADO_IDE=PASS          [ejecutado] clangd 14.0.0 (el del Arduino IDE 2.3.x) y clangd 22
A21_AUTOCOMPLETADO_GCC_IDENTICO=PASS [ejecutado] salida de xtensa-esp32-elf-g++ -E idéntica antes/después
A21_AUTOCOMPLETADO_PLACA=PENDING     [no verificado] mirar el IDE real en la PC de Jeykco
```

## 1. Qué pasaba

En Arduino IDE 2.3.10, con la placa JWPLC Basic, `digitalWrite(` mostraba
`__builtin_constant_p(...) -> int` y no sugería los pines. En el JWPLC Sim la misma
línea muestra la firma con su ayuda y ofrece `Q0_0…Q0_7` y luego `HIGH/LOW`.

Causa [visto + ejecutado]:

1. El editor del Arduino IDE es **clangd 14.0.0** (fijo en `arduino-ide-extension/package.json`).
   No se le puede añadir un proveedor propio como el del Sim (`app/renderer/completion.js`).
2. En el core, `pinMode`, `digitalWrite` y `digitalRead` son **macros** (alpha.17) para
   que GCC rechace `digitalWrite(I0_0, …)` al compilar con `static_assert`. Dentro de los
   argumentos de una macro, clangd muestra la firma de la primera llamada que encuentra en
   la expansión: `__builtin_constant_p(pin)`.
3. clang no conoce el Xtensa: sin `__XTENSA__`, los headers de ESP-IDF tomaban la rama
   RISC-V y faltaba `riscv/rv_utils.h` (error fatal en el análisis).
4. Los pines, `HIGH` y `LOW` no tenían comentario de documentación (`///`), así que la
   lista no mostraba descripción.

## 2. Qué se cambió

Todo va bajo `JWPLC_VISTA_EDITOR`, que se define al inicio de `Arduino.h` solo si el
compilador es clang, C++, `JWPLC_BASIC` y no `JWSIM`. **GCC no entra en ninguna rama
nueva**: el binario de la placa no cambia y el `core.a` precompilado no se regenera.

| Archivo | Cambio |
|---|---|
| `cores/jwcontrol/Arduino.h` | Define `JWPLC_VISTA_EDITOR` y `__XTENSA__` para clangd. En esa vista, `pinMode/digitalWrite/digitalRead` son funciones `inline` documentadas en español; las reglas (I0_x no se escribe, Q0_x no es entrada, GPIO27) son una segunda declaración `unavailable` que solo se elige con `enable_if` cuando el pin es constante y rompe la regla. |
| `cores/jwcontrol/esp32-hal-gpio.h` | En la vista del editor, `LOW/HIGH/INPUT/OUTPUT` son `constexpr` documentadas y no se declaran las versiones `uint8_t` de Arduino. |
| `variants/jwplcbasic/pins_is.h` | `///<` en cada `I0_x`, `Q0_x`, `I0_X`, `Q0_X`, `*_COUNT` y `EN_IO` (solo comentarios). |
| `tools/alpha21/probar_clangd.py` | Cliente LSP mínimo para repetir la prueba con el clangd del IDE. |

Por qué no `diagnose_if`: clangd 14 descarta ese aviso cuando el archivo tiene `#line`
(el `.ino.cpp` siempre los tiene). `enable_if` en la función documentada tampoco sirve:
clangd deja de mostrar la ayuda de firma mientras faltan argumentos.

## 3. Resultado con clangd 14 (antes → después)

| Al escribir | Antes | Después |
|---|---|---|
| `digitalWrite(` | `__builtin_constant_p(...) -> int` | `digitalWrite(uint16_t pin, uint8_t valor)` + «Escribe una salida a relé: Q0_0…Q0_7 (o su alias), HIGH (relé cerrado) o LOW (relé abierto)…» |
| `digitalRead(` | `jwplc_digitalRead(uint16_t pin) -> int` | `digitalRead(uint16_t pin)` + ayuda en español |
| `digitalWrite(Q` | Q0_0 en 2.º lugar, detrás de `queueOVERWRITE`; sin descripción propia | Q0_0 primero; cada Q0_x con «Salida a relé N (borne Q0.N)» |
| `digitalWrite(Q0_0, HI` | `HIGH` sin descripción | `HIGH` con «Encendido: relé cerrado (Q0_x) o entrada con señal (I0_x)» |
| `digitalWrite(I0_0, HIGH)` | error del `static_assert` con la macro expandida | «'digitalWrite' is unavailable: JWPLC Basic: I0_x es una entrada; digitalWrite() solo acepta salidas Q0_x» |
| `digitalWrite(Q0_X[i], LOW)`, `digitalWrite(v, HIGH)` | sin error | sin error |

## 4. Límites (clangd, no se pueden cambiar desde el package)

- clangd **no filtra** argumentos por tipo ni por función: tras `digitalWrite(` sin
  escribir nada, la lista trae todo lo visible. Hay que escribir `Q` (o `Q0`) para que
  queden los pines. El Sim sí filtra porque usa su propio proveedor.
- `HIGH/LOW` no se pueden limitar a «solo relé»: son constantes globales de Arduino.
- Ambos puntos se resolvieron el 09/12 (§6): documentación `///` en las librerías y extensión .vsix.

## 5. Cómo repetir

```bash
arduino-cli compile -b jwplc_local:esp32:jwplcbasic --build-path /tmp/b <sketch>
CLANGD=<clangd-14.0.0> QDRIVER=<xtensa-esp32-elf-g++> python3 tools/alpha21/probar_clangd.py \
  /tmp/b/sketch/<sketch>.ino.cpp texto.cpp '[["sig",12,15],["comp",13,16]]'
```

clangd 14.0.0: `github.com/clangd/clangd/releases/download/14.0.0/clangd-linux-14.0.0.zip`.

Con `["espera", 15, 0]` antes de `comp` clangd termina de indexar el preámbulo.

## 6. Segunda parte (09/12): documentación de métodos y extensión .vsix

Pedido de Jeykco (09/12): «¿Es posible hacer la extensión .vsix? También documentar los métodos
de las librerías».

### 6.1 Documentación `///` en las librerías

- 24 clases públicas documentadas en español con `///` (una línea por método, sobrecargas
  incluidas): Buzzer, Buttons, Cloud, Display, Ethernet, Expansion, FRAM, HTTP, IO/RTC (vistas),
  Icons, MDNS, ModbusRTU, ModbusTCP (servidor y cliente), MQTT, NTP, Red, RS485, Runtime, RTC, SD,
  TFT, Web (y `JWPLC_WebVar`), WiFi. Métodos internos: «Uso interno…».
- Solo cambian comentarios (verificado: el diff sin líneas `//` está vacío). No cambia el ABI de
  las librerías precompiladas (TFT, Display, MatrixButtons): no hace falta regenerar `.a`.
- clangd 14 junta un bloque `//` pegado con el `///` de abajo (duplicaba el texto en el hover):
  donde quedó un `//` viejo encima, se separó con una línea en blanco.
- [ejecutado] clangd 14.0.0: hover y ayuda de firma de `JWPLC_WiFi.connect`, `JWPLC_Buzzer.beep`
  en español. GCC: `JWPLC_Web/01.Panel_Basico` y un sketch WiFi+Buzzer compilan.
- Sim: `cli/lib/api-catalog.mjs` lee `///` (une líneas, quita `///<`, y el texto ya no corta la
  declaración en `;` o `(`). Métodos con documentación en el catálogo: 149 → 659 de 659.
  Rama `feature/alpha21` de jwplc-sim.

### 6.2 Extensión `tools/jwplc-arduino-ide-ext/` (JWPLC Autocompletado 0.1.0)

- Proveedor de autocompletado VS Code (Arduino IDE 2 carga extensiones de
  `~/.arduinoIDE/plugins/`). Disparadores `(`, `,` y espacio, que clangd no usa: no duplica listas.
- Lógica en `lib/autocompletado.js`, la misma regla que el Sim: `digitalWrite(` → Q0_x y alias,
  luego HIGH/LOW; `digitalRead(` → I0_x; `pinMode(pin, ` → INPUT u OUTPUT según el pin;
  `JWPLC_Buttons.pressed(` → BTN_*; `JWPLC_IO.input(` → 0…7. Sugerencias primero (`sortText` «!»).
- Solo con FQBN `…:jwplcbasic`, leído de `dankeboy36.vscode-arduino-api` (incluida en el IDE ≥ 2.2).
- `python3 empaquetar.py` arma el .vsix sin npm. Pruebas: `node --test test/extension.test.cjs`
  (vscode simulado, 6/6).
- [no verificado] en el Arduino IDE real: falta la prueba de Jeykco en su PC.

### 6.3 Prueba de Jeykco y versión 0.2.0 (09/12 noche)

- [ejecutado por Jeykco] con `JWPLC Basic (Local)` (`boards.local.txt` con `jwplcbasic.name=JWPLC Basic (Local)`,
  ignorado por git): `digitalRead/digitalWrite` bien, pero tarda en empezar. `JWPLC_ModbusRTU` sin nada.
- Causa: clangd tarda en leer el preámbulo del core (ESP-IDF completo) al abrir un sketch; mientras tanto solo
  sugiere palabras del archivo. `JWPLC_ModbusRTU` no necesita `#include` (lo trae `JWPLC_GlobalPeripherals.h`).
  [ejecutado] clangd 14 sí da sus métodos una vez listo el preámbulo.
- 0.2.0: la extensión lee el catálogo de la API del package de la placa elegida (`lib/catalogo.js`, parser del
  Sim) y ofrece objetos `JWPLC_*` y sus métodos al instante; agrega el `#include` si la librería no viene sola
  (WiFi, Web, MQTT…). Antes pregunta a clangd (`vscode.executeCompletionItemProvider`): si ya trae esos nombres,
  no repite la lista. Pruebas 8/8.
- Instalación: el .vsix no puede viajar en el package (el gestor de placas no instala extensiones del IDE). Va en
  el Setup del HMI Designer, igual que `jwplc-hmi-launcher` (`Build-Vsix.ps1`, `installer.nsh`).
  [no verificado] Setup en Windows: lo arma el workflow `hmi-designer-windows.yml`.

### 6.4 Solo funciones de uso final (20/12, versión 0.3.0)

Pedido de Jeykco: que la lista muestre las funciones finales, no las internas; UI_Widgets queda para el HMI Designer.
- Headers: «Avanzado:» al inicio del `///` de lo que no es del programa final (CRC, tiempos de trama, colas,
  tareas y `begin` que arranca el core, registros crudos de la DWIN, recorte/lotes de la TFT, registros del RTC y
  de la FRAM…). Documentadas también las clases que se declaran en el sketch: `JW_DWIN` (+ transportes),
  `JWPLC_TLSClient`, `JWPLCFile`, `JWPLCDataLog`, clases de `JWPLC_Red`, `JWPLC_TFTSprite`, widgets, `JW_ModbusRTU`
  y `JW_RS485` genéricas (solo comentarios).
- Extensión 0.3.0: oculta lo «Uso interno»/«Avanzado»/generado por el Designer; reconoce variables del sketch de
  las clases finales (`JW_DWIN dwin(...)` → `dwin.`); el parser ignora líneas `#if` (antes salía `defined` como método).
  Ejemplo: `JWPLC_ModbusRTU.` 82 → 60 métodos, `JWPLC_Buttons.` 25 → 9.
- [ejecutado] Pruebas 9/9; clangd 14: hover en español de `JW_DWIN`, `JWPLC_TLSClient`, `JWPLC_UIDigitEditor`.
  GCC: `JWPLC_ModbusRTU/02.ModbusRTU_Master_Read` y un sketch DWIN+TLS+widgets compilan.
- Pendiente de decisión: constructor `JW_DWIN dwin(JWPLC_ModbusRTU, id)` en una línea (hoy son 4 objetos).
