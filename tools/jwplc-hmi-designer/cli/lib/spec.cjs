// Especificación del formato .jwhmi (JWPLC_HMI_PROJECT v1) para agentes y CLI.
//
// Fuente única de verdad de: el esquema JSON (schema/jwhmi.schema.json), la
// referencia en Markdown (agent/REFERENCIA_JWHMI.md), la normalización y la
// validación de cli/jwhmi.cjs. `node cli/jwhmi.cjs schema` regenera los dos
// archivos; tests/agent-cli.test.cjs verifica que estén al día y que los
// valores por defecto coincidan con los que crea el Designer.
//
// Cada propiedad: { kind, desc, default?, enum?, min?, max?, required?, internal? }
//   kind: int | number | bool | string | color | symbol | enum | object | array | any
//   default: valor que pone la normalización cuando falta (lo que crea el Designer).
//   internal: el Designer la guarda pero no hace falta escribirla (no se documenta en la guía).
'use strict';

const SCREEN = Object.freeze({ width: 320, height: 170 });
const LIMITS = Object.freeze({ pages: 16, viewsPerPage: 8, fields: 64, totalObjects: 256, pixelMaps: 16, menus: 4, menuNodes: 64, menuDepth: 3, popups: 12, nameLength: 48 });

// Colores con nombre (RGB565). Los ocho primeros son la paleta del Designer;
// el resto, los TFT_* de TFT_eSPI más comunes.
const NAMED_COLORS = Object.freeze({
  BLACK: 0x0000, WHITE: 0xFFFF, RED: 0xF800, GREEN: 0x07E0, BLUE: 0x001F, CYAN: 0x07FF, YELLOW: 0xFFE0, ORANGE: 0xFD20,
  NAVY: 0x000F, DARKGREEN: 0x03E0, DARKCYAN: 0x03EF, MAROON: 0x7800, PURPLE: 0x780F, OLIVE: 0x7BE0,
  LIGHTGREY: 0xD69A, DARKGREY: 0x7BEF, GREY: 0x8410, MAGENTA: 0xF81F, PINK: 0xFE19, GREENYELLOW: 0xB7E0, BROWN: 0x9A60, GOLD: 0xFEA0
});

const FONTS = Object.freeze(['GLCD', 'FONT2', 'FONT4', 'FONT_16', 'FONT_26', 'FONT_7SEG_48', '7SEG_48',
  ...['SANS', 'SERIF', 'MONO'].flatMap((f) => [9, 12, 18, 24].flatMap((pt) => [`${f}_${pt}`, `${f}_BOLD_${pt}`]))]);

const int = (min, max, desc, extra = {}) => ({ kind: 'int', min, max, desc, ...extra });
const num = (desc, extra = {}) => ({ kind: 'number', desc, ...extra });
const bool = (desc, extra = {}) => ({ kind: 'bool', desc, ...extra });
const str = (desc, extra = {}) => ({ kind: 'string', desc, ...extra });
const color = (desc, extra = {}) => ({ kind: 'color', desc, ...extra });
const oneOf = (values, desc, extra = {}) => ({ kind: 'enum', enum: values, desc, ...extra });

// --- Propiedades comunes ------------------------------------------------------

const BASE = {
  type: { kind: 'string', desc: 'Tipo de objeto.', required: true },
  name: str('Nombre visible en la lista de objetos del Designer (no llega al C++).'),
  id: { kind: 'symbol', desc: 'Identificador C++ del objeto (único en el proyecto). Si falta se genera FIELD_<TIPO>_<n>.' },
  page: int(0, LIMITS.pages - 1, 'Página (id) donde se dibuja.', { default: 0 }),
  pages: { kind: 'array', desc: 'Lista opcional de IDs de página (0..N-1) para mostrar este objeto en múltiples páginas a la vez.' },
  views: { kind: 'array', desc: 'Subvistas opcionales (índices 0..7 dentro de la página) donde aparece el objeto. Omitido o vacío = visible en todas.' },
  layerOrder: int(0, 9999, 'Orden de capa: menor = más al frente. Si falta en todos, el orden del arreglo manda (el último queda encima).'),
  hidden: bool('Oculto en el lienzo y fuera del header.', { internal: true }),
  locked: bool('Bloqueado en el lienzo (no se puede mover con el ratón).', { internal: true }),
  cornerRadius: int(0, 85, 'Lo agrega el Designer al abrir (sólo lo usan RECT y MENU).', { internal: true })
};

const POS = {
  x: int(0, SCREEN.width - 1, 'Esquina superior izquierda, X (px).', { required: true }),
  y: int(0, SCREEN.height - 1, 'Esquina superior izquierda, Y (px).', { required: true })
};

// TEXT / VALUE / BOOL / BAR: campos dinámicos del runtime JWPLC_UI.
const FIELD = {
  ...BASE,
  ...POS,
  variable: { kind: 'symbol', desc: 'Variable C++ que el header declara y tu sketch asigna. Si falta se genera.' },
  label: str('Etiqueta. Vacía = sin etiqueta.', { default: '' }),
  unit: str('Unidad tras el valor. Vacía = sin unidad.', { default: '' }),
  labelSize: int(1, 4, 'Escala de la etiqueta (celda GLCD 6×8 px × escala).', { default: 1 }),
  valueSize: int(1, 4, 'Escala del valor.', { default: 2 }),
  labelFont: oneOf(FONTS, 'Fuente de la etiqueta (GLCD por defecto, bitmap o FreeFonts).', { default: 'GLCD' }),
  valueFont: oneOf(FONTS, 'Fuente del valor o estado (GLCD por defecto, bitmap, FreeFonts o 7SEG_48).', { default: 'GLCD' }),
  frame: bool('Marco alrededor del campo.', { default: false }),
  layout: oneOf(['INLINE', 'STACKED'], 'INLINE: etiqueta y valor en una fila. STACKED: etiqueta arriba, valor abajo.', { default: 'INLINE' }),
  align: oneOf(['LEFT', 'CENTER', 'RIGHT'], 'Alineación del valor dentro del campo.', { default: 'LEFT' }),
  labelColor: color('Color de la etiqueta.', { default: 0xFFFF }),
  valueColor: color('Color del valor.', { default: 0x07FF }),
  backgroundColor: color('Fondo del campo.', { default: 0x0000 }),
  frameColor: color('Color del marco.', { default: 0xFFFF }),
  preview: str('Texto de muestra en el lienzo del Designer (no llega al C++).')
};

