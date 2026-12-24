// JWPLC_SysScreen: pantalla de sistema del JWPLC Basic (A21 C2).
//
// ESC + OK juntos 3 s la abren desde la IDLE o el HMI del proyecto (JWPLC_Display). Páginas, con ◄► en la raíz:
//   Estado     PLC, programa, IP, red, RTU, bus del Backplane y MAC (sólo lectura)
//   Red TCP    DHCP; con DHCP en NO, IP / máscara / puerta / DNS; MAC router y chip; origen; usar la del proyecto; aplicar
//   Modbus RTU baudios, formato, ID; origen; usar la del proyecto; aplicar
//   Programas  historial de la microSD (reinicia en la recuperación), cambiar el PIN
// Lo editado es un borrador hasta «Aplicar», que guarda en la NVS "jwcfg" (JWPLC_SysConfig) y reinicia el PLC. Lo que
// cambia algo pide el PIN de administrador (de fábrica 0000) y una confirmación.
//
// Uso (lo hace el HAL de OpenPLC del VPP; en un sketch de Arduino, igual):
//   JWPLC_SysScreen.begin();      // en el arranque
//   JWPLC_SysScreen.service();    // en el loop: acciones, reinicios y textos de «Estado»
#pragma once

#include <Arduino.h>

class JWPLC_SysScreenClass
{
public:
    bool begin();
    void service();

    // Lo que el programa aplicó de verdad, para «Estado» (lo informa el HAL).
    void noteRtu(uint32_t baud, uint8_t format, uint8_t slaveId, bool fromBoard);
    void noteProgram(const char *text);
    void notePlcRunning(bool running);
    // Maestro RS-485 del Backplane: equipos en línea de total, primer slot fuera de línea (0 = ninguno), carga del
    // bus en % y ronda en ms (tiempo de bus para atender a todos una vez).
    void noteBus(uint8_t online, uint8_t total, uint8_t offlineSlot, uint8_t loadPercent, uint16_t roundMs);
    // Igual, con el Slave ID del primer equipo fuera de línea: «S7 ID2» (slot del Backplane), «ID3» (Remote Device,
    // slot 0) o «SER» (slot 0 e ID 0: un Remote Device con otro formato que el bus).
    void noteBus(uint8_t online, uint8_t total, uint8_t offlineSlot, uint8_t offlineUnit, uint8_t loadPercent,
                 uint16_t roundMs);
};

extern JWPLC_SysScreenClass JWPLC_SysScreen;
