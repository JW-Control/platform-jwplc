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

Los métodos, la ayuda de firma y la documentación en español de las librerías los
sigue dando clangd con los comentarios `///` del package (alpha.21). La extensión solo
actúa con la placa **JWPLC Basic** elegida (FQBN `…:jwplcbasic`); con otra placa no hace nada.

## Instalar (Windows)

1. Cerrar el Arduino IDE.
2. Copiar `jwplc-autocompletado.vsix` en `C:\Users\<usuario>\.arduinoIDE\plugins\`
   (crear la carpeta si no existe).
3. Abrir el Arduino IDE.

En PowerShell:

```powershell
New-Item -ItemType Directory -Force "$env:USERPROFILE\.arduinoIDE\plugins" | Out-Null
Copy-Item .\jwplc-autocompletado.vsix "$env:USERPROFILE\.arduinoIDE\plugins\"
```

Para quitarla, borrar el `.vsix` de esa carpeta y reabrir el IDE.

## Desarrollo

```bash
cd tools/jwplc-arduino-ide-ext
node --test test/extension.test.cjs   # pruebas con un vscode simulado
python3 empaquetar.py                 # genera jwplc-autocompletado.vsix (sin npm)
```

`lib/autocompletado.js` tiene la lógica (sin dependencia de vscode) y sigue a
`app/renderer/completion.js` de jwplc-sim; `extension.js` la conecta al IDE. La placa
elegida se lee de la extensión `dankeboy36.vscode-arduino-api`, que trae el Arduino IDE
desde la versión 2.2.