const TYPES = {
  TEXT: {
    group: 'campo',
    desc: 'Texto dinámico. Declara `char variable[2·capacity+1]`; el sketch lo llena y el runtime lo redibuja si cambia.',
    props: {
      ...FIELD,
      capacity: int(1, 39, 'Caracteres reservados en pantalla (el ancho del campo sale de aquí).', { default: 12 })
    }
  },
  VALUE: {
    group: 'campo',
    desc: 'Número con formato (o duración, o fecha/hora del RTC). Declara `float` (o `int32_t`/`uint32_t` en duraciones y contadores con miles).',
    props: {
      ...FIELD,
      align: { ...FIELD.align, default: 'RIGHT' },
      valueKind: oneOf(['NUMBER', 'DURATION', 'DATETIME'], 'NUMBER: número. DURATION: segundos o ms mostrados como tiempo. DATETIME: fecha/hora del RTC, sin variable ni setter.', { doc: 'NUMBER' }),
      integerDigits: int(1, 9, 'Dígitos enteros reservados.', { default: 3 }),
      decimalDigits: int(0, 6, 'Decimales (NUMBER).', { default: 1 }),
      signedValue: bool('Reserva el signo menos.', { default: false }),
      leadingZeros: bool('Rellena con ceros a la izquierda.', { default: false }),
      thousandsSep: oneOf(['', ',', '.', ' '], 'Separador de miles (NUMBER). Sin decimales declara un entero de 32 bits.', { doc: '' }),
      durationPattern: oneOf(['SS', 'MM_SS', 'HH_MM_SS', 'COMPACT'], 'Formato de la duración (DURATION).', { doc: 'MM_SS' }),
      durationUnit: oneOf(['S', 'MS'], 'Unidad de la variable de duración (DURATION).', { doc: 'S' }),
      dateTimePattern: oneOf(['HH_MM', 'HH_MM_SS', 'DD_MM', 'DD_MM_YYYY', 'DD_MM_YYYY_HH_MM'], 'Formato de fecha/hora (DATETIME).', { doc: 'HH_MM' })
    }
  },
  BOOL: {
    group: 'campo',
    desc: 'Estado ON/OFF. Declara `bool`. Muestra un texto por estado o un piloto (círculo).',
    props: {
      ...FIELD,
      align: { ...FIELD.align, default: 'CENTER' },
      falseText: str('Texto para false.', { default: 'OFF' }),
      trueText: str('Texto para true.', { default: 'ON' }),
      boolStyle: oneOf(['TEXT', 'PILOT'], 'TEXT: texto por estado. PILOT: círculo de color (7 px × valueSize).', { doc: 'TEXT' }),
      stateColors: bool('TEXT: colores distintos por estado (falseColor/trueColor y fondos).', { doc: false }),
      falseColor: color('Color del texto o del piloto en false.'),
      trueColor: color('Color del texto o del piloto en true.'),
      falseBackground: color('Fondo del campo en false.'),
      trueBackground: color('Fondo del campo en true.'),
      boolValue: bool('Estado de muestra en el lienzo.', { default: false }),
      capacity: int(1, 39, 'Uso interno del Designer.', { default: 3, internal: true })
    }
  },
  BAR: {
    group: 'campo',
    desc: 'Indicador de nivel: barra lineal (`barPreset: LINEAR`) o medidor circular (`barPreset: CIRCULAR`, JWPLC_UICircularField). Declara `float`.',
    props: {
      ...FIELD,
      layout: { ...FIELD.layout, default: 'STACKED' },
      valueSize: { ...FIELD.valueSize, default: 1 },
      showLabel: bool('Muestra barLabel.', { default: true }),
      barLabel: str('Etiqueta de la barra.', { default: 'Nivel' }),
      barUnit: str('Unidad tras el porcentaje.', { default: '%' }),
      barMin: num('Valor de la variable que dibuja la barra vacía.', { default: 0 }),
      barMax: num('Valor de la variable que dibuja la barra llena.', { default: 100 }),
      barValue: num('Valor de muestra en el lienzo.', { default: 50 }),
      barWidth: int(20, SCREEN.width, 'Ancho total del campo (px).', { default: 110 }),
      trackColor: color('Fondo de la pista (parte vacía).', { default: 0x0000 }),
      valueColor: { ...FIELD.valueColor, desc: 'Color del relleno.' },
      // Lo que sigue lo normaliza designer-bar.js (applyFirmwareCaps): el firmware no lo dibuja.
      capacity: int(1, 39, 'Uso interno.', { default: 1, internal: true }),
      barPreset: oneOf(['LINEAR', 'CIRCULAR', 'GRADIENT'], 'LINEAR = barra (JWPLC_UIBarField); CIRCULAR = medidor circular (JWPLC_UICircularField, propiedades circle*). GRADIENT cae a LINEAR con relleno degradado.', { default: 'LINEAR' }),
      barFillMode: oneOf(['SOLID', 'GRADIENT'], 'Relleno de la barra: sólido o degradado suave.', { default: 'SOLID' }),
      barOrientation: oneOf(['HORIZONTAL', 'VERTICAL'], 'Orientación: barra horizontal o vertical (tanque).', { default: 'HORIZONTAL' }),
      barStyle: oneOf(['SOLID', 'BLOCKS'], 'Estilo de barra: sólida continua o por bloques.', { default: 'SOLID' }),
      linearPctPos: { kind: 'string', desc: 'Sólo NONE.', default: 'NONE', internal: true },
      barCornerRadius: { kind: 'any', desc: 'Radio de esquinas: 0 (recto), 1..20 o FULL (píldora).', default: 0 },
      barBorderEnabled: bool('Borde perimetral de la barra.', { default: false }),
      barBorderColor: color('Color del borde de la barra.', { default: 0xFFFF }),
      barBorderWidth: int(1, 10, 'Grosor del borde de la barra (px).', { default: 1 }),
      barAutoWidth: bool('Sólo false.', { default: false, internal: true }),
      barHeight: int(1, SCREEN.height, 'Alto del campo o longitud en vertical (px).', { default: 12 }),
      alignV: { kind: 'string', desc: 'Lo fija el Designer.', default: 'TOP', internal: true },
      alignH: { kind: 'string', desc: 'Lo fija el Designer.', default: 'LEFT', internal: true },
      valueColorEnd: color('Color final del degradado cuando barFillMode es GRADIENT.', { default: 0x07E0 }),
      circleRadius: int(10, 80, 'CIRCULAR: radio (px); el campo ocupa 2·radio de lado.', { default: 26 }),
      circleThickness: int(2, 25, 'CIRCULAR: grosor del arco (px).', { default: 5 }),
      circleSweep: oneOf([360, 270, 240, 180], 'CIRCULAR: recorrido del arco (grados).', { default: 360 }),
      circleDirection: oneOf(['CW', 'CCW'], 'CIRCULAR: sentido de llenado.', { default: 'CW' }),
      circleStartAngle: oneOf(['TOP', 'RIGHT', 'BOTTOM', 'LEFT'], 'CIRCULAR: dónde empieza el arco.', { default: 'TOP' }),
      circleStyle: oneOf(['CONTINUOUS', 'SEGMENTED'], 'CIRCULAR: arco continuo o por segmentos.', { default: 'CONTINUOUS' }),
      circleCenterMode: oneOf(['NONE', 'PERCENT', 'VALUE'], 'CIRCULAR: texto del centro (nada, porcentaje o valor).', { default: 'PERCENT' }),
      circleColorMode: { kind: 'string', desc: 'Sólo SOLID.', default: 'SOLID', internal: true },
      circleShowPercent: { kind: 'bool', desc: 'Proyectos anteriores (hoy circleCenterMode).', default: true, internal: true },
      circleTextSize: int(1, 4, 'CIRCULAR: escala del texto del centro.', { default: 1 }),
      circleTextColor: color('CIRCULAR: color del texto del centro.', { default: 0xFFFF }),
      circleTrackColor: color('CIRCULAR: color de la parte vacía del arco.', { default: 0x0000 }),
      linearPctColor: color('Sin uso.', { default: 0xFFFF, internal: true }),
      transparentBackground: { kind: 'bool', desc: 'Sin uso.', internal: true }
    }
  },
  ICON: {
    group: 'campo',
    desc: 'Icono con estado (motor, piloto, válvula…; JWPLC_UIIconField): una imagen por estado, sin animación. Declara `bool` (2 estados) o `uint8_t` (0..N-1, hasta 8). Catálogo: «Iconos del catálogo» o `jwhmi icons`.',
    props: {
      ...FIELD,
      iconId: str('Icono del catálogo, `categoria/nombre` (p. ej. `motores/motor`).', { required: true }),
      iconSize: oneOf([24, 32, 48, 64], 'Lado del icono (px). Sólo los tamaños que tiene ese icono (64 en algunos).', { default: 32 }),
      iconVarType: oneOf(['bool', 'uint8'], 'Tipo de la variable: bool usa los estados 0 y 1; uint8 todos (0..N-1). Por defecto bool con 2 estados y uint8 con más.', { doc: 'bool' }),
      iconState: int(0, 7, 'Estado de muestra en el lienzo.', { default: 0 }),
      label: str('Etiqueta opcional (arriba con STACKED, a la izquierda con INLINE). Vacía = sin etiqueta.', { default: '' }),
      layout: { ...FIELD.layout, default: 'STACKED' },
      valueColor: color('Sin uso (los colores salen del icono).', { default: 0xFFFF, internal: true }),
      backgroundColor: color('Fondo del campo; también el de los píxeles transparentes del icono.', { default: 0x0000 }),
      transparentBackground: bool('Sin fondo: no pinta el recuadro ni detrás de la etiqueta, y lo transparente en todos los estados deja ver la gráfica estática (RECT, RAW_TEXT…). Lo que cambia entre estados usa backgroundColor.', { default: false }),
      // Apariencia personalizada (pestaña Apariencia del inspector). Si falta, el icono usa los colores del catálogo.
      stateCount: int(2, 8, 'Sólo `pilotos/piloto` con `uint8`: cantidad de estados (2..8).'),
      stateColors: { kind: 'array', desc: 'Sólo `pilotos/piloto`: color RGB565 de cada estado (`[apagado, encendido, …]`).' },
      stateNames: { kind: 'array', desc: 'Nombres de los estados (comentario del header y leyenda del inspector). Si falta, los del catálogo.' },
      bodyColor: color('Color del cuerpo del icono (en lugar del del catálogo).'),
      customColors: { kind: 'object', desc: 'Colores por rol del icono (`{rol: color}`), en lugar de los del catálogo.', internal: true },
      animIntervalMs: int(20, 2000, 'Iconos animados: ms entre cuadros (por defecto el del catálogo).'),
      tierCount: int(1, 4, 'Sólo `pilotos/baliza`: cantidad de pisos.'),
      tierColors: { kind: 'array', desc: 'Sólo `pilotos/baliza`: color RGB565 de cada piso, de abajo arriba.' },
      balizaMode: oneOf(['bitmask', 'independent'], 'Sólo `pilotos/baliza`: `bitmask` = una variable uint8_t (bit n = piso n); `independent` = una variable bool por piso.'),
      tierVariables: { kind: 'array', desc: 'Sólo `pilotos/baliza` con `independent`: nombre de la variable bool de cada piso.' },
      valueSize: int(1, 4, 'Uso interno.', { default: 1, internal: true }),
      align: { ...FIELD.align, default: 'LEFT', internal: true },
      unit: str('Sin uso.', { default: '', internal: true }),
      preview: str('Sin uso.', { internal: true }),
      capacity: int(1, 39, 'Uso interno.', { default: 1, internal: true })
    }
  },
  TREND: {
    group: 'campo',
    desc: 'Gráfica de tendencia temporal (JWPLC_UITrend). Declara `float`. Soporta auto-escala dinámica o fija, muestreo configurable y registro opcional en MicroSD.',
    props: {
      ...BASE,
      ...POS,
      width: int(40, SCREEN.width, 'Ancho total del widget (px).', { default: 200 }),
      height: int(30, SCREEN.height, 'Alto total del widget (px).', { default: 80 }),
      variable: { kind: 'symbol', desc: 'Variable analógica C++ a graficar.', default: 'temperatura' },
      title: str('Título / Identificador de la curva.', { default: 'TEND' }),
      unit: str('Unidad de la variable.', { default: '' }),
      preview: num('Valor de prueba para visualización en el lienzo.', { default: 24.5 }),
      sampleIntervalMs: int(50, 60000, 'Periodo de muestreo en ms (ej. 1000 = 1 muestra/s, 100 = 10 Hz).', { default: 1000 }),
      visibleSamples: int(20, SCREEN.width, 'Puntos visibles en la ventana en vivo.', { default: 150 }),
      scaleMode: oneOf(['AUTO', 'MANUAL'], 'AUTO: auto-escala dinámica con 3 guías. MANUAL: escala fija con minValue y maxValue.', { default: 'AUTO' }),
      minValue: num('Valor mínimo en escala MANUAL.', { default: 0 }),
      maxValue: num('Valor máximo en escala MANUAL.', { default: 100 }),
      decimals: int(0, 3, 'Decimales mostrados en las etiquetas del eje Y.', { default: 1 }),
      lineWidth: oneOf([1, 2], 'Grosor de la curva en píxeles.', { default: 1 }),
      showAxes: bool('Muestra el eje Y y eje X base.', { default: true }),
      showGuides: bool('Muestra las líneas guía referenciales (25% y 75%).', { default: true }),
      showTimeAxis: bool('Muestra marcas de tiempo en el eje X.', { default: true }),
      showLiveValue: bool('Muestra el título y valor en vivo integrados en el encabezado de la gráfica.', { default: true }),
      frame: bool('Marco exterior de la gráfica.', { default: true }),
      enableSD: bool('Activa el registro continuo en tarjeta MicroSD.', { default: false }),
      sdIntervalMs: int(100, 60000, 'Periodo de volcado a la tarjeta MicroSD.', { default: 1000 }),
      curveColor: color('Color de la línea de tendencia (Canal 1).', { default: 0xFD20 }),
      axesColor: color('Color de los ejes de coordenadas (color entero).', { default: 0xFFFF }),
      gridColor: color('Color de las líneas guía de fondo.', { default: 0x4208 }),
      textColor: color('Color de las etiquetas y textos.', { default: 0xFFFF }),
      backgroundColor: color('Fondo del área de la gráfica.', { default: 0x0000 }),
      ch2Enabled: bool('Activa un segundo canal simultáneo (ej. consigna / setpoint).', { default: false }),
      ch2Variable: { kind: 'symbol', desc: 'Variable analógica C++ del canal 2.', default: 'consigna' },
      ch2Label: str('Etiqueta corta del canal 2 en la leyenda.', { default: 'SP' }),
      ch2Color: color('Color de la curva del canal 2.', { default: 0x07FF }),
      ch3Enabled: bool('Activa un tercer canal simultáneo.', { default: false }),
      ch3Variable: { kind: 'symbol', desc: 'Variable analógica C++ del canal 3.', default: 'salida' },
      ch3Label: str('Etiqueta corta del canal 3 en la leyenda.', { default: 'CH3' }),
      ch3Color: color('Color de la curva del canal 3.', { default: 0x07E0 }),
      thr1Enabled: bool('Activa línea horizontal punteada de umbral/alarma 1.', { default: false }),
      thr1Value: num('Valor numérico del umbral 1.', { default: 85 }),
      thr1Color: color('Color de la línea punteada de umbral 1.', { default: 0xF800 }),
      thr2Enabled: bool('Activa línea horizontal punteada de umbral/alarma 2.', { default: false }),
      thr2Value: num('Valor numérico del umbral 2.', { default: 20 }),
      thr2Color: color('Color de la línea punteada de umbral 2.', { default: 0xFFE0 })
    }
  },
  MENU: {
    group: 'menu',
    desc: 'Árbol de menús para ver y editar variables con la botonera. Uno por página, hasta 4 en el proyecto, 64 nodos y 3 niveles.',
    props: {
      ...BASE,
      ...POS,
      title: str('Título de la cabecera.', { default: 'Ajustes' }),
      width: int(40, SCREEN.width, 'Ancho (px).', { default: 300 }),
      height: int(30, SCREEN.height, 'Alto (px). Filas de 12 px (textSize 1) o 20 px (textSize 2) bajo la cabecera.', { default: 124 }),
      textSize: oneOf([1, 2], 'Escala del texto.', { default: 1 }),
      font: oneOf(FONTS, 'Tipografía del menú (GLCD por defecto, bitmap o FreeFonts).', { default: 'GLCD' }),
      frame: bool('Marco exterior.', { default: true }),
      cornerRadius: int(0, 20, 'Radio de esquinas para tarjetas/píldoras (rowStyle = CARDS).', { default: 0 }),
      rowStyle: oneOf(['FLAT', 'CARDS'], 'FLAT: filas planas clásicas. CARDS: píldoras/tarjetas redondeadas separadas.', { default: 'FLAT' }),
      rowGap: int(0, 16, 'Separación vertical (px) entre tarjetas (rowStyle = CARDS).', { default: 4 }),
      rowPadY: int(0, 16, 'Relleno vertical interior (px) por fila (rowStyle = CARDS).', { default: 5 }),
      rowPadX: int(1, 24, 'Relleno horizontal interior (px) por fila (rowStyle = CARDS).', { default: 8 }),
      inlineValue: bool('Pone etiqueta y valor juntos a la izquierda en lugar de alinear el valor a la derecha.', { default: false }),
      selectOutlineOnly: bool('En CARDS, resalta la fila seleccionada con borde y texto de color en lugar de relleno sólido.', { default: false }),
      cardBackground: color('Color de fondo de tarjetas no seleccionadas (CARDS).', { default: 0x18E3 }),
      cardBorder: color('Color de borde de tarjetas no seleccionadas (CARDS).', { default: 0x39E7 }),
      colors: { kind: 'object', desc: 'Colores: text, background, value, selectText, selectBackground, editText, editBackground, title, titleBackground, frame. Los que falten toman su valor por defecto.', default: null },
      nodes: { kind: 'array', desc: 'Nodos del árbol (ver «Nodos de MENU»). Se pueden anidar con `children` en lugar de `parent`.', required: true }
    }
  },
  EVENT_LOG: {
    group: 'menu',
    desc: 'Historial y registro de eventos (Alpha16). 10 filas de altura fija con registro en RAM/FRAM/SD.',
    props: {
      ...BASE,
      ...POS,
      width: int(40, SCREEN.width, 'Ancho (px).', { default: 320 }),
      height: int(30, SCREEN.height, 'Alto (px).', { default: 170 }),
      frame: bool('Marco exterior alrededor del historial.', { default: true }),
      headerFont: oneOf(FONTS, 'Tipografía de la cabecera (GLCD por defecto).', { default: 'GLCD' }),
      rowFont: oneOf(FONTS, 'Tipografía de las filas de eventos (GLCD por defecto).', { default: 'GLCD' }),
      ramCapacity: int(16, 128, 'Capacidad del buffer en RAM.', { default: 64 }),
      enableFram: bool('Persistencia de los últimos 16 eventos en FRAM ante corte de luz.', { default: true }),
      enableSd: bool('Exportación no bloqueante a microSD.', { default: true }),
      sdFileName: str('Nombre del archivo CSV en microSD.', { default: '/EVENTOS.CSV' }),
      descriptors: { kind: 'array', desc: 'Descriptores de eventos conocidos del proyecto.', default: [] }
    }
  },
  RAW_TEXT: {
    group: 'estatico',
    desc: 'Texto fijo (se dibuja una vez al entrar a la página). Admite fuentes GLCD, bitmap y FreeFonts.',
    props: {
      ...BASE,
      ...POS,
      text: str('Texto. Tildes, ñ y ° sí existen en GLCD.', { required: true }),
      font: oneOf(FONTS, 'Fuente. GLCD = clásica 6×8 escalable; FONT2/FONT4 bitmap de 16/26 px; FreeFonts SANS/SERIF/MONO [BOLD] 9/12/18/24 pt.', { default: 'GLCD' }),
      size: int(1, 4, 'Escala (GLCD y bitmap).', { default: 1 }),
      textColor: color('Color del texto.', { default: 0xFFFF }),
      backgroundColor: color('Fondo detrás del texto (si no es transparente).', { default: 0x0000 }),
      transparentBackground: bool('Sin fondo detrás del texto.', { default: true })
    }
  },
  QR: {
    group: 'estatico',
    desc: 'Código QR (estático en Flash o dinámico con `JWPLC_UIQR` cuando `sourceMode` es `VARIABLE`).',
    props: {
      ...BASE,
      ...POS,
      sourceMode: oneOf(['STATIC', 'VARIABLE'], 'STATIC: fijo en Flash (`jwplcUIPageEnter`). VARIABLE: `char[]` dinámico con `JWPLC_UIQR`.', { default: 'STATIC' }),
      preset: oneOf(['URL', 'PAIR', 'DOCS', 'WIFI', 'SUPPORT', 'CUSTOM'], 'Plantilla rápida en el Designer.', { default: 'URL' }),
      text: str('Enlace o texto del QR (o valor inicial / de prueba en el lienzo si `sourceMode` es `VARIABLE`).', { default: 'http://192.168.1.50' }),
      variable: { kind: 'symbol', desc: 'Variable C++ `char[]` cuando `sourceMode` es `VARIABLE`.', default: 'qrTexto' },
      maxLength: int(16, 213, 'Capacidad del buffer `char[]` en bytes cuando `sourceMode` es `VARIABLE`.', { default: 80 }),
      scale: int(1, 4, 'Píxeles por módulo QR.', { default: 3 }),
      ecc: oneOf(['L', 'M', 'Q', 'H'], 'Nivel de corrección de errores Reed-Solomon (`QR_LEVEL_*`).', { default: 'M' }),
      quietZone: int(0, 4, 'Margen claro en módulos alrededor del QR (4 recomendado / estándar `JWPLC_UIQR`).', { default: 4 }),
      frame: bool('Marco exterior de 1 px alrededor del margen.', { default: false }),
      fgColor: color('Color de los módulos oscuros.', { default: 0x0000 }),
      bgColor: color('Color del fondo y margen.', { default: 0xFFFF }),
      frameColor: color('Color del marco exterior.', { default: 0xFFFF })
    }
  }
};

