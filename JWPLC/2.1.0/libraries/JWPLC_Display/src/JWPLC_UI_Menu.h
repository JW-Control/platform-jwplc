#ifndef JWPLC_UI_MENU_H
#define JWPLC_UI_MENU_H

#include <Arduino.h>
#include <stddef.h>

struct JWPLC_TFTFont;

// MENU declarativo (Alpha15, MVP): árbol de menús/submenús dentro de una
// página USER para ver y configurar variables con la botonera.
//
// - Profundidad máxima 3 (raíz = nivel 1).
// - Nodos: SUBMENU, VIEW (sólo lectura), EDIT_NUM y EDIT_BOOL (lectura/escritura).
// - Las variables se vinculan por puntero (float, int32_t o bool) y deben vivir
//   todo el programa (globales o static). La tabla de nodos también.
// - El MENU es dueño de UP/DOWN/LEFT/RIGHT/OK mientras su página está en
//   PAGE_CONTENT (o si sólo hay una página). ESC cancela la edición o sube un
//   nivel; en la raíz se deja al sistema (vuelve a PAGE_SELECT / IDLE).
// - Sólo se escribe la variable al confirmar con OK; ESC descarta.
// - Un MENU por página: si hay varios en la misma página sólo el primero
//   recibe teclas.
//
// Teclas:
//   UP/DOWN     mover selección / cambiar el valor en edición
//   OK, RIGHT   entrar al submenú; OK empieza y confirma la edición
//   LEFT        subir un nivel; en edición numérica, -10 pasos (RIGHT +10)
//   ESC         cancelar edición / subir un nivel

// El header generado por el Designer comprueba esta macro.
#define JWPLC_UI_HAS_MENU 1

static constexpr uint8_t JWPLC_UI_MENU_MAX_MENUS = 4;
static constexpr uint8_t JWPLC_UI_MENU_MAX_NODES = 64;
static constexpr uint8_t JWPLC_UI_MENU_MAX_DEPTH = 5;
static constexpr uint8_t JWPLC_UI_MENU_ROOT = 0xFF;

enum JWPLC_UIMenuNodeType : uint8_t
{
    JWPLC_UI_MENU_SUBMENU = 0,
    JWPLC_UI_MENU_VIEW,
    JWPLC_UI_MENU_EDIT_NUM,
    JWPLC_UI_MENU_EDIT_BOOL,
    // Alpha15: acción "volver a la pantalla IDLE" (OK -> JWPLC_Display.goIdle()).
    // Sirve con el retorno "Nunca" del Designer: la salida la decide el menú.
    JWPLC_UI_MENU_GO_IDLE,
    // Alpha17+: acción "cambiar a subvista dentro de la misma página" (OK -> setPageView(page, targetView)).
    JWPLC_UI_MENU_GO_VIEW,
    // A21 (pantalla de configuración de la placa):
    JWPLC_UI_MENU_VIEW_TEXT, // texto de sólo lectura (char[] terminado en '\0')
    JWPLC_UI_MENU_EDIT_ENUM, // lista de textos; la variable int32_t es el índice elegido
    JWPLC_UI_MENU_EDIT_IP,   // dirección IPv4 por octetos (uint8_t[4]): LEFT/RIGHT octeto, UP/DOWN valor
    JWPLC_UI_MENU_EDIT_PIN,  // PIN numérico oculto (char[digits + 1]): LEFT/RIGHT dígito, UP/DOWN valor
    JWPLC_UI_MENU_ACTION     // acción: OK -> menuChanged() (con confirmación opcional), sin variable
};

#define JWPLC_UI_HAS_MENU_A21_NODES 1

#define JWPLC_UI_HAS_MENU_GO_IDLE 1
#define JWPLC_UI_HAS_MENU_GO_VIEW 1
#define JWPLC_UI_HAS_MENU_VIEWS 1

enum JWPLC_UIMenuValueKind : uint8_t
{
    JWPLC_UI_MENU_VALUE_NONE = 0,
    JWPLC_UI_MENU_VALUE_FLOAT,
    JWPLC_UI_MENU_VALUE_INT32,
    JWPLC_UI_MENU_VALUE_BOOL,
    JWPLC_UI_MENU_VALUE_TEXT, // A21: const char[] (VIEW_TEXT) o char[] (EDIT_PIN)
    JWPLC_UI_MENU_VALUE_IP4   // A21: uint8_t[4]
};

