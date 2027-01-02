# A22-18 · CONFIG: entradas analógicas, sesión de PIN y DETENER / ARRANCAR PLC — 02/01/2027

Propuesta P02 y P03.1, revisada y aprobada por el propietario (02/01/2027). Reemplaza la organización de A22_5; el formato de la
calibración (`jwcal`) no cambia.

```text
A22_18_COMPILA=PASS          (v2 y v3; marcos de pila bajo 2048 B)
A22_18_SIMULADOR=PASS        (v3 con 0, 2 y 4 AI, canales fijados por el programa, v2)
A22_18_PLACA=PENDING         (pila de loopTask con CONFIG abierto, STOP con relés reales, guardado tras un corte)
```

## Entradas analógicas (v3)

- La lista muestra el valor en uso de cada entrada. OK abre AI0.x / AJUSTES: tipo, EN USO, shunt (solo en corriente), suavizado
  y un solo GUARDAR. Sin cambios, en su lugar está CALIBRAR de la señal vigente. El filtro de 50/60 Hz va aparte.
- Lo que el programa no fija lo decide CONFIG (de fábrica, 0-10 V). Lo fijado sale como `(PROGRAMA)` y el cursor lo salta. No hay
  compatibilidad con la regla anterior, en que un programa sin `mode()` era siempre de voltaje.
- Todo en un registro con versión: NVS `jwai`/`ch`. Incluye los ohmios exactos con los que se guardó la tabla de corriente, para no
  confundir 247,910 con 248,000.
- Shunt válido si 20 mA × (R en paralelo con 120 kΩ) ≤ 10,5 V: máximo 527 Ω (`JWPLC_AI_SHUNT_MAX_*`).
- Cambiar tipo o shunt requiere STOP. En RUN, GUARDAR ofrece detener el PLC empezando en CANCELAR y conserva el borrador.

## Zonas de la lectura (IDLE y CONFIG)

| Señal | Amarillo | Rojo |
|---|---|---|
| 0-10 V | desde 10,5 V | desde 12 V |
| 4-20 mA (NAMUR NE43) | desde 20,5 mA; entre 3,6 y 3,8 mA | desde 21 mA (`ALT`); 3,6 mA o menos (`ABR`) |

En corriente cuentan también los 10,5 V y 12 V del borne: manda lo que se pase primero.

## Calibración

- Una tabla nueva empieza vacía; la activa sigue en uso hasta GUARDAR TABLA. Cada punto se mide en su propia vista, cifra por cifra.
- Se guarda con todos los puntos de la plantilla, o al menos dos en PERSONALIZADO.
- Los puntos tomados quedan en RAM si vence la sesión o CONFIG se cierra por inactividad. Un reinicio los pierde.

## Acceso

- Candado OP / ADM en la cabecera. El PIN avanza con OK y, al aceptarlo, sigue con lo que se había pedido.
- La sesión dura 120 s sin teclas. Se cierra también al salir, al cambiar el PIN o con SEGURIDAD › CERRAR SESION.
- Cinco PIN errados seguidos bloquean el acceso 60 s; salir y entrar no lo levanta, un reinicio sí. DESCARTAR nunca pide PIN.

## DETENER PLC / ARRANCAR PLC (v2 y v3)

- DETENER: `loop()` y `loop1()` terminan su vuelta (se espera hasta 3 s), las salidas pasan a 0 y `EN_IO` a 0. Pantalla, red,
  Modbus y diagnóstico siguen. El Runtime deja de ejecutar sus bloques y el módulo de expansión apaga sus salidas.
- ARRANCAR: sigue `loop()` sin `setup()`. Las salidas vuelven al valor que tenían; los relés se habilitan tras la primera vuelta.
- Tras un corte de energía el equipo arranca en RUN. Cargar otro programa por la web sí reinicia desde el principio.
- Las tareas que cree el propio sketch no se detienen. Las salidas de equipos Modbus que maneja el sketch quedan como estaban
  hasta que actúe la vigilancia de cada equipo.
- v2: su core va precompilado; las filas aparecen cuando se regenere al cierre de la versión.
- Para otra tarea que ejecute lógica de proceso: no hacerlo mientras `jwplcPlcHold()` sea `true`.
