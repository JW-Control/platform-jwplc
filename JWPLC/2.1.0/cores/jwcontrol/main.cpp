#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_task_wdt.h"
#include "soc/rtc.h"
#include "Arduino.h"
#include "peripherals_init.h"
#include "jwplc_peripherals.h"
#include "jwplc_h3e0b_profile.h"
#include "jwplc_hardware_config.h"
#include "peripherals/include/jwplc_analog.h"
#include "peripherals/include/jwplc_usb_guard.h"
#include <string.h>
#if defined(JWPLC_BASIC_V3) && !defined(JWPLC_RECOVERY_BUILD)
#include "esp_system.h"
#include "esp_attr.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "nvs.h"
#include "rom/ets_sys.h"
#include "esp_freertos_hooks.h"
#include "esp_timer.h"
#define JWPLC_SAFE_MODE 1
#endif

#if (ARDUINO_USB_CDC_ON_BOOT | ARDUINO_USB_MSC_ON_BOOT | ARDUINO_USB_DFU_ON_BOOT) && !ARDUINO_USB_MODE
#include "USB.h"
#if ARDUINO_USB_MSC_ON_BOOT
#include "FirmwareMSC.h"
#endif
#endif

#include "chip-debug-report.h"

#ifndef ARDUINO_LOOP_STACK_SIZE
#ifndef CONFIG_ARDUINO_LOOP_STACK_SIZE
#define ARDUINO_LOOP_STACK_SIZE 8192
#else
#define ARDUINO_LOOP_STACK_SIZE CONFIG_ARDUINO_LOOP_STACK_SIZE
#endif
#endif

TaskHandle_t loopTaskHandle = NULL;
TaskHandle_t loop1TaskHandle = NULL;
TaskHandle_t jwplcSystemTaskHandle = NULL;
SemaphoreHandle_t initSemaphore = NULL;

// ============================================================================
// Alpha14 H3E.0B - profiler ligero del runtime fuera del loop()
// ============================================================================

static bool g_h3e0b_enabled = false;
static JWPLCH3E0BStats g_h3e0b_stats = {};

static uint32_t g_h3e0b_outside_start_us = 0;
static uint32_t g_h3e0b_pending_tcp_post_us = 0;
static uint32_t g_h3e0b_pending_serial_event_us = 0;
static uint32_t g_h3e0b_pending_task_yield_us = 0;

static uint32_t g_h3e0b_sys_active_start_total = 0;
static uint32_t g_h3e0b_sys_io_start_total = 0;
static uint32_t g_h3e0b_sys_rtc_start_total = 0;
static uint32_t g_h3e0b_sys_eth_start_total = 0;
static uint32_t g_h3e0b_sys_datalog_start_total = 0;
static uint32_t g_h3e0b_sys_display_start_total = 0;

extern "C" __attribute__((weak)) bool jwplcH3E0BProfilerEnabled(void)
{
  return false;
}

static inline void h3e0bAdd(
    JWPLCH3E0BStageStats &stats,
    uint32_t elapsed_us)
{
  ++stats.calls;
  stats.total_us += elapsed_us;
  if (elapsed_us > stats.max_us)
  {
    stats.max_us = elapsed_us;
  }
}

static inline void h3e0bSnapshotSystemStarts(void)
{
  g_h3e0b_sys_active_start_total = g_h3e0b_stats.system_active.total_us;
  g_h3e0b_sys_io_start_total = g_h3e0b_stats.system_io.total_us;
  g_h3e0b_sys_rtc_start_total = g_h3e0b_stats.system_rtc.total_us;
  g_h3e0b_sys_eth_start_total = g_h3e0b_stats.system_ethernet.total_us;
  g_h3e0b_sys_datalog_start_total = g_h3e0b_stats.system_datalog.total_us;
  g_h3e0b_sys_display_start_total = g_h3e0b_stats.system_display.total_us;
}

extern "C" void jwplcH3E0BReset(void)
{
  vTaskSuspendAll();

  memset(&g_h3e0b_stats, 0, sizeof(g_h3e0b_stats));

  g_h3e0b_outside_start_us = 0;
  g_h3e0b_pending_tcp_post_us = 0;
  g_h3e0b_pending_serial_event_us = 0;
  g_h3e0b_pending_task_yield_us = 0;

  h3e0bSnapshotSystemStarts();

  (void)xTaskResumeAll();
}

extern "C" void jwplcH3E0BSnapshot(JWPLCH3E0BStats *out)
{
  if (out == nullptr)
  {
    return;
  }

  vTaskSuspendAll();
  *out = g_h3e0b_stats;
  (void)xTaskResumeAll();
}