// Estilo BAR: vista completa para editar un número (CONFIG › medir un punto). Los textos son de quien la provee; live se
// vuelve a dibujar cuando cambia.
struct JWPLC_UIMenuEditView
{
    const char *title = nullptr;     // cabecera
    const char *action = nullptr;    // qué hacer («APLICA 10 V»)
    const char *liveLabel = nullptr; // «LECTURA»
    const char *live = nullptr;
    const char *prompt = nullptr;    // qué se escribe («VALOR DEL MULTIMETRO»)
    const char *hint = nullptr;      // ayuda de teclas, letra pequeña
    const char *okText = nullptr;    // verbo del pie
};

// Un nodo del árbol. parent es el índice (en la misma tabla) de un nodo
// SUBMENU declarado antes, o JWPLC_UI_MENU_ROOT. Se construye con los
// helpers JWPLC_UIMenuSubmenu/View/EditNum/EditBool.
struct JWPLC_UIMenuNode
{
    JWPLC_UIMenuNodeType type;
    JWPLC_UIMenuValueKind kind;
    uint8_t parent;
    uint8_t decimals;
    const char *label;
    void *value;
    float min;
    float max;
    float step;
    const char *unit;
    const char *falseText;
    const char *trueText;
    bool hasPillColors = false;
    uint16_t pillFalseBg = 0;
    uint16_t pillTrueBg = 0;
    uint16_t pillTextColor = 0xFFFF;
    const char *valuePrefix = nullptr;
    uint8_t zeroPad = 0;
    uint16_t lrStep = 0;
    bool directToggle = false;
    uint8_t targetView = 0xFFU;
    uint8_t confirmPopupId = 0xFFU;
    // A21: opciones de EDIT_ENUM (tabla const que vive todo el programa).
    const char *const *options = nullptr;
    uint8_t optionCount = 0;
    // A21: nodo protegido. Con el MENU bloqueado (setMenuLocked(true)) OK/RIGHT sobre
    // este nodo no actúa: deja una solicitud de desbloqueo (menuUnlockRequested()).
    bool locked = false;
    // A21 C2: fila visible sólo si *showIf == showWhen (nullptr = siempre). Ver JWPLC_UIMenuNodeShowIf.
    const bool *showIf = nullptr;
    bool showWhen = true;
    // A22 (estilo BAR, R3.4.1). Todos opcionales; los menús antiguos no los usan.
    const char *screenTitle = nullptr; // «Título al entrar» (SUBMENU); nullptr o vacío = label
    const char *description = nullptr; // línea secundaria bajo la opción (fila alta de 42 px)
    const char *okText = nullptr;      // verbo del pie («ENTRAR», «GUARDAR»); nullptr = según el tipo
    // SUBMENU: la sección tiene cambios sin guardar (cabecera BORRADOR y ESC pregunta antes de salir).
    // ACTION: fila «GUARDAR» de esa sección (se pinta en ámbar mientras *draftFlag sea true).
    const bool *draftFlag = nullptr;
    uint8_t discardConfirmId = 0xFFU; // SUBMENU: confirmación «¿Descartar cambios?» al salir con borrador
    const uint8_t *tone = nullptr;    // color del valor: JWPLC_UI_MENU_TONE_*
    const float *emptyStart = nullptr; // valor vacío (NAN): se ve «---» y se empieza a editar desde aquí
    // BAR: texto a la derecha mientras no se edita, en lugar del valor o del «>» (lectura en vivo, «2/3»).
    const char *shownText = nullptr;
    // ACTION que abre un SUBMENU de la misma tabla: varias filas pueden abrir la misma vista (AI0.0…AI0.3).
    uint8_t opens = 0xFFU;
    // Se llama justo antes de entrar a la vista (con el índice de esta fila): prepara sus textos y filas visibles.
    void (*beforeOpen)(uint8_t node) = nullptr;
    const JWPLC_UIMenuEditView *editView = nullptr;
    bool digitEdit = false; // EDIT_NUM con float: izquierda/derecha eligen la cifra y arriba/abajo la cambian (min >= 0)
};