// Figuras estáticas: dos puntos (x,y)-(x2,y2) que definen la caja (o los extremos de la línea).
const SHAPE = {
  ...BASE,
  ...POS,
  x2: int(0, SCREEN.width - 1, 'Esquina opuesta (o extremo de la línea), X.', { required: true }),
  y2: int(0, SCREEN.height - 1, 'Esquina opuesta (o extremo de la línea), Y.', { required: true }),
  frameColor: color('Color del contorno (o de la línea).', { default: 0xFFFF }),
  fill: bool('Relleno.', { default: false }),
  fillColor: color('Color de relleno.', { default: 0x001F }),
  borderEnabled: bool('Dibuja el contorno (con relleno se puede quitar).', { doc: true }),
  size: int(1, 8, 'Grosor del trazo (px).', { default: 1 }),
  rotation: num('Rotación en grados alrededor del centro.', { doc: 0 }),
  cornerRadius: int(0, 85, 'Radio de esquinas (RECT).', { default: 0 }),
  sides: int(3, 12, 'Lados (POLYGON).', { default: 5 }),
  variable: { kind: 'string', desc: 'Sin uso.', default: '', internal: true },
  backgroundColor: color('Sin uso.', { default: 0x0000, internal: true })
};
const SHAPE_DESC = {
  LINE: 'Línea de (x,y) a (x2,y2).',
  RECT: 'Rectángulo (cornerRadius para esquinas redondeadas).',
  ELLIPSE: 'Elipse inscrita en la caja.',
  TRIANGLE: 'Triángulo isósceles inscrito en la caja.',
  POLYGON: 'Polígono regular de `sides` lados inscrito en la caja.'
};
for (const [type, desc] of Object.entries(SHAPE_DESC)) TYPES[type] = { group: 'estatico', desc, props: { ...SHAPE } };