static void h3e0bFinishOutside(
    uint32_t tcp_pre_us,
    uint32_t outside_end_us)
{
  if (!g_h3e0b_enabled ||
      g_h3e0b_outside_start_us == 0)
  {
    return;
  }

  const uint32_t outside_us =
      (uint32_t)(
          outside_end_us -
          g_h3e0b_outside_start_us);

  h3e0bAdd(
      g_h3e0b_stats.outside_total,
      outside_us);

  const uint32_t direct_sum_us =
      g_h3e0b_pending_tcp_post_us +
      g_h3e0b_pending_serial_event_us +
      g_h3e0b_pending_task_yield_us +
      tcp_pre_us;

  const uint32_t residual_us =
      outside_us > direct_sum_us
          ? outside_us - direct_sum_us
          : 0U;

  if (outside_us > g_h3e0b_stats.worst_outside_us)
  {
    // Congelar el scheduler sólo durante la captura del nuevo récord evita
    // mezclar trabajo del siguiente turno de jwplcSystemTask en este gap.
    vTaskSuspendAll();

    g_h3e0b_stats.worst_outside_us = outside_us;
    g_h3e0b_stats.worst_tcp_pre_us = tcp_pre_us;
    g_h3e0b_stats.worst_tcp_post_us =
        g_h3e0b_pending_tcp_post_us;
    g_h3e0b_stats.worst_serial_event_us =
        g_h3e0b_pending_serial_event_us;
    g_h3e0b_stats.worst_task_yield_us =
        g_h3e0b_pending_task_yield_us;
    g_h3e0b_stats.worst_direct_sum_us =
        direct_sum_us;
    g_h3e0b_stats.worst_residual_us =
        residual_us;

    g_h3e0b_stats.worst_system_active_delta_us =
        g_h3e0b_stats.system_active.total_us -
        g_h3e0b_sys_active_start_total;
    g_h3e0b_stats.worst_system_io_delta_us =
        g_h3e0b_stats.system_io.total_us -
        g_h3e0b_sys_io_start_total;
    g_h3e0b_stats.worst_system_rtc_delta_us =
        g_h3e0b_stats.system_rtc.total_us -
        g_h3e0b_sys_rtc_start_total;
    g_h3e0b_stats.worst_system_ethernet_delta_us =
        g_h3e0b_stats.system_ethernet.total_us -
        g_h3e0b_sys_eth_start_total;
    g_h3e0b_stats.worst_system_datalog_delta_us =
        g_h3e0b_stats.system_datalog.total_us -
        g_h3e0b_sys_datalog_start_total;
    g_h3e0b_stats.worst_system_display_delta_us =
        g_h3e0b_stats.system_display.total_us -
        g_h3e0b_sys_display_start_total;

    (void)xTaskResumeAll();
  }
}

#if CONFIG_AUTOSTART_ARDUINO
#if CONFIG_FREERTOS_UNICORE
void yieldIfNecessary(void)
{
  static uint64_t lastYield = 0;
  uint64_t now = millis();
  if ((now - lastYield) > 2000)
  {
    lastYield = now;
    vTaskDelay(5); // delay 1 RTOS tick
  }
}
#endif

bool loopTaskWDTEnabled;

__attribute__((weak)) size_t getArduinoLoopTaskStackSize(void)
{
  return ARDUINO_LOOP_STACK_SIZE;
}

__attribute__((weak)) size_t getArduinoLoop1TaskStackSize(void)
{
  return ARDUINO_LOOP_STACK_SIZE;
}

__attribute__((weak)) size_t getArduinoJWPLCSystemTaskStackSize(void)
{
  return ARDUINO_LOOP_STACK_SIZE;
}

// El runtime integrado (I/O, RTC, Ethernet y Display) debe conservar una
// ventana de servicio aunque el sketch tenga un loop() intensivo que nunca
// invoque delay()/yield(). Se deja como hook débil para diagnóstico avanzado,
// pero la prioridad normal del sistema JWPLC queda por encima del loop de
// usuario (prioridad 1).
__attribute__((weak)) UBaseType_t getJWPLCSystemTaskPriority(void)
{
  return 2;
}

__attribute__((weak)) bool shouldPrintChipDebugReport(void)
{
  return false;
}

// this function can be changed by the sketch using the macro SET_TIME_BEFORE_STARTING_SKETCH_MS(time_ms)
__attribute__((weak)) uint64_t getArduinoSetupWaitTime_ms(void)
{
  return 0;
}

__attribute__((weak)) uint32_t getJWPLCIoScanPeriod_ms(void)
{
  return 20;
}

__attribute__((weak)) uint32_t getJWPLCRTCPeriod_ms(void)
{
  return 1000;
}

__attribute__((weak)) uint32_t getJWPLCEthernetPeriod_ms(void)
{
  return 1000;
}

extern "C" __attribute__((weak)) uint32_t jwplcDisplayDesiredPeriod_ms(void)
{
  return 50; // valor por defecto si no hay librería que lo sobrescriba
}

uint32_t getJWPLCDisplayPeriod_ms(void)
{
  uint32_t ms = jwplcDisplayDesiredPeriod_ms();
  return (ms == 0) ? 1 : ms;
}

__attribute__((weak)) uint32_t getJWPLCSystemTaskSleep_ms(void)
{
  return 5;
}

// Servicio registrado por JWPLC_ModbusRTU: se atiende en cada vuelta y durante los delay() de setup() y loop(). El servidor
// Modbus TCP no lo necesita: tiene su tarea, y copia sus tablas solo en el borde de cada vuelta.
static void (*g_loopService)(void) = NULL;
static bool g_loopServiceBusy = false; // un delay() dentro del servicio es un delay() normal; solo la usa loopTask

extern "C" void jwplcModbusTCPLoopServiceCallback(void) __attribute__((weak));
extern "C" void jwplcModbusTCPLoopServiceCallback(void)
{
}


// loop1 por defecto: segura si el usuario no la redefine
void loop1(void) __attribute__((weak));
void loop1(void)
{
  vTaskDelay(1);
}

// Ciclo minimo de loop(), en ms; 0 = sin espera (de fabrica).
static volatile uint16_t g_minCycleMs = 0;

// Ciclo fijo exacto (solo v3 y solo con setMinimum() activo). La espera por ticks es de 1 ms y, al despertar, loopTask aún
// esperaba a jwplcSystemTask, que tiene más prioridad: el inicio de la vuelta se corría unos 2,5 ms.
// Un esp_timer la despierta en su hora y le da una prioridad más que la del sistema. Esa prioridad dura como máximo medio
// ciclo: el resto queda siempre para el sistema y la pantalla. Si la vuelta no llega a tiempo, la siguiente corre normal.
#if defined(JWPLC_BASIC_V3) && !defined(JWPLC_RECOVERY_BUILD)
#define JWPLC_EXACT_CYCLE 1
#else
#define JWPLC_EXACT_CYCLE 0
#endif

