/*
  Red10_Maestro - maestro de la red de 10 JWPLC Basic v3 (JW Control, 02/01/2027). Va en la placa 0001.
  Busca a los 9 esclavos por el RS-485 y corre solo todos los casos de red10_comun.h: Modbus RTU a 500 kbps contra JW-Bus a
  500 kbps, 2, 4 y 5 Mbps. Carga: 16 módulos (4 DI + 4 DO + 4 AI + 4 AO) repartidos entre los esclavos, cada dato verificado.
  Mismas condiciones que JWBusTest_Master: RTU perfil FAST en loop(); JW-Bus v1 encadenado, en tarea propia, cada 5 ms.
  Monitor serie a 115200. «S» empieza con las placas que respondan; «R» repite todo.
  No mueve salidas ni usa la red. Entre caso y caso hay un reinicio provocado por este programa.
*/
#define JWB_TRAMA 1
#define JWBUS_MODE 1 // CHAIN
#define TEST_PROTOCOL 1
#define TEST_PROFILE 1
#define JWB_NUM_SLOTS 16
#define JWB_QUIET 1
#define JWB_CRC_TABLA 1 // se usan solo en los casos «rápido»
#define JWB_RX_UMBRAL 8
#define NUM_DEVICES numEquipos
#include <stdint.h>
static uint8_t numEquipos = 9;
#include "jwbus_test_common.h"
#include <JWPLC_RS485.h>
#include <JWPLC_ModbusRTU.h>
#include <jwplc_usb_guard.h>
#include "jwbus_master_isr.h"
#include "red10_comun.h"

static constexpr uint32_t DURACION_S = 60, PERIODO_MS = 5;
static constexpr uint32_t PLAZO_US = 3000;

struct Resultado
{
    uint8_t hecho;
    uint16_t participan, conConteo;
    uint32_t ciclos, ok, prom, p95, p99, min, max, sinRespuesta, malos, rescates, crc, saltados, cubiertos, caidas, regresos;
    red10::Conteo esclavo[red10::ESCLAVOS];
};
struct Estado
{
    uint32_t magia;
    uint8_t lanzar, caso, corriendo;
    uint16_t presentes;
    unsigned id;
    Resultado r[red10::NUM_CASOS];
    uint16_t crc;
};
RTC_NOINIT_ATTR static Estado rtc;
static constexpr uint32_t MAGIA = 0x5231304D;
static void guardar() { rtc.magia = MAGIA; rtc.crc = red10::crc16(&rtc, offsetof(Estado, crc)); }
static bool valido() { return rtc.magia == MAGIA && rtc.crc == red10::crc16(&rtc, offsetof(Estado, crc)); }

// ---------------------------------------------------------------- estadísticas
static constexpr uint32_t HIST_US = 10, HIST_N = 5000; // 0..50 ms
static uint32_t hist[HIST_N];
static uint32_t nCiclos = 0, nOk = 0, maxUs = 0, minUs = UINT32_MAX, sinRespuesta = 0, malos = 0, rescates = 0, saltados = 0;
static uint64_t sumaUs = 0;
static uint32_t percentil(float p)
{
    const uint32_t meta = (uint32_t)(nCiclos * p);
    uint32_t a = 0;
    for (uint32_t b = 0; b < HIST_N; b++)
    {
        a += hist[b];
        if (a > meta) return (b + 1) * HIST_US;
    }
    return HIST_N * HIST_US;
}

static uint32_t seq = 0;
static uint8_t outBuf[NUM_SLOTS][SLOT_MEM];
static bool verificar(uint8_t s, const uint8_t *in, uint8_t len)
{
    const SlotDef d = slotDef(s);
    for (uint8_t j = 0; j < len; j++)
        if (in[j] != (d.outLen ? outBuf[s][j] : initialPattern(s, j))) return false;
    return true;
}

