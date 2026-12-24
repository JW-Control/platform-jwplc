// A21 C0/C1 · Banco de los nodos nuevos del MENU (texto, lista, IP, PIN, acción), del
// bloqueo con PIN y de la configuración guardada en la NVS "jwcfg" (JWPLC_SysConfig).
// Las variables y el menú están en JWPLC_HMI_Generated.h (Designer).
//
// Prueba en la placa:
//   0. Al encender se ve la IDLE; ninguna tecla sola la despierta. ESC + OK juntos
//      (sólo esas dos) durante 3 s abren la configuración. ESC en la raíz vuelve a
//      la IDLE y la configuración queda bloqueada otra vez.
//   1. Al entrar, el MENU está bloqueado y muestra lo guardado en "jwcfg". ▲▼ se
//      mueven libres; OK sobre DHCP, IP, Formato o Aplicar (protegidos, 🔒 en el
//      Designer) no actúa: aviso «PIN requerido» en la pantalla.
//   2. OK sobre «PIN», poner el PIN (de fábrica 0000; ◄► dígito, ▲▼ valor) y OK:
//      aviso «Desbloqueado» o «PIN incorrecto».
//   3. Ahora DHCP, IP (◄► octeto, ▲▼ valor), Formato y Aplicar actúan.
//   4. Aplicar guarda red y RTU en "jwcfg" (origen «placa») y reinicia el PLC: lo
//      editado vuelve a aparecer (y hay que volver a poner el PIN). Un programa de OpenPLC compilado con el VPP de A21 arranca
//      con esa red y ese RTU.
//   5. Programas (protegido): confirma y reinicia en JWPLC_Recovery con el historial de la
//      microSD abierto; ahí OK restaura una versión y ESC vuelve a este programa.
//   6. «MAC router» y «MAC chip», reales y de sólo lectura (ver readMacs).
//   Monitor serie: 'n' uso de la NVS, 'c' configuración guardada, 'g' Programas sin PIN (banco), 'p' «Usar la del
//   proyecto» (red y RTU) y reinicio.
#include "JWPLC_HMI_Generated.h"
#include <JWPLC_SysConfig.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <esp_partition.h>
#include <esp_mac.h>

// Uso de la NVS («EEPROM» del ESP32): entradas de 32 bytes por página de 4 KB.
// También con la tecla 'n' en el monitor serie.
static void printNvsStats()
{
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, nullptr);
    nvs_stats_t st;
    if (nvs_get_stats(nullptr, &st) != ESP_OK)
    {
        Serial.println("NVS: nvs_get_stats falló");
        return;
    }
    Serial.println("==== NVS ====");
    if (part != nullptr)
        Serial.printf("particion %s en 0x%06lX, %lu bytes (%lu paginas de 4 KB)\r\n", part->label,
                      (unsigned long)part->address, (unsigned long)part->size, (unsigned long)(part->size / 4096));
    Serial.printf("entradas: usadas %u, libres %u, total %u, espacios de nombres %u\r\n",
                  (unsigned)st.used_entries, (unsigned)st.free_entries, (unsigned)st.total_entries, (unsigned)st.namespace_count);
    Serial.printf("uso: %.1f %% (~%u bytes de %u)\r\n",
                  st.total_entries ? 100.0 * st.used_entries / st.total_entries : 0.0,
                  (unsigned)(st.used_entries * 32), (unsigned)(st.total_entries * 32));

    // Detalle por clave: espacio de nombres, clave, tipo.
    nvs_iterator_t it = nullptr;
    esp_err_t err = nvs_entry_find(NVS_DEFAULT_PART_NAME, nullptr, NVS_TYPE_ANY, &it);
    while (err == ESP_OK)
    {
        nvs_entry_info_t info;
        nvs_entry_info(it, &info);
        size_t used = 0;
        nvs_handle_t h;
        if (nvs_open(info.namespace_name, NVS_READONLY, &h) == ESP_OK)
        {
            nvs_get_used_entry_count(h, &used);
            nvs_close(h);
        }
        Serial.printf("  %-15s %-15s tipo 0x%02X  (espacio: %u entradas)\r\n",
                      info.namespace_name, info.key, (unsigned)info.type, (unsigned)used);
        err = nvs_entry_next(&it);
    }
    nvs_release_iterator(it);
    Serial.println("=============");
}