TYPES.NAV_BAR = {
  group: 'navegacion',
  desc: 'Barra de navegación entre páginas (◀ ▶ de la botonera). Global: una sola, se ve en todas las páginas.',
  props: {
    type: BASE.type,
    name: { ...BASE.name, default: 'Barra de Navegación' },
    key: { kind: 'string', desc: 'Siempre NAV_BAR.', default: 'NAV_BAR', internal: true },
    label: { kind: 'string', desc: 'Siempre NAV_BAR.', default: 'NAV_BAR', internal: true },
    preset: oneOf(['industrial-color', 'dark-pill', 'segmented-bar', 'compact-dots', 'counter'], 'Estilo. counter: sólo el indicador NN/TT que pinta el firmware (sin barra).', { default: 'industrial-color' }),
    position: oneOf(['bottom', 'top', 'left', 'right'], 'Borde de la pantalla.', { default: 'bottom' }),
    x: int(0, SCREEN.width - 1, 'X (se calcula de position si falta).'),
    y: int(0, SCREEN.height - 1, 'Y (se calcula de position si falta).'),
    width: int(8, SCREEN.width, 'Ancho (320 horizontal, ~24 vertical).'),
    height: int(8, SCREEN.height, 'Alto (~22 horizontal, 170 vertical).', { default: 22 }),
    tabDistribution: oneOf(['center', 'start', 'end', 'stretch'], 'Reparto de las pestañas.', { doc: 'center' }),
    textAlign: oneOf(['center', 'left', 'right'], 'Texto dentro de la pestaña.', { doc: 'center' }),
    font: oneOf(['MICRO', ...FONTS.filter((f) => f !== 'FONT_7SEG_48' && f !== '7SEG_48')], 'Tipografía de pestañas (MICRO 4×6, GLCD, Bitmap o FreeFonts).', { doc: 'GLCD' }),
    textScale: int(1, 4, 'Escala del texto cuando font es GLCD (1× a 4×).', { doc: 1 }),
    fontSize: oneOf(['normal', 'medium', 'micro'], 'Alias legado de tipografía (preferir font y textScale).', { internal: true }),
    labelFormat: oneOf(['short', 'number', 'num_short'], 'short: nombre corto de la página; number: 1, 2, 3; num_short: ambos.', { doc: 'short' }),
    bgMode: oneOf(['solid', 'dark', 'transparent'], 'Fondo de la barra.', { doc: 'solid' }),
    borderMode: oneOf(['none', 'line', 'frame'], 'Borde de la barra.', { doc: 'none' }),
    radius: int(0, 11, 'Radio de las pestañas.', { doc: 3 }),
    gap: int(0, 10, 'Separación entre pestañas.', { doc: 3 }),
    orientation: { kind: 'string', desc: 'Sale de position.', internal: true },
    global: { kind: 'bool', desc: 'Siempre true.', default: true, internal: true },
    hidden: { kind: 'bool', desc: 'Oculta = sin barra.', default: false, internal: true },
    locked: { kind: 'bool', desc: 'Bloqueo en el lienzo.', default: false, internal: true },
    layerOrder: { kind: 'int', desc: 'Siempre al frente.', default: 999, internal: true },
    page: { kind: 'int', desc: 'Sin uso (es global).', internal: true },
    cornerRadius: { kind: 'int', desc: 'Lo agrega el Designer al abrir.', internal: true }
  }
};