// ---------------------------------------------------------------- Modbus RTU (igual que JWBusTest_Master)
static bool rtuEsperar()
{
    while (!JWPLC_ModbusRTU.masterDone()) JWPLC_ModbusRTU.task();
    const bool ok = JWPLC_ModbusRTU.masterSucceeded();
    JWPLC_ModbusRTU.clearMasterResult();
    if (!ok) sinRespuesta++;
    return ok;
}
static bool cicloRtu()
{
    bool todo = true;
    const uint32_t plazo = (PLAZO_US + 999) / 1000;
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
    {
        const SlotDef d = slotDef(s);
        const uint8_t id = d.device + 1;
        uint16_t regs[SLOT_REGS];
        if (d.outLen)
        {
            bool ok;
            if (d.kind == K_AO)
            {
                const uint8_t n = d.outLen / 2;
                for (uint8_t ch = 0; ch < n; ch++) regs[ch] = (uint16_t)((outBuf[s][2 * ch] << 8) | outBuf[s][2 * ch + 1]);
                ok = JWPLC_ModbusRTU.requestWriteMultipleRegisters(id, s * SLOT_REGS, n, regs, plazo);
            }
            else ok = JWPLC_ModbusRTU.requestWriteMultipleCoils(id, s * 8, 8, outBuf[s], plazo);
            todo &= ok && rtuEsperar();
        }
        if (d.inLen)
        {
            uint8_t in[SLOT_MEM];
            bool ok;
            if (d.kind == K_AI)
            {
                const uint8_t n = d.inLen / 2;
                ok = JWPLC_ModbusRTU.requestReadInputRegisters(id, s * SLOT_REGS, n, regs, plazo) && rtuEsperar();
                for (uint8_t ch = 0; ch < n; ch++)
                {
                    in[2 * ch] = (uint8_t)(regs[ch] >> 8);
                    in[2 * ch + 1] = (uint8_t)(regs[ch] & 0xFF);
                }
            }
            else ok = JWPLC_ModbusRTU.requestReadDiscreteInputs(id, s * 8, 8, in, plazo) && rtuEsperar();
            if (ok && !verificar(s, in, d.inLen)) { malos++; ok = false; }
            todo &= ok;
        }
    }
    return todo;
}

// ---------------------------------------------------------------- JW-Bus v1 encadenado (igual que JWBusTest_Master)
static JwbParserT parser;
static uint8_t rxBuf[64];
static uint32_t rxTs[sizeof(rxBuf)];
static size_t rxPos = 0, rxLen = 0;
static bool gotIn[NUM_SLOTS], okIn[NUM_SLOTS];

static void enviarTrama(uint8_t tipo, uint8_t addr, const uint8_t *p, uint8_t len)
{
    uint8_t f[6 + JWB_MAX_PAYLOAD];
    size_t n;
    if (tipo == JWB_OUT) n = jwb1Build(f, JWB1_OUT, p, len);
    else
    {
        const uint8_t c[2] = {addr, (uint8_t)seq};
        n = jwb1Build(f, JWB1_POLL, c, 2);
    }
    jwmisr::write(f, n);
}
// Módulo ausente (02/01): en la corrida 1 faltó una placa y el ciclo pasó de 2,6 a 72 ms, porque los demás esperan oír la IN
// del ausente para seguir la cadena. Ahora el maestro manda esa IN en su lugar («cubrir»), así la cadena sigue. Tras 3 ciclos
// sin respuesta el módulo queda «ausente»: el maestro solo le deja un hueco corto en su turno, por si volvió, y lo cubre.
static uint8_t fallasSeg[NUM_SLOTS];
static bool ausente[NUM_SLOTS], cubierto[NUM_SLOTS];
static uint32_t cubiertos = 0, caidas = 0, regresos = 0;
static constexpr uint8_t FALLAS_AUSENTE = 3;

