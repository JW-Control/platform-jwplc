#include "JWPLC_SysScreen.h"

#include <JWPLC_Display.h>
#include <JWPLC_Display_Geometry.h>
#include <JWPLC_Ethernet.h>
#include <JWPLC_SysConfig.h>

#include <cstdio>
#include <cstring>

JWPLC_SysScreenClass JWPLC_SysScreen;

namespace
{
    // ------------------------------------------------------------------ páginas
    enum Page : uint8_t
    {
        PAGE_ESTADO = 0,
        PAGE_RED,
        PAGE_RTU,
        PAGE_PROG,
        PAGE_COUNT
    };

    // Confirmaciones (confirmPopupId de los nodos de sistema).
    enum Confirm : uint8_t
    {
        CONFIRM_RED_APLICAR = 0,
        CONFIRM_RED_PROYECTO,
        CONFIRM_RTU_APLICAR,
        CONFIRM_RTU_PROYECTO,
        CONFIRM_PROGRAMAS,
        CONFIRM_PIN,
        CONFIRM_COUNT
    };

    const char *const CONFIRM_TITLES[CONFIRM_COUNT] = {"APLICAR RED", "RED DEL PROYECTO", "APLICAR MODBUS RTU",
                                                       "RTU DEL PROYECTO", "PROGRAMAS", "CAMBIAR PIN"};
    const char *const CONFIRM_TEXTS[CONFIRM_COUNT] = {
        "Guardar la red en la placa y reiniciar el PLC?",
        "Volver a la red del proyecto de OpenPLC y reiniciar el PLC?",
        "Guardar Modbus RTU en la placa y reiniciar el PLC?",
        "Volver al Modbus RTU del proyecto de OpenPLC y reiniciar el PLC?",
        "Detener el PLC e ir al historial de la microSD?",
        "Guardar el PIN nuevo?",
    };

    const char *const PAGE_NAMES[PAGE_COUNT] = {"Estado", "Red", "RTU", "Programas"};

    const char *const BAUD_TEXTS[] = {"1200", "2400", "4800", "9600", "19200", "38400", "57600", "115200"};
    const char *const FORMAT_TEXTS[] = {"8N1", "8E1", "8O1", "8N2", "8E2", "8O2"};

    // ------------------------------------------------------------------ variables de la pantalla
    // Estado (textos que arma service()).
    char sPlc[8] = "RUN";
    char sProg[24] = "OpenPLC";
    char sIp[18] = "sin red";
    char sNet[22] = "";
    char sRtu[28] = "no usado";
    char sBus[32] = "sin equipos";
    char macRouter[18] = "";
    char macChip[18] = "";
    // IP actual (la que dio el DHCP): se muestra, sin editar, cuando DHCP está en SÍ.
    char lIp[16] = "-";

    // Borrador de la red y del RTU (se recarga al abrir la pantalla).
    bool dDhcp = true;
    uint8_t dIp[4];
    uint8_t dMask[4];
    uint8_t dGw[4];
    uint8_t dDns[4];
    char netOrigin[10] = "proyecto";
    int32_t dBaud = 4;
    int32_t dFormat = 0;
    int32_t dId = 1;
    char rtuOrigin[10] = "proyecto";
    char newPin[7] = "";

    // Nodos (índices fijos: systemChanged() devuelve la posición en la tabla).
    enum RedNode : uint8_t
    {
        RED_DHCP = 0,
        RED_IP,
        RED_IP_DHCP,
        RED_MASK,
        RED_GW,
        RED_DNS,
        RED_MAC_ROUTER,
        RED_MAC_CHIP,
        RED_ORIGEN,
        RED_PROYECTO,
        RED_APLICAR,
        RED_COUNT
    };
    enum RtuNode : uint8_t
    {
        RTU_BAUD = 0,
        RTU_FORMAT,
        RTU_ID,
        RTU_ORIGEN,
        RTU_PROYECTO,
        RTU_APLICAR,
        RTU_COUNT
    };
    enum ProgNode : uint8_t
    {
        PROG_HIST = 0,
        PROG_PIN,
        PROG_COUNT
    };

    JWPLC_UIMenuNode estadoNodes[7];
    JWPLC_UIMenuNode redNodes[RED_COUNT];
    JWPLC_UIMenuNode rtuNodes[RTU_COUNT];
    JWPLC_UIMenuNode progNodes[PROG_COUNT];
    JWPLC_UIMenu pages[PAGE_COUNT];