const MENU_NODE = {
  key: str('Clave única del nodo dentro del MENU (se genera si falta).'),
  parent: { kind: 'string', desc: 'Clave del nodo padre (SUBMENU). null = raíz. Con `children` no hace falta.', default: null },
  type: oneOf(['SUBMENU', 'VIEW', 'EDIT_NUM', 'EDIT_BOOL', 'GO_IDLE', 'GO_VIEW', 'VIEW_TEXT', 'EDIT_ENUM', 'EDIT_IP', 'EDIT_PIN', 'ACTION'], 'SUBMENU: abre hijos. VIEW: muestra una variable. EDIT_NUM/EDIT_BOOL: el operador la edita. GO_IDLE: vuelve a inicio. GO_VIEW: cambia a otra subvista de la página. VIEW_TEXT: texto de sólo lectura (char[]). EDIT_ENUM: elegir de una lista (int32 = posición). EDIT_IP: IPv4 por octetos (uint8_t[4]). EDIT_PIN: PIN oculto de 4 a 6 dígitos (char[]). ACTION: OK avisa al programa (menuChanged).', { required: true }),
  label: str('Texto de la fila. Vacío = botón centrado (píldora).', { default: '' }),
  variable: { kind: 'symbol', desc: 'Variable C++ (VIEW, EDIT_NUM, EDIT_BOOL). Puede ser la misma que la de un campo si el tipo coincide.', default: '' },
  valueType: oneOf(['float', 'int32', 'bool', 'text', 'ip4', 'pin', ''], 'VIEW: float|int32|bool. EDIT_NUM: float|int32. EDIT_BOOL: bool. VIEW_TEXT: text. EDIT_ENUM: int32. EDIT_IP: ip4. EDIT_PIN: pin. SUBMENU/GO_IDLE/GO_VIEW/ACTION: vacío.'),
  initial: num('Valor inicial de la variable.', { default: 0 }),
  min: num('Mínimo (EDIT_NUM).', { default: 0 }),
  max: num('Máximo (EDIT_NUM).', { default: 100 }),
  step: num('Paso de ▲▼ (EDIT_NUM). int32: entero.', { default: 1 }),
  lrStep: int(0, 1000, 'Paso rápido de ◄► (EDIT_NUM). 0 = 10 pasos por defecto; 1 = igual que ▲▼.'),
  decimals: int(0, 6, 'Decimales mostrados (float).', { default: 1 }),
  unit: str('Unidad.', { default: '' }),
  valuePrefix: str('Prefijo opcional antes del valor numérico (ej. "P" -> P01).', { default: '' }),
  zeroPad: int(0, 6, 'Ceros a la izquierda para int32 (ej. 2 -> 01).', { default: 0 }),
  falseText: str('Texto para false (bool).', { default: 'OFF' }),
  trueText: str('Texto para true (bool).', { default: 'ON' }),
  directToggle: bool('Si es true en EDIT_BOOL, alterna al pulsar OK una sola vez sin entrar al modo flechas.'),
  hasPillColors: bool('Usa relleno propio en el nodo (botón/píldora principal en CARDS).', { default: false }),
  pillFalseBg: color('Fondo cuando el estado bool es false.', { default: 0x05E0 }),
  pillTrueBg: color('Fondo cuando el estado bool es true.', { default: 0xC800 }),
  pillTextColor: color('Color del texto de la píldora.', { default: 0xFFFF }),
  targetView: int(-1, LIMITS.viewsPerPage - 1, 'Subvista destino (0..7) al pulsar OK; -1 = sin cambio.', { doc: -1 }),
  confirmPopupId: int(-1, 254, 'ID de ventana CONFIRM previa antes de aplicar/navegar; -1 = ejecución directa.', { doc: -1 }),
  options: { kind: 'array', desc: 'Opciones de EDIT_ENUM (textos, en orden). `initial` es la posición inicial.' },
  capacity: int(1, 39, 'Caracteres del texto de VIEW_TEXT (la variable es char[capacity + 1]).', { default: 16 }),
  initialText: str('Texto inicial / de prueba de VIEW_TEXT.', { default: '' }),
  initialIp: str('IP inicial / de prueba de EDIT_IP ("a.b.c.d").', { default: '0.0.0.0' }),
  digits: int(4, 6, 'Dígitos del PIN (EDIT_PIN).', { default: 4 }),
  locked: bool('Protegido con PIN: con JWPLC_Display.setMenuLocked(true), OK no actúa y el programa lo sabe por menuUnlockRequested().', { default: false }),
  children: { kind: 'array', desc: 'Atajo: hijos anidados de un SUBMENU (la normalización los aplana con `parent`).' }
};
const MENU_COLORS = Object.freeze({
  text: 0xC618, background: 0x0000, value: 0x07FF, selectText: 0xFFFF, selectBackground: 0x03FF,
  editText: 0x0000, editBackground: 0xFD20, title: 0xFFFF, titleBackground: 0x2124, frame: 0xFFFF
});
const MENU_KINDS = Object.freeze({ SUBMENU: [''], VIEW: ['float', 'int32', 'bool'], EDIT_NUM: ['float', 'int32'], EDIT_BOOL: ['bool'], GO_IDLE: [''], GO_VIEW: [''], VIEW_TEXT: ['text'], EDIT_ENUM: ['int32'], EDIT_IP: ['ip4'], EDIT_PIN: ['pin'], ACTION: [''] });