static bool esperarSlot(uint8_t want, uint32_t plazoUs, bool reinicia, bool dormir = true)
{
    uint32_t t0 = micros();
    while (!gotIn[want])
    {
        if (rxPos >= rxLen)
        {
            const bool vencio = (uint32_t)(micros() - t0) >= plazoUs; // antes de leer: lo ya recibido se procesa
            rxLen = jwmisr::read(rxBuf, rxTs, sizeof(rxBuf));
            rxPos = 0;
            if (!rxLen)
            {
                if (vencio) break;
                if (dormir) jwmisr::waitData(parser.faltan());
                continue;
            }
        }
        while (rxPos < rxLen && !gotIn[want])
        {
            const bool lista = parser.feed(rxBuf[rxPos], rxTs[rxPos], jwmisr::gapResetCycles);
            rxPos++;
            if (!lista || parser.type != JWB_IN || parser.addr < 1 || parser.addr > NUM_SLOTS) continue;
            const uint8_t s = parser.addr - 1;
            if (gotIn[s] || cubierto[s]) continue; // repetida o eco de la que mandó el maestro
            const SlotDef d = slotDef(s);
            bool ok = true;
            if (parser.len != d.inLen) ok = false;
            else if (d.outLen && !parser.status) { malos++; ok = false; }
            else if (!verificar(s, parser.payload, d.inLen)) { malos++; ok = false; }
            gotIn[s] = true;
            okIn[s] = ok;
            if (reinicia && s != want) t0 = micros();
        }
    }
    return gotIn[want];
}
static void cubrir(uint8_t s)
{
    uint8_t c[1 + SLOT_MEM] = {(uint8_t)(s + 1)}, f[4 + SLOT_MEM];
    cubierto[s] = true;
    cubiertos++;
    jwmisr::write(f, jwb1Build(f, JWB1_IN, c, 1 + slotDef(s).inLen));
}
static bool cicloJwb()
{
    uint8_t p[JWB_MAX_PAYLOAD], len = 0;
    p[len++] = (uint8_t)seq;
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
    {
        const SlotDef d = slotDef(s);
        memcpy(&p[len], outBuf[s], d.outLen);
        len += d.outLen;
    }
    jwmisr::drop();
    rxPos = rxLen = 0;
    parser.reset();
    enviarTrama(JWB_OUT, 0, p, len);
    memset(gotIn, 0, sizeof(gotIn));
    memset(okIn, 0, sizeof(okIn));
    memset(cubierto, 0, sizeof(cubierto));
    bool todo = true;
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
    {
        if (ausente[s])
        {
            // ¿Volvió? Un módulo presente empieza a contestar en ~10 us; el hueco cubre una IN corta a cualquier velocidad.
            if (!esperarSlot(s, 40 + 10 * BYTE_US, true, false) && !(parser.n && esperarSlot(s, PLAZO_US, true)))
            {
                cubrir(s);
                continue; // ausente conocido: no cuenta como ciclo malo
            }
            ausente[s] = false;
            fallasSeg[s] = 0;
            regresos++;
        }
        else if (esperarSlot(s, PLAZO_US, true)) fallasSeg[s] = 0;
        else
        {
            rescates++;
            enviarTrama(JWB_POLL, s + 1, nullptr, 0);
            if (esperarSlot(s, PLAZO_US, false)) fallasSeg[s] = 0;
            else
            {
                sinRespuesta++;
                if (++fallasSeg[s] >= FALLAS_AUSENTE) { ausente[s] = true; caidas++; }
                cubrir(s);
            }
        }
        todo &= gotIn[s] && okIn[s];
    }
    return todo;
}

static void medirCiclo(bool (*ciclo)())
{
    seq++;
    for (uint8_t s = 0; s < NUM_SLOTS; s++)
        for (uint8_t j = 0; j < SLOT_MEM; j++) outBuf[s][j] = outputPattern(seq, s, j);
    const uint32_t t0 = micros();
    const bool ok = ciclo();
    const uint32_t dt = micros() - t0;
    nCiclos++;
    if (ok) nOk++;
    sumaUs += dt;
    if (dt > maxUs) maxUs = dt;
    if (dt < minUs) minUs = dt;
    hist[dt / HIST_US < HIST_N ? dt / HIST_US : HIST_N - 1]++;
}

static volatile bool correr = false, parar = false, parado = false, abierto = false, abrioBien = false;
static bool seguido = false;
static void tareaBus(void *)
{
    abrioBien = jwmisr::begin(TEST_BAUD); // la interrupción queda en el núcleo de esta tarea
    jwmisr::waiter = xTaskGetCurrentTaskHandle();
    abierto = true;
    while (!correr) vTaskDelay(1);
    TickType_t ultimo = xTaskGetTickCount();
    while (!parar)
    {
        medirCiclo(cicloJwb);
        if (seguido) continue;
        if (xTaskDelayUntil(&ultimo, pdMS_TO_TICKS(PERIODO_MS)) == pdFALSE)
        {
            saltados++;
            ultimo = xTaskGetTickCount();
        }
    }
    parado = true;
    vTaskDelete(nullptr);
}

// ---------------------------------------------------------------- órdenes
struct Puerto
{
    void enviar(const char *s, size_t n) { JWPLC_RS485.write((const uint8_t *)s, n); }
};
static Puerto puerto;
static red10::MaestroOrdenes<Puerto> ordenes(puerto);
static bool enCaso = false;
static uint32_t inicioMs = 0, esperaMs = 0;

static const char *nombre(uint8_t proto) { return proto == red10::RTU ? "Modbus RTU" : "JW-Bus    "; }

static const char *modo(const red10::Caso &c)
{
    return c.proto == red10::RTU ? "seguido" : c.rapido ? (c.seguido ? "rapido seguido" : "rapido 5 ms") : (c.seguido ? "seguido" : "5 ms");
}