// Color del valor de una fila en el estilo BAR (lo elige quien llena la variable de tono).
#define JWPLC_UI_MENU_TONE_NORMAL 0
#define JWPLC_UI_MENU_TONE_OK 1
#define JWPLC_UI_MENU_TONE_WARN 2
#define JWPLC_UI_MENU_TONE_ERROR 3
#define JWPLC_UI_MENU_TONE_MUTED 4

enum JWPLC_UIMenuRowStyle : uint8_t
{
    JWPLC_UI_MENU_ROW_FLAT = 0,
    JWPLC_UI_MENU_ROW_CARDS = 1,
    // A22 (R3.4.1): foco con barra lateral, cabecera de ruta de dos líneas, pie ESC/OK y GLCD ×2.
    JWPLC_UI_MENU_ROW_BAR = 2
};

// Geometría y paleta del estilo BAR. Los valores por defecto son los de la R3.4.1 (320 px de ancho).
struct JWPLC_UIMenuBar
{
    uint8_t margin = 7;        // margen lateral del foco
    uint8_t barWidth = 4;      // barra izquierda del foco
    uint8_t textX = 19;        // texto desde x (relativo al menú)
    uint8_t rowHeight = 24;    // fila normal
    uint8_t rowStep = 27;      // paso entre filas (3 px de separación)
    uint8_t compactHeight = 21; // lista que no cabe con el paso normal (p. ej. reloj de 7 filas)
    uint8_t compactStep = 23;
    uint8_t headerHeight = 43; // cabecera con ruta (dos líneas)
    uint8_t footerHeight = 30; // separador + ayudas ESC / OK
    uint16_t focus = 0x0988;     // #0B3344
    uint16_t accent = 0x66DF;    // #65DBFF
    uint16_t headerBg = 0x1187;  // #16303B
    uint16_t text = 0xF7BE;      // #F2F5F7
    uint16_t secondary = 0xA597; // #A4B3BC
    uint16_t amber = 0xFDE8;     // #FFBF47
    uint16_t green = 0x572E;     // #56E676
    uint16_t red = 0xFB0C;       // #FF6262
    uint16_t editBg = 0x5182;    // #543313
    uint16_t line = 0x31E8;      // #343C43
    const char *pathRoot = nullptr; // primer tramo de la ruta («CONFIG»); nullptr = cabecera de una línea
    const char *subtitle = nullptr; // cabecera de una línea: texto a la derecha («MENU PRINCIPAL»)
    bool footer = true;
};

struct JWPLC_UIMenuColors
{
    uint16_t text;
    uint16_t background;
    uint16_t value;
    uint16_t selectText;
    uint16_t selectBackground;
    uint16_t editText;
    uint16_t editBackground;
    uint16_t title;
    uint16_t titleBackground;
    uint16_t frame;

    JWPLC_UIMenuColors(
        uint16_t textValue = 0xFFFF,
        uint16_t backgroundValue = 0x0000,
        uint16_t valueValue = 0x07FF,
        uint16_t selectTextValue = 0x0000,
        uint16_t selectBackgroundValue = 0x07FF,
        uint16_t editTextValue = 0x0000,
        uint16_t editBackgroundValue = 0xFD20,
        uint16_t titleValue = 0x0000,
        uint16_t titleBackgroundValue = 0xFFFF,
        uint16_t frameValue = 0xFFFF);
};

struct JWPLC_UIMenu
{
    uint8_t id;
    uint8_t page;
    int16_t x;
    int16_t y;
    int16_t width;
    int16_t height;
    const char *title;
    const JWPLC_UIMenuNode *nodes;
    uint8_t nodeCount;
    uint8_t textSize;
    bool frame;
    JWPLC_UIMenuColors colors;
    const JWPLC_TFTFont *font = nullptr;
    JWPLC_UIMenuRowStyle rowStyle = JWPLC_UI_MENU_ROW_FLAT;
    uint8_t rowGap = 0;
    uint8_t cornerRadius = 0;
    uint8_t rowPadY = 0;
    uint8_t rowPadX = 0;
    bool inlineValue = false;
    bool selectOutlineOnly = false;
    uint16_t cardBackground = 0x18E3;
    uint16_t cardBorder = 0x39E7;
    uint8_t viewMask = 0xFFU;
    JWPLC_UIMenuBar bar; // sólo con rowStyle = JWPLC_UI_MENU_ROW_BAR
};