// MAC reales (sólo lectura). Las dos vienen grabadas de fábrica en el ESP32 de cada placa y nunca cambian (el router
// puede cambiar la IP con DHCP, no la MAC):
//  - «MAC router»: la que sale por el cable Ethernet (W5500) y la que aparece en la tabla del router. Sirve para
//    reconocer qué JWPLC es. Es la MAC de Ethernet que Espressif reserva a cada ESP32 (MAC base + 3); el HAL de
//    OpenPLC se la da al W5500 cuando el proyecto no fija una MAC.
//  - «MAC chip»: la MAC base del eFuse del ESP32 (la del WiFi, que hoy no se usa).
static void readMacs()
{
    uint8_t m[6];
    JWPLC_SysConfig.baseMac(m);
    snprintf(cfgMac, sizeof(cfgMac), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    JWPLC_SysConfig.ethernetMac(m);
    snprintf(cfgMacEth, sizeof(cfgMacEth), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
    Serial.printf("MAC router (Ethernet): %s\r\nMAC chip (ESP32): %s\r\n", cfgMacEth, cfgMac);
}

static void printConfig()
{
    const jwcfg::NetConfig &n = JWPLC_SysConfig.net();
    const jwcfg::RtuConfig &r = JWPLC_SysConfig.rtu();
    Serial.printf("jwcfg red (%s): %s %u.%u.%u.%u/%u.%u.%u.%u gw %u.%u.%u.%u dns %u.%u.%u.%u\r\n",
                  JWPLC_SysConfig.netFromBoard() ? "placa" : "proyecto", n.dhcp ? "DHCP" : "fija", n.ip[0], n.ip[1],
                  n.ip[2], n.ip[3], n.mask[0], n.mask[1], n.mask[2], n.mask[3], n.gw[0], n.gw[1], n.gw[2], n.gw[3],
                  n.dns[0], n.dns[1], n.dns[2], n.dns[3]);
    Serial.printf("jwcfg RTU (%s): %lu %s ID %u; PIN %s\r\n", JWPLC_SysConfig.rtuFromBoard() ? "placa" : "proyecto",
                  (unsigned long)r.baud, JWPLC_SysConfigClass::formatName(r.format), (unsigned)r.slaveId,
                  JWPLC_SysConfig.pinIsDefault() ? "de fabrica" : "cambiado");
}

// Lo guardado -> variables del MENU.
static void loadMenuFromConfig()
{
    const jwcfg::NetConfig &n = JWPLC_SysConfig.net();
    cfgDhcp = n.dhcp;
    memcpy(cfgIp, n.ip, 4);
    cfgFormato = JWPLC_SysConfig.rtu().format;
}

// Variables del MENU -> "jwcfg". La máscara, la puerta y el DNS no están en este banco:
// se conservan, y si la IP nueva cae en otra red la puerta y el DNS pasan a x.y.z.1.
static void applyConfig()
{
    jwcfg::NetConfig n = JWPLC_SysConfig.net();
    n.dhcp = cfgDhcp;
    memcpy(n.ip, cfgIp, 4);
    const uint32_t mask = jwcfg::packIp(n.mask);
    if ((jwcfg::packIp(n.gw) & mask) != (jwcfg::packIp(n.ip) & mask))
    {
        const uint8_t gw[4] = {n.ip[0], n.ip[1], n.ip[2], 1};
        memcpy(n.gw, gw, 4);
        memcpy(n.dns, gw, 4);
    }
    jwcfg::RtuConfig r = JWPLC_SysConfig.rtu();
    r.format = (uint8_t)cfgFormato;

    const bool netOk = JWPLC_SysConfig.saveNet(n);
    Serial.printf("Aplicar red: %s\r\n", netOk ? "guardada" : JWPLC_SysConfig.lastError());
    const bool rtuOk = JWPLC_SysConfig.saveRtu(r);
    Serial.printf("Aplicar RTU: %s\r\n", rtuOk ? "guardado" : JWPLC_SysConfig.lastError());
    if (netOk && rtuOk)
    {
        JWPLC_Display.showPopup(JWPLC_UI_POPUP_INFO, "Configuracion", "Guardada. Reiniciando el PLC...");
        Serial.println("Reiniciando el PLC...");
        Serial.flush();
        delay(1500); // que se vea el aviso
        ESP.restart();
    }
    JWPLC_Display.showPopup(JWPLC_UI_POPUP_WARN, "No se guardo", JWPLC_SysConfig.lastError(), nullptr, 3000);
}

// ESC + OK juntos (y ninguna otra tecla) durante 3 s desde la IDLE abren la configuración, bloqueada.
// Combo limpio: se parte de todas las teclas sueltas, ESC y OK bajan casi a la vez (≤ 400 ms entre una y otra) y se
// mantienen las dos sin soltar. Cualquier otra cosa (otra tecla, soltar antes, apretar una y mucho después la otra)
// anula el intento hasta soltar todo.
static constexpr uint32_t COMBO_HOLD_MS = 3000;
static constexpr uint32_t COMBO_PAIR_MS = 400;

static void serviceConfigCombo()
{
    static bool armed = false;       // se vio la botonera entera suelta
    static uint32_t firstDownAt = 0; // cuándo bajó la primera tecla del intento
    static uint32_t heldSince = 0;   // cuándo quedaron ESC y OK abajo a la vez
    static bool comboStarted = false;
    static bool comboHeld = false;
    static bool waitRelease = false;

    const bool esc = JWPLC_Buttons.isDown(BTN_ESC);
    const bool ok = JWPLC_Buttons.isDown(BTN_OK);
    const bool others = JWPLC_Buttons.isDown(BTN_LEFT) || JWPLC_Buttons.isDown(BTN_RIGHT) ||
                        JWPLC_Buttons.isDown(BTN_UP) || JWPLC_Buttons.isDown(BTN_DOWN);
    const bool none = !esc && !ok && !others;
    const uint32_t now = millis();

    if (none)
    {
        if (waitRelease)
            JWPLC_Display.clearPendingInput(); // los flancos del combo no llegan al MENU
        waitRelease = false;
        armed = JWPLC_Display.isIdleMode();
        comboStarted = false;
        comboHeld = false;
        return;
    }
    if (waitRelease || !armed)
        return;
    if (!JWPLC_Display.isIdleMode() || others)
    {
        armed = false;
        return;
    }
    // Bandera aparte: con «now | 1» y millis() par, now - firstDownAt daba 0xFFFFFFFF y anulaba el intento.
    if (!comboStarted)
    {
        comboStarted = true;
        firstDownAt = now;
    }

    if (!(esc && ok))
    {
        // Una sola tecla: o es el inicio del combo, o lo soltó antes de tiempo.
        if (comboHeld || now - firstDownAt > COMBO_PAIR_MS)
            armed = false;
        return;
    }
    if (!comboHeld)
    {
        if (now - firstDownAt > COMBO_PAIR_MS)
        {
            armed = false; // una apretada desde antes y la otra después: no es el combo
            return;
        }
        comboHeld = true;
        heldSince = now;
        return;
    }
    if (now - heldSince >= COMBO_HOLD_MS)
    {
        Serial.printf("ESC+OK %lu ms: configuracion\r\n", (unsigned long)(now - heldSince));
        armed = false;
        waitRelease = true;
        JWPLC_Display.setMenuLocked(true);
        JWPLC_Display.clearPendingInput();
        JWPLC_Display.enterUserUI();
    }
}

// «Programas»: reinicia en la recuperación con el historial de la microSD abierto.
static void openPrograms()
{
    JWPLC_Display.showPopup(JWPLC_UI_POPUP_INFO, "Programas", "Reiniciando en recuperacion...");
    Serial.println("Programas: reinicio en la recuperacion");
    Serial.flush();
    delay(1200); // que se vea el aviso
    if (!JWPLC_SysConfig.rebootToPrograms())
    {
        Serial.printf("Programas: %s\r\n", JWPLC_SysConfig.lastError());
        JWPLC_Display.showPopup(JWPLC_UI_POPUP_WARN, "Programas", JWPLC_SysConfig.lastError(), nullptr, 3000);
    }
}

void setup()
{
    Serial.begin(115200);
    jwplcHMISetup();
    JWPLC_SysConfig.begin();
    loadMenuFromConfig();
    JWPLC_Display.setMenuLocked(true);
    // La IDLE manda: ninguna tecla sola la despierta; sólo el combo ESC + OK.
    JWPLC_Display.setIdleWakeMode(JWPLC_DisplayClass::IDLE_WAKE_DISABLED);
    JWPLC_Display.goIdle();
    Serial.println("A21 C0/C1: MENU bloqueado; PIN de fabrica 0000");
    delay(1500); // tiempo para abrir el monitor serie tras la subida
    readMacs();
    printConfig();
    printNvsStats();
}

void loop()
{
    if (Serial.available())
    {
        switch (Serial.read())
        {
        case 'n':
            printNvsStats();
            break;
        case 'c':
            printConfig();
            break;
        case 'g': // sólo banco: «Programas» sin PIN, para probar la recuperación desde la PC
            openPrograms();
            break;
        case 'p':
            JWPLC_SysConfig.useProjectNet();
            JWPLC_SysConfig.useProjectRtu();
            Serial.println("Usar la del proyecto: reiniciando...");
            Serial.flush();
            delay(300);
            ESP.restart();
            break;
        default:
            break;
        }
    }

    serviceConfigCombo();

    if (JWPLC_Display.menuUnlockRequested())
    {
        JWPLC_Display.showPopup(JWPLC_UI_POPUP_WARN, "PIN requerido", "Ingrese el PIN en la fila PIN", nullptr, 2500);
        Serial.print("pide PIN (nodo ");
        Serial.print(JWPLC_Display.menuUnlockNode());
        Serial.println(")");
    }

    if (JWPLC_Display.menuChanged(MENU_RED))
    {
        switch (JWPLC_Display.menuNode())
        {
        case MENU_RED_PIN:
            if (JWPLC_SysConfig.checkPin(cfgPin))
            {
                JWPLC_Display.setMenuLocked(false);
                JWPLC_Display.showPopup(JWPLC_UI_POPUP_INFO, "PIN", "Desbloqueado", nullptr, 1500);
                Serial.println("PIN correcto: desbloqueado");
            }
            else
            {
                JWPLC_Display.showPopup(JWPLC_UI_POPUP_WARN, "PIN", "PIN incorrecto", nullptr, 2000);
                Serial.println("PIN incorrecto");
            }
            cfgPin[0] = '\0'; // no dejar el PIN escrito
            break;
        case MENU_RED_DHCP:
            Serial.println(cfgDhcp ? "DHCP: SI" : "DHCP: NO");
            break;
        case MENU_RED_IP:
            Serial.printf("IP: %u.%u.%u.%u\r\n", cfgIp[0], cfgIp[1], cfgIp[2], cfgIp[3]);
            break;
        case MENU_RED_FORMATO:
            Serial.printf("Formato: %ld\r\n", (long)cfgFormato);
            break;
        case MENU_RED_APLICAR:
            applyConfig();
            break;
        case MENU_RED_PROGRAMAS:
            openPrograms();
            break;
        default:
            break;
        }
    }
}
