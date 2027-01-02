# A22-5 · Calibración de las entradas analógicas en CONFIG (v3) — 29/12/2026

Pedido del propietario: calibrar cada entrada desde el propio equipo, llenando solo los puntos que se puedan generar.

```text
A22_5_CALCULO_HOST=PASS       (0, 1, 2 y 3 puntos; 24 mA; otro shunt; cero negativo)
A22_5_SHUNT_CONFIG=PASS_SIM     (guarda, sobrevive al reinicio, por entrada, fijo por programa, descartar, recalibrar; falta placa)
A22_5_CONFIG_SIMULADOR=PASS   (registrar, rechazar, guardar, descartar, reiniciar y conservar)
A22_5_COMPILA_V3_V2=PASS
A22_5_FABRICA_SIMULADOR=PASS  (fijar, calibrar encima, volver a fábrica y reiniciar)
A22_5_PLANTILLAS_SIMULADOR=PASS
A22_5_FILTRO_RED_SIMULADOR=PASS (guardar, reiniciar, fijado por el programa, «jwcal» sin cambios)
A22_5_FILTRO_RED_PLACA=PENDING
A22_5_PLACA=PENDING
```

## Uso

CONFIG › AJUSTES DEL PLC › ENTRADAS ANALOGICAS (una sola vista por entrada: propietario, 31/12):

1. Elegir ENTRADA y abrir CALIBRAR: SEÑAL (0-10 V o 0-20 mA) y PLANTILLA. Se parte de la señal que configuró el programa.
2. PUNTOS abre los puntos de esa plantilla (pide el PIN la primera vez). Aplicar la señal, abrir el punto con OK, escribir lo
   que marca el multímetro (arriba/abajo 0,001; izquierda/derecha 0,1) y OK.
3. Repetir con los puntos que se puedan generar y GUARDAR. LECTURA muestra el resultado desde el segundo punto.

Plantillas (propietario, 30/12): 0-10, 0-5-10 (la que sale sin calibrar), 0-2-4-6-8-10, 0-0.3-1-10 y PERSONALIZADO; en corriente,
4-20, 4-12-20, cada 4 mA y PERSONALIZADO. Un punto admite ±1 V o ±2 mA, sin pasar de la mitad de la distancia al vecino.
PERSONALIZADO empieza con dos filas vacías («---») que arrancan en la lectura actual, crece con AÑADIR PUNTO hasta 6 y se llena en
cualquier orden; al guardar se ordena. Elegir otra plantilla no borra nada: ESTADO dice «SIGUE LA ANTERIOR» hasta GUARDAR.

El formato de «jwcal» no cambia: el número de plantilla va en `JWPLC_AICalTable::reserved` (0 = 0-2-4-6-8-10, lo ya calibrado). Si
los puntos no corresponden a la plantilla anotada (tabla cargada por el grabador), se muestran como PERSONALIZADO.

## Cálculo

- Entre dos puntos registrados, recta entre ellos. Con 0, 4 y 20 mA: 2,5 mA usa 0 y 4; 5,6 mA usa 4 y 20.
- Fuera de los puntos sigue la recta de los dos más cercanos (20–24 mA).
- Mínimo 2 puntos (propietario, 29/12, tarde): uno solo corrige el desvío pero no la ganancia. Con uno, ESTADO dice «FALTA 1 PUNTO»,
  GUARDAR lo rechaza y no se aplica. Sin puntos vale el cálculo teórico. Conviene que los dos queden cerca de los extremos de la escala.
- [ejecutado, simulador] Entrada con +1 a +2,5 % de error, puntos 2 V y 8 V: 5,075 V medidos se corrigen a 5,000 V.
- Tensión y corriente tienen tablas separadas por entrada. La de corriente vale solo para el shunt con que se tomó; si el
  programa usa otro, se ignora y ESTADO dice «ERA 500 ohm».
- Corriente sin tabla propia (30/12, pedido del propietario): se aplica la tabla de **tensión** y la corriente sale de dividir
  por el shunt, así que calibrar solo en voltios sirve para 4-20 mA. `JWPLC_AI.shunt()` acepta `AI_SHUNT_250`,
  `AI_SHUNT_500` o el valor medido con el multímetro, con decimales (`249.6`); las tablas de corriente se casan con el
  valor redondeado (no cambia el formato de «jwcal»). La corriente se calcula con el shunt **en paralelo con el divisor de
  120 kΩ** (antes no se compensaba: con 500 Ω leía 0,4 % de menos). Medir el shunt antes de conectarlo al borne.
  El ADS1115 queda siempre en ±2,048 V (antes ±1,024 V con shunt < 300 Ω): con otra ganancia la tabla de tensión no
  valdría para 250 Ω. Con 250 Ω, 20 mA = 0,83 V en el ADC, ~13 600 cuentas (1,5 µA por cuenta).
