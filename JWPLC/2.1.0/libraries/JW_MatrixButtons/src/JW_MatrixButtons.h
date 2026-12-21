#pragma once
#include <Arduino.h>

// Opcional: soporte de task en ESP32 (FreeRTOS)
#if defined(ARDUINO_ARCH_ESP32)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#endif

class JW_MatrixButtons
{
public:
  enum EvType : uint8_t
  {
    EV_PRESS = 1,
    EV_RELEASE = 2,
    EV_REPEAT = 3
  };

  struct BtnEvent
  {
    uint8_t id;
    EvType type;
    int16_t mult;     // Para repeat: 1/10/100/1000 o el perfil configurado.
    uint32_t held_ms; // Tiempo sostenido.
  };

  struct BtnMapItem
  {
    uint8_t id;
    uint8_t row;
    uint8_t col;
  };

  JW_MatrixButtons();

  // =========================
  // Configuración principal
  // =========================

  // Modo matriz R x C.

  /// Avanzado: inicia una botonera en matriz filas x columnas. En el JWPLC Basic, JWPLC_Buttons ya viene iniciada por el core.
  bool begin(const uint8_t *rowPins, uint8_t nRows,
             const uint8_t *colPins, uint8_t nCols,
             const BtnMapItem *map, uint8_t mapLen,
             uint8_t buttonCount,
             bool invertLogic = false,
             uint32_t debounceMs = 35);

  // Modo botones directos 1 x N.
  //
  // En este modo:
  // - No se usan filas.
  // - No se usa mapa.
  // - No se configura ningún pin como OUTPUT.
  // - Cada botón se configura con pinMode(buttonPins[i], inputMode).

  /// Avanzado: inicia botones directos 1 x N (cada pin con pinMode(pin, inputMode)).
  bool beginDirect(const uint8_t *buttonPins,
                   uint8_t buttonCount,
                   bool invertLogic = false,
                   uint32_t debounceMs = 35,
                   uint8_t inputMode = INPUT);

  // Ajustes finos (opcionales)

  /// Avanzado: tiempos de asentamiento y entre filas del barrido de la matriz (µs).
  void setScanDelays(uint16_t settleUs, uint16_t betweenRowsUs);
  /// Activa o quita la repetición al mantener pulsada la tecla id (BTN_UP, BTN_DOWN…).
  void setRepeatEnabled(uint8_t id, bool enabled);
  /// Avanzado: espera en ms antes de la primera repetición al mantener una tecla.
  void setRepeatInitialDelay(uint32_t ms);

  // Umbrales por número de repeats, steps y delays.

  /// Avanzado: perfil de repetición: umbrales, pasos (1/10/100…) y periodos según cuánto se mantiene la tecla.
  void setRepeatProfile(uint16_t thr1, uint16_t thr2, uint16_t thr3,
                        int16_t s1, int16_t s2, int16_t s3, int16_t s4,
                        uint32_t d1, uint32_t d2, uint32_t d3, uint32_t d4);

  // Llamar en loop, ideal cada 3-10 ms si no se usa task.

  /// Avanzado: barre las teclas. Con JWPLC_Buttons el core lo hace solo: no hace falta en loop().
  void update();

  // =========================
  // ESP32: correr update() en un task
  // =========================
  // - En otros micros estas funciones devuelven false / no hacen nada.
  // - Si el task está activo, no necesitas llamar update() en loop.

  /// Avanzado: barre las teclas en una tarea propia. JWPLC_Buttons ya la tiene activa.
  bool startTask(uint8_t core = 1,
                 uint32_t stackBytes = 4096,
                 uint8_t priority = 1,
                 uint16_t periodMs = 5);
  /// Avanzado: detiene la tarea de barrido.
  void stopTask();
  /// Avanzado: true si la tarea de barrido de la botonera está activa.
  bool taskRunning() const;
  /// Avanzado: periodo de barrido de la tarea en ms.
  void setTaskPeriodMs(uint16_t periodMs);
  /// Avanzado: periodo de barrido de la botonera en ms.
  uint16_t taskPeriodMs() const;