#if JWPLC_EXACT_CYCLE
static esp_timer_handle_t g_cycleTimer = NULL;
static SemaphoreHandle_t g_cycleGo = NULL;
static volatile bool g_cycleHalf = false;    // el próximo aviso es el de medio ciclo
static volatile bool g_cycleWaiting = false; // loopTask terminó y espera su hora
static volatile uint32_t g_cycleDeadlineUs = 0;
static UBaseType_t g_cycleBasePrio = 1;
static bool g_cycleOn = false;

static void cycleTimerCallback(void *)
{
  if (g_cycleHalf)
  {
    g_cycleHalf = false;
    vTaskPrioritySet(loopTaskHandle, g_cycleBasePrio);
    const int32_t left = (int32_t)(g_cycleDeadlineUs - micros());
    esp_timer_start_once(g_cycleTimer, left > 1 ? left : 1);
    return;
  }
  if (g_cycleWaiting)
  {
    vTaskPrioritySet(loopTaskHandle, getJWPLCSystemTaskPriority() + 1);
    xSemaphoreGive(g_cycleGo);
  }
}

// Al empezar una vuelta: programa el aviso de medio ciclo, que a su vez programa el del final. false = sin temporizador.
static bool cycleArm(uint32_t startUs, uint32_t periodUs)
{
  if (g_cycleTimer == NULL)
  {
    if (g_cycleGo == NULL)
    {
      g_cycleGo = xSemaphoreCreateBinary();
    }
    esp_timer_create_args_t args = {};
    args.callback = cycleTimerCallback;
    args.name = "jwplcCycle";
    if (g_cycleGo == NULL || esp_timer_create(&args, &g_cycleTimer) != ESP_OK)
    {
      g_cycleTimer = NULL;
      return false;
    }
  }
  if (!g_cycleOn)
  {
    g_cycleBasePrio = uxTaskPriorityGet(NULL);
    g_cycleOn = true;
  }
  esp_timer_stop(g_cycleTimer);
  g_cycleDeadlineUs = startUs + periodUs;
  g_cycleHalf = true;
  const int32_t half = (int32_t)(startUs + periodUs / 2 - micros());
  return esp_timer_start_once(g_cycleTimer, half > 1 ? half : 1) == ESP_OK;
}

static void cycleOff(void)
{
  if (g_cycleOn)
  {
    g_cycleOn = false;
    esp_timer_stop(g_cycleTimer);
    vTaskPrioritySet(NULL, g_cycleBasePrio);
  }
}
#endif

static void runLoopService(void)
{
  // Una vez por ms: con vueltas de microsegundos, atenderlo en todas solo alargaria loop().
  static TickType_t lastTick = 0;
  const TickType_t tick = xTaskGetTickCount();
  if (g_loopService != NULL && !g_loopServiceBusy && tick != lastTick)
  {
    lastTick = tick;
    g_loopServiceBusy = true;
    g_loopService();
    g_loopServiceBusy = false;
  }
}

#if JWPLC_SAFE_MODE
// ============================================================================
// Modo seguro y vigilante de loop() (v3, aprobado por el propietario 30/12/2026)
// ============================================================================
// Como el tiempo de ciclo máximo de un PLC: si loop() o loop1() quedan girando sin volver ni ceder (ni delay(),
// ni yield(), ni esperar algo) más de getJWPLCLoopWatchdog_ms(), el equipo se reinicia. El tiempo se elige en
// Herramientas > «Vigilante de loop()» (0,5 / 1 / 5 / 10 s; 5 s de fábrica) y vale para los dos lazos. Si se cae
// 3 veces seguidas (pánico, watchdog del sistema o este vigilante, sin 60 s sanos entre una y otra; los cortes
// de energía y ESP.restart() no cuentan), el siguiente arranque va a la recuperación, que deja el USB y la red
// listos para subir otro programa y muestra el motivo (NVS «jwrec»: motivo = 1, causa = JWPLC_CAUSA_*, limite = ms).
// setup() no se vigila: un while (!Serial); sin PC conectada es habitual y no debe mandar el equipo a recuperación.
#ifndef JWPLC_LOOP_WDT_MS
#define JWPLC_LOOP_WDT_MS 5000
#endif
#define JWPLC_CAUSA_LOOP 1    // loop() trabado (este vigilante)
#define JWPLC_CAUSA_LOOP1 2   // loop1() trabado (este vigilante)
#define JWPLC_CAUSA_PANICO 3  // error del programa (puntero nulo, división por cero, pila llena...)
#define JWPLC_CAUSA_WDT 4     // watchdog del sistema (interrupciones o tareas sin ceder)
#define JWPLC_SAFE_MAGIC 0x4A57534DUL // «JWSM»
#define JWPLC_SAFE_FALLAS 3
#define JWPLC_SAFE_ESTABLE_MS 60000UL // 60 s sin caerse = las caídas anteriores ya no cuentan

static RTC_NOINIT_ATTR uint32_t g_safeMagic;
static RTC_NOINIT_ATTR uint32_t g_safeCaidas;
static RTC_NOINIT_ATTR uint32_t g_safeVigilante; // JWPLC_SAFE_MAGIC + causa si el último reinicio lo pidió el vigilante
static volatile uint32_t g_loopVueltas = 0;
static volatile uint32_t g_loop1Vueltas = 0;
static volatile uint32_t g_idleVueltas[2] = {0, 0}; // cuántas veces corrió la tarea IDLE de cada núcleo

// La tarea IDLE (prioridad 0) solo corre si nadie más quiere el núcleo: si corrió, el lazo de ese núcleo cedió
// (delay(1), vTaskDelay(1) dentro de una librería, esperar una cola...). Un bucle que gira sin ceder no la deja
// correr nunca. Es la misma señal que usa el watchdog de tareas de ESP-IDF.
static bool idleNucleo0(void)
{
  ++g_idleVueltas[0];
  return true;
}
static bool idleNucleo1(void)
{
  ++g_idleVueltas[1];
  return true;
}