const PAGE = {
  id: int(0, LIMITS.pages - 1, 'Índice 0..N-1 (se asigna por posición si falta).'),
  name: str('Nombre de la página (también da el símbolo C++ PAGE_<NOMBRE>).', { required: true }),
  shortName: str('Nombre corto para las pestañas de la barra de navegación.'),
  color: color('Color de la pestaña de la página.'),
  views: { kind: 'array', desc: 'Subvistas opcionales (1 a 8) dentro de esta página: strings o { id, name }.' },
  fields: { kind: 'array', desc: 'Atajo: objetos de esta página (la normalización los pasa a `fields` con page = id).' }
};

const POPUP_PRESETS = Object.freeze(['INFO', 'WARN', 'CRIT', 'CONFIRM']);
const POPUP_COLORS = Object.freeze({
  background: 0x1082, border: 0x2D7F, headerBg: 0x1B9C, headerText: 0xFFFF, text: 0xFFFF,
  acceptBg: 0x1B9C, acceptText: 0xFFFF, cancelBg: 0x3186, cancelText: 0xFFFF
});
const POPUP_PRESET_COLORS = Object.freeze({
  INFO: { ...POPUP_COLORS },
  WARN: { ...POPUP_COLORS, border: 0xFD20, headerBg: 0xFD20, headerText: 0x0000, acceptBg: 0xFD20, acceptText: 0x0000 },
  CRIT: { ...POPUP_COLORS, border: 0xF945, headerBg: 0xE8E4, headerText: 0xFFFF, acceptBg: 0xE8E4, acceptText: 0xFFFF },
  CONFIRM: { ...POPUP_COLORS, border: 0x07FF, headerBg: 0x055A, headerText: 0xFFFF, acceptBg: 0x0568, acceptText: 0xFFFF }
});

