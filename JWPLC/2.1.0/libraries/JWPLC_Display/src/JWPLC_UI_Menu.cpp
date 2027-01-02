#include "JWPLC_UI_Menu.h"
#include <JWPLC_TFT.h>

#include "JWPLC_Display_API.h"
#include "JWPLC_UI.h"
#include "JWPLC_UI_Pages.h"
#include "JWPLC_UI_RuntimeHooks.h"

#include <JWPLC_GlobalPeripherals.h>
#include <Arduino.h>

#include <cmath>
#include <cstdio>
#include <cstring>

// Motor del MENU declarativo. Este TU sólo se enlaza si el sketch usa
// setMenus()/JWPLC_UIMenu*: los hooks jwplcUIMenu* de abajo reemplazan a las
// versiones weak de JWPLC_UI_API.cpp.
//
// Bus SPI: todo el dibujo ocurre dentro de jwplcUIMenuDrawStatic/DrawDirty,
// que el runtime llama con el bus TFT tomado. serviceInput() no toca la TFT.

namespace
{
    static constexpr uint8_t MAX_VISIBLE_ROWS = 16;
    static constexpr int16_t ROW_PAD_X = 3;
    static constexpr int16_t ROW_PAD_Y = 2;

    struct MenuRuntime
    {
        JWPLC_UIMenu def;
        uint8_t depth;                                // 1..MAX_DEPTH
        uint8_t parent[JWPLC_UI_MENU_MAX_DEPTH];      // SUBMENU abierto por nivel
        uint8_t selected[JWPLC_UI_MENU_MAX_DEPTH];    // posición entre los hijos
        uint8_t scroll[JWPLC_UI_MENU_MAX_DEPTH];
        uint32_t scrollKey; // BAR: lo último dibujado en la barra de desplazamiento (0 = nada)
        bool editing;
        float editFloat;
        int32_t editInt;
        bool focused;
        bool fullDirty;
        bool headerDirty;
        uint16_t dirtyRows;
        // Último valor dibujado por fila: clave de 32 bits (bits del float, entero,
        // IP empaquetada o hash del texto) y máscara de filas con clave válida.
        uint32_t cacheKey[MAX_VISIBLE_ROWS];
        uint16_t cacheValid;
        uint8_t changedNode;                          // índice + 1; 0 = sin cambios
        // A21: edición de IP (4 octetos) y PIN (dígitos ASCII), con cursor.
        uint8_t editBytes[8];
        uint8_t editCursor;
        // A21 C2: menú de la pantalla de sistema (bloqueo y confirmación propios) y nodos ocultos por showIf.
        bool system;
        uint64_t hiddenMask;
        // A22 estilo BAR: cabecera (estado) y pie (verbo) se repintan aparte; clave de lo último dibujado.
        bool footerDirty;
        uint32_t headerKey; // estado dibujado en la cabecera (EDITANDO, BORRADOR…)
        uint32_t footerKey; // ayudas dibujadas en el pie
        uint32_t liveKey;   // lectura dibujada en la vista de edición completa
    };

    MenuRuntime g_menus[JWPLC_UI_MENU_MAX_MENUS];
    uint8_t g_menuCount = 0;
    // Nodo del último menuChanged() que devolvió true (alpha.17, menuNode()).
    uint8_t g_lastMenuNode = 0;

    // A21: bloqueo de nodos protegidos (PIN de administrador).
    bool g_menuLocked = false;
    bool g_unlockPending = false;
    uint8_t g_unlockMenu = 0xFFU;
    uint8_t g_unlockNode = 0xFFU;

    // A21 C2: pantalla de sistema. Sus menús viven aparte de los del proyecto (g_menus) y no usan las ventanas
    // emergentes del proyecto: la confirmación la dibuja la pantalla de sistema.
    static constexpr uint8_t SYS_MAX_PAGES = 6;
    MenuRuntime g_sysMenus[SYS_MAX_PAGES];
    uint8_t g_sysCount = 0;
    bool g_sysLocked = true;
    bool g_sysUnlockPending = false;
    struct SysConfirm
    {
        bool pending;
        MenuRuntime *menu;
        uint8_t nodeIdx;
        uint8_t rowPos;
        bool fromEdit;
        uint8_t id;
        bool leave; // A22: salir del SUBMENU con borrador (descartar)
    };
    SysConfirm g_sysConfirm = {false, nullptr, 0, 0, false, 0xFFU, false};

    bool nodeVisible(const JWPLC_UIMenuNode &node)
    {
        return node.showIf == nullptr || *node.showIf == node.showWhen;
    }

    bool isMenuOnView(const MenuRuntime &m, uint8_t subView)
    {
        return (m.def.viewMask == 0U)
                   ? (subView == 0U)
                   : (subView < 8U && ((m.def.viewMask & static_cast<uint8_t>(1U << subView)) != 0U));
    }

    bool isMenuOnPageView(const MenuRuntime &m, uint8_t page, uint8_t subView)
    {
        return m.def.page == page && isMenuOnView(m, subView);
    }

    // ------------------------------------------------------------------
    // Árbol
    // ------------------------------------------------------------------

    uint8_t childCount(const MenuRuntime &m, uint8_t parent)
    {
        uint8_t count = 0;
        for (uint8_t i = 0; i < m.def.nodeCount; ++i)
        {
            if (m.def.nodes[i].parent == parent && nodeVisible(m.def.nodes[i]))
                count++;
        }
        return count;
    }

    // Índice del nodo que ocupa la posición pos entre los hijos de parent.
    int16_t childAt(const MenuRuntime &m, uint8_t parent, uint8_t pos)
    {
        uint8_t seen = 0;
        for (uint8_t i = 0; i < m.def.nodeCount; ++i)
        {
            if (m.def.nodes[i].parent != parent || !nodeVisible(m.def.nodes[i]))
                continue;
            if (seen == pos)
                return i;
            seen++;
        }
        return -1;
    }

    uint8_t level(const MenuRuntime &m)
    {
        return (uint8_t)(m.depth - 1);
    }

    uint8_t currentParent(const MenuRuntime &m)
    {
        return m.parent[level(m)];
    }

    // ------------------------------------------------------------------
    // Geometría
    // ------------------------------------------------------------------

    uint8_t textScale(const MenuRuntime &m)
    {
        return (m.def.textSize >= 2) ? 2 : 1;
    }

    int16_t border(const MenuRuntime &m)
    {
        return m.def.frame ? 1 : 0;
    }

    bool isCardsStyle(const MenuRuntime &m)
    {
        return m.def.rowStyle == JWPLC_UI_MENU_ROW_CARDS;
    }

    bool isBar(const MenuRuntime &m)
    {
        return m.def.rowStyle == JWPLC_UI_MENU_ROW_BAR;
    }

    // ------------------------------------------------------------------
    // A22: estilo BAR (R3.4.1). Una sola función de geometría para todas las filas de un nivel: la altura se decide
    // por el tipo de lista (con descripción, normal o compacta) y no cambia al mostrarse u ocultarse filas.
    // ------------------------------------------------------------------
    struct BarLayout
    {
        int16_t top;      // y de la primera fila
        int16_t rowH;     // alto del foco
        int16_t step;     // paso entre filas
        int16_t textDy;   // y del texto dentro de la fila
        int16_t footerY;  // y del separador del pie (o fin del área de filas)
        int16_t headerH;
        uint8_t rows;     // filas que caben
        bool described;   // filas con descripción (label ×2 + descripción ×1)
    };

    int16_t barRowsFit(int16_t avail, int16_t rowH, int16_t step)
    {
        if (avail < rowH || step <= 0)
            return 0;
        return (int16_t)((avail - rowH) / step + 1);
    }

    BarLayout barLayout(const MenuRuntime &m, uint8_t parent)
    {
        const JWPLC_UIMenuBar &b = m.def.bar;
        BarLayout L;
        L.headerH = (b.pathRoot != nullptr) ? (int16_t)b.headerHeight : 31;
        L.top = (int16_t)(m.def.y + L.headerH + 3);
        L.footerY = (int16_t)(m.def.y + m.def.height - (b.footer ? b.footerHeight : 0));
        const int16_t avail = (int16_t)(L.footerY - L.top);

        uint8_t total = 0;
        bool desc = false;
        for (uint8_t i = 0; i < m.def.nodeCount; ++i)
        {
            if (m.def.nodes[i].parent != parent)
                continue;
            total++;
            if (m.def.nodes[i].description != nullptr && m.def.nodes[i].description[0] != '\0')
                desc = true;
        }

        if (desc && total <= barRowsFit(avail, 42, 44))
        {
            L.rowH = 42;
            L.step = 44;
            L.textDy = 6;
            L.described = true;
        }
        else
        {
            const int16_t normal = barRowsFit(avail, b.rowHeight, b.rowStep);
            const bool compact = total > normal && total <= barRowsFit(avail, b.compactHeight, b.compactStep);
            L.rowH = compact ? b.compactHeight : b.rowHeight;
            L.step = compact ? b.compactStep : b.rowStep;
            L.textDy = (int16_t)((L.rowH - 13) / 2);
            L.described = false;
        }
        int16_t rows = barRowsFit(avail, L.rowH, L.step);
        if (rows > MAX_VISIBLE_ROWS)
            rows = MAX_VISIBLE_ROWS;
        L.rows = (uint8_t)(rows > 0 ? rows : 0);
        return L;
    }

    int16_t effectiveRowPadY(const MenuRuntime &m)
    {
        if (m.def.rowPadY > 0)
            return (int16_t)m.def.rowPadY;
        return isCardsStyle(m) ? 5 : ROW_PAD_Y;
    }

    int16_t effectiveRowPadX(const MenuRuntime &m)
    {
        if (m.def.rowPadX > 0)
            return (int16_t)m.def.rowPadX;
        return isCardsStyle(m) ? 8 : ROW_PAD_X;
    }

    int16_t effectiveRowGap(const MenuRuntime &m)
    {
        return isCardsStyle(m) ? (int16_t)m.def.rowGap : 0;
    }

    int16_t rowHeight(const MenuRuntime &m)
    {
        return (int16_t)(8 * textScale(m) + 2 * effectiveRowPadY(m));
    }

    int16_t headerHeight(const MenuRuntime &m)
    {
        return (m.def.title != nullptr) ? rowHeight(m) : 0;
    }

    uint8_t visibleRows(const MenuRuntime &m)
    {
        if (isBar(m))
            return barLayout(m, currentParent(m)).rows;
        const int16_t avail = m.def.height - 2 * border(m) - headerHeight(m);
        const int16_t rh = rowHeight(m);
        const int16_t gap = effectiveRowGap(m);
        const int16_t step = rh + gap;
        int16_t rows = (avail > 0 && step > 0) ? (avail + gap) / step : 0;
        if (rows > MAX_VISIBLE_ROWS)
            rows = MAX_VISIBLE_ROWS;
        return (uint8_t)rows;
    }

    int16_t rowY(const MenuRuntime &m, uint8_t row)
    {
        if (isBar(m))
        {
            const BarLayout L = barLayout(m, currentParent(m));
            return (int16_t)(L.top + row * L.step);
        }
        return (int16_t)(m.def.y + border(m) + headerHeight(m) + row * (rowHeight(m) + effectiveRowGap(m)));
    }

    // ------------------------------------------------------------------
    // Valores
    // ------------------------------------------------------------------

    float readValue(const JWPLC_UIMenuNode &node)
    {
        if (node.value == nullptr)
            return 0.0f;

        switch (node.kind)
        {
        case JWPLC_UI_MENU_VALUE_FLOAT:
            return *static_cast<const float *>(node.value);
        case JWPLC_UI_MENU_VALUE_INT32:
            return (float)*static_cast<const int32_t *>(node.value);
        case JWPLC_UI_MENU_VALUE_BOOL:
            return *static_cast<const bool *>(node.value) ? 1.0f : 0.0f;
        default:
            return 0.0f;
        }
    }

    // Nodos sin variable: sólo navegan o actúan.
    bool isActionNode(const JWPLC_UIMenuNode &node)
    {
        return node.type == JWPLC_UI_MENU_SUBMENU ||
               node.type == JWPLC_UI_MENU_GO_IDLE ||
               node.type == JWPLC_UI_MENU_GO_VIEW ||
               node.type == JWPLC_UI_MENU_ACTION;
    }

    bool isEditNode(const JWPLC_UIMenuNode &node)
    {
        return node.type == JWPLC_UI_MENU_EDIT_NUM ||
               node.type == JWPLC_UI_MENU_EDIT_BOOL ||
               node.type == JWPLC_UI_MENU_EDIT_ENUM ||
               node.type == JWPLC_UI_MENU_EDIT_IP ||
               node.type == JWPLC_UI_MENU_EDIT_PIN;
    }

    // A22 BAR: sólo reciben el foco las filas que hacen algo; las de lectura no deben parecer editables.
    bool isInteractive(const JWPLC_UIMenuNode &node)
    {
        if (node.type == JWPLC_UI_MENU_VIEW || node.type == JWPLC_UI_MENU_VIEW_TEXT)
            return node.targetView < 8U || node.confirmPopupId != 0xFFU;
        return true;
    }

    bool focusable(const MenuRuntime &m, const JWPLC_UIMenuNode &node)
    {
        return !isBar(m) || isInteractive(node);
    }

    // Posición (entre los hijos visibles) de la primera fila con foco; 0 si no hay ninguna.
    uint8_t firstFocusable(const MenuRuntime &m, uint8_t parent)
    {
        uint8_t pos = 0;
        for (uint8_t i = 0; i < m.def.nodeCount; ++i)
        {
            const JWPLC_UIMenuNode &n = m.def.nodes[i];
            if (n.parent != parent || !nodeVisible(n))
                continue;
            if (focusable(m, n))
                return pos;
            pos++;
        }
        return 0;
    }

    bool anyFocusable(const MenuRuntime &m, uint8_t parent)
    {
        for (uint8_t i = 0; i < m.def.nodeCount; ++i)
        {
            const JWPLC_UIMenuNode &n = m.def.nodes[i];
            if (n.parent == parent && nodeVisible(n) && focusable(m, n))
                return true;
        }
        return false;
    }

    uint8_t pinDigits(const JWPLC_UIMenuNode &node)
    {
        const long d = lroundf(node.max);
        return (uint8_t)((d < 4) ? 4 : (d > 6 ? 6 : d));
    }

    uint32_t textHash(const char *text)
    {
        uint32_t h = 2166136261u; // FNV-1a
        if (text == nullptr)
            return h;
        for (const char *c = text; *c != '\0'; ++c)
        {
            h ^= (uint8_t)*c;
            h *= 16777619u;
        }
        return h;
    }