static void tabla()
{
    Serial.println();
    Serial.println("==== RESULTADOS: 16 modulos (4 DI + 4 DO + 4 AI + 4 AO), 60 s por caso ====");
    Serial.println("caso protocolo   kbps esclavos modo            ciclos  malos act_por_seg | prom_ms p99_ms max_ms | sin_resp rescates dato_malo crc saltados ausentes regresos cubiertos");
    for (uint8_t i = 0; i < red10::NUM_CASOS; i++)
    {
        const Resultado &r = rtc.r[i];
        const red10::Caso &c = red10::CASOS[i];
        if (!r.hecho) { Serial.printf("%4u %s %5lu  (sin medir)\n", i + 1, nombre(c.proto), (unsigned long)c.baud / 1000); continue; }
        Serial.printf("%4u %s %5lu %8u %-14s %7lu %6lu %11lu | %7.3f %6.2f %6.2f | %8lu %8lu %9lu %3lu %8lu %8lu %8lu %9lu%s\n", i + 1, nombre(c.proto),
                      (unsigned long)c.baud / 1000, red10::contar(r.participan), modo(c), (unsigned long)r.ciclos,
                      (unsigned long)(r.ciclos - r.ok), (unsigned long)((uint64_t)r.ciclos * NUM_SLOTS / DURACION_S), r.prom / 1000.0, r.p99 / 1000.0, r.max / 1000.0,
                      (unsigned long)r.sinRespuesta, (unsigned long)r.rescates, (unsigned long)r.malos,
                      (unsigned long)r.crc, (unsigned long)r.saltados, (unsigned long)r.caidas,
                      (unsigned long)r.regresos, (unsigned long)r.cubiertos, c.fantasma ? "  <- falta 1 placa a proposito" : "");
    }
    for (uint8_t i = 0; i < red10::NUM_CASOS; i++)
    {
        const Resultado &r = rtc.r[i];
        if (!r.hecho || red10::CASOS[i].proto != red10::JWB) continue;
        Serial.printf("caso %u, errores CRC vistos por cada esclavo:", i + 1);
        for (uint8_t k = 0; k < red10::ESCLAVOS; k++)
        {
            if (!(r.participan & (1u << k))) continue;
            if (r.conConteo & (1u << k))
                Serial.printf(" %04u=%lu%s", red10::SERIE[k], (unsigned long)r.esclavo[k].crc, r.esclavo[k].desborde ? "(desborde)" : "");
            else Serial.printf(" %04u=?", red10::SERIE[k]);
        }
        Serial.println();
    }
    Serial.println("==== FIN DE RESULTADOS: copiar desde RESULTADOS hasta aqui. «R» + Enviar repite todo ====");
}

// Un paso por vuelta de loop(), como JWBusTest_Master: un ciclo Modbus RTU, o nada si el JW-Bus va en su tarea. loop() no se
// puede quedar aquí los 60 s: el vigilante de loop() (5 s de fábrica) reiniciaría la placa.
static uint16_t participan = 0;
static bool bien = false;
static uint32_t t0Ms = 0;
static uint8_t fase = 0; // 0 abrir, 1 esperar a que arranquen los esclavos, 2 medir

static void abrirCaso()
{
    const red10::Caso &c = red10::CASOS[rtc.caso];
    participan = red10::elegir(rtc.presentes, c.equipos);
    numEquipos = red10::contar(participan) + (c.fantasma ? 1 : 0);
    fijarBaud(c.baud);
    jwbRapido = c.rapido;
    seguido = c.seguido;
    if (c.proto == red10::RTU)
    {
        JWPLC_ModbusRTU.motor(ASYNC);
        JWPLC_ModbusRTU.setFrameGapUs(100);
        JWPLC_ModbusRTU.setQueuedTxEnabled(true);
        JWPLC_ModbusRTU.setBulkRxEnabled(true);
        bien = JWPLC_ModbusRTU.begin(247, c.baud, TEST_SERIAL_CONFIG);
        if (bien) JWPLC_RS485.serial().setRxFIFOFull(9); // FIFO maestro 9 (Alpha14)
    }
    else
    {
        xTaskCreatePinnedToCore(tareaBus, "jwbus", 6144, nullptr, 4, nullptr, ARDUINO_RUNNING_CORE);
        while (!abierto) delay(1);
        bien = abrioBien;
    }
}