const POPUP = {
  id: int(0, 254, 'ID numérico único de la ventana emergente (0..254).', { required: true }),
  name: str('Nombre descriptivo en el Designer.', { default: '' }),
  preset: oneOf(POPUP_PRESETS, 'Preset visual y comportamiento modal.', { required: true }),
  title: str('Título de la cabecera.', { default: 'AVISO' }),
  code: str('Código breve opcional arriba a la derecha (ej. E104).', { default: '' }),
  message: str('Mensaje del cuerpo (multilínea con ajuste de línea).', { default: '' }),
  acceptText: str('Texto del botón OK / Aceptar.', { default: 'OK' }),
  cancelText: str('Texto del botón Cancelar (en preset CONFIRM).', { default: 'CANCELAR' }),
  triggerVar: { kind: 'symbol', desc: 'Variable bool C++ opcional: dispara por flanco 0 -> 1.', default: '' },
  confirmOutVar: { kind: 'symbol', desc: 'Variable bool C++ opcional donde CONFIRM escribe true/false.', default: '' },
  errCode: str('Código ERR lateral IDLE opcional (hasta 4 chars, recomendado en CRIT).', { default: '' }),
  autoCloseMs: int(0, 60000, 'Auto-cierre en ms (0 = manual). No aplica a CRIT.', { default: 0 }),
  showOverIdle: bool('Permitir mostrarse sobre pantalla IDLE.', { default: true }),
  blocksIdle: bool('Bloquear retorno automático a IDLE mientras está activo.', { default: false }),
  latched: bool('Mantener modal aunque triggerVar vuelva a false hasta pulsar OK.', { default: false }),
  logToEventLog: bool('Registrar activación/ACK en EVENT_LOG.', { default: false }),
  targetPage: int(-1, LIMITS.pages - 1, 'Página opcional al aceptar CONFIRM (-1 = sin cambio).', { default: -1 }),
  targetView: int(-1, LIMITS.viewsPerPage - 1, 'Subvista opcional al aceptar CONFIRM (-1 = sin cambio).', { default: -1 }),
  x: int(0, SCREEN.width - 120, 'Posición X del cuadro (px).', { default: 36 }),
  y: int(0, SCREEN.height - 72, 'Posición Y del cuadro (px).', { default: 27 }),
  width: int(120, SCREEN.width - 8, 'Ancho del cuadro (px).', { default: 248 }),
  height: int(72, SCREEN.height - 8, 'Alto del cuadro (px).', { default: 116 }),
  cornerRadius: int(0, 12, 'Radio de esquinas (px).', { default: 6 }),
  messageTextSize: int(1, 3, 'Escala del texto GLCD del mensaje (1 = 6×8 px, 2 = 12×16 px, 3 = 18×24 px).', { default: 1 }),
  colors: { kind: 'object', desc: 'Colores RGB565 opcionales.', default: null }
};