    // Clave del valor que muestra la fila: si cambia, la fila se repinta.
    uint32_t valueKey(const JWPLC_UIMenuNode &node)
    {
        if (isActionNode(node) || node.value == nullptr)
            return 0;
        switch (node.kind)
        {
        case JWPLC_UI_MENU_VALUE_FLOAT:
        {
            uint32_t bits = 0;
            const float v = *static_cast<const float *>(node.value);
            memcpy(&bits, &v, sizeof(bits));
            return bits;
        }
        case JWPLC_UI_MENU_VALUE_INT32:
            return (uint32_t)*static_cast<const int32_t *>(node.value);
        case JWPLC_UI_MENU_VALUE_BOOL:
            return *static_cast<const bool *>(node.value) ? 1u : 0u;
        case JWPLC_UI_MENU_VALUE_TEXT:
            return textHash(static_cast<const char *>(node.value));
        case JWPLC_UI_MENU_VALUE_IP4:
        {
            const uint8_t *ip = static_cast<const uint8_t *>(node.value);
            return ((uint32_t)ip[0] << 24) | ((uint32_t)ip[1] << 16) | ((uint32_t)ip[2] << 8) | ip[3];
        }
        default:
            return 0;
        }
    }

    void formatIp(const uint8_t *ip, int8_t cursor, char *out, size_t size)
    {
        size_t len = 0;
        out[0] = '\0';
        for (uint8_t i = 0; i < 4 && len + 1 < size; ++i)
        {
            const int n = snprintf(out + len, size - len, (i == (uint8_t)cursor && cursor >= 0) ? "%s[%u]" : "%s%u",
                                   (i == 0) ? "" : ".", (unsigned)ip[i]);
            if (n < 0)
                break;
            len += (size_t)n;
            if (len >= size)
            {
                len = size - 1;
                break;
            }
        }
    }

    void formatNumber(const JWPLC_UIMenuNode &node, float value, int32_t intValue, char *out, size_t size)
    {
        if (node.kind == JWPLC_UI_MENU_VALUE_FLOAT && isnan(value))
        {
            snprintf(out, size, "---");
            return;
        }
        const char *pfx = (node.valuePrefix != nullptr) ? node.valuePrefix : "";
        if (node.kind == JWPLC_UI_MENU_VALUE_INT32)
        {
            if (node.zeroPad > 1)
                snprintf(out, size, "%s%0*ld", pfx, (int)node.zeroPad, (long)intValue);
            else
                snprintf(out, size, "%s%ld", pfx, (long)intValue);
        }
        else
            snprintf(out, size, "%s%.*f", pfx, (int)node.decimals, (double)value);

        if (node.unit != nullptr && node.unit[0] != '\0')
        {
            const size_t len = strlen(out);
            snprintf(out + len, size - len, " %s", node.unit);
        }
    }

    bool editsDigits(const JWPLC_UIMenuNode &node)
    {
        return node.digitEdit && node.type == JWPLC_UI_MENU_EDIT_NUM && node.kind == JWPLC_UI_MENU_VALUE_FLOAT;
    }

    uint8_t integerDigits(const JWPLC_UIMenuNode &node)
    {
        uint8_t n = 1;
        for (uint32_t v = (uint32_t)node.max; v >= 10; v /= 10)
            ++n;
        return n;
    }

    uint32_t power10(uint8_t n)
    {
        uint32_t p = 1;
        while (n-- > 0)
            p *= 10;
        return p;
    }

    // «4[9]4.700 ohm»: todas las cifras, con la que se está cambiando entre corchetes.
    void formatDigits(const MenuRuntime &m, const JWPLC_UIMenuNode &node, char *out, size_t size)
    {
        char digits[20];
        const uint8_t ints = integerDigits(node);
        snprintf(digits, sizeof(digits), "%0*.*f", (int)(ints + (node.decimals ? node.decimals + 1 : 0)), (int)node.decimals,
                 (double)m.editFloat);
        const uint8_t at = m.editCursor < ints ? m.editCursor : (uint8_t)(m.editCursor + 1); // salta el punto
        const bool unit = node.unit != nullptr && node.unit[0] != '\0';
        snprintf(out, size, "%.*s[%c]%s%s%s", (int)at, digits, digits[at], digits + at + 1, unit ? " " : "", unit ? node.unit : "");
    }

    void formatNode(const MenuRuntime &m, const JWPLC_UIMenuNode &node, bool editingRow, char *out, size_t size)
    {
        out[0] = '\0';

        if (node.type == JWPLC_UI_MENU_SUBMENU)
        {
            snprintf(out, size, ">");
            return;
        }

        if (node.type == JWPLC_UI_MENU_GO_IDLE)
        {
            snprintf(out, size, "<");
            return;
        }

        if (node.type == JWPLC_UI_MENU_GO_VIEW || node.type == JWPLC_UI_MENU_ACTION)
        {
            snprintf(out, size, ">");
            return;
        }

        if (node.type == JWPLC_UI_MENU_VIEW_TEXT)
        {
            snprintf(out, size, "%s", (node.value != nullptr) ? static_cast<const char *>(node.value) : "");
            return;
        }

        if (node.type == JWPLC_UI_MENU_EDIT_ENUM)
        {
            const int32_t idx = editingRow ? m.editInt
                                           : ((node.value != nullptr) ? *static_cast<const int32_t *>(node.value) : -1);
            const char *text = (node.options != nullptr && idx >= 0 && idx < (int32_t)node.optionCount)
                                   ? node.options[idx]
                                   : "?";
            snprintf(out, size, "%s", (text != nullptr) ? text : "?");
            return;
        }

        if (node.type == JWPLC_UI_MENU_EDIT_IP)
        {
            if (editingRow)
                formatIp(m.editBytes, (int8_t)m.editCursor, out, size);
            else if (node.value != nullptr)
                formatIp(static_cast<const uint8_t *>(node.value), -1, out, size);
            return;
        }

        if (node.type == JWPLC_UI_MENU_EDIT_PIN)
        {
            // Oculto: '*' por dígito; en edición sólo se ve el dígito del cursor.
            const uint8_t digits = pinDigits(node);
            size_t len = 0;
            for (uint8_t i = 0; i < digits && len + 4 < size; ++i)
            {
                if (editingRow && i == m.editCursor)
                {
                    out[len++] = '[';
                    out[len++] = (char)m.editBytes[i];
                    out[len++] = ']';
                }
                else
                {
                    out[len++] = '*';
                }
            }
            out[len] = '\0';
            return;
        }

        if (node.kind == JWPLC_UI_MENU_VALUE_BOOL)
        {
            const bool state = editingRow
                                   ? (m.editInt != 0)
                                   : (readValue(node) != 0.0f);
            const char *text = state ? node.trueText : node.falseText;
            snprintf(out, size, "%s", (text != nullptr) ? text : (state ? "ON" : "OFF"));
            return;
        }

        if (editingRow && editsDigits(node))
            formatDigits(m, node, out, size);
        else if (editingRow)
            formatNumber(node, m.editFloat, m.editInt, out, size);
        else
            formatNumber(node, readValue(node), (node.kind == JWPLC_UI_MENU_VALUE_INT32 && node.value != nullptr)
                                                    ? *static_cast<const int32_t *>(node.value)
                                                    : 0,
                         out, size);
    }

    // ------------------------------------------------------------------
    // Dirty
    // ------------------------------------------------------------------

    void markRow(MenuRuntime &m, uint8_t pos)
    {
        const uint8_t sc = m.scroll[level(m)];
        if (pos < sc)
            return;
        const uint8_t row = (uint8_t)(pos - sc);
        if (row < visibleRows(m))
            m.dirtyRows |= (uint16_t)(1u << row);
    }

    void markAll(MenuRuntime &m)
    {
        m.fullDirty = true;
        m.cacheValid = 0;
        m.headerKey = 0;
        m.footerKey = 0;
    }

    uint64_t hiddenMaskOf(const MenuRuntime &m)
    {
        uint64_t mask = 0;
        for (uint8_t i = 0; i < m.def.nodeCount && i < 64; ++i)
        {
            if (!nodeVisible(m.def.nodes[i]))
                mask |= (uint64_t)1 << i;
        }
        return mask;
    }

    void resetMenu(MenuRuntime &m)
    {
        m.depth = 1;
        for (uint8_t i = 0; i < JWPLC_UI_MENU_MAX_DEPTH; ++i)
        {
            m.parent[i] = JWPLC_UI_MENU_ROOT;
            m.selected[i] = 0;
            m.scroll[i] = 0;
        }
        m.editing = false;
        m.dirtyRows = 0;
        m.headerDirty = false;
        m.hiddenMask = hiddenMaskOf(m);
        if (isBar(m))
            m.selected[0] = firstFocusable(m, JWPLC_UI_MENU_ROOT);
        markAll(m);
    }

    bool anyDirty(const MenuRuntime &m)
    {
        return m.fullDirty || m.headerDirty || m.footerDirty || m.dirtyRows != 0;
    }

    // ------------------------------------------------------------------
    // Navegación
    // ------------------------------------------------------------------

    void ensureVisible(MenuRuntime &m)
    {
        const uint8_t lv = level(m);
        const uint8_t rows = visibleRows(m);
        if (rows == 0)
            return;

        const uint8_t sel = m.selected[lv];
        uint8_t sc = m.scroll[lv];

        if (sel < sc)
            sc = sel;
        else if (sel >= (uint8_t)(sc + rows))
            sc = (uint8_t)(sel - rows + 1);

        if (sc != m.scroll[lv])
        {
            m.scroll[lv] = sc;
            m.dirtyRows = (uint16_t)((1u << rows) - 1u);
            m.headerDirty = true; // flechas de scroll
            m.cacheValid = 0;
        }
    }

    void enterLevel(MenuRuntime &m, uint8_t submenu)
    {
        if (m.depth >= JWPLC_UI_MENU_MAX_DEPTH || childCount(m, submenu) == 0)
            return;
        m.depth++;
        m.parent[level(m)] = submenu;
        m.hiddenMask = hiddenMaskOf(m);
        m.selected[level(m)] = isBar(m) ? firstFocusable(m, submenu) : 0;
        m.scroll[level(m)] = 0;
        markAll(m);
    }

    void leaveLevel(MenuRuntime &m)
    {
        if (m.depth <= 1)
            return;
        m.depth--;
        m.editing = false;
        markAll(m);
    }

    // Nodo con vista propia para editarse: ocupa toda la pantalla mientras dura la edición.
    const JWPLC_UIMenuEditView *openEditView(const MenuRuntime &m)
    {
        if (!m.editing || !isBar(m))
            return nullptr;
        const int16_t idx = childAt(m, currentParent(m), m.selected[level(m)]);
        return idx >= 0 ? m.def.nodes[idx].editView : nullptr;
    }

    void endEdit(MenuRuntime &m, uint8_t pos)
    {
        const bool view = openEditView(m) != nullptr;
        m.editing = false;
        if (view)
            markAll(m);
        else
            markRow(m, pos);
    }

    void startEdit(MenuRuntime &m, const JWPLC_UIMenuNode &node, uint8_t pos)
    {
        if (node.value == nullptr)
            return;
        m.editing = true;
        m.editCursor = 0;
        if (node.type == JWPLC_UI_MENU_EDIT_IP)
            memcpy(m.editBytes, node.value, 4);
        else if (node.type == JWPLC_UI_MENU_EDIT_PIN)
            memset(m.editBytes, '0', sizeof(m.editBytes)); // nunca muestra el PIN guardado
        else if (node.type == JWPLC_UI_MENU_EDIT_ENUM)
        {
            const int32_t idx = *static_cast<const int32_t *>(node.value);
            m.editInt = (idx >= 0 && idx < (int32_t)node.optionCount) ? idx : 0;
        }
        else if (node.kind == JWPLC_UI_MENU_VALUE_INT32)
            m.editInt = *static_cast<const int32_t *>(node.value);
        else if (node.kind == JWPLC_UI_MENU_VALUE_BOOL)
            m.editInt = *static_cast<const bool *>(node.value) ? 1 : 0;
        else
        {
            m.editFloat = *static_cast<const float *>(node.value);
            if (isnan(m.editFloat))
            {
                m.editFloat = node.emptyStart != nullptr ? *node.emptyStart : node.min;
                m.editFloat = m.editFloat < node.min ? node.min : (m.editFloat > node.max ? node.max : m.editFloat);
            }
        }
        if (editsDigits(node))
            m.editCursor = (uint8_t)(integerDigits(node) - 1); // unidades
        if (openEditView(m) != nullptr)
            markAll(m);
        else
            markRow(m, pos);
    }

    void commitEdit(MenuRuntime &m, uint8_t nodeIndex, uint8_t pos)
    {
        const JWPLC_UIMenuNode &node = m.def.nodes[nodeIndex];
        if (node.type == JWPLC_UI_MENU_EDIT_IP)
            memcpy(node.value, m.editBytes, 4);
        else if (node.type == JWPLC_UI_MENU_EDIT_PIN)
        {
            const uint8_t digits = pinDigits(node);
            char *pin = static_cast<char *>(node.value);
            memcpy(pin, m.editBytes, digits);
            pin[digits] = '\0';
        }
        else if (node.kind == JWPLC_UI_MENU_VALUE_INT32)
            *static_cast<int32_t *>(node.value) = m.editInt;
        else if (node.kind == JWPLC_UI_MENU_VALUE_BOOL)
            *static_cast<bool *>(node.value) = (m.editInt != 0);
        else
            *static_cast<float *>(node.value) = m.editFloat;

        m.changedNode = (uint8_t)(nodeIndex + 1);
        endEdit(m, pos);
    }

    // Índice de paso del valor editado dentro de [min, max].
    uint32_t stepCount(const JWPLC_UIMenuNode &node)
    {
        const float span = node.max - node.min;
        const float step = (node.step > 0.0f) ? node.step : 1.0f;
        if (span <= 0.0f)
            return 0;
        return (uint32_t)lroundf(span / step);
    }

    void applyStepIndex(MenuRuntime &m, const JWPLC_UIMenuNode &node, uint32_t idx)
    {
        const float step = (node.step > 0.0f) ? node.step : 1.0f;
        if (node.kind == JWPLC_UI_MENU_VALUE_INT32)
            m.editInt = (int32_t)lroundf(node.min) + (int32_t)idx * (int32_t)lroundf(step);
        else
            m.editFloat = node.min + (float)idx * step;
    }

    uint32_t currentStepIndex(const MenuRuntime &m, const JWPLC_UIMenuNode &node)
    {
        const float step = (node.step > 0.0f) ? node.step : 1.0f;
        const float value = (node.kind == JWPLC_UI_MENU_VALUE_INT32) ? (float)m.editInt : m.editFloat;
        const long idx = lroundf((value - node.min) / step);
        const uint32_t maxIdx = stepCount(node);
        if (idx < 0)
            return 0;
        return ((uint32_t)idx > maxIdx) ? maxIdx : (uint32_t)idx;
    }

    struct PendingConfirmCtx
    {
        uint8_t menuIdx;
        uint8_t nodeIdx;
        uint8_t rowPos;
        bool fromEdit;
    };

    PendingConfirmCtx g_pendingConfirm = {0, 0, 0, false};

