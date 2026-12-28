// Código generado por JWPLC HMI Designer
// API pública JWPLC_UI · Alpha11 A11-4
// Destino recomendado: JWPLC_HMI_Generated.h
// Archivo autogenerado: regenerar desde el Designer en lugar de editar a mano.

#pragma once

#include <JWPLC_Display.h>

enum HMIPageId : uint8_t
{
    PAGE_RED = 0
};

enum HMIFieldId : uint8_t
{

};

// Variables HMI

// MENU Red TCP
bool cfgDhcp = false;
uint8_t cfgIp[4] = {192, 168, 0, 87};
char cfgMacEth[18] = "02:4A:57:12:CF:A4";
char cfgMac[18] = "A4:CF:12:9B:30:7C";
int32_t cfgFormato = 0;
char cfgPin[5] = "";

// Definición declarativa
// Sin campos dinámicos: sólo gráfica estática por página.

// MENU (A15-8): requiere JWPLC_Display con soporte de MENU.
#ifndef JWPLC_UI_HAS_MENU
#error "El MENU requiere JWPLC_Display con soporte de MENU (package JWPLC Alpha15 o posterior)."
#endif

enum HMIMenuId : uint8_t
{
    MENU_RED = 0,
};

// Opciones de las listas de MENU_RED.
static const char *const HMI_MENU_RED_FORMATO_OPCIONES[] = {"8N1", "8E1", "8O1", "8N2"};

// Nodos de MENU_RED: el índice es el que informa JWPLC_Display.menuNode().
enum : uint8_t
{
    MENU_RED_DHCP = 0,
    MENU_RED_IP = 1,
    MENU_RED_MAC_ROUTER = 2,
    MENU_RED_MAC_CHIP = 3,
    MENU_RED_FORMATO = 4,
    MENU_RED_PIN = 5,
    MENU_RED_APLICAR = 6,
    MENU_RED_PROGRAMAS = 7,
};

static const JWPLC_UIMenuNode HMI_MENU_RED_NODES[] =
{
    JWPLC_UIMenuNodeLocked(JWPLC_UIMenuEditBool(JWPLC_UI_MENU_ROOT, "DHCP", &cfgDhcp, "NO", "SI")),
    JWPLC_UIMenuNodeLocked(JWPLC_UIMenuEditIp(JWPLC_UI_MENU_ROOT, "IP", cfgIp)),
    JWPLC_UIMenuViewText(JWPLC_UI_MENU_ROOT, "MAC router", cfgMacEth),
    JWPLC_UIMenuViewText(JWPLC_UI_MENU_ROOT, "MAC chip", cfgMac),
    JWPLC_UIMenuNodeLocked(JWPLC_UIMenuEditEnum(JWPLC_UI_MENU_ROOT, "Formato", &cfgFormato, HMI_MENU_RED_FORMATO_OPCIONES, sizeof(HMI_MENU_RED_FORMATO_OPCIONES) / sizeof(HMI_MENU_RED_FORMATO_OPCIONES[0]))),
    JWPLC_UIMenuEditPin(JWPLC_UI_MENU_ROOT, "PIN", cfgPin, 4),
    JWPLC_UIMenuNodeLocked(JWPLC_UIMenuNodeConfirm(JWPLC_UIMenuAction(JWPLC_UI_MENU_ROOT, "Aplicar"), 0)),
    JWPLC_UIMenuNodeLocked(JWPLC_UIMenuNodeConfirm(JWPLC_UIMenuAction(JWPLC_UI_MENU_ROOT, "Programas"), 1))
};

static const JWPLC_UIMenu HMI_MENUS[] =
{
    JWPLC_UIMenuField(
        MENU_RED,
        4, 4, 312, 160,
        "Red TCP",
        HMI_MENU_RED_NODES,
        sizeof(HMI_MENU_RED_NODES) / sizeof(HMI_MENU_RED_NODES[0]),
        PAGE_RED,
        1,
        true,
        JWPLC_UIMenuColors(
            0xC618,
            0x0000,
            0x07FF,
            0xFFFF,
            0x03FF,
            0x0000,
            0xFD20,
            0xFFFF,
            0x2124,
            0xFFFF))
};

// Ventanas emergentes (I5-I6): requiere JWPLC_Display con soporte de Popups.
#ifndef JWPLC_UI_HAS_POPUP
#error "Las ventanas emergentes requieren JWPLC_Display con soporte I5-I6."
#endif

enum HMIPopupId : uint8_t
{
    POPUP_APLICAR = 0,
    POPUP_PROGRAMAS = 1
};

static const JWPLC_UIPopup HMI_POPUPS[] =
{
    JWPLC_UIPopupConfirm(POPUP_APLICAR, "APLICAR", "Guardar y reiniciar el PLC?", nullptr, "NO", "SI"),
    JWPLC_UIPopupConfirm(POPUP_PROGRAMAS, "PROGRAMAS", "Detener el PLC e ir a Programas (microSD)?", nullptr, "NO", "SI")
};

void jwplcHMISetup()
{
    JWPLC_Display.setPopups(
        HMI_POPUPS,
        sizeof(HMI_POPUPS) / sizeof(HMI_POPUPS[0]));
    JWPLC_Display.setMenus(
        HMI_MENUS,
        sizeof(HMI_MENUS) / sizeof(HMI_MENUS[0]));
    JWPLC_Display.setUserPageCount(1);
    JWPLC_Display.setUserPage(PAGE_RED);
    JWPLC_Display.setUserRefreshMode(USER_REFRESH_ON_DEMAND);

    // Pantalla IDLE (Designer · Pantalla y arranque)
    JWPLC_Display.setIdleWakeMode(JWPLC_DisplayClass::IDLE_WAKE_ANY_BUTTON);
    JWPLC_Display.setIdleReturnMode(JWPLC_DisplayClass::IDLE_RETURN_ESC_ONLY);
    JWPLC_Display.enterUserUI();
}

// Sincronización gráfica autogenerada (cada tick de refresco).
// Sólo setters: el runtime redibuja únicamente los campos que cambiaron.
// La lógica de aplicación debe permanecer en loop().
void jwplcUIUpdate()
{
    // Sin campos dinámicos.
}