static void terminarCaso();
static void pasoCaso()
{
    const red10::Caso &c = red10::CASOS[rtc.caso];
    if (fase == 0) { abrirCaso(); fase = 1; return; }
    if (fase == 2)
    {
        if (bien && c.proto == red10::RTU) medirCiclo(cicloRtu);
        else delay(1);
        if (!bien || millis() - t0Ms >= DURACION_S * 1000UL) terminarCaso();
        return;
    }
    if (millis() - inicioMs < red10::ESPERA_ARRANQUE_MS) { delay(5); return; }
    Serial.printf("CASO %u de %u | %s a %lu kbps con %u esclavos, %s | midiendo %lu s...\n", rtc.caso + 1, red10::NUM_CASOS,
                  nombre(c.proto), (unsigned long)c.baud / 1000, numEquipos, modo(c), (unsigned long)DURACION_S);
    t0Ms = millis();
    correr = true;
    fase = 2;
}

static void terminarCaso()
{
    const red10::Caso &c = red10::CASOS[rtc.caso];
    if (bien && c.proto == red10::JWB)
    {
        parar = true;
        while (!parado) delay(1);
    }
    if (!bien) Serial.println("No se pudo abrir el puerto RS-485");
    Resultado &r = rtc.r[rtc.caso];
    memset(&r, 0, sizeof(r));
    r.hecho = 1;
    r.participan = participan;
    r.ciclos = nCiclos;
    r.ok = nOk;
    r.prom = nCiclos ? (uint32_t)(sumaUs / nCiclos) : 0;
    r.p95 = percentil(0.95f);
    r.p99 = percentil(0.99f);
    r.min = nCiclos ? minUs : 0;
    r.max = maxUs;
    r.sinRespuesta = sinRespuesta;
    r.malos = malos;
    r.rescates = rescates;
    r.crc = parser.crcErrors;
    r.saltados = saltados;
    r.cubiertos = cubiertos;
    r.caidas = caidas;
    r.regresos = regresos;
    Serial.printf("FINAL | caso=%u | %s | baud=%lu | dev=%u | cycles=%lu ok=%lu | avg=%luus p95=%luus p99=%luus min=%luus max=%luus |"
                  " timeouts=%lu verify=%lu recov=%lu crc=%lu saltados=%lu txTimeout=%lu ovf=%lu ausentes=%lu regresos=%lu cubiertos=%lu\n",
                  rtc.caso + 1, nombre(c.proto), (unsigned long)c.baud, numEquipos, (unsigned long)r.ciclos, (unsigned long)r.ok,
                  (unsigned long)r.prom, (unsigned long)r.p95, (unsigned long)r.p99, (unsigned long)r.min, (unsigned long)r.max,
                  (unsigned long)r.sinRespuesta, (unsigned long)r.malos, (unsigned long)r.rescates, (unsigned long)r.crc,
                  (unsigned long)r.saltados, (unsigned long)jwmisr::txTimeouts, (unsigned long)jwmisr::rxOverflows,
                  (unsigned long)caidas, (unsigned long)regresos, (unsigned long)cubiertos);
    rtc.caso++;
    guardar();
    Serial.println("Reinicio provocado para pasar al siguiente caso");
    Serial.flush();
    delay(50);
    esp_restart();
}

void setup()
{
    Serial.begin(115200);
    if (jwplcUsbProtected()) jwplcUsbUnlock(86400000UL);
    inicioMs = millis();
    if (!valido())
    {
        memset(&rtc, 0, sizeof(rtc));
        guardar();
    }
    if (rtc.lanzar)
    {
        rtc.lanzar = 0; // si algo reinicia al maestro a mitad del caso, ese caso se repite
        guardar();
        enCaso = true;
        return;
    }
    JWPLC_RS485.begin(red10::BAUD_ORDENES, SERIAL_8N1);
    esperaMs = millis();
}

static void empezar(uint16_t presentes)
{
    memset(rtc.r, 0, sizeof(rtc.r));
    rtc.caso = 0;
    rtc.corriendo = 1;
    rtc.presentes = presentes;
    guardar();
    esperaMs = millis();
    Serial.printf("\nEMPIEZA LA PRUEBA con %u esclavos: unos %u minutos. No hay que tocar nada.\n", red10::contar(presentes),
                  (unsigned)(red10::NUM_CASOS * (DURACION_S + 12) / 60 + 1));
}