    void executeNode(MenuRuntime &m, uint8_t nodeIdx, uint8_t rowPos, bool fromEdit)
    {
        if (nodeIdx >= m.def.nodeCount)
            return;
        const JWPLC_UIMenuNode &node = m.def.nodes[nodeIdx];

        if (fromEdit)
        {
            commitEdit(m, nodeIdx, rowPos);
            JWPLCUI::requestRefresh();
            if (node.targetView < 8U && !m.system)
                JWPLCUI::setPageView(m.def.page, node.targetView);
            return;
        }

        if (node.type == JWPLC_UI_MENU_SUBMENU || (node.type == JWPLC_UI_MENU_ACTION && node.opens < m.def.nodeCount))
        {
            if (node.beforeOpen != nullptr)
                node.beforeOpen(nodeIdx);
            enterLevel(m, node.type == JWPLC_UI_MENU_SUBMENU ? nodeIdx : node.opens);
            if (node.targetView < 8U && !m.system)
                JWPLCUI::setPageView(m.def.page, node.targetView);
        }
        else if (node.type == JWPLC_UI_MENU_EDIT_BOOL && node.directToggle)
        {
            if (node.value != nullptr)
            {
                bool *target = static_cast<bool *>(node.value);
                *target = !(*target);
                m.changedNode = (uint8_t)(nodeIdx + 1);
                markRow(m, rowPos);
                JWPLCUI::requestRefresh();
            }
            if (node.targetView < 8U && !m.system)
                JWPLCUI::setPageView(m.def.page, node.targetView);
        }
        else if (node.type == JWPLC_UI_MENU_GO_IDLE)
        {
            JWPLC_Display.goIdle();
        }
        else if (node.type == JWPLC_UI_MENU_GO_VIEW || node.type == JWPLC_UI_MENU_ACTION ||
                 (node.type == JWPLC_UI_MENU_VIEW && (node.targetView < 8U || node.confirmPopupId != 0xFFU)))
        {
            m.changedNode = (uint8_t)(nodeIdx + 1);
            if (node.targetView < 8U && !m.system)
                JWPLCUI::setPageView(m.def.page, node.targetView);
        }
    }

    void executeConfirmedNode(uint8_t menuIdx, uint8_t nodeIdx, uint8_t rowPos, bool fromEdit)
    {
        if (menuIdx >= g_menuCount)
            return;
        executeNode(g_menus[menuIdx], nodeIdx, rowPos, fromEdit);
    }

    void onMenuConfirmAccepted(void *ctx)
    {
        const PendingConfirmCtx *p = static_cast<const PendingConfirmCtx *>(ctx);
        if (p != nullptr)
        {
            executeConfirmedNode(p->menuIdx, p->nodeIdx, p->rowPos, p->fromEdit);
        }
    }

    // Nodo con confirmación: el menú del proyecto usa su ventana CONFIRM; el de sistema deja la pregunta pendiente
    // para la pantalla de sistema. true = quedó pendiente (no ejecutar todavía).
    bool requestConfirm(MenuRuntime &m, const JWPLC_UIMenuNode &node, uint8_t nodeIdx, uint8_t pos, bool fromEdit)
    {
        if (node.confirmPopupId == 0xFFU)
            return false;
        if (m.system)
        {
            g_sysConfirm = {true, &m, nodeIdx, pos, fromEdit, node.confirmPopupId, false};
            return true;
        }
        g_pendingConfirm = {(uint8_t)(&m - g_menus), nodeIdx, pos, fromEdit};
        return jwplcUIOverlayRequestConfirm(node.confirmPopupId, onMenuConfirmAccepted, &g_pendingConfirm);
    }

    // A22 BAR: ↑ ↓ recorren sólo las filas con foco, con salto entre extremos. Sin filas con foco (vista de
    // lectura) desplazan la lista de a una página.
    bool barMove(MenuRuntime &m, uint8_t parent, uint8_t count)
    {
        const uint8_t lv = level(m);
        uint8_t focusPos[JWPLC_UI_MENU_MAX_NODES];
        uint8_t n = 0;
        uint8_t current = 0;
        for (uint8_t pos = 0; pos < count; ++pos)
        {
            const int16_t idx = childAt(m, parent, pos);
            if (idx >= 0 && isInteractive(m.def.nodes[idx]))
            {
                if (pos == m.selected[lv])
                    current = n;
                focusPos[n++] = pos;
            }
        }

        if (n == 0)
        {
            const uint8_t rows = visibleRows(m);
            if (rows == 0 || count <= rows)
            {
                uint32_t dummy = 0;
                return JWPLC_Buttons.applyAxis(&dummy, 0, 0, BTN_UP, BTN_DOWN, false, false);
            }
            const uint32_t pages = (uint32_t)((count + rows - 1) / rows);
            uint32_t pg = m.scroll[lv] / rows;
            const uint32_t before = pg;
            const bool moved = JWPLC_Buttons.applyAxis(&pg, 0, pages - 1, BTN_UP, BTN_DOWN, false, false);
            if (pg != before)
            {
                m.scroll[lv] = (uint8_t)(pg * rows);
                markAll(m);
            }
            return moved;
        }

        uint32_t k = current;
        if (!JWPLC_Buttons.applyAxis(&k, 0, (uint32_t)(n - 1), BTN_UP, BTN_DOWN, true, false))
            return false;
        const uint8_t before = m.selected[lv];
        const uint8_t after = focusPos[k];
        if (after != before)
        {
            markRow(m, before);
            m.selected[lv] = after;
            markRow(m, after);
            ensureVisible(m);
        }
        return true;
    }

    // A22: salir de un SUBMENU con borrador. Aceptar descarta: sube de nivel e informa el SUBMENU por menuChanged()
    // (quien lo provee recarga su borrador). true = quedó pendiente.
    PendingConfirmCtx g_pendingLeave = {0, 0, 0, false};

    void onMenuLeaveAccepted(void *ctx)
    {
        const PendingConfirmCtx *p = static_cast<const PendingConfirmCtx *>(ctx);
        if (p == nullptr || p->menuIdx >= g_menuCount)
            return;
        MenuRuntime &m = g_menus[p->menuIdx];
        leaveLevel(m);
        m.changedNode = (uint8_t)(p->nodeIdx + 1);
        JWPLCUI::requestRefresh();
    }

    bool requestLeave(MenuRuntime &m, uint8_t sectionIdx)
    {
        const uint8_t id = m.def.nodes[sectionIdx].discardConfirmId;
        if (m.system)
        {
            g_sysConfirm = {true, &m, sectionIdx, 0, false, id, true};
            return true;
        }
        g_pendingLeave = {(uint8_t)(&m - g_menus), sectionIdx, 0, false};
        return jwplcUIOverlayRequestConfirm(id, onMenuLeaveAccepted, &g_pendingLeave);
    }

    bool handleEdit(MenuRuntime &m)
    {
        const uint8_t lv = level(m);
        const uint8_t pos = m.selected[lv];
        const int16_t nodeIndex = childAt(m, currentParent(m), pos);
        if (nodeIndex < 0)
        {
            m.editing = false;
            return false;
        }
        const JWPLC_UIMenuNode &node = m.def.nodes[nodeIndex];

        if (JWPLC_Buttons.pressed(BTN_ESC))
        {
            endEdit(m, pos);
            JWPLC_Buttons.clearPendingInput();
            return true;
        }

        if (JWPLC_Buttons.pressed(BTN_OK))
        {
            // CONFIG: en el PIN, OK pasa a la cifra siguiente y en la última lo acepta.
            if (m.system && node.type == JWPLC_UI_MENU_EDIT_PIN && m.editCursor + 1 < pinDigits(node))
            {
                m.editCursor++;
                markRow(m, pos);
                JWPLC_Buttons.clearPendingInput();
                return true;
            }
            if (requestConfirm(m, node, (uint8_t)nodeIndex, pos, true))
            {
                JWPLC_Buttons.clearPendingInput();
                return true;
            }
            executeNode(m, (uint8_t)nodeIndex, pos, true);
            JWPLC_Buttons.clearPendingInput();
            return true;
        }

        // LEFT/RIGHT no tienen repeat: se consumen todas las pulsaciones
        // pendientes para que ninguna quede como navegación al confirmar.
        uint8_t left = 0;
        uint8_t right = 0;
        while (JWPLC_Buttons.pressed(BTN_LEFT))
            left++;
        while (JWPLC_Buttons.pressed(BTN_RIGHT))
            right++;

        if (node.type == JWPLC_UI_MENU_EDIT_ENUM)
        {
            const uint32_t last = (node.optionCount > 0) ? (uint32_t)(node.optionCount - 1) : 0;
            uint32_t idx = (uint32_t)m.editInt;
            bool changed = JWPLC_Buttons.applyAxis(&idx, 0, last, BTN_DOWN, BTN_UP, true, false);
            for (uint8_t i = 0; i < left; ++i)
            {
                idx = (idx > 0) ? idx - 1 : last;
                changed = true;
            }
            for (uint8_t i = 0; i < right; ++i)
            {
                idx = (idx < last) ? idx + 1 : 0;
                changed = true;
            }
            if (changed)
            {
                m.editInt = (int32_t)idx;
                markRow(m, pos);
            }
            return changed || left > 0 || right > 0;
        }

        if (node.type == JWPLC_UI_MENU_EDIT_IP || node.type == JWPLC_UI_MENU_EDIT_PIN)
        {
            const bool ip = (node.type == JWPLC_UI_MENU_EDIT_IP);
            const uint8_t lastPos = ip ? 3 : (uint8_t)(pinDigits(node) - 1);
            uint8_t cursor = m.editCursor;
            for (uint8_t i = 0; i < left; ++i)
                if (cursor > 0)
                    cursor--;
            for (uint8_t i = 0; i < right; ++i)
                if (cursor < lastPos)
                    cursor++;

            uint32_t v = ip ? m.editBytes[cursor] : (uint32_t)(m.editBytes[cursor] - '0');
            const bool ud = JWPLC_Buttons.applyAxis(&v, 0, ip ? 255 : 9, BTN_DOWN, BTN_UP, true, false);
            if (ud)
                m.editBytes[cursor] = ip ? (uint8_t)v : (uint8_t)('0' + v);

            const bool changed = ud || cursor != m.editCursor;
            m.editCursor = cursor;
            if (changed)
                markRow(m, pos);
            return changed || left > 0 || right > 0;
        }

        if (node.kind == JWPLC_UI_MENU_VALUE_BOOL)
        {
            uint32_t state = (uint32_t)(m.editInt != 0);
            const bool ud = JWPLC_Buttons.applyAxis(&state, 0, 1, BTN_DOWN, BTN_UP, true, false);
            const bool lr = ((left + right) & 1u) != 0;
            if (lr)
                state ^= 1u;
            if (lr || ud)
            {
                m.editInt = (int32_t)state;
                markRow(m, pos);
            }
            return lr || ud || left > 0 || right > 0;
        }

        if (editsDigits(node))
        {
            const uint8_t last = (uint8_t)(integerDigits(node) + node.decimals - 1);
            uint8_t cursor = m.editCursor;
            for (uint8_t i = 0; i < left && cursor > 0; ++i)
                cursor--;
            for (uint8_t i = 0; i < right && cursor < last; ++i)
                cursor++;

            const float scale = (float)power10(node.decimals);
            const uint32_t lo = (uint32_t)lroundf(node.min * scale);
            const uint32_t hi = (uint32_t)lroundf(node.max * scale);
            const uint32_t v = (uint32_t)lroundf(m.editFloat * scale);
            const uint32_t place = power10((uint8_t)(last - cursor));
            uint32_t q = v / place;
            const bool ud = JWPLC_Buttons.applyAxis(&q, 0, hi / place, BTN_DOWN, BTN_UP, false, false);
            if (ud)
            {
                const uint32_t next = q * place + v % place;
                m.editFloat = (float)(next < lo ? lo : (next > hi ? hi : next)) / scale;
            }
            const bool changed = ud || cursor != m.editCursor;
            m.editCursor = cursor;
            if (changed)
                markRow(m, pos);
            return changed || left > 0 || right > 0;
        }

        const uint32_t maxIdx = stepCount(node);
        uint32_t idx = currentStepIndex(m, node);
        const bool ud = JWPLC_Buttons.applyAxis(&idx, 0, maxIdx, BTN_DOWN, BTN_UP, false, true);
        bool changed = ud;
        const uint32_t lr = (node.lrStep > 0) ? (uint32_t)node.lrStep : 10U;

        for (uint8_t i = 0; i < left; ++i)
        {
            idx = (idx > lr) ? idx - lr : 0;
            changed = true;
        }
        for (uint8_t i = 0; i < right; ++i)
        {
            idx = (idx + lr < maxIdx) ? idx + lr : maxIdx;
            changed = true;
        }

        if (changed)
        {
            applyStepIndex(m, node, idx);
            markRow(m, pos);
        }
        return changed || left > 0 || right > 0;
    }

    bool activateSelected(MenuRuntime &m);

    bool handleNavigate(MenuRuntime &m)
    {
        const uint8_t lv = level(m);
        const uint8_t parent = currentParent(m);
        const uint8_t count = childCount(m, parent);
        bool consumed = false;

        if (count > 0 && isBar(m))
        {
            consumed = barMove(m, parent, count) || consumed;
        }
        else if (count > 0)
        {
            uint32_t sel = m.selected[lv];
            if (sel >= count)
                sel = (uint32_t)(count - 1);
            const uint8_t before = (uint8_t)sel;
            if (JWPLC_Buttons.applyAxis(&sel, 0, (uint32_t)(count - 1), BTN_UP, BTN_DOWN, true, false))
            {
                consumed = true;
                if ((uint8_t)sel != before)
                {
                    markRow(m, before);
                    m.selected[lv] = (uint8_t)sel;
                    markRow(m, (uint8_t)sel);
                    ensureVisible(m);
                }
            }
        }

        const bool ok = JWPLC_Buttons.pressed(BTN_OK);
        // Entre menús, sólo OK avanza y sólo ESC retrocede. LEFT/RIGHT se usan al editar; aquí se descartan.
        (void)JWPLC_Buttons.pressed(BTN_RIGHT);
        (void)JWPLC_Buttons.pressed(BTN_LEFT);

        // ESC sólo se consume fuera de la raíz: en la raíz pertenece al
        // sistema (PAGE_SELECT / retorno a IDLE).
        const bool esc = (m.depth > 1) && JWPLC_Buttons.pressed(BTN_ESC);

        if (esc)
        {
            // A22: la sección tiene borrador: se pregunta antes de salir (¿Descartar cambios?).
            const JWPLC_UIMenuNode &sec = m.def.nodes[parent];
            if (sec.draftFlag != nullptr && *sec.draftFlag && sec.discardConfirmId != 0xFFU &&
                requestLeave(m, parent))
            {
                JWPLC_Buttons.clearPendingInput();
                return true;
            }
            leaveLevel(m);
            JWPLC_Buttons.clearPendingInput();
            return true;
        }

        if (count == 0 || !ok)
            return consumed;
        return activateSelected(m) || consumed;
    }