    JWPLC_UIMenuNode prot(JWPLC_UIMenuNode node, uint8_t confirm = 0xFFU)
    {
        node = JWPLC_UIMenuNodeLocked(node);
        if (confirm != 0xFFU)
            node = JWPLC_UIMenuNodeConfirm(node, confirm);
        return node;
    }

    JWPLC_UIMenuNode staticOnly(JWPLC_UIMenuNode node)
    {
        return JWPLC_UIMenuNodeShowIf(node, &dDhcp, false); // sólo con DHCP en NO
    }

    JWPLC_UIMenuNode dhcpOnly(JWPLC_UIMenuNode node)
    {
        return JWPLC_UIMenuNodeShowIf(node, &dDhcp, true); // sólo con DHCP en SÍ
    }

    JWPLC_UIMenu page(uint8_t id, const char *title, const JWPLC_UIMenuNode *nodes, uint8_t count)
    {
        // Seleccionada = sólo borde turquesa sobre la tarjeta oscura: texto en blanco (en negro no se lee).
        JWPLC_UIMenuColors colors(0xFFFF, 0x0000, 0x07FF, 0xFFFF, 0x07FF, 0x0000, 0xFD20, 0xFFFF, 0x0000, 0x39E7);
        JWPLC_UIMenu m = JWPLC_UIMenuField(id, 4, 22, 312, JWPLC_DISPLAY_H - 44, title, nodes, count, 0, 1, false, colors);
        return JWPLC_UIMenuCardStyle(m, 3, 4, 4, 8, true, true);
    }

    void buildPages()
    {
        const uint8_t R = JWPLC_UI_MENU_ROOT;
        estadoNodes[0] = JWPLC_UIMenuViewText(R, "PLC", sPlc);
        estadoNodes[1] = JWPLC_UIMenuViewText(R, "Programa", sProg);
        estadoNodes[2] = JWPLC_UIMenuViewText(R, "IP", sIp);
        estadoNodes[3] = JWPLC_UIMenuViewText(R, "Red", sNet);
        estadoNodes[4] = JWPLC_UIMenuViewText(R, "RTU", sRtu);
        estadoNodes[5] = JWPLC_UIMenuViewText(R, "Bus", sBus);
        estadoNodes[6] = JWPLC_UIMenuViewText(R, "MAC router", macRouter);

        redNodes[RED_DHCP] = prot(JWPLC_UIMenuEditBool(R, "DHCP", &dDhcp, "NO", "SI"));
        // DHCP en NO: IP, Máscara, Puerta y DNS editables. DHCP en SÍ: sólo la IP que dio el router, sin editar.
        redNodes[RED_IP] = staticOnly(prot(JWPLC_UIMenuEditIp(R, "IP", dIp)));
        redNodes[RED_IP_DHCP] = dhcpOnly(JWPLC_UIMenuViewText(R, "IP", lIp));
        redNodes[RED_MASK] = staticOnly(prot(JWPLC_UIMenuEditIp(R, "Mascara", dMask)));
        redNodes[RED_GW] = staticOnly(prot(JWPLC_UIMenuEditIp(R, "Puerta", dGw)));
        redNodes[RED_DNS] = staticOnly(prot(JWPLC_UIMenuEditIp(R, "DNS", dDns)));
        redNodes[RED_MAC_ROUTER] = JWPLC_UIMenuViewText(R, "MAC router", macRouter);
        redNodes[RED_MAC_CHIP] = JWPLC_UIMenuViewText(R, "MAC chip", macChip);
        redNodes[RED_ORIGEN] = JWPLC_UIMenuViewText(R, "Origen", netOrigin);
        redNodes[RED_PROYECTO] = prot(JWPLC_UIMenuAction(R, "Usar la del proyecto"), CONFIRM_RED_PROYECTO);
        redNodes[RED_APLICAR] = prot(JWPLC_UIMenuAction(R, "Aplicar"), CONFIRM_RED_APLICAR);

        rtuNodes[RTU_BAUD] = prot(JWPLC_UIMenuEditEnum(R, "Baudios", &dBaud, BAUD_TEXTS, 8));
        rtuNodes[RTU_FORMAT] = prot(JWPLC_UIMenuEditEnum(R, "Formato", &dFormat, FORMAT_TEXTS, 6));
        rtuNodes[RTU_ID] = prot(JWPLC_UIMenuEditNum(R, "ID", &dId, 1, 247, 1));
        rtuNodes[RTU_ORIGEN] = JWPLC_UIMenuViewText(R, "Origen", rtuOrigin);
        rtuNodes[RTU_PROYECTO] = prot(JWPLC_UIMenuAction(R, "Usar la del proyecto"), CONFIRM_RTU_PROYECTO);
        rtuNodes[RTU_APLICAR] = prot(JWPLC_UIMenuAction(R, "Aplicar"), CONFIRM_RTU_APLICAR);

        progNodes[PROG_HIST] = prot(JWPLC_UIMenuAction(R, "Historial de la microSD"), CONFIRM_PROGRAMAS);
        progNodes[PROG_PIN] = prot(JWPLC_UIMenuEditPin(R, "Cambiar PIN", newPin, 4), CONFIRM_PIN);

        pages[PAGE_ESTADO] = page(0xE0, "Estado", estadoNodes, 7);
        pages[PAGE_RED] = page(0xE1, "Red TCP", redNodes, RED_COUNT);
        pages[PAGE_RTU] = page(0xE2, "Modbus RTU", rtuNodes, RTU_COUNT);
        pages[PAGE_PROG] = page(0xE3, "Programas (microSD)", progNodes, PROG_COUNT);
    }