// 0 = sin vigilante. Un sketch puede redefinirla (como getJWPLCIoScanPeriod_ms).
__attribute__((weak)) uint32_t getJWPLCLoopWatchdog_ms(void)
{
  return JWPLC_LOOP_WDT_MS;
}

extern "C" uint8_t jwplcSafeModeFalls(void)
{
  return g_safeMagic == JWPLC_SAFE_MAGIC ? (uint8_t)g_safeCaidas : 0;
}

static void safeModeAlArrancar(void)
{
  const esp_reset_reason_t r = esp_reset_reason();
  if (g_safeMagic != JWPLC_SAFE_MAGIC || r == ESP_RST_POWERON || r == ESP_RST_EXT)
  {
    g_safeMagic = JWPLC_SAFE_MAGIC;
    g_safeCaidas = 0;
  }
  const uint32_t pedido = g_safeVigilante;
  const bool vigilante = r == ESP_RST_SW && (pedido == JWPLC_SAFE_MAGIC + JWPLC_CAUSA_LOOP ||
                                             pedido == JWPLC_SAFE_MAGIC + JWPLC_CAUSA_LOOP1);
  g_safeVigilante = 0;
  uint8_t causa = 0;
  if (vigilante)
    causa = (uint8_t)(pedido - JWPLC_SAFE_MAGIC);
  else if (r == ESP_RST_PANIC)
    causa = JWPLC_CAUSA_PANICO;
  else if (r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT)
    causa = JWPLC_CAUSA_WDT;
  const bool falla = causa != 0;
  if (!falla)
  {
    if (r != ESP_RST_BROWNOUT) // una baja de tensión no es culpa del programa, pero tampoco prueba que esté sano
      g_safeCaidas = 0;
    return;
  }
  ++g_safeCaidas;
  ets_printf("[JWPLC] caida %u de %u seguidas (%s)\n", (unsigned)g_safeCaidas, (unsigned)JWPLC_SAFE_FALLAS,
             causa == JWPLC_CAUSA_LOOP    ? "loop() trabado"
             : causa == JWPLC_CAUSA_LOOP1 ? "loop1() trabado"
             : causa == JWPLC_CAUSA_PANICO ? "error del programa"
                                           : "watchdog del sistema");
  if (g_safeCaidas < JWPLC_SAFE_FALLAS)
    return;
  const esp_partition_t *rec =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
  if (rec == NULL || rec == esp_ota_get_running_partition())
    return; // sin recuperación (partición «Programa máximo»): sigue intentando
  g_safeCaidas = 0;
  // La recuperación abre en Programas; «motivo» = 1 y «causa» (la de la última caída) quedan para que muestre
  // por qué llegó ahí.
  nvs_handle_t h;
  if (nvs_open("jwrec", NVS_READWRITE, &h) == ESP_OK)
  {
    nvs_set_u8(h, "abrir", 1);
    nvs_set_u8(h, "motivo", 1);
    nvs_set_u8(h, "causa", causa);
    nvs_set_u32(h, "limite", getJWPLCLoopWatchdog_ms()); // ms del vigilante, para «más de 5 s»
    nvs_commit(h);
    nvs_close(h);
  }
  if (esp_ota_set_boot_partition(rec) == ESP_OK)
  {
    ets_printf("[JWPLC] modo seguro: el programa se cayo %u veces seguidas, arranca la recuperacion\n",
               (unsigned)JWPLC_SAFE_FALLAS);
    esp_restart();
  }
}

// yield() desde loop() (esp32-hal-misc.c) cuenta como ceder: las peticiones «Sync» de Modbus RTU/TCP esperan
// la respuesta con while (busy) { task(); yield(); } y cada una tiene su timeout; varias seguidas a esclavos
// apagados pueden sumar más de 5 s en una vuelta sana. Un while (true) { yield(); } ya no se detecta.
extern "C" void jwplcLoopYieldHook(void)
{
  const TaskHandle_t t = xTaskGetCurrentTaskHandle();
  if (t == NULL)
    return;
  if (t == loopTaskHandle)
    ++g_loopVueltas;
  else if (t == loop1TaskHandle)
    ++g_loop1Vueltas;
}

struct JwplcVigia
{
  uint32_t vueltas;
  uint32_t idle;
  uint32_t vivoMs;
};

// true si el lazo lleva más de «limite» ms girando sin volver ni ceder. Vivo = volvió (o hizo yield()), la
// tarea IDLE de su núcleo corrió desde la última mirada (durmió aunque sea 1 ms) o está bloqueada en algo.
// Mirar solo eTaskGetState() no basta: un lazo que duerme de 1 ms en 1 ms despierta en el mismo tick que el
// vigilante y siempre aparece «listo» (medido en placa con EthernetClient.connect(), 30/12).
static bool lazoTrabado(JwplcVigia &g, TaskHandle_t tarea, uint32_t v, uint32_t idle, uint32_t now,
                        uint32_t limite, bool otroNucleo = false)
{
  eTaskState e = tarea != NULL ? eTaskGetState(tarea) : eDeleted;
  if (g.vivoMs == 0 || v != g.vueltas || idle != g.idle || limite == 0 || (e != eReady && e != eRunning))
  {
    g.vueltas = v;
    g.idle = idle;
    g.vivoMs = now;
    return false;
  }
  // En el otro núcleo solo se culpa al lazo si es él quien ocupa el núcleo (no otra tarea que lo desplaza).
  return (uint32_t)(now - g.vivoMs) >= limite && (!otroNucleo || e == eRunning);
}