    // OK sobre la fila marcada.
    bool activateSelected(MenuRuntime &m)
    {
        const uint8_t lv = level(m);
        const uint8_t parent = currentParent(m);
        const uint8_t pos = m.selected[lv];
        const int16_t nodeIndex = childAt(m, parent, pos);
        if (nodeIndex < 0)
            return false;
        const JWPLC_UIMenuNode &node = m.def.nodes[nodeIndex];

        // A21: nodo protegido con el MENU bloqueado: no actúa, pide el PIN.
        const bool lockedNow = m.system ? g_sysLocked : g_menuLocked;
        if (node.locked && lockedNow)
        {
            if (m.system)
            {
                g_sysUnlockPending = true;
            }
            else
            {
                g_unlockMenu = m.def.id;
                g_unlockNode = (uint8_t)nodeIndex;
                g_unlockPending = true;
            }
            JWPLC_Buttons.clearPendingInput();
            return true;
        }

        if (node.type == JWPLC_UI_MENU_SUBMENU)
        {
            if (requestConfirm(m, node, (uint8_t)nodeIndex, pos, false))
            {
                JWPLC_Buttons.clearPendingInput();
                return true;
            }
            executeNode(m, (uint8_t)nodeIndex, pos, false);
            JWPLC_Buttons.clearPendingInput();
            return true;
        }
        else if (node.type == JWPLC_UI_MENU_EDIT_BOOL && node.directToggle)
        {
            if (requestConfirm(m, node, (uint8_t)nodeIndex, pos, false))
            {
                JWPLC_Buttons.clearPendingInput();
                return true;
            }
            executeNode(m, (uint8_t)nodeIndex, pos, false);
            JWPLC_Buttons.clearPendingInput();
            return true;
        }
        else if (isEditNode(node))
        {
            startEdit(m, node, pos);
            JWPLC_Buttons.clearPendingInput();
            return true;
        }
        else if (node.type == JWPLC_UI_MENU_GO_IDLE ||
                 node.type == JWPLC_UI_MENU_GO_VIEW ||
                 node.type == JWPLC_UI_MENU_ACTION ||
                 (node.type == JWPLC_UI_MENU_VIEW && (node.targetView < 8U || node.confirmPopupId != 0xFFU)))
        {
            if (requestConfirm(m, node, (uint8_t)nodeIndex, pos, false))
            {
                JWPLC_Buttons.clearPendingInput();
                return true;
            }
            JWPLC_Buttons.clearPendingInput();
            executeNode(m, (uint8_t)nodeIndex, pos, false);
            return true;
        }

        return false;
    }

    // Repinta las filas cuyo valor vinculado cambió desde el último dibujo.
    // Una fila condicional apareció o desapareció: la selección y el desplazamiento se acomodan y se redibuja todo.
    bool refreshHidden(MenuRuntime &m)
    {
        const uint64_t hidden = hiddenMaskOf(m);
        if (hidden == m.hiddenMask)
            return false;
        m.hiddenMask = hidden;
        const uint8_t lv = level(m);
        const uint8_t count = childCount(m, currentParent(m));
        if (m.selected[lv] >= count)
            m.selected[lv] = count > 0 ? (uint8_t)(count - 1) : 0;
        const uint8_t rows = visibleRows(m);
        if (count <= rows)
            m.scroll[lv] = 0;
        else if ((uint8_t)(m.scroll[lv] + rows) > count)
            m.scroll[lv] = (uint8_t)(count - rows);
        ensureVisible(m);
        markAll(m);
        return true;
    }

    uint32_t barRowKey(const JWPLC_UIMenuNode &node);
    uint32_t barHeaderKey(const MenuRuntime &m);
    uint32_t barFooterKey(const MenuRuntime &m);

    void pollValues(MenuRuntime &m)
    {
        if (const JWPLC_UIMenuEditView *view = openEditView(m))
        {
            m.hiddenMask = hiddenMaskOf(m);
            if (!m.fullDirty && m.liveKey != textHash(view->live))
                m.headerDirty = true; // basta para pedir el dibujo
            return;
        }
        if (refreshHidden(m))
            return;
        if (m.fullDirty)
            return;

        const uint8_t lv = level(m);
        const uint8_t rows = visibleRows(m);
        const uint8_t parent = currentParent(m);

        for (uint8_t r = 0; r < rows; ++r)
        {
            const uint8_t pos = (uint8_t)(m.scroll[lv] + r);
            const int16_t nodeIndex = childAt(m, parent, pos);
            if (nodeIndex < 0)
                break;
            const JWPLC_UIMenuNode &node = m.def.nodes[nodeIndex];
            if (isActionNode(node) && !isBar(m))
                continue;
            if (m.editing && pos == m.selected[lv])
                continue;

            const bool valid = (m.cacheValid & (uint16_t)(1u << r)) != 0;
            const uint32_t key = isBar(m) ? barRowKey(node) : valueKey(node);
            if (!valid || key != m.cacheKey[r])
                m.dirtyRows |= (uint16_t)(1u << r);
        }
        if (isBar(m))
        {
            if (m.headerKey != barHeaderKey(m))
                m.headerDirty = true;
            if (m.footerKey != barFooterKey(m))
                m.footerDirty = true;
        }
    }

    MenuRuntime *activeMenu(uint8_t page)
    {
        const uint8_t subView = JWPLCUI::pageView(page);
        for (uint8_t i = 0; i < g_menuCount; ++i)
        {
            if (isMenuOnPageView(g_menus[i], page, subView))
                return &g_menus[i];
        }
        return nullptr;
    }

    // ------------------------------------------------------------------
    // Dibujo (bus TFT ya tomado por el runtime)
    // ------------------------------------------------------------------

    void drawText(JWPLC_TFTClass &tft, const MenuRuntime &m, int16_t x, int16_t y, const char *text, uint16_t fg, uint16_t bg)
    {
        if (m.def.font != nullptr && m.def.font->kind != 0)
        {
            tft.setFont(*m.def.font);
        }
        else
        {
            tft.setFont(JWPLC_FONT_GLCD);
        }
        tft.setTextSize(textScale(m));
        tft.setTextColor(fg, bg);
        tft.setCursor(x, y);
        tft.print(text);
        tft.setFont(JWPLC_FONT_GLCD);
    }

    void drawHeader(JWPLC_TFTClass &tft, MenuRuntime &m)
    {
        m.headerDirty = false;
        if (m.def.title == nullptr)
            return;

        const JWPLC_UIMenuColors &c = m.def.colors;
        const int16_t b = border(m);
        const int16_t x = m.def.x + b;
        const int16_t y = m.def.y + b;
        const int16_t w = m.def.width - 2 * b;
        const int16_t h = rowHeight(m);
        const int16_t cw = 6 * textScale(m);

        tft.fillRect(x, y, w, h, c.titleBackground);

        const char *title = m.def.title;
        if (m.depth > 1)
            title = m.def.nodes[currentParent(m)].label;

        char text[48];
        snprintf(text, sizeof(text), "%s%s", (m.depth > 1) ? "< " : "", (title != nullptr) ? title : "");

        // Flechas de scroll a la derecha (0x1E / 0x1F de la fuente GLCD).
        const uint8_t lv = level(m);
        const uint8_t count = childCount(m, currentParent(m));
        const bool up = m.scroll[lv] > 0;
        const bool down = (uint8_t)(m.scroll[lv] + visibleRows(m)) < count;
        const int16_t arrowsW = (up || down) ? 2 * cw : 0;

        int16_t maxChars = (int16_t)((w - 2 * ROW_PAD_X - arrowsW) / cw);
        if (maxChars < 0)
            maxChars = 0;
        if ((int16_t)strlen(text) > maxChars)
            text[maxChars] = '\0';

        drawText(tft, m, x + ROW_PAD_X, y + ROW_PAD_Y, text, c.title, c.titleBackground);

        if (arrowsW > 0)
        {
            char arrows[3] = {up ? '\x1E' : ' ', down ? '\x1F' : ' ', '\0'};
            drawText(tft, m, x + w - ROW_PAD_X - arrowsW, y + ROW_PAD_Y, arrows, c.title, c.titleBackground);
        }
    }

    void drawRow(JWPLC_TFTClass &tft, MenuRuntime &m, uint8_t row)
    {
        const JWPLC_UIMenuColors &c = m.def.colors;
        const uint8_t lv = level(m);
        const uint8_t pos = (uint8_t)(m.scroll[lv] + row);
        const int16_t b = border(m);
        const int16_t x = m.def.x + b;
        const int16_t y = rowY(m, row);
        const int16_t w = m.def.width - 2 * b;
        const int16_t h = rowHeight(m);
        const int16_t padX = effectiveRowPadX(m);
        const int16_t padY = effectiveRowPadY(m);
        const int16_t cw = 6 * textScale(m);
        const bool cards = isCardsStyle(m);

        const int16_t nodeIndex = childAt(m, currentParent(m), pos);
        const bool selected = (nodeIndex >= 0) && (pos == m.selected[lv]);
        const bool editingRow = selected && m.editing;

        if (nodeIndex < 0)
        {
            tft.fillRect(x, y, w, h, c.background);
            m.cacheValid &= (uint16_t)~(1u << row);
            return;
        }

        const JWPLC_UIMenuNode &node = m.def.nodes[nodeIndex];

        uint16_t bg = cards ? m.def.cardBackground : c.background;
        uint16_t fg = c.text;
        uint16_t vfg = c.value;
        bool hasCardBorder = cards;
        uint16_t cardBorderColor = m.def.cardBorder;

        if (node.hasPillColors)
        {
            const bool boolState = editingRow ? (m.editInt != 0) : (readValue(node) != 0.0f);
            bg = boolState ? node.pillTrueBg : node.pillFalseBg;
            fg = node.pillTextColor;
            vfg = node.pillTextColor;
            hasCardBorder = selected;
            cardBorderColor = (selected && m.focused) ? 0xFFFF : c.selectBackground;
        }
        else if (editingRow)
        {
            bg = c.editBackground;
            fg = c.editText;
            vfg = c.editText;
            cardBorderColor = c.editBackground;
        }
        else if (selected && m.focused)
        {
            if (cards && m.def.selectOutlineOnly)
            {
                bg = m.def.cardBackground;
                fg = c.selectText;
                vfg = c.selectText;
                hasCardBorder = true;
                cardBorderColor = c.selectBackground;
            }
            else
            {
                bg = c.selectBackground;
                fg = c.selectText;
                vfg = c.selectText;
                cardBorderColor = c.selectBackground;
            }
        }
        else if (selected && !m.focused)
        {
            hasCardBorder = true;
            cardBorderColor = c.selectBackground;
        }

        if (cards)
        {
            // drawFull() ya pintó c.background en las esquinas exteriores; evitar
            // rellenar todo el rectángulo de negro antes de fillRoundRect para no
            // provocar destellos diagonales en el barrido del ST7789.
            const int16_t r = (int16_t)m.def.cornerRadius;
            if (r > 0)
            {
                tft.fillRoundRect(x, y, w, h, r, bg);
                if (hasCardBorder)
                    tft.drawRoundRect(x, y, w, h, r, cardBorderColor);
            }
            else
            {
                tft.fillRect(x, y, w, h, bg);
                if (hasCardBorder)
                    tft.drawRect(x, y, w, h, cardBorderColor);
            }
        }
        else
        {
            tft.fillRect(x, y, w, h, bg);
            if (selected && !m.focused && !editingRow)
                tft.drawRect(x, y, w, h, c.selectBackground);
        }

        char value[32];
        formatNode(m, node, editingRow, value, sizeof(value));
        if (editingRow && node.kind != JWPLC_UI_MENU_VALUE_BOOL &&
            node.type != JWPLC_UI_MENU_EDIT_IP && node.type != JWPLC_UI_MENU_EDIT_PIN && !editsDigits(node))
        {
            char framed[34];
            snprintf(framed, sizeof(framed), "<%s>", value);
            strncpy(value, framed, sizeof(value) - 1);
            value[sizeof(value) - 1] = '\0';
        }

        int16_t valueChars = (int16_t)strlen(value);
        int16_t maxValueChars = (int16_t)((w - 2 * padX) / cw);
        if (valueChars > maxValueChars)
        {
            valueChars = maxValueChars;
            value[valueChars] = '\0';
        }
        const int16_t valueW = valueChars * cw;

        char label[40];
        snprintf(label, sizeof(label), "%s", (node.label != nullptr) ? node.label : "");
        int16_t labelChars = (int16_t)((w - 2 * padX - valueW - (valueW > 0 ? cw : 0)) / cw);
        if (labelChars < 0)
            labelChars = 0;
        if ((int16_t)strlen(label) > labelChars)
            label[labelChars] = '\0';
        const int16_t labelW = (int16_t)strlen(label) * cw;

        if (cards && labelW == 0 && valueW > 0)
        {
            const int16_t vx = (int16_t)(x + (w - valueW) / 2);
            drawText(tft, m, vx, y + padY, value, vfg, bg);
        }
        else if (cards && m.def.inlineValue)
        {
            if (labelW > 0)
                drawText(tft, m, x + padX, y + padY, label, fg, bg);
            if (valueW > 0)
                drawText(tft, m, x + padX + labelW + (labelW > 0 ? cw : 0), y + padY, value, vfg, bg);
        }
        else
        {
            if (labelW > 0)
                drawText(tft, m, x + padX, y + padY, label, fg, bg);
            if (valueW > 0)
                drawText(tft, m, x + w - padX - valueW, y + padY, value, vfg, bg);
        }

        m.cacheKey[row] = valueKey(node);
        m.cacheValid |= (uint16_t)(1u << row);
    }

    // ------------------------------------------------------------------
    // A22: dibujo del estilo BAR (R3.4.1). GLCD ×2 (12 px por carácter) en filas, ×1 en ruta y descripción.
    // ------------------------------------------------------------------

    // Copia text en out pasando Ñ/ñ (UTF-8) a la GLCD (CP437 0xA5/0xA4). Devuelve el número de caracteres.
    size_t barGlyphs(const char *text, char *out, size_t size)
    {
        size_t n = 0;
        if (size == 0)
            return 0;
        for (const uint8_t *c = (const uint8_t *)(text != nullptr ? text : ""); *c != '\0' && n + 1 < size; ++c)
        {
            if (c[0] == 0xC3 && (c[1] == 0x91 || c[1] == 0xB1))
            {
                out[n++] = (char)(c[1] == 0x91 ? 0xA5 : 0xA4);
                ++c;
            }
            else
            {
                out[n++] = (char)*c;
            }
        }
        out[n] = '\0';
        return n;
    }

    void barText(JWPLC_TFTClass &tft, int16_t x, int16_t y, const char *text, uint16_t fg, uint16_t bg, uint8_t size)
    {
        tft.setFont(JWPLC_FONT_GLCD);
        tft.setTextSize(size);
        tft.setTextColor(fg, bg);
        tft.setCursor(x, y);
        tft.print(text);
        tft.setTextSize(1);
    }