    bool checkPin(const char *pin)
    {
        return JWPLC_SysConfig.checkPin(pin);
    }

    void formatMac(char *out, size_t n, const uint8_t m[6])
    {
        snprintf(out, n, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    }

    bool isZero(const uint8_t a[4])
    {
        return a[0] == 0 && a[1] == 0 && a[2] == 0 && a[3] == 0;
    }

    void ipText(char *out, size_t n, const IPAddress &a)
    {
        if (a[0] == 0 && a[1] == 0 && a[2] == 0 && a[3] == 0)
            snprintf(out, n, "-");
        else
            snprintf(out, n, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]);
    }

    // Red con la que está trabajando el W5500 ahora (DHCP o fija).
    bool liveNet(uint8_t ip[4], uint8_t mask[4], uint8_t gw[4], uint8_t dns[4])
    {
        if (!JWPLC_Ethernet.isReady())
            return false;
        const IPAddress a = JWPLC_Ethernet.localIP();
        const IPAddress m = JWPLC_Ethernet.subnetMask();
        const IPAddress g = JWPLC_Ethernet.gatewayIP();
        const IPAddress d = JWPLC_Ethernet.dnsServerIP();
        for (uint8_t i = 0; i < 4; ++i)
        {
            ip[i] = a[i];
            mask[i] = m[i];
            gw[i] = g[i];
            dns[i] = d[i];
        }
        return !isZero(ip);
    }

    // ------------------------------------------------------------------ borrador
    void loadDraft()
    {
        JWPLC_SysConfig.reload();
        const jwcfg::NetConfig &n = JWPLC_SysConfig.net();
        dDhcp = n.dhcp;
        memcpy(dIp, n.ip, 4);
        memcpy(dMask, n.mask, 4);
        memcpy(dGw, n.gw, 4);
        memcpy(dDns, n.dns, 4);
        // Sin red fija guardada: se parte de la actual, así al pasar a NO sólo se retoca lo necesario.
        uint8_t ip[4], mask[4], gw[4], dns[4];
        if (isZero(dIp) && liveNet(ip, mask, gw, dns))
        {
            memcpy(dIp, ip, 4);
            memcpy(dMask, mask, 4);
            memcpy(dGw, gw, 4);
            memcpy(dDns, dns, 4);
        }
        strcpy(netOrigin, JWPLC_SysConfig.netFromBoard() ? "placa" : "proyecto");

        const jwcfg::RtuConfig &r = JWPLC_SysConfig.rtu();
        const int16_t bi = jwcfg::baudIndex(r.baud);
        dBaud = bi >= 0 ? bi : 4;
        dFormat = r.format;
        dId = r.slaveId;
        strcpy(rtuOrigin, JWPLC_SysConfig.rtuFromBoard() ? "placa" : "proyecto");
        memset(newPin, 0, sizeof(newPin));
    }

    // ------------------------------------------------------------------ estado
    bool plcRunning = true;
    bool rtuNoted = false;
    uint32_t rtuBaud = 0;
    uint8_t rtuFormat = 0;
    uint8_t rtuId = 0;
    bool rtuFromBoard = false;
    bool busNoted = false;
    uint8_t busOnline = 0;
    uint8_t busTotal = 0;
    uint8_t busOfflineSlot = 0;
    // Slave ID del primer caído; BUS_UNIT_UNKNOWN si el HAL usa el noteBus sin ID (se muestra como antes).
    static constexpr uint16_t BUS_UNIT_UNKNOWN = 0x100;
    uint16_t busOfflineUnit = BUS_UNIT_UNKNOWN;
    uint8_t busLoad = 0;
    uint16_t busRoundMs = 0;
    uint32_t statusAt = 0;

