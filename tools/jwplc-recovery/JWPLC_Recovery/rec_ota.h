// Instalación por OTA (doc A22_8): el programa dejó la versión nueva en la microSD y pidió instalarla. Aquí nadie
// está frente al equipo, así que cada camino termina con un programa corriendo: el nuevo, o el anterior si el nuevo no
// se pudo escribir o no arrancó. C++ puro: se prueba en la PC (tests/rec_ota_host_test.cpp).
#pragma once

#include <stdint.h>

#include <JWPLC_OtaRecord.h>

namespace jwrec
{

constexpr uint8_t OTA_MAX_TRIES = 3; // por etapa: un corte de energía repite, no se repite para siempre

class OtaHost
{
public:
    virtual ~OtaHost() = default;
    virtual bool load(jwota::Record &r) = 0;
    virtual bool save(const jwota::Record &r) = 0;
    virtual uint8_t app0State() = 0;  // App0State
    virtual uint16_t currentId() = 0; // versión del historial que está en app0 (0 = ninguna)
    virtual bool histReady() = 0;
    // Comprueba el archivo, respalda app0 y lo pasa al historial. Devuelve un Status; no toca app0.
    virtual uint8_t import(const jwota::Record &r, uint16_t &newId, uint16_t &prevId) = 0;
    virtual uint8_t restore(uint16_t id) = 0; // copia a app0 y valida
    virtual void show(uint8_t stage) = 0;     // pantalla: lo que sigue bloquea unos segundos
};

enum OtaResult : uint8_t
{
    OTA_NOTHING = 0, // no hay nada que instalar: la recuperación sigue como siempre
    OTA_BOOT = 1,    // arrancar app0 ya
    OTA_STAY = 2,    // no quedó programa válido: quedarse en la lista
};

// Llamar una vez en setup(), con el historial ya leído. powerCut: este arranque viene de un corte de energía, no de un
// reinicio pedido por el programa (así entrar a la recuperación a mano siempre muestra la lista).
OtaResult runOta(OtaHost &h, bool powerCut);

} // namespace jwrec