    // Texto alineado a la derecha terminando en xEnd.
    void barRight(JWPLC_TFTClass &tft, int16_t xEnd, int16_t y, const char *glyphs, uint16_t fg, uint16_t bg, uint8_t size)
    {
        const int16_t w = (int16_t)(strlen(glyphs) * 6 * size);
        barText(tft, (int16_t)(xEnd - w), y, glyphs, fg, bg, size);
    }

    bool blank(const char *t)
    {
        if (t == nullptr)
            return true;
        for (; *t != '\0'; ++t)
            if (*t != ' ')
                return false;
        return true;
    }

    // «Título al entrar» efectivo de un SUBMENU (o el título del menú en la raíz).
    const char *effectiveTitle(const MenuRuntime &m, uint8_t nodeIdx)
    {
        if (nodeIdx == JWPLC_UI_MENU_ROOT || nodeIdx >= m.def.nodeCount)
            return m.def.title != nullptr ? m.def.title : "";
        const JWPLC_UIMenuNode &n = m.def.nodes[nodeIdx];
        if (!blank(n.screenTitle))
            return n.screenTitle;
        return n.label != nullptr ? n.label : "";
    }

    // Primera palabra (pie: «ESC RED» para RED ETHERNET).
    void firstWord(const char *text, char *out, size_t size)
    {
        size_t n = 0;
        for (const char *c = text != nullptr ? text : ""; *c != '\0' && *c != ' ' && n + 1 < size; ++c)
            out[n++] = *c;
        out[n] = '\0';
    }

    int16_t barRightEdge(const MenuRuntime &m)
    {
        return (int16_t)(m.def.x + m.def.width - (m.def.bar.textX - 2)); // 303 en 320 px
    }

    enum BarStatus : uint8_t
    {
        BAR_STATUS_NONE = 0,
        BAR_STATUS_READ,
        BAR_STATUS_ADJUST,
        BAR_STATUS_EDITING,
        BAR_STATUS_DRAFT
    };

    BarStatus barStatus(const MenuRuntime &m)
    {
        const uint8_t parent = currentParent(m);
        if (m.editing)
            return BAR_STATUS_EDITING;
        if (parent != JWPLC_UI_MENU_ROOT)
        {
            const JWPLC_UIMenuNode &sec = m.def.nodes[parent];
            if (sec.draftFlag != nullptr && *sec.draftFlag)
                return BAR_STATUS_DRAFT;
        }
        bool editable = false;
        bool focus = false;
        for (uint8_t i = 0; i < m.def.nodeCount; ++i)
        {
            const JWPLC_UIMenuNode &n = m.def.nodes[i];
            if (n.parent != parent || !nodeVisible(n))
                continue;
            if (isEditNode(n) && n.type != JWPLC_UI_MENU_EDIT_PIN) // CAMBIAR PIN es una acción en la lista
                editable = true;
            if (isInteractive(n))
                focus = true;
        }
        if (editable)
            return BAR_STATUS_ADJUST;
        return focus ? BAR_STATUS_NONE : BAR_STATUS_READ;
    }

    // Ruta de la cabecera: «CONFIG», «CONFIG > RED ETHERNET >», …
    void barPath(const MenuRuntime &m, char *out, size_t size)
    {
        snprintf(out, size, "%s", m.def.bar.pathRoot != nullptr ? m.def.bar.pathRoot : "");
        if (m.system)
        {
            // CONFIG: la vista anterior y nada más; el resto de la línea es del candado.
            if (m.depth > 1)
                snprintf(out, size, "%s > %s", m.def.bar.pathRoot != nullptr ? m.def.bar.pathRoot : "",
                         effectiveTitle(m, m.parent[m.depth - 2]));
            return;
        }
        // Con tres niveles o más no cabe junto al estado: «CONFIG > .. > ANALOGICAS >».
        if (m.depth > 2)
        {
            const size_t len = strlen(out);
            snprintf(out + len, size - len, " > ..");
        }
        for (uint8_t d = m.depth > 2 ? (uint8_t)(m.depth - 1) : 1; d < m.depth; ++d)
        {
            const size_t len = strlen(out);
            snprintf(out + len, size - len, " > %s", effectiveTitle(m, m.parent[d - 1]));
        }
        if (m.depth > 1)
        {
            const size_t len = strlen(out);
            snprintf(out + len, size - len, " >");
        }
    }

    void barHeaderTexts(const MenuRuntime &m, char *path, size_t pathSize, const char **title)
    {
        barPath(m, path, pathSize);
        *title = effectiveTitle(m, currentParent(m));
    }

    // CONFIG: candado cerrado y OP (consulta) o abierto y ADM (con el PIN), siempre en el mismo sitio.
    void sysDrawLock(JWPLC_TFTClass &tft, const MenuRuntime &m, int16_t y, uint16_t bg)
    {
        const bool adm = !g_sysLocked;
        const uint16_t color = adm ? m.def.bar.green : m.def.bar.accent;
        const int16_t x = (int16_t)(m.def.x + 260);
        tft.fillRect(x, (int16_t)(y + 4), 9, 6, color);
        tft.fillRect((int16_t)(x + 4), (int16_t)(y + 6), 1, 3, bg);
        tft.fillRect((int16_t)(x + 1), y, 7, 1, color);
        tft.fillRect((int16_t)(x + 1), y, 1, 4, color);
        tft.fillRect((int16_t)(x + 7), y, 1, adm ? 2 : 4, color);
        barRight(tft, barRightEdge(m), (int16_t)(y + 2), adm ? "ADM" : "OP", color, bg, 1);
    }

    void barDrawHeaderWith(JWPLC_TFTClass &tft, const MenuRuntime &m, const char *tag, uint16_t tagColor, uint16_t bg,
                           uint16_t pathColor)
    {
        const JWPLC_UIMenuBar &b = m.def.bar;
        const int16_t x = m.def.x;
        const int16_t y = m.def.y;
        const int16_t w = m.def.width;
        const int16_t end = barRightEdge(m);
        char title[48];
        char tagText[24];
        barGlyphs(tag, tagText, sizeof(tagText));

        if (b.pathRoot == nullptr)
        {
            // Cabecera de una línea (raíz): título a la izquierda y subtitle a la derecha.
            tft.fillRect(x, y, w, 31, bg);
            barGlyphs(effectiveTitle(m, currentParent(m)), title, sizeof(title));
            barText(tft, (int16_t)(x + b.textX), (int16_t)(y + 8), title, b.text, bg, 2);
            if (m.system)
            {
                sysDrawLock(tft, m, (int16_t)(y + 7), bg);
                barRight(tft, end, (int16_t)(y + 21), tagText, tagColor, bg, 1);
            }
            else if (tagText[0] != '\0')
                barRight(tft, end, (int16_t)(y + 8), tagText, tagColor, bg, 2);
            return;
        }

        char path[64];
        char pathGlyphs[64];
        const char *t = nullptr;
        barHeaderTexts(m, path, sizeof(path), &t);
        if (const JWPLC_UIMenuEditView *view = openEditView(m))
            t = view->title;
        barGlyphs(path, pathGlyphs, sizeof(pathGlyphs));
        const size_t titleLen = barGlyphs(t, title, sizeof(title));
        const size_t tagLen = strlen(tagText);
        if (m.system)
        {
            const int16_t tx = (int16_t)(x + b.textX);
            const size_t pathRoom = (size_t)((m.def.x + 254 - tx) / 6);
            if (strlen(pathGlyphs) > pathRoom)
                pathGlyphs[pathRoom] = '\0';
            const size_t titleRoom = (size_t)((end - tx - (tagLen > 0 ? (int16_t)(tagLen * 6 + 4) : 0)) / 12);
            if (titleLen > titleRoom)
                title[titleRoom] = '\0';
            tft.fillRect(x, y, w, b.headerHeight, bg);
            barText(tft, tx, (int16_t)(y + 7), pathGlyphs, pathColor, bg, 1);
            barText(tft, tx, (int16_t)(y + 22), title, b.text, bg, 2);
            barRight(tft, end, (int16_t)(y + 26), tagText, tagColor, bg, 1);
            sysDrawLock(tft, m, (int16_t)(y + 7), bg);
            return;
        }
        const int16_t maxPath = (int16_t)((end - (x + b.textX)) / 6);
        if ((int16_t)strlen(pathGlyphs) > maxPath && maxPath > 0)
            pathGlyphs[maxPath] = '\0';
        const bool tagOnTitle = titleLen + tagLen <= (size_t)((end - (x + b.textX)) / 12) - 1;
        int16_t maxTitle = (int16_t)((end - (x + b.textX)) / 12 - (tagOnTitle && tagLen > 0 ? tagLen + 1 : 0));
        if ((int16_t)titleLen > maxTitle && maxTitle > 0)
            title[maxTitle] = '\0';

        tft.fillRect(x, y, w, b.headerHeight, bg);
        barText(tft, (int16_t)(x + b.textX), (int16_t)(y + 7), pathGlyphs, pathColor, bg, 1);
        barText(tft, (int16_t)(x + b.textX), (int16_t)(y + 22), title, b.text, bg, 2);
        if (tagLen > 0)
        {
            if (tagOnTitle)
                barRight(tft, end, (int16_t)(y + 22), tagText, tagColor, bg, 2);
            else
                barRight(tft, end, (int16_t)(y + 7), tagText, tagColor, bg, 1);
        }
    }

    void barStatusText(const MenuRuntime &m, const char **tag, uint16_t *color)
    {
        const JWPLC_UIMenuBar &b = m.def.bar;
        *color = b.accent;
        if (b.pathRoot == nullptr && m.depth <= 1)
        {
            *tag = b.subtitle != nullptr ? b.subtitle : "";
            return;
        }
        if (m.system) // la fila en edición ya va en marrón; aquí solo lo que falta guardar
        {
            const uint8_t sec = currentParent(m);
            const bool draft = sec != JWPLC_UI_MENU_ROOT && m.def.nodes[sec].draftFlag != nullptr && *m.def.nodes[sec].draftFlag;
            *tag = draft && openEditView(m) == nullptr ? "SIN GUARDAR" : "";
            *color = b.amber;
            return;
        }
        switch (barStatus(m))
        {
        case BAR_STATUS_EDITING:
            *tag = "EDITANDO";
            *color = b.amber;
            break;
        case BAR_STATUS_DRAFT:
            *tag = "BORRADOR";
            *color = b.amber;
            break;
        case BAR_STATUS_ADJUST:
            *tag = "AJUSTE";
            break;
        case BAR_STATUS_READ:
            *tag = "LECTURA";
            break;
        default:
            *tag = "";
            break;
        }
    }

    uint32_t barHeaderKey(const MenuRuntime &m)
    {
        const char *tag;
        uint16_t color;
        barStatusText(m, &tag, &color);
        const uint32_t title = m.system ? textHash(effectiveTitle(m, currentParent(m))) * 7u + (g_sysLocked ? 0u : 0x10101u) : 0u;
        return (title ^ textHash(tag) ^ ((uint32_t)color << 8) ^ ((uint32_t)m.depth << 28) ^ m.parent[level(m)]) | 1u;
    }

    // Pie: «ESC <nivel anterior>» a la izquierda y el verbo de OK a la derecha.
    void barFooterTexts(const MenuRuntime &m, char *back, size_t backSize, char *ok, size_t okSize, uint16_t *okColor)
    {
        const JWPLC_UIMenuBar &b = m.def.bar;
        *okColor = b.accent;
        ok[0] = '\0';

        if (m.editing)
        {
            snprintf(back, backSize, "ESC CANCELAR");
            snprintf(ok, okSize, "OK ACEPTAR");
            *okColor = b.amber;
            const JWPLC_UIMenuEditView *view = openEditView(m);
            if (view != nullptr && view->okText != nullptr)
                snprintf(ok, okSize, "OK %s", view->okText);
            else if (m.system && m.def.nodes[childAt(m, currentParent(m), m.selected[level(m)])].type == JWPLC_UI_MENU_EDIT_PIN &&
                     m.editCursor + 1 < pinDigits(m.def.nodes[childAt(m, currentParent(m), m.selected[level(m)])]))
                snprintf(ok, okSize, "OK SEGUIR");
            return;
        }

        char word[24];
        if (m.depth <= 1)
            snprintf(word, sizeof(word), "%s", b.pathRoot != nullptr ? b.pathRoot : "SALIR");
        else
            firstWord(effectiveTitle(m, m.depth >= 3 ? m.parent[m.depth - 2] : JWPLC_UI_MENU_ROOT), word, sizeof(word));
        snprintf(back, backSize, "ESC %s", m.system && (m.depth > 1 || b.pathRoot != nullptr) ? "VOLVER" : word);

        const uint8_t lv = level(m);
        const uint8_t parent = currentParent(m);
        const uint8_t count = childCount(m, parent);
        if (!anyFocusable(m, parent))
        {
            const uint8_t rows = visibleRows(m);
            if (rows > 0 && count > rows)
                snprintf(ok, okSize, "%u/%u", (unsigned)(m.scroll[lv] / rows + 1), (unsigned)((count + rows - 1) / rows));
            return;
        }

        const int16_t idx = childAt(m, parent, m.selected[lv]);
        if (idx < 0)
            return;
        const JWPLC_UIMenuNode &n = m.def.nodes[idx];
        const char *verb = n.okText;
        if (verb == nullptr)
        {
            switch (n.type)
            {
            case JWPLC_UI_MENU_SUBMENU:
            case JWPLC_UI_MENU_GO_VIEW:
                verb = "ABRIR";
                break;
            case JWPLC_UI_MENU_GO_IDLE:
                verb = "SALIR";
                break;
            case JWPLC_UI_MENU_ACTION:
                verb = n.opens != 0xFFU ? "ABRIR" : (n.draftFlag != nullptr ? "GUARDAR" : "REVISAR");
                break;
            case JWPLC_UI_MENU_EDIT_PIN:
                verb = "CAMBIAR";
                break;
            case JWPLC_UI_MENU_EDIT_BOOL:
                verb = n.directToggle ? "CAMBIAR" : "EDITAR";
                break;
            default:
                verb = isEditNode(n) ? "EDITAR" : "ABRIR";
                break;
            }
        }
        snprintf(ok, okSize, "OK %s", verb);
        if (strlen(back) + strlen(ok) > 22) // en GLCD x2 caben 23 caracteres: el nombre de la sección se pisaría con OK
            snprintf(back, backSize, "ESC VOLVER");
        if (n.type == JWPLC_UI_MENU_ACTION && n.opens == 0xFFU && !(m.system && b.pathRoot == nullptr) && (n.draftFlag == nullptr || *n.draftFlag))
            *okColor = b.amber;
        if (!m.system && parent != JWPLC_UI_MENU_ROOT && m.def.nodes[parent].draftFlag != nullptr && *m.def.nodes[parent].draftFlag)
            *okColor = b.amber;
    }