static void listar(uint16_t presentes)
{
    Serial.print("MAESTRO 0001 | responden:");
    for (uint8_t k = 0; k < red10::ESCLAVOS; k++)
        if (presentes & (1u << k)) Serial.printf(" %04u", red10::SERIE[k]);
    if (!presentes) Serial.print(" ninguno");
    if (presentes != (1u << red10::ESCLAVOS) - 1)
    {
        Serial.print(" | FALTAN:");
        for (uint8_t k = 0; k < red10::ESCLAVOS; k++)
            if (!(presentes & (1u << k))) Serial.printf(" %04u", red10::SERIE[k]);
    }
    Serial.println();
}

void loop()
{
    if (enCaso) { pasoCaso(); return; } // termina en un reinicio

    uint8_t b[64];
    const size_t n = JWPLC_RS485.readAvailable(b, sizeof(b));
    for (size_t i = 0; i < n; i++) ordenes.recibir((char)b[i]);
    if (ordenes.paso(millis()))
    {
        rtc.lanzar = 1;
        guardar();
        Serial.flush();
        esp_restart();
    }
    if (ordenes.ordenando) return;

    bool pideS = false;
    while (Serial.available())
    {
        const char c = (char)Serial.read();
        if (c == 'R' || c == 'r') { rtc.corriendo = 0; rtc.caso = 0; memset(rtc.r, 0, sizeof(rtc.r)); guardar(); Serial.println("Se repite todo"); }
        if (c == 'S' || c == 's') pideS = true;
    }

    // Lo que contó cada esclavo en el caso anterior.
    if (rtc.corriendo && rtc.caso > 0)
    {
        Resultado &r = rtc.r[rtc.caso - 1];
        for (uint8_t k = 0; k < red10::ESCLAVOS; k++)
            if (!(r.conConteo & (1u << k)) && ordenes.resp[k].serie && ordenes.resp[k].caso == rtc.id)
            {
                r.esclavo[k] = ordenes.resp[k].c;
                r.conConteo |= 1u << k;
                guardar();
            }
    }

    static uint32_t tAviso = 0, rondaVista = 0;
    static uint8_t completas = 0;
    const uint16_t todos = (1u << red10::ESCLAVOS) - 1;
    const uint32_t ahora = millis();

    if (rtc.corriendo && rtc.caso >= red10::NUM_CASOS)
    {
        if ((ahora - esperaMs > 15000 && tAviso == 0) || (tAviso && ahora - tAviso > 30000)) { tAviso = ahora; tabla(); }
        return;
    }
    if (ahora - tAviso > 3000) { tAviso = ahora; listar(ordenes.presentes); if (!rtc.corriendo) Serial.println("  (empieza solo cuando respondan los 9; «S» + Enviar empieza con los que respondan)"); }

    if (!rtc.corriendo)
    {
        if (ordenes.rondas != rondaVista)
        {
            rondaVista = ordenes.rondas;
            completas = ordenes.presentes == todos ? completas + 1 : 0;
        }
        if (completas >= 5) empezar(todos);
        else if (pideS && ordenes.presentes) empezar(ordenes.presentes);
        return;
    }
    // Siguiente caso: cuando volvieron todos, o a los 80 s con los que estén. Más que lo que un esclavo pasa en un caso (68 s):
    // si el maestro se reinicia a mitad del caso, los esclavos siguen en él (pasó el 02/01 a las 11:48, con 30 s).
    const bool volvieron = ordenes.rondas >= 2 && (rtc.presentes & ~ordenes.presentes) == 0;
    const bool contados = rtc.caso == 0 || (rtc.r[rtc.caso - 1].participan & ~rtc.r[rtc.caso - 1].conConteo) == 0;
    if ((volvieron && contados) || ahora - esperaMs > (DURACION_S + 20) * 1000UL)
    {
        if (!volvieron)
        {
            Serial.print("AVISO: antes de este caso no volvieron todos. ");
            listar(ordenes.presentes);
        }
        const red10::Caso &c = red10::CASOS[rtc.caso];
        rtc.id = rtc.id % 60000 + 1;
        guardar();
        red10::Orden o;
        o.id = rtc.id;
        o.proto = c.proto;
        o.baud = c.baud;
        o.participan = red10::elegir(rtc.presentes, c.equipos) | (c.fantasma ? red10::FANTASMA : 0);
        o.seg = DURACION_S;
        o.faltanMs = 0;
        ordenes.ordenar(o, ahora);
        Serial.printf("Ordenando el caso %u: %s a %lu kbps\n", rtc.caso + 1, nombre(c.proto), (unsigned long)c.baud / 1000);
    }
}