// El watchdog de tareas de ESP-IDF (5 s, tarea IDLE del núcleo 0) también ve un loop1() trabado. Para que salte
// primero este vigilante, con su motivo, y se respete el tiempo elegido (10 s), el del sistema se alarga a
// límite + 2 s. Sigue vigilando lo demás del núcleo 0 (WiFi, red); solo cambia el plazo.
static void vigilanteAntesQueElDelSistema(void)
{
#if defined(CONFIG_ESP_TASK_WDT_INIT) && defined(CONFIG_ESP_TASK_WDT_TIMEOUT_S)
  const uint32_t limite = getJWPLCLoopWatchdog_ms();
  const uint32_t sistema = (uint32_t)CONFIG_ESP_TASK_WDT_TIMEOUT_S * 1000UL;
  if (limite == 0 || limite + 2000UL <= sistema)
    return;
  uint32_t mascara = 0;
#if defined(CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0)
  mascara |= 1u << 0;
#endif
#if defined(CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU1)
  mascara |= 1u << 1;
#endif
  esp_task_wdt_config_t c = {};
  c.timeout_ms = limite + 2000UL;
  c.idle_core_mask = mascara;
#if defined(CONFIG_ESP_TASK_WDT_PANIC)
  c.trigger_panic = true;
#else
  c.trigger_panic = false;
#endif
  esp_task_wdt_reconfigure(&c);
#endif
}

static void reiniciarPorVigilante(const char *lazo, uint32_t causa, uint32_t ms)
{
  ets_printf("[JWPLC] %s lleva %u ms sin volver ni ceder: se reinicia\n", lazo, (unsigned)ms);
  g_safeVigilante = JWPLC_SAFE_MAGIC + causa;
  esp_restart();
}

// Desde jwplcSystemTask (prioridad 2, mismo núcleo que loop()): si loopTask corre, la desplaza; loop1Task va
// en el otro núcleo y se ve igual. El watchdog del sistema se alarga a límite + 2 s al arrancar.
static void vigilarLoop(uint32_t now)
{
  static JwplcVigia g0 = {0, 0, 0};
  static JwplcVigia g1 = {0, 0, 0};
  static bool estable = false;
  if (!estable && now >= JWPLC_SAFE_ESTABLE_MS)
  {
    estable = true;
    g_safeCaidas = 0;
  }
  const uint32_t limite = getJWPLCLoopWatchdog_ms();
  const int n0 = ARDUINO_RUNNING_CORE ? 1 : 0;
  if (lazoTrabado(g0, loopTaskHandle, g_loopVueltas, g_idleVueltas[n0], now, limite))
    reiniciarPorVigilante("loop()", JWPLC_CAUSA_LOOP, now - g0.vivoMs);
  if (lazoTrabado(g1, loop1TaskHandle, g_loop1Vueltas, g_idleVueltas[1 - n0], now, limite, true))
    reiniciarPorVigilante("loop1()", JWPLC_CAUSA_LOOP1, now - g1.vivoMs);
}
#endif

#if !defined(JWPLC_RECOVERY_BUILD)
// ============================================================================
// STOP / RUN del PLC (aprobado por el propietario 02/01/2027), CONFIG > AJUSTES DEL PLC
// ============================================================================
// STOP: loop() y loop1() terminan su vuelta y no se vuelven a llamar; las salidas quedan en 0 y los relés sin habilitar
// (EN_IO en 0). Pantalla, red, Modbus y diagnóstico siguen. RUN: se vuelve a llamar a loop(), sin setup(). Las salidas
// recuperan el valor que tenían y los relés se habilitan al terminar la primera vuelta, ya con las entradas de ahora.
// Un corte de energía arranca siempre en RUN. Las tareas que cree el propio sketch no se detienen.
#define JWPLC_STOP_WAIT_MS 3000UL  // una vuelta más larga que esto no retrasa el apagado de las salidas
#define JWPLC_START_WAIT_MS 200UL  // igual al arrancar: no se espera más a la primera vuelta

static volatile uint8_t g_plcState = JWPLC_PLC_RUN;
static volatile bool g_plcHold = false; // no llamar a loop() ni a loop1()
static volatile bool g_loopHeld = false;
static volatile bool g_loop1Held = false;
static volatile bool g_plcTurn = false; // loop() terminó una vuelta desde que se pidió RUN
static uint8_t g_plcOutputs = 0;
static uint32_t g_plcSinceMs = 0;

extern "C" uint8_t jwplcPlcState(void)
{
  return g_plcState;
}

extern "C" bool jwplcPlcHold(void)
{
  return g_plcHold;
}

extern "C" bool jwplcPlcStop(void)
{
  if (g_plcState != JWPLC_PLC_RUN)
  {
    return false;
  }
  g_plcSinceMs = millis();
  g_plcState = JWPLC_PLC_STOPPING;
  g_plcHold = true;
  return true;
}

extern "C" bool jwplcPlcRun(void)
{
  if (g_plcState != JWPLC_PLC_STOP)
  {
    return false;
  }
  JWPLC_writeOutputs(g_plcOutputs); // todavía sin habilitar los relés
  g_plcSinceMs = millis();
  g_plcTurn = false;
  g_plcState = JWPLC_PLC_STARTING;
  g_plcHold = false;
  return true;
}

// Desde jwplcSystemTask.
static void plcTick(uint32_t now)
{
  const uint32_t elapsed = now - g_plcSinceMs;
  if (g_plcState == JWPLC_PLC_STOPPING)
  {
    const bool held = g_loopHeld && (loop1TaskHandle == NULL || g_loop1Held);
    if (!held && elapsed < JWPLC_STOP_WAIT_MS)
    {
      return;
    }
    g_plcOutputs = JWPLC_readOutputs();
    gpio_set_level((gpio_num_t)EN_IO, 0);
    JWPLC_writeOutputs(0);
    g_plcState = JWPLC_PLC_STOP;
  }
  else if (g_plcState == JWPLC_PLC_STOP)
  {
    gpio_set_level((gpio_num_t)EN_IO, 0); // el reintento del TCA6424A lo pondría en 1
  }
  else if (g_plcState == JWPLC_PLC_STARTING && (g_plcTurn || elapsed >= JWPLC_START_WAIT_MS))
  {
    gpio_set_level((gpio_num_t)EN_IO, jwplcGetIOState()->initialized ? 1 : 0);
    g_plcState = JWPLC_PLC_RUN;
  }
}
#endif