    uint32_t barFooterKey(const MenuRuntime &m)
    {
        char back[32];
        char ok[32];
        uint16_t color;
        barFooterTexts(m, back, sizeof(back), ok, sizeof(ok), &color);
        return (textHash(back) * 31u + textHash(ok)) ^ color ^ 1u;
    }

    void barDrawFooter(JWPLC_TFTClass &tft, MenuRuntime &m)
    {
        const JWPLC_UIMenuBar &b = m.def.bar;
        m.footerDirty = false;
        m.footerKey = barFooterKey(m);
        if (!b.footer)
            return;
        const BarLayout L = barLayout(m, currentParent(m));
        const int16_t x = m.def.x;
        tft.fillRect(x, L.footerY, m.def.width, (int16_t)(m.def.y + m.def.height - L.footerY), m.def.colors.background);
        tft.fillRect((int16_t)(x + b.margin), L.footerY, (int16_t)(m.def.width - 2 * b.margin), 1, b.line);
        char back[32];
        char ok[32];
        char glyphs[32];
        uint16_t okColor;
        barFooterTexts(m, back, sizeof(back), ok, sizeof(ok), &okColor);
        barGlyphs(back, glyphs, sizeof(glyphs));
        barText(tft, (int16_t)(x + b.textX), (int16_t)(L.footerY + 8), glyphs, b.secondary, m.def.colors.background, 2);
        barGlyphs(ok, glyphs, sizeof(glyphs));
        if (glyphs[0] != '\0')
            barRight(tft, barRightEdge(m), (int16_t)(L.footerY + 8), glyphs, okColor, m.def.colors.background, 2);
    }

    void barDrawHeader(JWPLC_TFTClass &tft, MenuRuntime &m)
    {
        const JWPLC_UIMenuBar &b = m.def.bar;
        const char *tag;
        uint16_t color;
        barStatusText(m, &tag, &color);
        const uint16_t bg = (b.pathRoot == nullptr) ? b.focus : b.headerBg;
        barDrawHeaderWith(tft, m, tag, color, bg, b.secondary);
        m.headerDirty = false;
        m.headerKey = barHeaderKey(m);
    }

    uint16_t toneColor(const MenuRuntime &m, const JWPLC_UIMenuNode &node, uint16_t normal)
    {
        if (node.tone == nullptr)
            return normal;
        switch (*node.tone)
        {
        case JWPLC_UI_MENU_TONE_OK:
            return m.def.bar.green;
        case JWPLC_UI_MENU_TONE_WARN:
            return m.def.bar.amber;
        case JWPLC_UI_MENU_TONE_ERROR:
            return m.def.bar.red;
        case JWPLC_UI_MENU_TONE_MUTED:
            return m.def.bar.secondary;
        default:
            return normal;
        }
    }

    // Clave de la fila: valor + estado de borrador + tono (si cambia, la fila se repinta).
    uint32_t barRowKey(const JWPLC_UIMenuNode &node)
    {
        uint32_t k = valueKey(node) ^ (textHash(node.label) * 3u);
        if (node.shownText != nullptr)
            k ^= textHash(node.shownText) * 5u;
        if (node.draftFlag != nullptr)
            k ^= *node.draftFlag ? 0x5A5A0000u : 0x00005A5Au;
        if (node.tone != nullptr)
            k ^= (uint32_t)(*node.tone + 1) * 0x01000193u;
        return k;
    }

    void formatNode(const MenuRuntime &m, const JWPLC_UIMenuNode &node, bool editingRow, char *out, size_t size);

    void barDrawRow(JWPLC_TFTClass &tft, MenuRuntime &m, uint8_t row)
    {
        const JWPLC_UIMenuBar &b = m.def.bar;
        const uint8_t parent = currentParent(m);
        const BarLayout L = barLayout(m, parent);
        const uint8_t lv = level(m);
        const uint8_t pos = (uint8_t)(m.scroll[lv] + row);
        const int16_t x = m.def.x;
        const int16_t y = (int16_t)(L.top + row * L.step);
        const int16_t fx = (int16_t)(x + b.margin);
        const int16_t fw = (int16_t)(m.def.width - 2 * b.margin);
        const int16_t tx = (int16_t)(x + b.textX);
        const int16_t end = barRightEdge(m);
        const uint16_t black = m.def.colors.background;

        const int16_t nodeIndex = childAt(m, parent, pos);
        if (nodeIndex < 0)
        {
            tft.fillRect(fx, y, fw, L.rowH, black);
            m.cacheValid &= (uint16_t)~(1u << row);
            return;
        }
        const JWPLC_UIMenuNode &node = m.def.nodes[nodeIndex];
        const bool interactive = isInteractive(node);
        const bool selected = interactive && pos == m.selected[lv];
        const bool editingRow = selected && m.editing;
        const bool showFocus = selected && (m.focused || editingRow);

        uint16_t bg = black;
        if (showFocus)
        {
            bg = editingRow ? b.editBg : b.focus;
            tft.fillRect((int16_t)(fx + b.barWidth), y, (int16_t)(fw - b.barWidth), L.rowH, bg);
            tft.fillRect(fx, y, b.barWidth, L.rowH, editingRow ? b.amber : b.accent);
        }
        else
        {
            tft.fillRect(fx, y, fw, L.rowH, black);
            if (selected) // sin foco (selección de página): sólo la barra
                tft.fillRect(fx, y, b.barWidth, L.rowH, b.secondary);
        }

        const bool draftSave = node.type == JWPLC_UI_MENU_ACTION && node.draftFlag != nullptr;
        const bool draftOn = draftSave && *node.draftFlag;

        char label[48];
        size_t labelLen = barGlyphs(node.label, label, sizeof(label));

        if (L.described)
        {
            // Raíz con descripción: etiqueta ×2, descripción ×1 y «>».
            char desc[64];
            barGlyphs(node.description, desc, sizeof(desc));
            const int16_t maxLabel = (int16_t)((end - 24 - tx) / 12);
            if ((int16_t)labelLen > maxLabel && maxLabel > 0)
                label[maxLabel] = '\0';
            const int16_t maxDesc = (int16_t)((end - 24 - tx) / 6);
            if ((int16_t)strlen(desc) > maxDesc && maxDesc > 0)
                desc[maxDesc] = '\0';
            barText(tft, tx, (int16_t)(y + 6), label, selected ? b.accent : b.text, bg, 2);
            barText(tft, tx, (int16_t)(y + 27), desc, b.secondary, bg, 1);
            barRight(tft, end, (int16_t)(y + 14), ">", selected ? b.accent : b.secondary, bg, 2);
            m.cacheKey[row] = barRowKey(node);
            m.cacheValid |= (uint16_t)(1u << row);
            return;
        }

        char value[40];
        char raw[40];
        uint16_t vColor = b.text;
        if (node.shownText != nullptr && !editingRow)
        {
            snprintf(raw, sizeof(raw), "%s", node.shownText);
            vColor = draftOn ? b.amber : (draftSave ? b.secondary : toneColor(m, node, interactive && node.opens == 0xFFU ? b.accent : b.text));
        }
        else if (node.type == JWPLC_UI_MENU_SUBMENU || node.type == JWPLC_UI_MENU_GO_VIEW)
        {
            snprintf(raw, sizeof(raw), ">");
            vColor = b.accent;
        }
        else if (node.type == JWPLC_UI_MENU_GO_IDLE)
        {
            snprintf(raw, sizeof(raw), "<");
            vColor = b.accent;
        }
        else if (node.type == JWPLC_UI_MENU_EDIT_PIN && !editingRow)
        {
            snprintf(raw, sizeof(raw), "!"); // el PIN guardado nunca se muestra
            vColor = b.amber;
        }
        else if (node.type == JWPLC_UI_MENU_ACTION && node.description != nullptr)
        {
            snprintf(raw, sizeof(raw), ">"); // acción que entra a una sección (raíz de CONFIG)
            vColor = b.accent;
        }
        else if (node.type == JWPLC_UI_MENU_ACTION)
        {
            snprintf(raw, sizeof(raw), draftSave ? ">" : "!");
            vColor = draftSave ? (draftOn ? b.amber : b.secondary) : b.amber;
            if (!draftSave && node.valuePrefix != nullptr) // signo propio de la acción («+»)
            {
                snprintf(raw, sizeof(raw), "%s", node.valuePrefix);
                vColor = b.accent;
            }
        }
        else
        {
            formatNode(m, node, editingRow, raw, sizeof(raw));
            if (editingRow && !m.system && node.type != JWPLC_UI_MENU_EDIT_IP && node.type != JWPLC_UI_MENU_EDIT_PIN &&
                node.kind != JWPLC_UI_MENU_VALUE_BOOL && !editsDigits(node))
            {
                size_t n = strlen(raw);
                if (n > sizeof(raw) - 3)
                    n = sizeof(raw) - 3;
                memmove(raw + 1, raw, n);
                raw[0] = '<';
                raw[n + 1] = '>';
                raw[n + 2] = '\0';
            }
            vColor = editingRow ? b.amber : (isEditNode(node) ? b.accent : b.text);
            vColor = editingRow ? vColor : toneColor(m, node, vColor);
        }
        size_t valueLen = barGlyphs(raw, value, sizeof(value));
        const int16_t maxValue = (int16_t)((end - tx) / 12);
        if ((int16_t)valueLen > maxValue)
        {
            value[maxValue] = '\0';
            valueLen = (size_t)maxValue;
        }

        // La etiqueta cede lugar al valor (cifras, unidades y octetos completos).
        const int16_t labelRoom = (int16_t)((end - (int16_t)valueLen * 12 - 6 - tx) / 12);
        // CONFIG: si no cabe, el rótulo entero en letra pequeña antes que cortado.
        const bool small = m.system && (int16_t)labelLen > labelRoom && (int16_t)labelLen <= labelRoom * 2;
        if ((int16_t)labelLen > labelRoom && !small)
        {
            if (labelRoom >= 2)
            {
                label[labelRoom - 1] = '.';
                label[labelRoom] = '\0';
            }
            else
            {
                label[labelRoom > 0 ? labelRoom : 0] = '\0';
            }
        }

        uint16_t lColor = draftOn ? b.amber : (selected || m.system ? b.text : b.secondary);
        if (m.system && !interactive && valueLen == 0) // fila de aviso: solo texto, con su color
            lColor = toneColor(m, node, b.secondary);
        barText(tft, tx, (int16_t)(y + L.textDy + (small ? 4 : 0)), label, lColor, bg, small ? 1 : 2);
        if (valueLen > 0)
            barRight(tft, end, (int16_t)(y + L.textDy), value, vColor, bg, 2);

        m.cacheKey[row] = barRowKey(node);
        m.cacheValid |= (uint16_t)(1u << row);
    }

    // Barra de desplazamiento en el margen derecho (3 px), sólo si hay más opciones que filas. El tramo claro es la
    // parte visible de la lista. No pisa las filas: sólo se redibuja al cambiar el scroll o la cantidad de opciones.
    uint32_t barScrollKey(const MenuRuntime &m)
    {
        const uint8_t count = childCount(m, currentParent(m));
        const uint8_t rows = visibleRows(m);
        if (rows == 0 || count <= rows)
            return 0;
        return ((uint32_t)count << 16) | ((uint32_t)rows << 8) | m.scroll[level(m)];
    }

    void barDrawScroll(JWPLC_TFTClass &tft, MenuRuntime &m)
    {
        const JWPLC_UIMenuBar &b = m.def.bar;
        const BarLayout L = barLayout(m, currentParent(m));
        const uint32_t key = barScrollKey(m);
        const uint32_t before = m.scrollKey;
        m.scrollKey = key;
        if (b.margin < 5 || L.rows == 0)
            return;
        const int16_t bx = (int16_t)(m.def.x + m.def.width - 5);
        const int16_t trackH = (int16_t)((L.rows - 1) * L.step + L.rowH);
        if (key == 0)
        {
            if (before != 0)
                tft.fillRect(bx, L.top, 3, trackH, m.def.colors.background);
            return;
        }
        const int16_t count = (int16_t)childCount(m, currentParent(m));
        int16_t thumb = (int16_t)((int32_t)trackH * L.rows / count);
        if (thumb < 12)
            thumb = 12;
        const int16_t ty = (int16_t)(L.top + (int32_t)(trackH - thumb) * m.scroll[level(m)] / (count - L.rows));
        const int16_t end = (int16_t)(L.top + trackH);
        if (ty > L.top)
            tft.fillRect(bx, L.top, 3, (int16_t)(ty - L.top), b.line);
        tft.fillRect(bx, ty, 3, thumb, b.accent);
        if (ty + thumb < end)
            tft.fillRect(bx, (int16_t)(ty + thumb), 3, (int16_t)(end - ty - thumb), b.line);
    }

    // Vista completa para editar un número. full = toda; si no, solo la lectura y las cifras.
    void barDrawEditView(JWPLC_TFTClass &tft, MenuRuntime &m, const JWPLC_UIMenuEditView &v, bool full)
    {
        const JWPLC_UIMenuBar &b = m.def.bar;
        const uint16_t black = m.def.colors.background;
        const int16_t x = m.def.x;
        const int16_t tx = (int16_t)(x + b.textX);
        const int16_t end = barRightEdge(m);
        const int16_t y = (int16_t)(m.def.y + b.headerHeight);
        const JWPLC_UIMenuNode &node = m.def.nodes[childAt(m, currentParent(m), m.selected[level(m)])];
        char text[40];
        if (full)
        {
            tft.fillRect(x, y, m.def.width, (int16_t)(m.def.y + m.def.height - b.footerHeight - y), black);
            barDrawHeader(tft, m);
            barText(tft, tx, (int16_t)(y + 14), v.action != nullptr ? v.action : "", b.text, black, 2);
            barText(tft, tx, (int16_t)(y + 42), v.liveLabel != nullptr ? v.liveLabel : "", b.secondary, black, 2);
            barText(tft, tx, (int16_t)(y + 74), v.prompt != nullptr ? v.prompt : "", b.text, black, 2);
            barText(tft, tx, (int16_t)(y + 142), v.hint != nullptr ? v.hint : "", b.secondary, black, 1);
            barDrawFooter(tft, m);
        }
        m.headerDirty = false;
        const uint32_t live = textHash(v.live);
        if (full || live != m.liveKey)
        {
            m.liveKey = live;
            barGlyphs(v.live, text, sizeof(text));
            tft.fillRect((int16_t)(end - 144), (int16_t)(y + 42), 144, 16, black);
            barRight(tft, end, (int16_t)(y + 42), text, b.text, black, 2);
        }
        if (full || m.dirtyRows != 0)
        {
            const int16_t fy = (int16_t)(y + 98);
            tft.fillRect((int16_t)(x + b.margin), fy, (int16_t)(m.def.width - 2 * b.margin), 34, b.editBg);
            tft.fillRect((int16_t)(x + b.margin), fy, b.barWidth, 34, b.amber);
            formatNode(m, node, true, text, sizeof(text));
            barText(tft, tx, (int16_t)(fy + 6), text, b.amber, b.editBg, 3);
        }
        m.fullDirty = false;
        m.dirtyRows = 0;
    }