JWPLC_UIMenuNode JWPLC_UIMenuSubmenu(
    uint8_t parent,
    const char *label);

JWPLC_UIMenuNode JWPLC_UIMenuView(
    uint8_t parent,
    const char *label,
    const float *value,
    uint8_t decimals = 1,
    const char *unit = nullptr);

JWPLC_UIMenuNode JWPLC_UIMenuView(
    uint8_t parent,
    const char *label,
    const int32_t *value,
    const char *unit = nullptr);

JWPLC_UIMenuNode JWPLC_UIMenuView(
    uint8_t parent,
    const char *label,
    const bool *value,
    const char *falseText = "OFF",
    const char *trueText = "ON");

JWPLC_UIMenuNode JWPLC_UIMenuEditNum(
    uint8_t parent,
    const char *label,
    float *value,
    float min,
    float max,
    float step = 1.0f,
    uint8_t decimals = 1,
    const char *unit = nullptr);

JWPLC_UIMenuNode JWPLC_UIMenuEditNum(
    uint8_t parent,
    const char *label,
    int32_t *value,
    int32_t min,
    int32_t max,
    int32_t step = 1,
    const char *unit = nullptr);

JWPLC_UIMenuNode JWPLC_UIMenuEditBool(
    uint8_t parent,
    const char *label,
    bool *value,
    const char *falseText = "OFF",
    const char *trueText = "ON");

// Ítem de acción: con OK vuelve a la pantalla IDLE. Se dibuja con "<" a la derecha.
JWPLC_UIMenuNode JWPLC_UIMenuGoIdle(
    uint8_t parent,
    const char *label);

// Ítem de acción: con OK cambia a otra subvista (0..7) dentro de la página actual.
JWPLC_UIMenuNode JWPLC_UIMenuGoView(
    uint8_t parent,
    const char *label,
    uint8_t targetView);

// A21: texto de sólo lectura (IP asignada, MAC, versión). El texto se relee en
// cada refresco y la fila se repinta si cambia.
JWPLC_UIMenuNode JWPLC_UIMenuViewText(
    uint8_t parent,
    const char *label,
    const char *text);

// A21: lista de opciones. index es la posición en options (0..count-1).
JWPLC_UIMenuNode JWPLC_UIMenuEditEnum(
    uint8_t parent,
    const char *label,
    int32_t *index,
    const char *const *options,
    uint8_t count);

// A21: IPv4 editable por octetos (ip debe apuntar a 4 bytes).
JWPLC_UIMenuNode JWPLC_UIMenuEditIp(
    uint8_t parent,
    const char *label,
    uint8_t *ip);

// A21: PIN numérico de 4 a 6 dígitos, oculto. pin necesita digits + 1 bytes.
// La edición empieza en ceros (no muestra el PIN guardado).
JWPLC_UIMenuNode JWPLC_UIMenuEditPin(
    uint8_t parent,
    const char *label,
    char *pin,
    uint8_t digits = 4);

// A21: acción (Aplicar, Usar la del proyecto, Abrir historial…). OK la informa por
// menuChanged()/menuNode(); con JWPLC_UIMenuNodeConfirm pide confirmación antes.
JWPLC_UIMenuNode JWPLC_UIMenuAction(
    uint8_t parent,
    const char *label);

// width/height obligatorios (> 0). textSize 1 (filas de 12 px) o 2 (20 px).
JWPLC_UIMenu JWPLC_UIMenuField(
    uint8_t id,
    int16_t x,
    int16_t y,
    int16_t width,
    int16_t height,
    const char *title,
    const JWPLC_UIMenuNode *nodes,
    uint8_t nodeCount,
    uint8_t page = 0,
    uint8_t textSize = 1,
    bool frame = true,
    JWPLC_UIMenuColors colors = JWPLC_UIMenuColors(),
    const JWPLC_TFTFont *font = nullptr);

