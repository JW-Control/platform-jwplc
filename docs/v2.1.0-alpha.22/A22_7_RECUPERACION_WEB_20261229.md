# A22-7 · Página web de la recuperación — 29/12/2026

Pedido del propietario: con el equipo en recuperación, entrar a su IP desde el navegador, ver la versión actual y las copias de la
microSD, elegir una o cargar un archivo, confirmar y poner el PIN, sin manual.

```text
A22_7_PROTOCOLO_HOST=PASS     (141/141)
A22_7_NAVEGADOR=PASS          (Chromium contra el protocolo real compilado en la PC)
A22_7_PANTALLA_SIM=PASS       (v2 y v3: lista, revisar, pedido de red, carga, error)
A22_7_COMPILA=PASS            (v2 y v3; tamaños abajo)
A22_7_STOP_DESDE_LA_WEB=PASS_SIM  (OK, ESC y vencimiento de 60 s; v2 y v3)
A22_7_PLACA=PASS_PARCIAL      (29/12, commit 43755c3a: PIN propio, carga, restaurar, corte de cable; lo nuevo de la tarde, PENDING)
```

## Uso

`http://<IP del equipo>`: la IP sale en la pantalla (la guardada, DHCP o 192.168.1.250 sin DHCP). PIN → PROGRAMAS → revisar «actual» y
«nuevo» → avance → resultado. Si el programa nuevo no arranca y el equipo vuelve a recuperación, la misma página lo dice.

| | PIN de fábrica | PIN propio |
|---|---|---|
| Ver la lista | libre | PIN |
| Cargar o restaurar desde la web | OK en el equipo | PIN |
| Volver al programa desde la web | libre | PIN |
| Editor por Modbus TCP (502) | OK en el equipo | PIN |

Corregido el 29/12: si el programa nunca había usado la red (sin `jwnet` en la NVS), la recuperación no leía `jwcfg` y trataba el
PIN propio como de fábrica. Visto en placa (v3) y reproducido en el simulador; también afecta a la v2 (su `.bin` se regenera al cierre).

Tras «Volver al programa», la página distingue tres casos con `inicio`, `app` y `rst` de `/info`: el equipo no se reinició, el programa
no arrancó (`app` = 2) o se reinició y volvió a recuperación sin marca de falla (`rst` = `esp_reset_reason()`).

Cable desconectado: el plazo de 15 s del DHCP cuenta desde que hay enlace. Antes contaba desde el arranque y un corte pasaba el equipo a
192.168.1.250 sin volver a su IP (visto en placa; reproducido y corregido en el simulador, también con pedidos a medias).

Desde el 29/12 (propietario) la web y el puerto 502 siguen la misma regla; reemplaza la decisión del 08/12. El editor recibe
`ST_NEED_OK` mientras espera el OK. **[no verificado]** que OpenPLC Editor lo muestre bien: hay que probarlo o adaptarlo con esa parte.

La página rechaza antes de enviar: programas de otra placa, imágenes completas o de bootloader, y archivos que no caben.

## Cómo está hecho

- `rec_http.h/.cpp`: GET `/`, GET `/info` y POST `/api`. `/api` lleva las mismas PDU del editor, cada una con su largo; 60 bloques por
  pedido. La lógica y las reglas de PIN están en `rec_protocol`, iguales para la web y el 502.
- `web/recuperacion.html` → `web/generar_pagina.cjs` → `rec_page.h` (8 868 B comprimida). Sin recursos externos.
- `/api` exige la cabecera `X-JWPLC` y un Host que sea IP: otra página abierta en el navegador no puede mandar órdenes al equipo.
- Hasta 3 conexiones; las que no piden nada se cierran a los 5 s.
- El PIN viaja sin cifrar (HTTP). Es para la red de la planta, no para abrir el puerto a internet.

Pruebas: `node tools/jwplc-recovery/tests/run-host-tests.cjs` y `node tools/jwplc-recovery/tests/web-e2e.cjs [capturas]`.

`JWPLC_Recovery_S3.bin` ya incluye la página. El de la v2 se regenera al cierre.

## STOP: pasar del programa a la recuperación

Regla del propietario (29/12): STOP = todas las salidas apagadas. Se pide en `JWPLC_Web`, pestaña **Programas** (técnico o más, solo por
cable), o en CONFIG › RESTAURAR FIRMWARE.

- Las 8 salidas apagadas desde hace 3 s o más: se detiene al confirmar en la web.
- Alguna salida activa: el equipo pregunta «DETENER EL PLC?» y quién lo pide. OK detiene; ESC o 60 s sin respuesta dejan el programa en
  marcha, y la web dice cuál de los dos fue.
- El OK tiene que ser en la botonera: el de la pestaña Pantalla de la web se rechaza (409) mientras dura la pregunta.
- Detener baja EN_IO (corta las 8 salidas), avisa y reinicia en recuperación. Si el reinicio falla, EN_IO vuelve a su estado.

API interna: `JWPLC_SysScreen.requestStop()`, `stopState()` y `JWPLC_Display.systemAsk()`. Web: `GET /api/programas`, `POST /api/detener`.
El simulador no tiene partición de recuperación: para probarlo se simuló una en una copia temporal.

## Pantalla del equipo

Mismo estilo que CONFIG. PROGRAMAS es la pantalla de inicio: arriba el programa actual (nombre, versión, fecha y hora), debajo las versiones
de la microSD, y la IP en la cabecera. OK revisa «actual» y «nuevo» antes de restaurar; ESC sale al programa. Un pedido de la red muestra qué
versión se pide y desde qué IP, y un error queda en pantalla hasta pulsar OK. Capturas del firmware en el simulador, v2 (3 filas) y v3 (5).

Sin las FreeFonts la recuperación ocupa menos: v2 429 KB, con ~29 KB libres ya incluida la web.

## Falta

Probar en placa lo nuevo (STOP desde la web, OK por el puerto 502, pantallas) y un programa que no arranca. Búsqueda de equipos desde el IDE.
