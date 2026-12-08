<!-- Generado por JWPLC HMI Designer: se reescribe en cada «Escribir en sketch». No la edites: tus notas, en otro archivo. -->
# HMI del sketch «A21_C0_MenuNodos»

Archivos que escribe el JWPLC HMI Designer en esta carpeta:

| Archivo | Qué es | ¿Se edita a mano? |
|---|---|---|
| `JWPLC_HMI_Generated.h` | Pantallas, campos, MENU e IDLE en C++ | No: se reemplaza al escribir |
| `A21_C0_MenuNodos.jwhmi` | El diseño, para volver a abrirlo en el Designer | No |
| `JWPLC_HMI_LEEME.md` | Esta guía | No |

**Tu `A21_C0_MenuNodos.ino` es tuyo: el Designer nunca lo modifica.** Para empezar uno nuevo, copia el
sketch base de abajo; si ya tienes uno, sigue los tres pasos.

## Sketch base

```cpp
#include "JWPLC_HMI_Generated.h"

void setup()
{
    jwplcHMISetup(); // páginas, campos, MENU e IDLE del Designer
}

void loop()
{
    // Escribe las variables: la pantalla redibuja sólo lo que cambió.
    // MENU Red TCP
    strncpy(cfgMac, "Listo", sizeof(cfgMac) - 1); // TEXT: 17 bytes
    strncpy(cfgMacEth, "Listo", sizeof(cfgMacEth) - 1); // TEXT: 17 bytes

    // MENU_RED: el operador cambió un valor (OK en la botonera).
    if (JWPLC_Display.menuChanged(MENU_RED))
    {
        switch (JWPLC_Display.menuNode())
        {
        case MENU_RED_DHCP:
            // «DHCP» -> cfgDhcp ya tiene el valor nuevo
            break;
        case MENU_RED_IP:
            // «IP» -> cfgIp ya tiene el valor nuevo
            break;
        case MENU_RED_FORMATO:
            // «Formato» -> cfgFormato ya tiene el valor nuevo
            break;
        case MENU_RED_PIN:
            // «PIN» -> cfgPin ya tiene el valor nuevo
            break;
        case MENU_RED_APLICAR:
            // «Aplicar»: el operador eligió esta acción
            break;
        case MENU_RED_PROGRAMAS:
            // «Programas»: el operador eligió esta acción
            break;
        default:
            break;
        }
    }
}
```

## Si ya tienes un sketch

1. Arriba de todo: `#include "JWPLC_HMI_Generated.h"`.
2. Dentro de `setup()`, una vez: `jwplcHMISetup();`.
3. En `loop()` asigna las variables de la tabla. No hace falta dibujar nada: el runtime redibuja
   sólo los campos que cambiaron. No uses `delay()`: la botonera y la pantalla siguen solas.

No vuelvas a declarar estas variables en tu `.ino`: ya están en `JWPLC_HMI_Generated.h` (declararlas
otra vez da error de redefinición). Si cambias un nombre en el Designer, cámbialo también en tu código.

## Variables del HMI

| Variable | Tipo C++ | Dónde | Nota |
|---|---|---|---|
| `cfgDhcp` | `bool` | MENU Red TCP | La cambia el operador desde el MENU; léela en tu lógica |
| `cfgIp` | `uint8_t[4]` | MENU Red TCP | La cambia el operador desde el MENU; léela en tu lógica |
| `cfgMac` | `char[18]` | MENU Red TCP | El MENU la muestra («Ver»); escríbela en tu lógica |
| `cfgMacEth` | `char[18]` | MENU Red TCP | El MENU la muestra («Ver»); escríbela en tu lógica |
| `cfgFormato` | `int32_t` | MENU Red TCP | La cambia el operador desde el MENU; léela en tu lógica |
| `cfgPin` | `char[5]` | MENU Red TCP | La cambia el operador desde el MENU; léela en tu lógica |

## MENU

`MENU_RED`: `JWPLC_Display.menuChanged(MENU_RED)` devuelve `true` una vez cuando el operador confirma un valor; `JWPLC_Display.menuNode()` dice cuál: `MENU_RED_DHCP`, `MENU_RED_IP`, `MENU_RED_FORMATO`, `MENU_RED_PIN`, `MENU_RED_APLICAR`, `MENU_RED_PROGRAMAS`.

Generado el 2026-12-08 por el JWPLC HMI Designer.