    void updateStatus()
    {
        strcpy(sPlc, plcRunning ? "RUN" : "STOP");

        const bool ready = JWPLC_Ethernet.isReady();
        IPAddress ip = ready ? JWPLC_Ethernet.localIP() : IPAddress(0, 0, 0, 0);
        ipText(lIp, sizeof(lIp), ip);
        if (ip[0] == 0 && ip[1] == 0 && ip[2] == 0 && ip[3] == 0)
        {
            strcpy(sIp, "sin red");
            snprintf(sNet, sizeof(sNet), "- / %s", JWPLC_SysConfig.netFromBoard() ? "placa" : "proyecto");
        }
        else
        {
            snprintf(sIp, sizeof(sIp), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
            snprintf(sNet, sizeof(sNet), "%s / %s", JWPLC_Ethernet.mode() == JWPLC_ETH_MODE_DHCP ? "DHCP" : "fija",
                     JWPLC_SysConfig.netFromBoard() ? "placa" : "proyecto");
        }

        if (rtuNoted)
            snprintf(sRtu, sizeof(sRtu), "%lu %s ID%u %s", (unsigned long)rtuBaud, jwcfg::formatName(rtuFormat),
                     (unsigned)rtuId, rtuFromBoard ? "placa" : "proy.");
        else
            strcpy(sRtu, "no usado");

        // «5/5 OK 30% 120ms» con todos en línea. Con alguno caído, el primero: «4/5 S4 ID1 …» (slot del Backplane),
        // «4/5 ID3 …» (Remote Device) o «4/5 SER …» (Remote Device con otro formato que el bus).
        char who[12];
        if (busOfflineUnit == BUS_UNIT_UNKNOWN)
            snprintf(who, sizeof(who), "S%u", (unsigned)busOfflineSlot);
        else if (busOfflineSlot != 0)
            snprintf(who, sizeof(who), "S%u ID%u", (unsigned)busOfflineSlot, (unsigned)busOfflineUnit);
        else if (busOfflineUnit != 0)
            snprintf(who, sizeof(who), "ID%u", (unsigned)busOfflineUnit);
        else
            strcpy(who, "SER");

        if (!busNoted || busTotal == 0)
            strcpy(sBus, "sin equipos");
        else if (busOnline < busTotal)
            snprintf(sBus, sizeof(sBus), "%u/%u %s %u%% %ums", (unsigned)busOnline, (unsigned)busTotal, who,
                     (unsigned)busLoad, (unsigned)busRoundMs);
        else
            snprintf(sBus, sizeof(sBus), "%u/%u OK %u%% %ums", (unsigned)busOnline, (unsigned)busTotal,
                     (unsigned)busLoad, (unsigned)busRoundMs);
    }

    // ------------------------------------------------------------------ acciones
    enum Pending : uint8_t
    {
        PENDING_NONE = 0,
        PENDING_RESTART,
        PENDING_PROGRAMS
    };
    Pending pending = PENDING_NONE;
    uint32_t pendingAt = 0;
    constexpr uint32_t RESTART_DELAY_MS = 1500;

    void schedule(Pending what)
    {
        pending = what;
        pendingAt = millis() + RESTART_DELAY_MS;
    }

    void saved(const char *title, bool ok)
    {
        if (ok)
        {
            JWPLC_Display.systemNotice(title, "Guardado. Reiniciando el PLC...", 3000);
            schedule(PENDING_RESTART);
        }
        else
        {
            JWPLC_Display.systemNotice(title, JWPLC_SysConfig.lastError() ? JWPLC_SysConfig.lastError() : "Error", 2500);
        }
    }

    void handle(uint8_t pg, uint8_t node)
    {
        if (pg == PAGE_RED && node == RED_APLICAR)
        {
            jwcfg::NetConfig n;
            n.dhcp = dDhcp;
            memcpy(n.ip, dIp, 4);
            memcpy(n.mask, dMask, 4);
            memcpy(n.gw, dGw, 4);
            memcpy(n.dns, dDns, 4);
            saved("Red TCP", JWPLC_SysConfig.saveNet(n));
        }
        else if (pg == PAGE_RED && node == RED_PROYECTO)
        {
            saved("Red TCP", JWPLC_SysConfig.useProjectNet());
        }
        else if (pg == PAGE_RTU && node == RTU_APLICAR)
        {
            jwcfg::RtuConfig r;
            r.baud = jwcfg::baudAt((uint8_t)dBaud);
            r.format = (uint8_t)dFormat;
            r.slaveId = (uint8_t)dId;
            saved("Modbus RTU", JWPLC_SysConfig.saveRtu(r));
        }
        else if (pg == PAGE_RTU && node == RTU_PROYECTO)
        {
            saved("Modbus RTU", JWPLC_SysConfig.useProjectRtu());
        }
        else if (pg == PAGE_PROG && node == PROG_HIST)
        {
            JWPLC_Display.systemNotice("Programas", "Reiniciando en recuperacion...", 3000);
            schedule(PENDING_PROGRAMS);
        }
        else if (pg == PAGE_PROG && node == PROG_PIN)
        {
            const bool ok = JWPLC_SysConfig.setPin(newPin);
            memset(newPin, 0, sizeof(newPin));
            JWPLC_Display.systemNotice("PIN", ok ? "PIN cambiado" : JWPLC_SysConfig.lastError(), 2000);
        }
        // Las ediciones (DHCP, IP, baudios…) sólo cambian el borrador: se guardan con «Aplicar».
    }

    bool started = false;
    bool wasActive = false;
}

bool JWPLC_SysScreenClass::begin()
{
    JWPLC_SysConfig.begin();
    uint8_t m[6];
    JWPLC_SysConfig.ethernetMac(m);
    formatMac(macRouter, sizeof(macRouter), m);
    JWPLC_SysConfig.baseMac(m);
    formatMac(macChip, sizeof(macChip), m);
    loadDraft();
    buildPages();
    JWPLC_Display.setSystemConfirmTexts(CONFIRM_TITLES, CONFIRM_TEXTS, CONFIRM_COUNT);
    JWPLC_Display.setSystemPinCheck(checkPin);
    started = JWPLC_Display.setSystemPages(pages, PAGE_NAMES, PAGE_COUNT);
    return started;
}

void JWPLC_SysScreenClass::service()
{
    if (!started)
        return;

    if (pending != PENDING_NONE && (int32_t)(millis() - pendingAt) >= 0)
    {
        const Pending what = pending;
        pending = PENDING_NONE;
        if (what == PENDING_PROGRAMS)
        {
            if (!JWPLC_SysConfig.rebootToPrograms())
                JWPLC_Display.systemNotice("Programas", JWPLC_SysConfig.lastError(), 2500);
        }
        else
        {
            ESP.restart();
        }
        return;
    }

    const bool active = JWPLC_Display.systemActive();
    if (active && !wasActive)
    {
        loadDraft();
        updateStatus();
        statusAt = millis();
    }
    wasActive = active;
    if (!active)
        return;

    uint8_t pg;
    uint8_t node;
    while (JWPLC_Display.systemChanged(&pg, &node))
        handle(pg, node);

    if (millis() - statusAt >= 500)
    {
        statusAt = millis();
        updateStatus();
    }
}

void JWPLC_SysScreenClass::noteRtu(uint32_t baud, uint8_t format, uint8_t slaveId, bool fromBoard)
{
    rtuNoted = true;
    rtuBaud = baud;
    rtuFormat = format;
    rtuId = slaveId;
    rtuFromBoard = fromBoard;
}

void JWPLC_SysScreenClass::noteBus(uint8_t online, uint8_t total, uint8_t offlineSlot, uint8_t loadPercent,
                                   uint16_t roundMs)
{
    busNoted = true;
    busOnline = online;
    busTotal = total;
    busOfflineSlot = offlineSlot;
    busOfflineUnit = BUS_UNIT_UNKNOWN;
    busLoad = loadPercent;
    busRoundMs = roundMs;
}

void JWPLC_SysScreenClass::noteBus(uint8_t online, uint8_t total, uint8_t offlineSlot, uint8_t offlineUnit,
                                   uint8_t loadPercent, uint16_t roundMs)
{
    noteBus(online, total, offlineSlot, loadPercent, roundMs);
    busOfflineUnit = offlineUnit;
}

void JWPLC_SysScreenClass::noteProgram(const char *text)
{
    strncpy(sProg, text != nullptr ? text : "", sizeof(sProg) - 1);
    sProg[sizeof(sProg) - 1] = '\0';
}

void JWPLC_SysScreenClass::notePlcRunning(bool running)
{
    plcRunning = running;
}