#define JWPLC_UI_HAS_MENU_CARDS 1
#define JWPLC_UI_HAS_MENU_BAR 1

// A22: estilo BAR (R3.4.1). pathRoot = primer tramo de la ruta de la cabecera (p. ej. el nombre de la pantalla);
// sin pathRoot la cabecera es de una línea con subtitle a la derecha.
inline JWPLC_UIMenu JWPLC_UIMenuBarStyle(
    JWPLC_UIMenu menu,
    const char *pathRoot = nullptr,
    const char *subtitle = nullptr,
    bool footer = true)
{
    menu.rowStyle = JWPLC_UI_MENU_ROW_BAR;
    menu.textSize = 2;
    menu.frame = false;
    menu.bar.pathRoot = pathRoot;
    menu.bar.subtitle = subtitle;
    menu.bar.footer = footer;
    return menu;
}

inline JWPLC_UIMenu JWPLC_UIMenuBarColors(
    JWPLC_UIMenu menu,
    uint16_t focus,
    uint16_t accent,
    uint16_t headerBg,
    uint16_t text,
    uint16_t secondary,
    uint16_t amber)
{
    menu.bar.focus = focus;
    menu.bar.accent = accent;
    menu.bar.headerBg = headerBg;
    menu.bar.text = text;
    menu.bar.secondary = secondary;
    menu.bar.amber = amber;
    return menu;
}

inline JWPLC_UIMenu JWPLC_UIMenuBarGeometry(
    JWPLC_UIMenu menu,
    uint8_t margin,
    uint8_t barWidth,
    uint8_t rowHeight,
    uint8_t rowStep)
{
    menu.bar.margin = margin;
    menu.bar.barWidth = barWidth;
    menu.bar.rowHeight = rowHeight;
    menu.bar.rowStep = rowStep;
    return menu;
}

// A22: «Título al entrar» del SUBMENU (cabecera al abrirlo); vacío = el texto de la opción.
inline JWPLC_UIMenuNode JWPLC_UIMenuNodeScreenTitle(JWPLC_UIMenuNode node, const char *screenTitle)
{
    node.screenTitle = screenTitle;
    return node;
}

// A22: descripción bajo la opción (estilo BAR: la fila pasa a 42 px en ese nivel).
inline JWPLC_UIMenuNode JWPLC_UIMenuNodeDescription(JWPLC_UIMenuNode node, const char *description)
{
    node.description = description;
    return node;
}

// A22: verbo del pie para la opción («ENTRAR», «GUARDAR», «REINICIAR»).
inline JWPLC_UIMenuNode JWPLC_UIMenuNodeOkText(JWPLC_UIMenuNode node, const char *okText)
{
    node.okText = okText;
    return node;
}

// A22: borrador de una sección (SUBMENU) o fila «GUARDAR» de esa sección (ACTION). discardConfirmId: confirmación
// que se pide al salir del SUBMENU con *draft en true.
inline JWPLC_UIMenuNode JWPLC_UIMenuNodeDraft(JWPLC_UIMenuNode node, const bool *draft, uint8_t discardConfirmId = 0xFFU)
{
    node.draftFlag = draft;
    node.discardConfirmId = discardConfirmId;
    return node;
}

// A22: color del valor según *tone (JWPLC_UI_MENU_TONE_*), para estados RUN/OK/FALLO.
inline JWPLC_UIMenuNode JWPLC_UIMenuNodeTone(JWPLC_UIMenuNode node, const uint8_t *tone)
{
    node.tone = tone;
    return node;
}

inline JWPLC_UIMenu JWPLC_UIMenuCardStyle(
    JWPLC_UIMenu menu,
    uint8_t rowGap = 4,
    uint8_t cornerRadius = 4,
    uint8_t rowPadY = 5,
    uint8_t rowPadX = 8,
    bool inlineValue = true,
    bool selectOutlineOnly = true,
    uint16_t cardBackground = 0x18E3,
    uint16_t cardBorder = 0x39E7)
{
    menu.rowStyle = JWPLC_UI_MENU_ROW_CARDS;
    menu.rowGap = rowGap;
    menu.cornerRadius = cornerRadius;
    menu.rowPadY = rowPadY;
    menu.rowPadX = rowPadX;
    menu.inlineValue = inlineValue;
    menu.selectOutlineOnly = selectOutlineOnly;
    menu.cardBackground = cardBackground;
    menu.cardBorder = cardBorder;
    return menu;
}

