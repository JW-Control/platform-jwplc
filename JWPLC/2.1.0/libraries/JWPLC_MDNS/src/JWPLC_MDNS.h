// JWPLC_MDNS: nombre del equipo en la red local (mDNS / Bonjour).
//
//   #include <JWPLC_MDNS.h>
//
//   void setup()
//   {
//       JWPLC_MDNS.begin("planta1");     // el equipo responde como planta1.local
//   }
//
// - Con el panel web (JWPLC_Web) se entra con http://planta1.local desde la PC o el celular, aunque
//   el router le cambie la IP al JWPLC.
// - Nombre: letras sin tilde, números y guiones (máx. 32). Debe ser único en la red.
// - Por cable responde una tarea aparte (usa un socket del W5500 mientras está activo). Si el sketch
//   incluye JWPLC_WiFi.h, también responde por WiFi.
// - Funciona en Windows 10/11, macOS, iPhone, Linux y Android 12 o más nuevo. Algunos Android viejos
//   no resuelven ".local": ahí usar la IP.
#pragma once

#include <Arduino.h>
#include <JWPLC_Red.h>

struct JWPLC_MDNSState;

class JWPLC_MDNSClass
{
public:
    /// Publica el nombre del equipo en la red local: begin("planta1") responde como planta1.local.
    bool begin(const char name[]);
    /// Publica el nombre del equipo en la red local: begin("planta1") responde como planta1.local.
    bool begin(const String &name);
    /// Deja de responder al nombre .local.
    void end();

    /// "planta1.local" (vacío si no hay nombre).
    String hostname();
    /// true mientras responde al nombre .local.
    bool isRunning();
    /// Consultas respondidas desde begin() (sirve para comprobar que alguien lo busca).
    uint32_t answerCount();

private:
    JWPLC_MDNSState *state_ = nullptr;
};

extern JWPLC_MDNSClass JWPLC_MDNS;
