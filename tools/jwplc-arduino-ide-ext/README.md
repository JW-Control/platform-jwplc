# JWPLC Autocompletado (extensión para Arduino IDE 2)

Suma al autocompletado del Arduino IDE (clangd) los valores que corresponden a cada
argumento en un sketch del **JWPLC Basic**, como hace el editor del JWPLC Sim:

| Escribes | Sugiere |
|---|---|
| `digitalWrite(` | `Q0_0`…`Q0_7` y los alias del sketch (`#define BOMBA Q0_1`) |
| `digitalWrite(Q0_0, ` | `HIGH` (relé cerrado) y `LOW` (relé abierto) |
| `digitalRead(` | `I0_0`…`I0_7` y sus alias |
| `pinMode(Q0_3, ` / `pinMode(I0_3, ` | `OUTPUT` / `INPUT` según el pin |
| `JWPLC_Buttons.pressed(` (y `isDown`, `released`…) | `BTN_LEFT`, `BTN_UP`, `BTN_RIGHT`, `BTN_ESC`, `BTN_OK`, `BTN_DOWN` |
| `JWPLC_IO.input(` / `JWPLC_IO.output(` | `0`…`7` |
| `JWPLC_Mo…` | los objetos del package (`JWPLC_ModbusRTU`, `JWPLC_WiFi`…); si su librería no está incluida, al elegirlo agrega el `#include` |
| `JWPLC_ModbusRTU.` | sus métodos de uso final, con firma y descripción en español |
| `dwin.` (con `JW_DWIN dwin(...);` en el sketch) | los métodos de uso final de esa clase |

Solo se ofrece lo que usa el programa final: los métodos cuya documentación `///` empieza con
«Uso interno» o «Avanzado», o que genera el HMI Designer, no salen en esta lista (clangd los sigue
mostrando cuando termina de cargar, porque en C++ son públicos). Las clases que el sketch declara
y que se ofrecen son `JW_DWIN`, `JWPLC_TLSClient`, `JWPLCFile` y `JWPLCDataLog`
(`CLASES_FINALES` en `lib/catalogo.js`).

Los objetos y métodos salen de los headers del package de la placa elegida (publicado o
`jwplc_local`), así que aparecen desde el primer momento, sin esperar a que clangd termine
de leer el core (al abrir un sketch puede tardar un minuto). Cuando clangd ya trae esa
lista, la extensión no la repite.

La ayuda de firma y la descripción al pasar el mouse las sigue dando clangd con los
comentarios `///` del package (alpha.21). La extensión solo
actúa con la placa **JWPLC Basic** elegida (FQBN `…:jwplcbasic`); con otra placa no hace nada.

## Instalar (Windows)

El Setup del JWPLC HMI Designer la instala sola (junto con el botón «JW HMI»). A mano:

1. Cerrar el Arduino IDE.
2. Copiar `jwplc-autocompletado.vsix` en `C:\Users\<usuario>\.arduinoIDE\plugins\`
   (crear la carpeta si no existe).
3. Abrir el Arduino IDE.

En PowerShell:

```powershell
New-Item -ItemType Directory -Force "$env:USERPROFILE\.arduinoIDE\plugins" | Out-Null
Copy-Item .\jwplc-autocompletado-0.3.0.vsix "$env:USERPROFILE\.arduinoIDE\plugins\"
```

Para quitarla, borrar el `.vsix` de esa carpeta y reabrir el IDE.

## Desarrollo

```bash
cd tools/jwplc-arduino-ide-ext
node --test test/extension.test.cjs   # pruebas con un vscode simulado
python3 empaquetar.py                 # genera jwplc-autocompletado-<versión>.vsix (sin npm)
pwsh ./Build-Vsix.ps1                 # lo mismo en PowerShell (lo usa el Setup del HMI Designer)
```

`lib/autocompletado.js` tiene la lógica, `lib/catalogo.js` lee los headers (copia del
parser de `cli/lib/api-catalog.mjs` de jwplc-sim) (sin dependencia de vscode) y sigue a
`app/renderer/completion.js` de jwplc-sim; `extension.js` la conecta al IDE. La placa
elegida se lee de la extensión `dankeboy36.vscode-arduino-api`, que trae el Arduino IDE
desde la versión 2.2.
