#ifndef JWPLC_UI_SYSTEM_MENU_H
#define JWPLC_UI_SYSTEM_MENU_H

// Interno (A21 C2): menús de la pantalla de sistema, separados de los MENU del proyecto. Los usa sólo
// JWPLC_UI_System.cpp; el sketch nunca los llama.

#include "JWPLC_UI_Menu.h"

class JWPLC_TFTClass;

namespace JWPLCUISysMenu
{
    bool setPages(const JWPLC_UIMenu *menus, uint8_t count);
    uint8_t pageCount();
    void reset(uint8_t page);

    // Teclas del menú (navegar / editar). No consume ESC, LEFT ni RIGHT en la raíz: son de la pantalla de sistema.
    bool handleInput(uint8_t page);
    bool atRoot(uint8_t page);
    bool editing(uint8_t page);

    // Relee valores y filas condicionales; true si hay algo que dibujar.
    bool poll(uint8_t page);
    void invalidate(uint8_t page);
    void drawFull(uint8_t page, JWPLC_TFTClass &tft);
    void drawDirty(uint8_t page, JWPLC_TFTClass &tft);

    bool changed(uint8_t page, uint8_t *node);

    // Bloqueo propio (PIN de administrador).
    void setLocked(bool locked);
    bool locked();
    bool unlockRequested();

    // Confirmación pendiente (id = confirmPopupId del nodo); la pantalla de sistema la pregunta y la resuelve.
    bool confirmPending(uint8_t *id);
    void resolveConfirm(bool accept);

    // Reinicia la página y empieza a editar su primera fila (pantalla del PIN).
    bool startEditFirst(uint8_t page);
}

#endif