    void barDrawFull(JWPLC_TFTClass &tft, MenuRuntime &m)
    {
        if (const JWPLC_UIMenuEditView *view = openEditView(m))
        {
            barDrawEditView(tft, m, *view, true);
            return;
        }
        // Cabecera, filas y pie rellenan su propio fondo: aquí sólo los márgenes y los huecos entre filas (en la v3,
        // borrar la pantalla entera son 15 ms de bus que luego se vuelven a pintar).
        const BarLayout L = barLayout(m, currentParent(m));
        const uint16_t back = m.def.colors.background;
        const int16_t x = m.def.x;
        const int16_t w = m.def.width;
        const int16_t margin = m.def.bar.margin;
        const int16_t bodyY = (int16_t)(m.def.y + L.headerH);
        const int16_t bodyH = (int16_t)(L.footerY - bodyY);
        if (bodyH > 0)
        {
            tft.fillRect(x, bodyY, margin, bodyH, back);
            tft.fillRect((int16_t)(x + w - margin), bodyY, margin, bodyH, back);
            int16_t gapY = bodyY;
            for (uint8_t r = 0; r <= L.rows; ++r)
            {
                const int16_t next = r < L.rows ? (int16_t)(L.top + r * L.step) : L.footerY;
                if (next > gapY)
                    tft.fillRect((int16_t)(x + margin), gapY, (int16_t)(w - 2 * margin), (int16_t)(next - gapY), back);
                gapY = (int16_t)(next + L.rowH);
            }
        }
        barDrawHeader(tft, m);
        const uint8_t rows = visibleRows(m);
        for (uint8_t r = 0; r < rows; ++r)
            barDrawRow(tft, m, r);
        m.scrollKey = 0;
        barDrawScroll(tft, m);
        barDrawFooter(tft, m);
        m.fullDirty = false;
        m.dirtyRows = 0;
    }

    void drawFull(JWPLC_TFTClass &tft, MenuRuntime &m)
    {
        if (isBar(m))
        {
            barDrawFull(tft, m);
            return;
        }
        const JWPLC_UIMenuColors &c = m.def.colors;
        tft.fillRect(m.def.x, m.def.y, m.def.width, m.def.height, c.background);
        if (m.def.frame)
            tft.drawRect(m.def.x, m.def.y, m.def.width, m.def.height, c.frame);

        drawHeader(tft, m);
        const uint8_t rows = visibleRows(m);
        for (uint8_t r = 0; r < rows; ++r)
            drawRow(tft, m, r);

        m.fullDirty = false;
        m.dirtyRows = 0;
    }

    void drawPending(JWPLC_TFTClass &tft, MenuRuntime &m)
    {
        if (!m.system && jwplcUIOverlayOverlapsRect(m.def.x, m.def.y, m.def.width, m.def.height))
        {
            m.fullDirty = false;
            m.dirtyRows = 0;
            return;
        }

        bool drew = false;
        if (m.fullDirty)
        {
            drawFull(tft, m);
            return;
        }
        if (const JWPLC_UIMenuEditView *view = openEditView(m))
        {
            barDrawEditView(tft, m, *view, false);
            return;
        }
        if (isBar(m))
        {
            if (m.headerDirty || m.headerKey != barHeaderKey(m))
                barDrawHeader(tft, m);
            const uint8_t barRows = visibleRows(m);
            for (uint8_t r = 0; r < barRows; ++r)
            {
                if (m.dirtyRows & (uint16_t)(1u << r))
                    barDrawRow(tft, m, r);
            }
            m.dirtyRows = 0;
            if (m.scrollKey != barScrollKey(m))
                barDrawScroll(tft, m);
            if (m.footerDirty || m.footerKey != barFooterKey(m))
                barDrawFooter(tft, m);
            return;
        }
        if (m.headerDirty)
        {
            drawHeader(tft, m);
            drew = true;
        }

        const uint8_t rows = visibleRows(m);
        for (uint8_t r = 0; r < rows; ++r)
        {
            if (m.dirtyRows & (uint16_t)(1u << r))
            {
                drawRow(tft, m, r);
                drew = true;
            }
        }
        m.dirtyRows = 0;
        (void)drew;
    }

    // ------------------------------------------------------------------
    // Validación
    // ------------------------------------------------------------------

    bool validMenu(const JWPLC_UIMenu &menu)
    {
        if (menu.nodes == nullptr || menu.nodeCount == 0 ||
            menu.nodeCount > JWPLC_UI_MENU_MAX_NODES ||
            menu.width <= 0 || menu.height <= 0)
        {
            return false;
        }

        for (uint8_t i = 0; i < menu.nodeCount; ++i)
        {
            const JWPLC_UIMenuNode &node = menu.nodes[i];

            // El padre debe ser un SUBMENU declarado antes (sin ciclos).
            uint8_t depth = 1;
            uint8_t p = node.parent;
            while (p != JWPLC_UI_MENU_ROOT)
            {
                if (p >= i || menu.nodes[p].type != JWPLC_UI_MENU_SUBMENU)
                    return false;
                depth++;
                p = menu.nodes[p].parent;
            }
            if (depth > JWPLC_UI_MENU_MAX_DEPTH)
                return false;

            if (!isActionNode(node) && node.value == nullptr)
                return false;
            if (node.opens != 0xFFU && (node.opens >= menu.nodeCount || menu.nodes[node.opens].type != JWPLC_UI_MENU_SUBMENU))
                return false;
            if (node.type == JWPLC_UI_MENU_EDIT_ENUM && (node.options == nullptr || node.optionCount == 0))
                return false;
            if (node.type == JWPLC_UI_MENU_GO_VIEW && node.targetView >= 8U)
                return false;
            if (node.type == JWPLC_UI_MENU_EDIT_NUM && node.max < node.min)
                return false;
        }
        return true;
    }
}

// ----------------------------------------------------------------------
// Constructores públicos
// ----------------------------------------------------------------------

JWPLC_UIMenuColors::JWPLC_UIMenuColors(
    uint16_t textValue,
    uint16_t backgroundValue,
    uint16_t valueValue,
    uint16_t selectTextValue,
    uint16_t selectBackgroundValue,
    uint16_t editTextValue,
    uint16_t editBackgroundValue,
    uint16_t titleValue,
    uint16_t titleBackgroundValue,
    uint16_t frameValue)
    : text(textValue),
      background(backgroundValue),
      value(valueValue),
      selectText(selectTextValue),
      selectBackground(selectBackgroundValue),
      editText(editTextValue),
      editBackground(editBackgroundValue),
      title(titleValue),
      titleBackground(titleBackgroundValue),
      frame(frameValue)
{
}

static JWPLC_UIMenuNode makeNode(JWPLC_UIMenuNodeType type, JWPLC_UIMenuValueKind kind, uint8_t parent, const char *label, void *value)
{
    JWPLC_UIMenuNode node;
    node.type = type;
    node.kind = kind;
    node.parent = parent;
    node.decimals = 0;
    node.label = label;
    node.value = value;
    node.min = 0.0f;
    node.max = 0.0f;
    node.step = 1.0f;
    node.unit = nullptr;
    node.falseText = "OFF";
    node.trueText = "ON";
    node.hasPillColors = false;
    node.pillFalseBg = 0;
    node.pillTrueBg = 0;
    node.pillTextColor = 0xFFFF;
    node.valuePrefix = nullptr;
    node.zeroPad = 0;
    node.lrStep = 0;
    node.directToggle = false;
    node.targetView = 0xFFU;
    node.confirmPopupId = 0xFFU;
    node.options = nullptr;
    node.optionCount = 0;
    node.locked = false;
    node.showIf = nullptr;
    node.showWhen = true;
    return node;
}

JWPLC_UIMenuNode JWPLC_UIMenuSubmenu(uint8_t parent, const char *label)
{
    return makeNode(JWPLC_UI_MENU_SUBMENU, JWPLC_UI_MENU_VALUE_NONE, parent, label, nullptr);
}

JWPLC_UIMenuNode JWPLC_UIMenuGoIdle(uint8_t parent, const char *label)
{
    return makeNode(JWPLC_UI_MENU_GO_IDLE, JWPLC_UI_MENU_VALUE_NONE, parent, label, nullptr);
}

JWPLC_UIMenuNode JWPLC_UIMenuGoView(uint8_t parent, const char *label, uint8_t targetView)
{
    JWPLC_UIMenuNode node = makeNode(JWPLC_UI_MENU_GO_VIEW, JWPLC_UI_MENU_VALUE_NONE, parent, label, nullptr);
    node.targetView = targetView;
    return node;
}

JWPLC_UIMenuNode JWPLC_UIMenuView(uint8_t parent, const char *label, const float *value, uint8_t decimals, const char *unit)
{
    JWPLC_UIMenuNode node = makeNode(JWPLC_UI_MENU_VIEW, JWPLC_UI_MENU_VALUE_FLOAT, parent, label, const_cast<float *>(value));
    node.decimals = decimals;
    node.unit = unit;
    return node;
}

JWPLC_UIMenuNode JWPLC_UIMenuView(uint8_t parent, const char *label, const int32_t *value, const char *unit)
{
    JWPLC_UIMenuNode node = makeNode(JWPLC_UI_MENU_VIEW, JWPLC_UI_MENU_VALUE_INT32, parent, label, const_cast<int32_t *>(value));
    node.unit = unit;
    return node;
}

JWPLC_UIMenuNode JWPLC_UIMenuView(uint8_t parent, const char *label, const bool *value, const char *falseText, const char *trueText)
{
    JWPLC_UIMenuNode node = makeNode(JWPLC_UI_MENU_VIEW, JWPLC_UI_MENU_VALUE_BOOL, parent, label, const_cast<bool *>(value));
    node.falseText = falseText;
    node.trueText = trueText;
    return node;
}

JWPLC_UIMenuNode JWPLC_UIMenuEditNum(uint8_t parent, const char *label, float *value, float min, float max, float step, uint8_t decimals, const char *unit)
{
    JWPLC_UIMenuNode node = makeNode(JWPLC_UI_MENU_EDIT_NUM, JWPLC_UI_MENU_VALUE_FLOAT, parent, label, value);
    node.min = min;
    node.max = max;
    node.step = (step > 0.0f) ? step : 1.0f;
    node.decimals = decimals;
    node.unit = unit;
    return node;
}

JWPLC_UIMenuNode JWPLC_UIMenuEditNum(uint8_t parent, const char *label, int32_t *value, int32_t min, int32_t max, int32_t step, const char *unit)
{
    JWPLC_UIMenuNode node = makeNode(JWPLC_UI_MENU_EDIT_NUM, JWPLC_UI_MENU_VALUE_INT32, parent, label, value);
    node.min = (float)min;
    node.max = (float)max;
    node.step = (float)((step > 0) ? step : 1);
    node.unit = unit;
    return node;
}

JWPLC_UIMenuNode JWPLC_UIMenuEditBool(uint8_t parent, const char *label, bool *value, const char *falseText, const char *trueText)
{
    JWPLC_UIMenuNode node = makeNode(JWPLC_UI_MENU_EDIT_BOOL, JWPLC_UI_MENU_VALUE_BOOL, parent, label, value);
    node.falseText = falseText;
    node.trueText = trueText;
    return node;
}

JWPLC_UIMenuNode JWPLC_UIMenuViewText(uint8_t parent, const char *label, const char *text)
{
    return makeNode(JWPLC_UI_MENU_VIEW_TEXT, JWPLC_UI_MENU_VALUE_TEXT, parent, label, const_cast<char *>(text));
}

JWPLC_UIMenuNode JWPLC_UIMenuEditEnum(uint8_t parent, const char *label, int32_t *index, const char *const *options, uint8_t count)
{
    JWPLC_UIMenuNode node = makeNode(JWPLC_UI_MENU_EDIT_ENUM, JWPLC_UI_MENU_VALUE_INT32, parent, label, index);
    node.options = options;
    node.optionCount = count;
    node.min = 0.0f;
    node.max = (count > 0) ? (float)(count - 1) : 0.0f;
    return node;
}

JWPLC_UIMenuNode JWPLC_UIMenuEditIp(uint8_t parent, const char *label, uint8_t *ip)
{
    return makeNode(JWPLC_UI_MENU_EDIT_IP, JWPLC_UI_MENU_VALUE_IP4, parent, label, ip);
}

JWPLC_UIMenuNode JWPLC_UIMenuEditPin(uint8_t parent, const char *label, char *pin, uint8_t digits)
{
    JWPLC_UIMenuNode node = makeNode(JWPLC_UI_MENU_EDIT_PIN, JWPLC_UI_MENU_VALUE_TEXT, parent, label, pin);
    node.max = (float)((digits < 4) ? 4 : (digits > 6 ? 6 : digits));
    return node;
}

JWPLC_UIMenuNode JWPLC_UIMenuAction(uint8_t parent, const char *label)
{
    return makeNode(JWPLC_UI_MENU_ACTION, JWPLC_UI_MENU_VALUE_NONE, parent, label, nullptr);
}

JWPLC_UIMenu JWPLC_UIMenuField(
    uint8_t id,
    int16_t x,
    int16_t y,
    int16_t width,
    int16_t height,
    const char *title,
    const JWPLC_UIMenuNode *nodes,
    uint8_t nodeCount,
    uint8_t page,
    uint8_t textSize,
    bool frame,
    JWPLC_UIMenuColors colors,
    const JWPLC_TFTFont *font)
{
    JWPLC_UIMenu menu;
    menu.id = id;
    menu.page = page;
    menu.x = x;
    menu.y = y;
    menu.width = width;
    menu.height = height;
    menu.title = title;
    menu.nodes = nodes;
    menu.nodeCount = nodeCount;
    menu.textSize = textSize;
    menu.frame = frame;
    menu.colors = colors;
    menu.font = font;
    return menu;
}

// ----------------------------------------------------------------------
// Registro
// ----------------------------------------------------------------------

namespace JWPLCUI
{
    bool setMenus(const JWPLC_UIMenu *menus, size_t count)
    {
        jwplcUIRuntimeEnsureLinked();

        if ((menus == nullptr && count != 0) || count > JWPLC_UI_MENU_MAX_MENUS)
            return false;

        for (size_t i = 0; i < count; ++i)
        {
            if (!validMenu(menus[i]))
                return false;
            for (size_t j = 0; j < i; ++j)
            {
                if (menus[i].id == menus[j].id)
                    return false;
            }
        }

        g_menuCount = 0;
        for (size_t i = 0; i < count; ++i)
        {
            g_menus[i] = MenuRuntime();
            g_menus[i].def = menus[i];
            g_menus[i].focused = false;
            g_menus[i].changedNode = 0;
            resetMenu(g_menus[i]);
            g_menuCount++;
        }

        invalidateAll(true);
        return true;
    }