  // =========================
  // Eventos
  // =========================
  // Eventos generados en el último update().

  /// Avanzado: cantidad de eventos (pulsar, soltar, repetir) del último barrido.
  uint8_t eventCount() const;
  /// Avanzado: copia en out el evento número index del último barrido; false si no existe.
  bool getEvent(uint8_t index, BtnEvent &out) const;

  // Helpers de estado.
  // pressed()/released() son latcheados y consumibles:
  // si ocurre un PRESS/RELEASE, queda pendiente hasta que lo leas.

  /// true mientras la tecla id está pulsada: BTN_LEFT, BTN_UP, BTN_RIGHT, BTN_ESC, BTN_OK o BTN_DOWN.
  bool isDown(uint8_t id) const;
  /// true una vez por cada pulsación de la tecla id (BTN_OK…): queda pendiente hasta que se lee.
  bool pressed(uint8_t id) const;
  /// true una vez cuando se suelta la tecla id: queda pendiente hasta que se lee.
  bool released(uint8_t id) const;

  /// Avanzado: tecla virtual (p. ej. la botonera de JWPLC_Web): mientras está en
  /// true cuenta como pulsada, sin antirrebote, con eventos y repetición normales.
  void setVirtualDown(uint8_t id, bool down);
  /// Avanzado: true si la tecla id está pulsada de forma virtual (setVirtualDown).
  bool virtualDown(uint8_t id) const;

  // Limpieza de estados/eventos pendientes.

  /// Descarta las pulsaciones pendientes de leer con pressed().
  void clearPendingPresses() const;
  /// Descarta las sueltas pendientes de leer con released().
  void clearPendingReleases() const;
  /// Descarta las repeticiones pendientes.
  void clearPendingRepeats() const;
  /// Avanzado: vacía la lista de eventos del último barrido.
  void clearEventQueue() const;
  /// Descarta todo lo pendiente: pulsaciones, sueltas, repeticiones y eventos.
  void clearPendingInput() const;

  // Helper genérico de eje.

  /// Sube o baja val entre minv y maxv con las teclas decId/incId (con repetición). true si cambió.
  bool applyAxis(uint32_t *val, uint32_t minv, uint32_t maxv,
                 uint8_t decId, uint8_t incId,
                 bool circularWrapOnPress = true,
                 bool snapToStepOnRepeat = true) const;

  // Overload cómodo por referencia.

  /// Sube o baja val entre minv y maxv con las teclas decId/incId (con repetición). true si cambió.
  inline bool applyAxis(uint32_t &val, uint32_t minv, uint32_t maxv,
                        uint8_t decId, uint8_t incId,
                        bool circularWrapOnPress = true,
                        bool snapToStepOnRepeat = true) const
  {
    return applyAxis(&val, minv, maxv, decId, incId, circularWrapOnPress, snapToStepOnRepeat);
  }

private:
  static const uint8_t MAX_ROWS = 8;
  static const uint8_t MAX_COLS = 8;
  static const uint8_t MAX_BTNS = 32;
  static const uint8_t MAX_EVENTS = 40;
  static const uint8_t REPEAT_Q = 8; // Cola por botón para repeats.

  struct DebouncedKey
  {
    bool stable;
    bool lastRaw;
    uint32_t lastChange;
  };

  enum ScanMode : uint8_t
  {
    SCAN_MODE_MATRIX = 0,
    SCAN_MODE_DIRECT
  };

  // Config
  ScanMode _scanMode;

  const uint8_t *_rowPins;
  const uint8_t *_colPins;
  uint8_t _nRows;
  uint8_t _nCols;

  const BtnMapItem *_map;
  uint8_t _mapLen;
  uint8_t _btnCount;

  const uint8_t *_directPins;
  uint8_t _directCount;
  uint8_t _inputMode;

  bool _invert;
  uint32_t _debounceMs;

  // Scan delays para modo matriz.
  uint16_t _settleUs;
  uint16_t _betweenRowsUs;

