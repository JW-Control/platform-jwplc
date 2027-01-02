#pragma once

// Uso interno del package: formatear BORRA la tarjeta. No es una función del sketch a propósito: solo la usa el menú
// CONFIG, detrás del PIN y con confirmación (JWPLC_SysScreen). No incluir en ejemplos ni en código generado.
#include "JW_SD.h"

struct JW_SDFormat
{
    static bool start(JW_SD &sd); // deja el pedido y vuelve; en la v2 devuelve false
    static bool running(const JW_SD &sd);
    static bool ok(const JW_SD &sd); // resultado del último
    static uint64_t capacity();      // bytes de la última tarjeta sin montar que respondió; 0 = no se sabe
};