void loopTask(void *pvParameters)
{
  delay(getArduinoSetupWaitTime_ms());

#if defined(JWPLC_RECOVERY_BUILD)
  // Modo recuperación (partición factory, A21): sin reporte del chip ni Serial0. Así no se enlazan el
  // driver UART ni chip-debug-report; los avisos del core salen por ets_printf (ROM).
  initPeripherals();
#else
#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_DEBUG
  printBeforeSetupInfo();
#else
  if (shouldPrintChipDebugReport())
  {
    printBeforeSetupInfo();
  }
#endif

#if !defined(NO_GLOBAL_INSTANCES) && !defined(NO_GLOBAL_SERIAL)
  Serial0.setPins(gpioNumberToDigitalPin(SOC_RX0), gpioNumberToDigitalPin(SOC_TX0));
#endif

  initPeripherals();
  jwplcSystemScanIO(); // dejar inputs ya disponibles antes de setup()
#endif
  setup();

  // El hook fuerte del sketch de qualification activa H3E.0B.
  // En cualquier build normal permanece false y no se cronometra el runtime.
  g_h3e0b_enabled =
      jwplcH3E0BProfilerEnabled();

#if !defined(JWPLC_RECOVERY_BUILD)
#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_DEBUG
  printAfterSetupInfo();
#else
  if (shouldPrintChipDebugReport())
  {
    printAfterSetupInfo();
  }
#endif
#endif

#if !defined(JWPLC_RECOVERY_BUILD)
  // Regla del propietario (29/12/2026): la IDLE aparece completa recien al terminar setup(). Antes quedaba a medias.
  jwplcSystemShowFirstFrame();
#endif

  if (initSemaphore != NULL)
  {
    xSemaphoreGive(initSemaphore);
  }

  uint32_t cycleStartUs = 0;
  bool cycleStarted = false;

  for (;;)
  {
#if CONFIG_FREERTOS_UNICORE
    yieldIfNecessary();
#endif
    if (loopTaskWDTEnabled)
    {
      esp_task_wdt_reset();
    }

    // H3E.0B: medir por separado el servicio TCP previo al loop.
    uint32_t tcpPreUs = 0;
    if (g_h3e0b_enabled)
    {
      const uint32_t t0 = micros();
      jwplcModbusTCPLoopServiceCallback();
      tcpPreUs = (uint32_t)(micros() - t0);
      h3e0bAdd(g_h3e0b_stats.tcp_pre, tcpPreUs);
      h3e0bFinishOutside(tcpPreUs, micros());
    }
    else
    {
      jwplcModbusTCPLoopServiceCallback();
    }
    runLoopService();

#if !defined(JWPLC_RECOVERY_BUILD)
    if (g_plcHold)
    {
      g_loopHeld = true;
      cycleStarted = false;
#if JWPLC_EXACT_CYCLE
      cycleOff();
#endif
#if JWPLC_SAFE_MODE
      ++g_loopVueltas;
#endif
      g_h3e0b_outside_start_us = 0;
      vTaskDelay(1);
      continue;
    }
    g_loopHeld = false;
#endif

    loop();
#if !defined(JWPLC_RECOVERY_BUILD)
    g_plcTurn = true;
#endif
#if JWPLC_SAFE_MODE
    ++g_loopVueltas;
#endif

    if (g_h3e0b_enabled)
    {
      // Desde aquí empieza exactamente el tramo invisible al sketch.
      g_h3e0b_outside_start_us = micros();
      h3e0bSnapshotSystemStarts();

      uint32_t t0 = micros();
      jwplcModbusTCPLoopServiceCallback();
      g_h3e0b_pending_tcp_post_us =
          (uint32_t)(micros() - t0);
      h3e0bAdd(
          g_h3e0b_stats.tcp_post,
          g_h3e0b_pending_tcp_post_us);

      t0 = micros();
      if (serialEventRun)
      {
        serialEventRun();
      }
      g_h3e0b_pending_serial_event_us =
          (uint32_t)(micros() - t0);
      h3e0bAdd(
          g_h3e0b_stats.serial_event,
          g_h3e0b_pending_serial_event_us);

      // El tiempo alrededor de taskYIELD incluye cuánto tarda loopTask
      // en recuperar CPU después de cederla.
      t0 = micros();
      taskYIELD();
      g_h3e0b_pending_task_yield_us =
          (uint32_t)(micros() - t0);
      h3e0bAdd(
          g_h3e0b_stats.task_yield,
          g_h3e0b_pending_task_yield_us);
    }
    else
    {
      jwplcModbusTCPLoopServiceCallback();

      if (serialEventRun)
      {
        serialEventRun();
      }

      taskYIELD();
    }

    const uint32_t minCycleUs = g_minCycleMs * 1000UL;
    if (minCycleUs == 0)
    {
      cycleStarted = false; // apagado: no cuesta ni leer el reloj
#if JWPLC_EXACT_CYCLE
      cycleOff();
#endif
    }
    else if (cycleStarted && (uint32_t)(micros() - cycleStartUs) < minCycleUs)
    {
#if JWPLC_EXACT_CYCLE
      if (g_cycleOn)
      {
        vTaskPrioritySet(NULL, g_cycleBasePrio); // la espera es para los demás
        xSemaphoreTake(g_cycleGo, 0);
        g_cycleWaiting = true;
        do
        {
          runLoopService();
        } while ((uint32_t)(micros() - cycleStartUs) < minCycleUs && xSemaphoreTake(g_cycleGo, 1) != pdTRUE);
        g_cycleWaiting = false;
        vTaskPrioritySet(NULL, getJWPLCSystemTaskPriority() + 1); // también si el tick se adelantó al temporizador
      }
      else
#endif
      {
        do
        {
          runLoopService();
          vTaskDelay(1);
        } while ((uint32_t)(micros() - cycleStartUs) < minCycleUs);
      }
      cycleStartUs += minCycleUs; // desde el inicio previsto: el redondeo de la espera no se acumula
#if JWPLC_EXACT_CYCLE
      if (!cycleArm(cycleStartUs, minCycleUs))
      {
        cycleOff();
      }
#endif
    }
    else
    {
      cycleStartUs = micros(); // vuelta larga, o la primera: la siguiente empieza de inmediato
      cycleStarted = true;
#if JWPLC_EXACT_CYCLE
      if (g_cycleOn)
      {
        vTaskPrioritySet(NULL, g_cycleBasePrio); // no llegó a tiempo: que los demás recuperen su turno
      }
      if (!cycleArm(cycleStartUs, minCycleUs))
      {
        cycleOff();
      }
#endif
    }
  }
}

