// JWPLC_SysScreen: pantalla CONFIG del JWPLC Basic (A21 C2, rediseñada en A22 según la maqueta R3.4.1).
//
// ESC + OK juntos 3 s la abren desde la IDLE o el HMI del proyecto (JWPLC_Display). Raíz con cuatro categorías:
//   DIAGNOSTICO        estado del PLC, tiempo de ciclo, eventos, memoria y microSD (lectura)
//   RED ETHERNET       red activa, IP y DHCP, direcciones MAC, usar la red del proyecto
//   BUS Y EXPANSIONES  estado del bus, equipos, ajustes Modbus RTU, usar el RTU del proyecto
//   AJUSTES DEL PLC    pantalla y brillo, fecha y hora, calibración AI (lectura), restaurar firmware, cambiar PIN
// Lo editado es un borrador hasta «Guardar». Red y RTU se guardan en la NVS "jwcfg" (JWPLC_SysConfig) y reinician el
// PLC; pantalla y reloj se aplican sin reiniciar. Lo que cambia algo pide el PIN de administrador (de fábrica 0000).
//
// Es estándar en la v2 y la v3, igual que la IDLE: no hay que escribir nada en el sketch (JWPLC_Display_Auto.h).
// Los programas que ya la llaman a mano, como el HAL de OpenPLC del VPP, siguen valiendo:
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
    // A22: protocolo del puerto RS-485 (true = JW-Bus: se ocultan los ajustes Modbus RTU).
    void noteBusProtocol(bool jwBus);
    // A22: duración de un ciclo del programa en µs y límite (periodo configurado; 0 = sin límite). Sin llamadas,
    // DIAGNOSTICO > TIEMPO DE CICLO muestra N/D.
    void noteCycle(uint32_t cycleUs, uint32_t limitUs = 0);

    // Uso interno (JWPLC_Web): detener el PLC y pasar a la recuperación para cambiar el programa. Con todas las salidas
    // apagadas durante 3 s se hace de inmediato; con el proceso en marcha se pide OK en la pantalla del equipo (60 s).
    // Antes de reiniciar se quita la habilitación de las salidas (EN_IO).
    enum StopState : uint8_t
    {
        STOP_NONE = 0,
        STOP_REQUESTED,
        STOP_WAITING,  // esperando OK en el equipo
        STOP_STOPPING, // salidas apagadas, reiniciando
        STOP_REJECTED,
        STOP_TIMEOUT,
        STOP_FAILED
    };
    bool requestStop(const char *who); // false = ya hay un pedido en curso
    StopState stopState() const;
    bool outputsIdle() const;

private:
    void serviceOnce();
};

extern JWPLC_SysScreenClass JWPLC_SysScreen;
