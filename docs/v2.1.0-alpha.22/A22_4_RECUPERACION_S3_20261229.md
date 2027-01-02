# A22-4 · Recuperación de la JWPLC Basic v3 (ESP32-S3) — 29/12/2026

Es el firmware de Kenyi de alpha.21 (`tools/jwplc-recovery`), compilado también para el ESP32-S3. Rama
`v2.1.0-alpha.22/JWPLC-Sim/feature/placa-v3-s3` (PR #278).

```text
A22_4_COMPILA_S3=PASS          (464 496 B de 1 048 576 B, 44,3 %)
A22_4_PROTOCOLO_HOST=PASS
A22_4_PARTICIONES=PASS         (tools/alpha21/particiones.test.cjs, 13/13)
A22_4_PLACA=PENDING
```

## Qué cambió

- `build-recovery.cjs --placa v3` genera `firmware/JWPLC_Recovery_S3.bin`. Sin `--placa` sigue haciendo la v2.
- `boards.txt`: la opción «Programa 14,9 MB + recuperación por red» graba la recuperación en 0xF00000 en cada subida USB,
  igual que la v2. Con «Programa máximo» no se graba.
- Pantalla de 320×240: red, programa y estado repartidos en el alto disponible, y más filas de historial.
- **Protección nueva entre v2 y v3:** el programa trae en su cabecera el chip para el que se compiló. Si no es el de la
  placa se rechaza en el primer bloque, antes de borrar el programa que tenía. Vale para la carga por red y para restaurar
  desde una microSD que venga de la otra placa.

La v2 compila con la misma protección (427 792 B de 458 752 B), pero `firmware/JWPLC_Recovery.bin` sigue siendo el validado en
placa el 10/12. Se regenera al cierre, con su prueba.

## Pruebas en placa que faltan (v3)

| # | Prueba | Criterio |
|---|---|---|
| R1 | Subir por USB y entrar desde CONFIG › AJUSTES DEL PLC › RESTAURAR FIRMWARE | Abre la recuperación; ESC vuelve al programa |
| R2 | Cargar un programa por Ethernet con `jwrec.mjs` | Termina y arranca el nuevo |
| R3 | Restaurar una versión de la microSD con OK | Arranca la versión elegida |
| R4 | Cargar un programa que se reinicia antes de 5 s | Vuelve a la recuperación |
| R5 | Enviar un programa de la v2 | «imagen invalida o de otra placa» y el programa anterior sigue intacto |
| R6 | 20 cargas seguidas por red, y cargar mientras un SCADA consulta | Sin fallos (pendiente también en la v2) |

R4 necesita que el programa aplace su validación (`verifyRollbackLater()`). Hoy lo hace el HAL de OpenPLC solo con la tabla de
la v2; se agrega la de la v3 con la placa en OpenPLC Editor.