inline JWPLC_UIMenuNode JWPLC_UIMenuNodePill(
    JWPLC_UIMenuNode node,
    uint16_t falseBg,
    uint16_t trueBg,
    uint16_t textColor = 0xFFFF)
{
    node.hasPillColors = true;
    node.pillFalseBg = falseBg;
    node.pillTrueBg = trueBg;
    node.pillTextColor = textColor;
    return node;
}

inline JWPLC_UIMenuNode JWPLC_UIMenuNodeFormat(
    JWPLC_UIMenuNode node,
    const char *valuePrefix,
    uint8_t zeroPad = 0)
{
    node.valuePrefix = valuePrefix;
    node.zeroPad = zeroPad;
    return node;
}

inline JWPLC_UIMenuNode JWPLC_UIMenuNodeLRStep(
    JWPLC_UIMenuNode node,
    uint16_t lrStep)
{
    node.lrStep = lrStep;
    return node;
}

// Para valores medidos con varios decimales: se escriben cifra por cifra en vez de por pasos.
inline JWPLC_UIMenuNode JWPLC_UIMenuNodeDigits(
    JWPLC_UIMenuNode node)
{
    node.digitEdit = true;
    return node;
}

inline JWPLC_UIMenuNode JWPLC_UIMenuNodeDirectToggle(
    JWPLC_UIMenuNode node,
    bool direct = true)
{
    node.directToggle = direct;
    return node;
}

inline JWPLC_UIMenu JWPLC_UIMenuViews(
    JWPLC_UIMenu menu,
    uint8_t viewMask)
{
    menu.viewMask = viewMask;
    return menu;
}

inline JWPLC_UIMenuNode JWPLC_UIMenuNodeTargetView(
    JWPLC_UIMenuNode node,
    uint8_t targetView)
{
    node.targetView = targetView;
    return node;
}

inline JWPLC_UIMenuNode JWPLC_UIMenuNodeConfirm(
    JWPLC_UIMenuNode node,
    uint8_t popupId)
{
    node.confirmPopupId = popupId;
    return node;
}

// A21: marca un nodo como protegido por PIN (ver setMenuLocked).
inline JWPLC_UIMenuNode JWPLC_UIMenuNodeLocked(
    JWPLC_UIMenuNode node,
    bool locked = true)
{
    node.locked = locked;
    return node;
}

// A21 C2: fila condicional. El nodo sólo se ve (y se puede elegir) mientras *flag == when; al cambiar la variable el
// MENU se vuelve a armar solo. Ej.: IP, máscara, puerta y DNS visibles sólo con DHCP en NO.
#define JWPLC_UI_HAS_MENU_SHOW_IF 1
inline JWPLC_UIMenuNode JWPLC_UIMenuNodeShowIf(
    JWPLC_UIMenuNode node,
    const bool *flag,
    bool when = true)
{
    node.showIf = flag;
    node.showWhen = when;
    return node;
}

namespace JWPLCUI
{
    // A21: bloqueo de los nodos protegidos (PIN de administrador). Ver y moverse
    // sigue libre; OK/RIGHT sobre un nodo protegido con el MENU bloqueado no actúa
    // y deja una solicitud que la aplicación lee con menuUnlockRequested().
    void setMenuLocked(bool locked);
    bool menuLocked();
    bool menuUnlockRequested(uint8_t *menuId, uint8_t *nodeIndex);

    bool setMenus(const JWPLC_UIMenu *menus, size_t count);
    void clearMenus();
    size_t menuCount();
    bool menuChanged(uint8_t menuId, uint8_t *nodeIndex);
    uint8_t menuNode();
    bool menuEditing();
}

#endif // JWPLC_UI_MENU_H