extern "C" void jwplcSetMinimumCycle(uint16_t ms)
{
  g_minCycleMs = ms;
}

extern "C" void jwplcSetLoopService(void (*service)(void))
{
  g_loopService = service;
}

extern "C" bool jwplcLoopDelay(uint32_t ms)
{
  if (ms < portTICK_PERIOD_MS || g_loopService == NULL || g_loopServiceBusy ||
      xTaskGetCurrentTaskHandle() != loopTaskHandle)
  {
    return false;
  }
  const TickType_t start = xTaskGetTickCount();
  const TickType_t ticks = ms / portTICK_PERIOD_MS;
  while ((TickType_t)(xTaskGetTickCount() - start) < ticks)
  {
    runLoopService();
    vTaskDelay(1);
  }
  return true;
}

void loop1Task(void *pvParameters)
{
  if (initSemaphore != NULL)
  {
    xSemaphoreTake(initSemaphore, portMAX_DELAY);
    xSemaphoreGive(initSemaphore);
  }

  for (;;)
  {
#if CONFIG_FREERTOS_UNICORE
    yieldIfNecessary();
#endif
#if !defined(JWPLC_RECOVERY_BUILD)
    if (g_plcHold)
    {
      g_loop1Held = true;
#if JWPLC_SAFE_MODE
      ++g_loop1Vueltas;
#endif
      vTaskDelay(1);
      continue;
    }
    g_loop1Held = false;
#endif
    loop1();
#if JWPLC_SAFE_MODE
    ++g_loop1Vueltas;
#endif
  }
}

static uint32_t g_lastIoScan = 0;

bool jwplcSystemPause(void)
{
  if (jwplcSystemTaskHandle == NULL || xTaskGetCurrentTaskHandle() != jwplcSystemTaskHandle)
  {
    return false;
  }
  vTaskDelay(1);
#if !defined(JWPLC_RECOVERY_BUILD)
  const uint32_t now = millis();
  if ((uint32_t)(now - g_lastIoScan) >= getJWPLCIoScanPeriod_ms())
  {
    g_lastIoScan = now;
    jwplcSystemScanIO();
  }
#endif
  return true;
}

