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
    static constexpr uint8_t SYS_MAX_PAGES = 5;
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
    };
    SysConfirm g_sysConfirm = {false, nullptr, 0, 0, false, 0xFFU};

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

        if (editingRow)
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
        markAll(m);
    }

    bool anyDirty(const MenuRuntime &m)
    {
        return m.fullDirty || m.headerDirty || m.dirtyRows != 0;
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
        m.selected[level(m)] = 0;
        m.scroll[level(m)] = 0;
        markAll(m);
    }

    void leaveLevel(MenuRuntime &m)
    {
        if (m.depth <= 1)
            return;
        m.depth--;
        markAll(m);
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
            m.editFloat = *static_cast<const float *>(node.value);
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
        m.editing = false;
        markRow(m, pos);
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

        if (node.type == JWPLC_UI_MENU_SUBMENU)
        {
            enterLevel(m, nodeIdx);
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
            g_sysConfirm = {true, &m, nodeIdx, pos, fromEdit, node.confirmPopupId};
            return true;
        }
        g_pendingConfirm = {(uint8_t)(&m - g_menus), nodeIdx, pos, fromEdit};
        return jwplcUIOverlayRequestConfirm(node.confirmPopupId, onMenuConfirmAccepted, &g_pendingConfirm);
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
            m.editing = false;
            markRow(m, pos);
            JWPLC_Buttons.clearPendingInput();
            return true;
        }

        if (JWPLC_Buttons.pressed(BTN_OK))
        {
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

    bool handleNavigate(MenuRuntime &m)
    {
        const uint8_t lv = level(m);
        const uint8_t parent = currentParent(m);
        const uint8_t count = childCount(m, parent);
        bool consumed = false;

        if (count > 0)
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
        const bool right = JWPLC_Buttons.pressed(BTN_RIGHT);
        const bool left = JWPLC_Buttons.pressed(BTN_LEFT);

        // ESC sólo se consume fuera de la raíz: en la raíz pertenece al
        // sistema (PAGE_SELECT / retorno a IDLE).
        const bool esc = (m.depth > 1) && JWPLC_Buttons.pressed(BTN_ESC);

        if (esc || (left && m.depth > 1))
        {
            leaveLevel(m);
            JWPLC_Buttons.clearPendingInput();
            return true;
        }

        if (count == 0 || !(ok || right))
            return consumed;

        const uint8_t pos = m.selected[lv];
        const int16_t nodeIndex = childAt(m, parent, pos);
        if (nodeIndex < 0)
            return consumed;
        const JWPLC_UIMenuNode &node = m.def.nodes[nodeIndex];

        // A21: nodo protegido con el MENU bloqueado: no actúa, pide el PIN.
        const bool lockedNow = m.system ? g_sysLocked : g_menuLocked;
        if (node.locked && lockedNow && (ok || node.type == JWPLC_UI_MENU_SUBMENU))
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
        else if (ok && node.type == JWPLC_UI_MENU_EDIT_BOOL && node.directToggle)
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
        else if (ok && isEditNode(node))
        {
            startEdit(m, node, pos);
            JWPLC_Buttons.clearPendingInput();
            return true;
        }
        else if (ok && (node.type == JWPLC_UI_MENU_GO_IDLE ||
                        node.type == JWPLC_UI_MENU_GO_VIEW ||
                        node.type == JWPLC_UI_MENU_ACTION ||
                        (node.type == JWPLC_UI_MENU_VIEW && (node.targetView < 8U || node.confirmPopupId != 0xFFU))))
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

        return consumed;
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

    void pollValues(MenuRuntime &m)
    {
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
            if (isActionNode(node))
                continue;
            if (m.editing && pos == m.selected[lv])
                continue;

            const bool valid = (m.cacheValid & (uint16_t)(1u << r)) != 0;
            if (!valid || valueKey(node) != m.cacheKey[r])
                m.dirtyRows |= (uint16_t)(1u << r);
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
            node.type != JWPLC_UI_MENU_EDIT_IP && node.type != JWPLC_UI_MENU_EDIT_PIN)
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

    void drawFull(JWPLC_TFTClass &tft, MenuRuntime &m)
    {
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
        if (accept)
        {
            executeNode(*m, g_sysConfirm.nodeIdx, g_sysConfirm.rowPos, g_sysConfirm.fromEdit);
        }
        else if (g_sysConfirm.fromEdit)
        {
            m->editing = false; // cancelar descarta la edición
        }
        markAll(*m);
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
}