- **Shunt editable en CONFIG** (pedido del propietario, 02/01/2027). En CALIBRAR con señal en mA, la fila SHUNT se escribe
  cifra por cifra (◄ ► eligen la cifra, ▲ ▼ la cambian), de 10 a 999,999 Ω con 3 decimales, uno por entrada. Se guarda con
  «GUARDAR SHUNT» en NVS «jwai»/«shunt», clave aparte: «cfg» y «jwcal» no cambian de formato. Si el programa llama a
  `JWPLC_AI.shunt()`, manda el programa y la fila queda fija con «(PROGRAMA)». Si cambia el valor redondeado, la tabla de mA
  deja de valer: la confirmación avisa «DEBE RECALIBRAR LOS mA» y ESTADO muestra «ERA xxx ohm». Con el shunt sin guardar no
  se capturan puntos.

Se aplica a `volts()`, `milliamps()`, `value()`, `read()`, `fault()` y `analogRead(AI0_x)`. `JWPLC_AI.calibrated(AI0_1)` dice si
la entrada tiene calibración vigente.

## Un punto se rechaza si

- la señal varió más de 30 mV en el borne durante los últimos 640 ms;
- difiere más de 0,3 V + 10 % de lo escrito (cable en otro borne, shunt distinto);
- queda a menos de 0,2 V de otro punto o en orden inverso.

## Dónde se guarda

NVS, espacio `jwcal`: clave `fab` (fábrica) y clave `ai` (usuario), cada una con las 8 tablas; las lee el core al arrancar. No usa la FRAM. La calibración queda en
la placa Top, pero corrige el ADC de la Bottom: si se cambia la Bottom hay que recalibrar.

En la v2 la sección sigue mostrando «SOLO V3».

## Calibración de fábrica

JW Control calibra el equipo antes de venderlo con `tools/fabrica/Calibracion_AI_V3`: se calibra en CONFIG, se guarda y por el monitor
serie se escribe `FABRICA`. Los puntos pasan a la tabla de fábrica y se imprimen para archivarlos con el número de serie.

Por cada entrada y señal vale la tabla del usuario; si no hay, o es de otro shunt, la de fábrica. «VALOR DE FABRICA» borra solo la
del usuario. ESTADO dice «DE FABRICA», «n PUNTOS» o «SIN CALIBRAR». Cargar un programa por USB o por red no toca ninguna de las dos;
borrar toda la flash elimina ambas, y se recuperan calibrando de nuevo.

## Filtro de red y suavizado (31/12)

En la misma vista ENTRADAS ANALOGICAS, con PIN y un solo GUARDAR:

- **SUAVIZADO**, por entrada: NINGUNO, DEBIL (4, de fábrica), MEDIO (16) o FUERTE (32 muestras).
- **RED (TODAS)**, común porque las entradas comparten el ADS1115: 60 Hz, 50 Hz o RAPIDO. Con 60 o 50 Hz un `esp_timer` despierta
  a `jwplcAI` (núcleo 0, prioridad 4) 8 veces por ciclo de red; esa tarea lee la conversión anterior y arranca la siguiente a
  860 SPS. Con 2 AI son 4 muestras por ciclo y entrada; con 4 AI, 2. Cada muestra del filtro es el promedio de un ciclo entero, así
  que los 60 (50) Hz se anulan; con 4 AI no se anulan los 120 Hz. Si un arranque se atrasa más de 0,5 ms o se pierde, ese ciclo se
  descarta y queda el último valor bueno; sin un ciclo bueno en 1 s la lectura deja de valer. RAPIDO es el modo de siempre.
- Funciones: `JWPLC_AI.mains(AI_MAINS_60HZ)` y `JWPLC_AI.filter(AI0_0, AI_FILTER_MEDIUM)`. Lo que fija el programa manda y CONFIG
  lo muestra como «(PROGRAMA)», sin editarlo.
- NVS: espacio propio `jwai`, clave `cfg`, con versión. No comparte nada con `jwcal`, `jwcfg` ni `jwid`; si falta, vale lo de fábrica.
- De fábrica, `JWPLC_AI_MAINS_DEFAULT` = RAPIDO hasta medir el modo sincronizado en placa; después, 60 Hz (aprobado 31/12). Al
  cambiarlo, los equipos que nunca guardaron esta vista pasan solos a 60 Hz.

El motor de menús admite 4 niveles (`JWPLC_UI_MENU_MAX_DEPTH`, antes 3) y desde el tercero abrevia la ruta: «CONFIG > .. > ANALOGICAS >».

## Teclas en los menús (propietario, 02/01/2027)

Entre menús solo OK avanza y solo ESC retrocede; ◄ y ► no cambian de nivel. Siguen sirviendo al editar (cifra, paso u opción).
Vale para CONFIG y para el objeto MENU del HMI Designer, en v2 y v3.