void jwplcSystemTask(void *pvParameters)
{
  if (initSemaphore != NULL)
  {
    xSemaphoreTake(initSemaphore, portMAX_DELAY);
    xSemaphoreGive(initSemaphore);
  }

#if defined(JWPLC_RECOVERY_BUILD)
  // Modo recuperación: sin E/S (EN_IO queda en 0), RTC, DataLog ni pantalla del sistema; solo el servicio de
  // Ethernet (DHCP, enlace), con el mismo período que el runtime normal.
  uint32_t lastEthernetTickRec = 0;

  for (;;)
  {
    const uint32_t now = millis();

    if ((uint32_t)(now - lastEthernetTickRec) >= getJWPLCEthernetPeriod_ms())
    {
      lastEthernetTickRec = now;
      jwplcEthernetTickCallback();
    }

    vTaskDelay(pdMS_TO_TICKS(getJWPLCSystemTaskSleep_ms()));
  }
#else
  uint32_t lastRtcTick = 0;
  uint32_t lastEthernetTick = 0;
  uint32_t lastDisplayTick = 0;
  uint32_t lastIoRetry = millis();

  for (;;)
  {
    const uint32_t activeStartUs =
        g_h3e0b_enabled
            ? micros()
            : 0U;

    uint32_t now = millis();
#if JWPLC_SAFE_MODE
    vigilarLoop(now);
#endif

    if ((uint32_t)(now - g_lastIoScan) >= getJWPLCIoScanPeriod_ms())
    {
      g_lastIoScan = now;

      if (g_h3e0b_enabled)
      {
        const uint32_t t0 = micros();
        jwplcSystemScanIO();
        h3e0bAdd(
            g_h3e0b_stats.system_io,
            (uint32_t)(micros() - t0));
      }
      else
      {
        jwplcSystemScanIO();
      }
    }

    // Si el TCA6424A no respondio al arrancar, EN_IO sigue en 0. Se reintenta
    // aqui (fuera del loop() del sketch) hasta que el expansor quede listo.
    if (!jwplcGetIOState()->initialized &&
        (uint32_t)(now - lastIoRetry) >= JWPLC_IO_RETRY_PERIOD_MS)
    {
      lastIoRetry = now;
      jwplcPeripheralsRetryIO();
    }

    plcTick(now);

    if ((uint32_t)(now - lastRtcTick) >= getJWPLCRTCPeriod_ms())
    {
      lastRtcTick = now;

      if (g_h3e0b_enabled)
      {
        const uint32_t t0 = micros();
        jwplcSystemTickRTC();
        h3e0bAdd(
            g_h3e0b_stats.system_rtc,
            (uint32_t)(micros() - t0));
      }
      else
      {
        jwplcSystemTickRTC();
      }
    }

    if ((uint32_t)(now - lastEthernetTick) >= getJWPLCEthernetPeriod_ms())
    {
      lastEthernetTick = now;

      if (g_h3e0b_enabled)
      {
        const uint32_t t0 = micros();
        jwplcEthernetTickCallback();
        h3e0bAdd(
            g_h3e0b_stats.system_ethernet,
            (uint32_t)(micros() - t0));
      }
      else
      {
        jwplcEthernetTickCallback();
      }
    }

#if defined(JWPLC_HAS_ADS1115) && JWPLC_HAS_ADS1115
    // v3: entradas analógicas (ADS1115). Una lectura y un arranque de conversión por vuelta, sin esperas.
    jwplcAnalogTick();
#endif

#if JWPLC_HAS_SD
    // DataLog usa buffer RAM. Este tick solo comprueba threshold/timeout
    // y atiende como maximo un logger por vuelta del system task.
    if (g_h3e0b_enabled)
    {
      const uint32_t t0 = micros();
      jwplcDataLogTickCallback();
      h3e0bAdd(
          g_h3e0b_stats.system_datalog,
          (uint32_t)(micros() - t0));
    }
    else
    {
      jwplcDataLogTickCallback();
    }
#endif

    if ((uint32_t)(now - lastDisplayTick) >= getJWPLCDisplayPeriod_ms())
    {
      lastDisplayTick = now;

      if (g_h3e0b_enabled)
      {
        const uint32_t t0 = micros();
        jwplcSystemDisplayHook();
        h3e0bAdd(
            g_h3e0b_stats.system_display,
            (uint32_t)(micros() - t0));
      }
      else
      {
        jwplcSystemDisplayHook();
      }
    }

    if (g_h3e0b_enabled)
    {
      h3e0bAdd(
          g_h3e0b_stats.system_active,
          (uint32_t)(
              micros() -
              activeStartUs));
    }

    vTaskDelay(pdMS_TO_TICKS(getJWPLCSystemTaskSleep_ms()));
  }
#endif
}

extern "C" void app_main()
{
#if defined(JWPLC_BASIC_V3)
  // IO43 es el TX del JW-Bus: la ROM y ets_printf escriben ahí por la UART0. Se suelta la pata (entrada con pull-up =
  // línea en reposo) antes de cualquier aviso del core; los avisos siguen saliendo por el USB. Serial1.begin() la toma
  // después. Lo que la ROM escribe antes de llegar aquí solo se quita con un eFuse, que es irreversible.
  gpio_reset_pin((gpio_num_t)JWPLC_JWBUS_TX_PIN);
#endif
#ifdef F_XTAL_MHZ
#if !CONFIG_IDF_TARGET_ESP32S2
  rtc_clk_xtal_freq_update((rtc_xtal_freq_t)F_XTAL_MHZ);
  rtc_clk_cpu_freq_set_xtal();
#endif
#endif

#ifdef F_CPU
  setCpuFrequencyMhz(F_CPU / 1000000);
#endif

#if ARDUINO_USB_CDC_ON_BOOT && !ARDUINO_USB_MODE
  Serial.begin();
#endif
#if ARDUINO_USB_MSC_ON_BOOT && !ARDUINO_USB_MODE
  MSC_Update.begin();
#endif
#if ARDUINO_USB_DFU_ON_BOOT && !ARDUINO_USB_MODE
  USB.enableDFU();
#endif
#if ARDUINO_USB_ON_BOOT && !ARDUINO_USB_MODE
  USB.begin();
#endif

  loopTaskWDTEnabled = false;
  initArduino();
#if defined(JWPLC_BASIC_V3)
  jwplcUsbGuardBegin(); // lo antes posible: hasta aquí el USB está conectado
#endif
#if JWPLC_SAFE_MODE
  safeModeAlArrancar(); // después de initArduino(): ya hay NVS
  esp_register_freertos_idle_hook_for_cpu(idleNucleo0, 0);
  esp_register_freertos_idle_hook_for_cpu(idleNucleo1, 1);
  vigilanteAntesQueElDelSistema();
#endif

  initSemaphore = xSemaphoreCreateBinary();

  xTaskCreateUniversal(
      loopTask,
      "loopTask",
      getArduinoLoopTaskStackSize(),
      NULL,
      1,
      &loopTaskHandle,
      ARDUINO_RUNNING_CORE);

#if CONFIG_FREERTOS_UNICORE
  BaseType_t loop1Core = ARDUINO_RUNNING_CORE;
#else
  BaseType_t loop1Core = (ARDUINO_RUNNING_CORE == 0) ? 1 : 0;
#endif

  xTaskCreateUniversal(
      loop1Task,
      "loop1Task",
      getArduinoLoop1TaskStackSize(),
      NULL,
      1,
      &loop1TaskHandle,
      loop1Core);

  // La tarea del sistema JWPLC se queda con el mismo core de loopTask y una
  // prioridad ligeramente superior para garantizar servicio determinista del
  // runtime integrado incluso ante un loop() sin esperas cooperativas.
  xTaskCreateUniversal(
      jwplcSystemTask,
      "jwplcSystemTask",
      getArduinoJWPLCSystemTaskStackSize(),
      NULL,
      getJWPLCSystemTaskPriority(),
      &jwplcSystemTaskHandle,
      ARDUINO_RUNNING_CORE);
}

#endif