const DISPLAY = {
  start: oneOf(['IDLE', 'HMI'], 'Al encender: pantalla de inicio JWPLC (IDLE) o directo al HMI.', { default: 'IDLE' }),
  wake: oneOf(['ANY', 'BUTTON', 'NONE'], 'Cómo se entra al HMI desde IDLE: cualquier tecla, una tecla (wakeButton) o nunca.', { default: 'ANY' }),
  wakeButton: oneOf(['BTN_LEFT', 'BTN_UP', 'BTN_RIGHT', 'BTN_ESC', 'BTN_OK', 'BTN_DOWN'], 'Tecla de entrada si wake = BUTTON.', { default: 'BTN_OK' }),
  back: oneOf(['ESC', 'TIMEOUT', 'NONE'], 'Cómo se vuelve a IDLE: ESC, por inactividad (timeoutS) o nunca.', { default: 'ESC' }),
  timeoutS: int(1, 3600, 'Segundos sin teclas para volver a IDLE (back = TIMEOUT).', { default: 15 }),
  backButton: { kind: 'string', desc: 'Retirado (proyectos anteriores); se ignora.', internal: true }
};

const PIXELMAP = {
  type: { kind: 'string', desc: 'Siempre PIXELMAP.', default: 'PIXELMAP' },
  name: str('Nombre de la capa.'),
  page: int(0, LIMITS.pages - 1, 'Página.', { default: 0 }),
  x: int(0, SCREEN.width - 1, 'Origen X.', { default: 0 }),
  y: int(0, SCREEN.height - 1, 'Origen Y.', { default: 0 }),
  pixels: { kind: 'array', desc: 'Píxeles {x, y, color} relativos al origen. Una capa = un solo color (para otro color, otra capa).', default: [] },
  editorVisible: { kind: 'bool', desc: 'Visibilidad en el lienzo.', default: true, internal: true },
  editorOpacity: { kind: 'number', desc: 'Opacidad en el lienzo.', default: 1, internal: true },
  layerOrder: { kind: 'int', desc: 'Orden de capa.', internal: true }
};

const PROJECT = {
  format: { kind: 'string', desc: 'Siempre JWPLC_HMI_PROJECT.', default: 'JWPLC_HMI_PROJECT' },
  version: { kind: 'int', desc: 'Siempre 1.', default: 1 },
  projectName: str('Nombre del proyecto (48 caracteres).', { default: 'HMI_ST7789' }),
  target: { kind: 'object', desc: 'Pantalla: ST7789 320×170, rotación 3, RGB565 (fijo).', internal: true },
  savedAt: { kind: 'string', desc: 'Fecha de guardado.', internal: true },
  activePage: { kind: 'int', desc: 'Página abierta en el Designer.', default: 0, internal: true },
  navigationBar: { kind: 'object', desc: 'Copia de la configuración de la NAV_BAR (la rellena la normalización).', internal: true },
  display: { kind: 'object', desc: 'Pantalla IDLE y arranque (ver «display»).' },
  pages: { kind: 'array', desc: 'Páginas (1 a 16).', required: true },
  fields: { kind: 'array', desc: 'Objetos (máximo 64 campos dinámicos TEXT/VALUE/BOOL/BAR/ICON/TREND; figuras, RAW_TEXT, MENU, EVENT_LOG y NAV_BAR no gastan cupo).', default: [] },
  popups: { kind: 'array', desc: 'Ventanas emergentes modales I5-I6 (máximo 12).', default: [] },
  pixelMaps: { kind: 'array', desc: 'Capas de píxeles (máximo 16).', default: [] },
  iconAssets: { kind: 'object', desc: 'Copia de los bitmaps de los ICON usados (la guarda el Designer).', internal: true },
  declarativeOnly: { kind: 'bool', desc: 'Siempre true.', default: true, internal: true },
  $schema: { kind: 'string', desc: 'Ruta opcional al esquema JSON (para editores).', internal: true }
};

const TARGET = Object.freeze({ display: 'ST7789', width: 320, height: 170, rotation: 3, pixelFormat: 'RGB565' });

module.exports = {
  SCREEN, LIMITS, NAMED_COLORS, FONTS, TYPES, MENU_NODE, MENU_COLORS, MENU_KINDS, PAGE, POPUP_PRESETS, POPUP_COLORS, POPUP_PRESET_COLORS, POPUP, DISPLAY, PIXELMAP, PROJECT, TARGET,
  FIELD_TYPES: ['TEXT', 'VALUE', 'BOOL', 'BAR', 'ICON', 'TREND'],
  SHAPE_TYPES: Object.keys(SHAPE_DESC)
};
