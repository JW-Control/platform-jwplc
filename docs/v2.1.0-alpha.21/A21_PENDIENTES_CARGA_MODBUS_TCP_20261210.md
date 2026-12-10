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
- `[visto]` Ajustes de la placa reordenados (sin commit todavía):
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