  // Raw + debounced keys para modo matriz.
  DebouncedKey _keyDeb[MAX_ROWS][MAX_COLS];
  bool _raw[MAX_ROWS][MAX_COLS];
  bool _deb[MAX_ROWS][MAX_COLS];

  // Debounce para modo directo.
  DebouncedKey _directDeb[MAX_BTNS];

  // Estado lógico por botón.
  bool _btnStable[MAX_BTNS];
  volatile uint32_t _virtualMask = 0;
  bool _btnPrev[MAX_BTNS];
  uint32_t _btnPressStart[MAX_BTNS];

  // Repeat config/state.
  bool _repeatEnabled[MAX_BTNS];
  uint32_t _repeatInitialDelay;

  uint16_t _thr1, _thr2, _thr3;
  int16_t _s1, _s2, _s3, _s4;
  uint32_t _d1, _d2, _d3, _d4;

  uint32_t _nextRepeatAt[MAX_BTNS];
  uint16_t _repeatCount[MAX_BTNS];

  // Eventos del último update.
  BtnEvent _events[MAX_EVENTS];

  // Mutable porque los helpers const limpian eventos pendientes sin cambiar
  // la identidad lógica del objeto.
  mutable uint8_t _evN;

  // Latches: persisten hasta que el sketch los consume.
  mutable uint8_t _pressPend[MAX_BTNS];
  mutable uint8_t _releasePend[MAX_BTNS];
  mutable int16_t _repQ[MAX_BTNS][REPEAT_Q];
  mutable uint8_t _repHead[MAX_BTNS];
  mutable uint8_t _repTail[MAX_BTNS];
  mutable uint8_t _repCountPend[MAX_BTNS];

#if defined(ARDUINO_ARCH_ESP32)
  // Sincronización + task.
  mutable SemaphoreHandle_t _mtx;
  volatile bool _taskRun;
  volatile TaskHandle_t _taskHandle;
  volatile uint16_t _taskPeriod;
  static void taskTrampoline(void *arg);
#endif

  inline void lock() const
  {
#if defined(ARDUINO_ARCH_ESP32)
    if (_mtx)
      xSemaphoreTake(_mtx, portMAX_DELAY);
#endif
  }

  inline void unlock() const
  {
#if defined(ARDUINO_ARCH_ESP32)
    if (_mtx)
      xSemaphoreGive(_mtx);
#endif
  }

  void resetStates();

  bool readCol(uint8_t pin) const;
  bool readDirectPin(uint8_t pin) const;

  void scanRaw(bool raw[MAX_ROWS][MAX_COLS]);
  void debounceUpdate(DebouncedKey &k, bool rawNow);

  void updateMatrix();
  void updateDirect();

  void mapButtons();
  void applyVirtual_();
  void pushEvent(uint8_t id, EvType type, int16_t mult, uint32_t held);
  void emitEdgesAndRepeats();

  void latchEvent_(const BtnEvent &e);
  void repQPush_(uint8_t id, int16_t mult) const;
  bool repQPop_(uint8_t id, int16_t &mult) const;
};

// -----------------------------------------------------------------------------
// Nombres globales (regla del «.»: el sketch no escribe «JW_MatrixButtons::»).
//
//   JW_ButtonEvent e;
//   if (JWPLC_Buttons.getEvent(i, e) && e.type == BTN_EV_PRESS) { ... }
//
//   const JW_ButtonMapItem MAPA[] = { {0, 0, 0}, {1, 0, 1} };  // id, fila, columna
// -----------------------------------------------------------------------------
constexpr JW_MatrixButtons::EvType BTN_EV_PRESS = JW_MatrixButtons::EV_PRESS;
constexpr JW_MatrixButtons::EvType BTN_EV_RELEASE = JW_MatrixButtons::EV_RELEASE;
constexpr JW_MatrixButtons::EvType BTN_EV_REPEAT = JW_MatrixButtons::EV_REPEAT;
typedef JW_MatrixButtons::BtnEvent JW_ButtonEvent;
typedef JW_MatrixButtons::BtnMapItem JW_ButtonMapItem;
