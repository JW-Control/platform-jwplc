# Manual de usuario del JWPLC (LaTeX)

Manual para quien programa un JWPLC con OpenPLC Editor, JWPLC Edition. Va aparte de `docs/v2.1.0-alpha.N/`: esas carpetas
guardan planes y bancos de cada alpha; el manual dura entre versiones y se mejora con cada una.

## Compilar

Con MiKTeX o TeX Live, desde esta carpeta:

```bash
latexmk -pdf -outdir=build manual-jwplc-basic.tex
```

El PDF queda en `build/manual-jwplc-basic.pdf`. `build/` no se versiona: el PDF se adjunta a la publicación.

## Estructura

```text
manual-jwplc-basic.tex      archivo principal de un modelo: estilo + datos del modelo + capítulos
comun/estilo.tex            paquetes, colores, cajas (nota, importante), código ST y comandos \ui, \tecla, \codigo
comun/portada.tex           portada con los datos del modelo
modelos/jwplc-basic-esp32.tex   datos del JWPLC Basic (ESP32, 4 MB): versiones, hardware, particiones, límites, banderas
modelos/plantilla-modelo.tex    plantilla para un modelo nuevo (por ejemplo, con ESP32-S3)
capitulos/01..06            capítulos comunes a todos los modelos
apendices/                  códigos de STATUS, modelos y versiones, historial del manual
```

## Varios modelos (ESP32 hoy, ESP32-S3 a futuro)

Los capítulos no nombran un modelo ni escriben sus números: usan los comandos del archivo del modelo
(`\JWmodelo`, `\JWparticionPrograma`, `\JWconexionesMaestroTCP`, …) y sus banderas (`\ifJWrecuperacion`,
`\ifJWethernet`, `\ifJWrsCuatro`, `\ifJWwifi`, …).

Para un modelo nuevo:

1. Copia `modelos/plantilla-modelo.tex` como `modelos/<modelo>.tex`. Reemplaza cada «POR DEFINIR» con lo medido en esa placa:
   particiones, sockets, puertos y versiones. Ningún valor se copia del Basic sin comprobarlo.
2. Copia `manual-jwplc-basic.tex` como `manual-<modelo>.tex` y cambia su línea `\input{modelos/...}`.
3. Si el modelo trae algo nuevo (por ejemplo, Wi-Fi):
   - agrega una bandera en todos los archivos de modelo (`false` en los que no lo tienen);
   - escribe la sección dentro de `\ifJW<bandera> … \fi` en el capítulo que corresponda.
4. Anota el modelo en `apendices/compatibilidad.tex`.

## Cómo se mejora

- Cada versión que cambie lo que ve el usuario agrega o corrige su parte. Al cerrar una versión, súbele la edición:
  `\JWedicionManual` en el archivo del modelo y una fila en `apendices/historial.tex`.
- Solo entra lo probado en la placa o en el editor. Lo pendiente se queda en los documentos de la alpha.
- Los nombres de botones y campos se copian del editor en español o de la pantalla del JWPLC, tal cual.
- Los ejemplos de código se compilan antes de publicarlos (STruC++ y la librería del repo).
- El texto va en español claro, para técnicos y programadores de PLC.