    void clearMenus()
    {
        g_menuCount = 0;
        invalidateAll(true);
    }

    size_t menuCount()
    {
        return g_menuCount;
    }

    bool menuChanged(uint8_t menuId, uint8_t *nodeIndex)
    {
        for (uint8_t i = 0; i < g_menuCount; ++i)
        {
            MenuRuntime &m = g_menus[i];
            if (m.def.id != menuId)
                continue;
            if (m.changedNode == 0)
                return false;
            g_lastMenuNode = (uint8_t)(m.changedNode - 1);
            if (nodeIndex != nullptr)
                *nodeIndex = g_lastMenuNode;
            m.changedNode = 0;
            return true;
        }
        return false;
    }

    uint8_t menuNode()
    {
        return g_lastMenuNode;
    }

    bool menuEditing()
    {
        for (uint8_t i = 0; i < g_menuCount; ++i)
        {
            if (g_menus[i].editing)
                return true;
        }
        return false;
    }

    void setMenuLocked(bool locked)
    {
        g_menuLocked = locked;
        if (!locked)
            g_unlockPending = false;
    }

    bool menuLocked()
    {
        return g_menuLocked;
    }

    bool menuUnlockRequested(uint8_t *menuId, uint8_t *nodeIndex)
    {
        if (!g_unlockPending)
            return false;
        g_unlockPending = false;
        if (menuId != nullptr)
            *menuId = g_unlockMenu;
        if (nodeIndex != nullptr)
            *nodeIndex = g_unlockNode;
        return true;
    }
}

void JWPLC_DisplayClass::setMenuLocked(bool locked)
{
    JWPLCUI::setMenuLocked(locked);
}

bool JWPLC_DisplayClass::menuLocked() const
{
    return JWPLCUI::menuLocked();
}

bool JWPLC_DisplayClass::menuUnlockRequested()
{
    return JWPLCUI::menuUnlockRequested(nullptr, nullptr);
}

uint8_t JWPLC_DisplayClass::menuUnlockMenu() const
{
    return g_unlockMenu;
}

uint8_t JWPLC_DisplayClass::menuUnlockNode() const
{
    return g_unlockNode;
}

bool JWPLC_DisplayClass::setMenus(const JWPLC_UIMenu *menus, size_t count)
{
    return JWPLCUI::setMenus(menus, count);
}

void JWPLC_DisplayClass::clearMenus()
{
    JWPLCUI::clearMenus();
}

size_t JWPLC_DisplayClass::menuCount() const
{
    return JWPLCUI::menuCount();
}

bool JWPLC_DisplayClass::menuChanged(uint8_t menuId, uint8_t *nodeIndex)
{
    return JWPLCUI::menuChanged(menuId, nodeIndex);
}

uint8_t JWPLC_DisplayClass::menuNode() const
{
    return JWPLCUI::menuNode();
}

bool JWPLC_DisplayClass::menuEditing() const
{
    return JWPLCUI::menuEditing();
}

// ----------------------------------------------------------------------
// Hooks strong (reemplazan los weak de JWPLC_UI_API.cpp)
// ----------------------------------------------------------------------

static bool serviceMenu(bool allowInput)
{
    if (g_menuCount == 0)
        return false;

    const uint8_t page = JWPLCUI::currentPage();
    const uint8_t subView = JWPLCUI::pageView(page);
    const bool focused = !JWPLCUIPages::selectionMode();
    bool dirty = false;
    bool consumed = false;

    for (uint8_t i = 0; i < g_menuCount; ++i)
    {
        MenuRuntime &m = g_menus[i];
        if (!isMenuOnPageView(m, page, subView))
        {
            // Salir de la página o subvista cancela una edición sin confirmar.
            m.editing = false;
            continue;
        }
        if (m.focused != focused)
        {
            m.focused = focused;
            markRow(m, m.selected[level(m)]);
        }
    }

    MenuRuntime *m = activeMenu(page);
    if (m == nullptr)
        return false;

    if (allowInput && focused && JWPLCButtons::isReady())
    {
        consumed = m->editing ? handleEdit(*m) : handleNavigate(*m);
    }

    pollValues(*m);

    for (uint8_t i = 0; i < g_menuCount; ++i)
    {
        if (isMenuOnPageView(g_menus[i], page, subView) && anyDirty(g_menus[i]))
            dirty = true;
    }

    if (dirty)
        JWPLCUI::requestRefresh();

    return consumed;
}

extern "C" bool jwplcUIMenuHandleInput(bool allowInput)
{
    return serviceMenu(allowInput);
}

extern "C" bool jwplcUIMenuHasFocus(void)
{
    const uint8_t page = JWPLCUI::currentPage();
    MenuRuntime *m = activeMenu(page);
    return (m != nullptr) && !JWPLCUIPages::selectionMode() && (m->editing || m->depth > 1);
}

extern "C" void jwplcUIMenuCancelEdit(void)
{
    for (uint8_t i = 0; i < g_menuCount; ++i)
    {
        if (g_menus[i].editing)
        {
            g_menus[i].editing = false;
            markRow(g_menus[i], g_menus[i].selected[level(g_menus[i])]);
            JWPLCUI::requestRefresh();
        }
    }
}

extern "C" void jwplcUIMenuServiceInput(void)
{
    (void)serviceMenu(true);
}

extern "C" void jwplcUIMenuOnViewChanged(uint8_t page, uint8_t subView)
{
    (void)subView;
    for (uint8_t i = 0; i < g_menuCount; ++i)
    {
        if (g_menus[i].def.page == page)
        {
            g_menus[i].editing = false;
            markAll(g_menus[i]);
        }
    }
}

extern "C" void jwplcUIMenuPrepareEnter(void)
{
    bool menuOnPage = false;
    const uint8_t page = JWPLCUI::currentPage();
    const uint8_t subView = JWPLCUI::pageView(page);
    for (uint8_t i = 0; i < g_menuCount; ++i)
    {
        resetMenu(g_menus[i]);
        menuOnPage = menuOnPage || isMenuOnPageView(g_menus[i], page, subView);
    }

    // Un MENU en la página/subvista de entrada es dueño de la botonera (con una sola
    // página tiene el foco al instante): la tecla que despertó la IDLE no debe
    // editar ni moverse en él. Sin MENU los latches siguen siendo del sketch
    // (Alpha8).
    if (menuOnPage)
        JWPLCButtons::clearPendingInput();
}

extern "C" void jwplcUIMenuInvalidateAll(void)
{
    for (uint8_t i = 0; i < g_menuCount; ++i)
        markAll(g_menus[i]);
}

extern "C" void jwplcUIMenuDrawStatic(JWPLC_TFTClass *tft)
{
    if (tft == nullptr)
        return;
    const uint8_t page = JWPLCUI::currentPage();
    const uint8_t subView = JWPLCUI::pageView(page);
    for (uint8_t i = 0; i < g_menuCount; ++i)
    {
        if (isMenuOnPageView(g_menus[i], page, subView))
            drawFull(*tft, g_menus[i]);
    }
}

extern "C" void jwplcUIMenuDrawDirty(JWPLC_TFTClass *tft)
{
    if (tft == nullptr)
        return;
    const uint8_t page = JWPLCUI::currentPage();
    const uint8_t subView = JWPLCUI::pageView(page);
    for (uint8_t i = 0; i < g_menuCount; ++i)
    {
        if (isMenuOnPageView(g_menus[i], page, subView))
            drawPending(*tft, g_menus[i]);
    }
}

// ----------------------------------------------------------------------
// A21 C2: menús de la pantalla de sistema (JWPLC_UI_System.cpp)
// ----------------------------------------------------------------------

namespace JWPLCUISysMenu
{
    bool setPages(const JWPLC_UIMenu *menus, uint8_t count)
    {
        if (menus == nullptr || count == 0 || count > SYS_MAX_PAGES)
            return false;
        for (uint8_t i = 0; i < count; ++i)
        {
            if (!validMenu(menus[i]))
                return false;
        }
        for (uint8_t i = 0; i < count; ++i)
        {
            g_sysMenus[i] = MenuRuntime();
            g_sysMenus[i].def = menus[i];
            g_sysMenus[i].system = true;
            g_sysMenus[i].focused = true;
            g_sysMenus[i].changedNode = 0;
            resetMenu(g_sysMenus[i]);
        }
        g_sysCount = count;
        g_sysConfirm.pending = false;
        return true;
    }

    uint8_t pageCount()
    {
        return g_sysCount;
    }

    void reset(uint8_t page)
    {
        if (page < g_sysCount)
        {
            resetMenu(g_sysMenus[page]);
            g_sysMenus[page].changedNode = 0;
        }
    }

    bool handleInput(uint8_t page)
    {
        if (page >= g_sysCount || g_sysConfirm.pending)
            return false;
        MenuRuntime &m = g_sysMenus[page];
        return m.editing ? handleEdit(m) : handleNavigate(m);
    }

    bool atRoot(uint8_t page)
    {
        return page >= g_sysCount || (g_sysMenus[page].depth <= 1 && !g_sysMenus[page].editing);
    }

    bool poll(uint8_t page)
    {
        if (page >= g_sysCount)
            return false;
        pollValues(g_sysMenus[page]);
        return anyDirty(g_sysMenus[page]);
    }

    void invalidate(uint8_t page)
    {
        if (page < g_sysCount)
            markAll(g_sysMenus[page]);
    }

    void drawFull(uint8_t page, JWPLC_TFTClass &tft)
    {
        if (page < g_sysCount)
            ::drawFull(tft, g_sysMenus[page]);
    }

    void drawDirty(uint8_t page, JWPLC_TFTClass &tft)
    {
        if (page < g_sysCount)
            drawPending(tft, g_sysMenus[page]);
    }

    bool changed(uint8_t page, uint8_t *node)
    {
        if (page >= g_sysCount || g_sysMenus[page].changedNode == 0)
            return false;
        if (node != nullptr)
            *node = (uint8_t)(g_sysMenus[page].changedNode - 1);
        g_sysMenus[page].changedNode = 0;
        return true;
    }

    void setLocked(bool locked)
    {
        g_sysLocked = locked;
        g_sysUnlockPending = false;
    }

    bool locked()
    {
        return g_sysLocked;
    }

    bool unlockRequested()
    {
        const bool r = g_sysUnlockPending;
        g_sysUnlockPending = false;
        return r;
    }

    bool confirmPending(uint8_t *id)
    {
        if (!g_sysConfirm.pending)
            return false;
        if (id != nullptr)
            *id = g_sysConfirm.id;
        return true;
    }

    void resolveConfirm(bool accept)
    {
        if (!g_sysConfirm.pending)
            return;
        g_sysConfirm.pending = false;
        MenuRuntime *m = g_sysConfirm.menu;
        if (m == nullptr)
            return;
        // El PIN pudo vencer con la pregunta abierta: se comprueba otra vez antes de ejecutar.
        if (accept && !g_sysConfirm.leave && g_sysLocked && m->def.nodes[g_sysConfirm.nodeIdx].locked)
            accept = false;
        if (g_sysConfirm.leave)
        {
            if (accept)
            {
                leaveLevel(*m);
                m->changedNode = (uint8_t)(g_sysConfirm.nodeIdx + 1);
            }
        }
        else if (accept)
        {
            executeNode(*m, g_sysConfirm.nodeIdx, g_sysConfirm.rowPos, g_sysConfirm.fromEdit);
        }
        else if (g_sysConfirm.fromEdit)
        {
            m->editing = false; // cancelar descarta la edición
        }
        markAll(*m);
    }

    const char *selectedLabel(uint8_t page)
    {
        if (page >= g_sysCount)
            return "";
        const MenuRuntime &m = g_sysMenus[page];
        const int16_t idx = childAt(m, currentParent(m), m.selected[level(m)]);
        return idx >= 0 && m.def.nodes[idx].label != nullptr ? m.def.nodes[idx].label : "";
    }

    void select(uint8_t page, uint8_t node)
    {
        if (page >= g_sysCount)
            return;
        MenuRuntime &m = g_sysMenus[page];
        const uint8_t count = childCount(m, currentParent(m));
        for (uint8_t pos = 0; pos < count; ++pos)
            if (childAt(m, currentParent(m), pos) == node)
            {
                m.selected[level(m)] = pos;
                m.hiddenMask = hiddenMaskOf(m);
                ensureVisible(m);
                markAll(m);
            }
    }

    void back(uint8_t page, uint8_t levels)
    {
        if (page >= g_sysCount)
            return;
        while (levels-- > 0)
            leaveLevel(g_sysMenus[page]);
    }

    void activate(uint8_t page)
    {
        if (page < g_sysCount && !g_sysMenus[page].editing)
            activateSelected(g_sysMenus[page]);
    }

    void cancelEdit(uint8_t page)
    {
        if (page < g_sysCount && g_sysMenus[page].editing)
        {
            g_sysMenus[page].editing = false;
            markAll(g_sysMenus[page]);
        }
    }

    const uint8_t *pinEdit(uint8_t page, uint8_t *cursor, uint8_t *digits)
    {
        const MenuRuntime &m = g_sysMenus[page];
        *cursor = m.editCursor;
        *digits = pinDigits(m.def.nodes[0]);
        return m.editBytes;
    }

    bool startEditFirst(uint8_t page)
    {
        if (page >= g_sysCount)
            return false;
        MenuRuntime &m = g_sysMenus[page];
        resetMenu(m);
        const int16_t idx = childAt(m, JWPLC_UI_MENU_ROOT, 0);
        if (idx < 0 || !isEditNode(m.def.nodes[idx]))
            return false;
        startEdit(m, m.def.nodes[idx], 0);
        return true;
    }

    bool editing(uint8_t page)
    {
        return page < g_sysCount && g_sysMenus[page].editing;
    }

    bool confirmIsLeave()
    {
        return g_sysConfirm.pending && g_sysConfirm.leave;
    }

    void drawHeaderAs(uint8_t page, JWPLC_TFTClass &tft, const char *tag, uint16_t tagColor, uint16_t bg,
                      uint16_t pathColor)
    {
        if (page < g_sysCount && isBar(g_sysMenus[page]))
            barDrawHeaderWith(tft, g_sysMenus[page], tag, tagColor, bg, pathColor);
    }

    uint8_t selected(uint8_t page)
    {
        if (page >= g_sysCount)
            return 0;
        const MenuRuntime &m = g_sysMenus[page];
        return m.selected[level(m)];
    }

    uint8_t depth(uint8_t page)
    {
        return page < g_sysCount ? g_sysMenus[page].depth : 0;
    }

    uint8_t currentSection(uint8_t page)
    {
        return page < g_sysCount ? currentParent(g_sysMenus[page]) : JWPLC_UI_MENU_ROOT;
    }

    void setFocused(uint8_t page, bool focused)
    {
        if (page < g_sysCount)
        {
            g_sysMenus[page].focused = focused;
            markAll(g_sysMenus[page]);
        }
    }
}
