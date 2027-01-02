/*
 Arduino.h - Main include file for the Arduino SDK
 Copyright (c) 2005-2013 Arduino Team.  All right reserved.

 This library is free software; you can redistribute it and/or
 modify it under the terms of the GNU Lesser General Public
 License as published by the Free Software Foundation; either
 version 2.1 of the License, or (at your option) any later version.

 This library is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 Lesser General Public License for more details.

 You should have received a copy of the GNU Lesser General Public
 License along with this library; if not, write to the Free Software
 Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
 */

#ifndef Arduino_h
#define Arduino_h

#if defined(JWPLC_LIBRARY_DISCOVERY_PHASE) && JWPLC_LIBRARY_DISCOVERY_PHASE
// Fase de deteccion de librerias de arduino-cli: solo importan #include y #if.
// Se cargan solo las macros de configuracion (sdkconfig, version, capacidades del SoC, pines).
#include "sdkconfig.h"
#include "esp_arduino_version.h"
#include "soc/soc_caps.h"
#include "pins_arduino.h"
// El autoload de JWPLC (ver final de este archivo) debe verse tambien aqui: es lo que hace
// que arduino-cli detecte JWPLC_Display/JWPLC_GlobalPeripherals en sketches sin #include.
#if defined(__cplusplus) && defined(JWPLC_BASIC) && !defined(ARDUINO_CORE_BUILD) && (__INCLUDE_LEVEL__ <= 1)
#if defined(JWPLC_TFT_ESPI_DIAGNOSTIC_NO_DISPLAY_AUTOLOAD) || defined(JWPLC_RECOVERY_BUILD)
#include <JWPLC_GlobalPeripherals_Auto.h>
#else
#include <JWPLC_Display_Auto.h>
#endif
#endif
#else

#include <stdbool.h>
#include <stdint.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

#include "esp_arduino_version.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp8266-compat.h"
#include "soc/gpio_reg.h"

#include "stdlib_noniso.h"
#include "binary.h"
#include "extra_attr.h"

#include "pins_arduino.h"
#include "esp32-hal.h"

#define PI 3.1415926535897932384626433832795
#define HALF_PI 1.5707963267948966192313216916398
#define TWO_PI 6.283185307179586476925286766559
#define DEG_TO_RAD 0.017453292519943295769236907684886
#define RAD_TO_DEG 57.295779513082320876798154814105
#define EULER 2.718281828459045235360287471352

#define SERIAL 0x0
#define DISPLAY 0x1

#define LSBFIRST 0
#define MSBFIRST 1

// Interrupt Modes
#define RISING 0x01
#define FALLING 0x02
#define CHANGE 0x03
#define ONLOW 0x04
#define ONHIGH 0x05
#define ONLOW_WE 0x0C
#define ONHIGH_WE 0x0D

#define DEFAULT 1
#define EXTERNAL 0

#ifndef __STRINGIFY
#define __STRINGIFY(a) #a
#endif

// can't define max() / min() because of conflicts with C++
#define _min(a, b) ((a) < (b) ? (a) : (b))
#define _max(a, b) ((a) > (b) ? (a) : (b))
#define _abs(x) ((x) > 0 ? (x) : -(x)) // abs() comes from STL
#define constrain(amt, low, high) ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))
#define _round(x) ((x) >= 0 ? (long)((x) + 0.5) : (long)((x) - 0.5)) // round() comes from STL
#define radians(deg) ((deg) * DEG_TO_RAD)
#define degrees(rad) ((rad) * RAD_TO_DEG)
#define sq(x) ((x) * (x))

// ESP32xx runs FreeRTOS... disabling interrupts can lead to issues, such as Watchdog Timeout
#define sei() portENABLE_INTERRUPTS()
#define cli() portDISABLE_INTERRUPTS()
#define interrupts() sei()
#define noInterrupts() cli()

#define clockCyclesPerMicrosecond() ((long int)getCpuFrequencyMhz())
#define clockCyclesToMicroseconds(a) ((a) / clockCyclesPerMicrosecond())
#define microsecondsToClockCycles(a) ((a) * clockCyclesPerMicrosecond())

#define lowByte(w) ((uint8_t)((w) & 0xff))
#define highByte(w) ((uint8_t)((w) >> 8))

#define bitRead(value, bit) (((value) >> (bit)) & 0x01)
#define bitSet(value, bit) ((value) |= (1UL << (bit)))
#define bitClear(value, bit) ((value) &= ~(1UL << (bit)))
#define bitToggle(value, bit) ((value) ^= (1UL << (bit)))
#define bitWrite(value, bit, bitvalue) ((bitvalue) ? bitSet(value, bit) : bitClear(value, bit))

// avr-libc defines _NOP() since 1.6.2
#ifndef _NOP
#define _NOP()               \
  do                         \
  {                          \
    __asm__ volatile("nop"); \
  } while (0)
#endif

#define bit(b) (1UL << (b))
#define _BV(b) (1UL << (b))

#define digitalPinToTimer(pin) (0)
#define analogInPinToBit(P) (P)
#if SOC_GPIO_PIN_COUNT <= 32
#define digitalPinToPort(pin) (0)
#define digitalPinToBitMask(pin) (1UL << digitalPinToGPIONumber(pin))
#define portOutputRegister(port) ((volatile uint32_t *)GPIO_OUT_REG)
#define portInputRegister(port) ((volatile uint32_t *)GPIO_IN_REG)
#define portModeRegister(port) ((volatile uint32_t *)GPIO_ENABLE_REG)
#elif SOC_GPIO_PIN_COUNT <= 64
#define digitalPinToPort(pin) ((digitalPinToGPIONumber(pin) > 31) ? 1 : 0)
#define digitalPinToBitMask(pin) (1UL << (digitalPinToGPIONumber(pin) & 31))
#define portOutputRegister(port) ((volatile uint32_t *)((port) ? GPIO_OUT1_REG : GPIO_OUT_REG))
#define portInputRegister(port) ((volatile uint32_t *)((port) ? GPIO_IN1_REG : GPIO_IN_REG))
#define portModeRegister(port) ((volatile uint32_t *)((port) ? GPIO_ENABLE1_REG : GPIO_ENABLE_REG))
#else
#error SOC_GPIO_PIN_COUNT > 64 not implemented
#endif

#define NOT_A_PIN -1
#define NOT_A_PORT -1
#define NOT_AN_INTERRUPT -1
#define NOT_ON_TIMER 0

// some defines generic for all SoC moved from variants/board_name/pins_arduino.h
#define NUM_DIGITAL_PINS SOC_GPIO_PIN_COUNT // All GPIOs
#if SOC_ADC_PERIPH_NUM == 1
#define NUM_ANALOG_INPUTS (SOC_ADC_CHANNEL_NUM(0)) // Depends on the SoC (ESP32C6, ESP32H2, ESP32C2, ESP32P4)
#elif SOC_ADC_PERIPH_NUM == 2
#define NUM_ANALOG_INPUTS (SOC_ADC_CHANNEL_NUM(0) + SOC_ADC_CHANNEL_NUM(1)) // Depends on the SoC (ESP32, ESP32S2, ESP32S3, ESP32C3)
#endif
#define EXTERNAL_NUM_INTERRUPTS NUM_DIGITAL_PINS // All GPIOs
#define analogInputToDigitalPin(p) (((p) < NUM_ANALOG_INPUTS) ? (analogChannelToDigitalPin(p)) : -1)
#define digitalPinToInterrupt(p) ((((uint8_t)digitalPinToGPIONumber(p)) < NUM_DIGITAL_PINS) ? (p) : NOT_AN_INTERRUPT)
#define digitalPinHasPWM(p) (((uint8_t)digitalPinToGPIONumber(p)) < NUM_DIGITAL_PINS)

typedef bool boolean;
typedef uint8_t byte;
typedef unsigned int word;

#ifdef __cplusplus
void setup(void);
void loop(void);
void loop1(void);

#if defined(JWPLC_BASIC)

#include "jwplc_peripherals.h"

// Restricciones de programación del JWPLC Basic (alpha.17). Cuando el pin es una
// constante (I0_0, Q0_3, 27...) el error sale al compilar; cuando es una variable
// (I0_X[i]) lo atrapa el core en tiempo de ejecución y lo ignora con un aviso.
// __builtin_constant_p dentro de static_assert lo resuelve el compilador también
// con -O0, y para una variable vale false sin evaluar el resto de la condición.
constexpr bool jwplc_isInputPinValue(uint16_t pin)
{
  return (pin & 0xFF00u) == 0x2200u && (pin & 0x00FFu) <= 7u;
}

constexpr bool jwplc_isOutputPinValue(uint16_t pin)
{
  return (pin & 0xFF00u) == 0x2200u && (pin & 0x00FFu) >= 8u && (pin & 0x00FFu) <= 23u;
}

constexpr bool jwplc_isEnablePinValue(uint16_t pin)
{
  return pin == (uint16_t)EN_IO;
}

#define JWPLC_PIN_IS_CONST(pin) __builtin_constant_p((uint16_t)(pin))

#if defined(JWPLC_BASIC_V3)
// v3 (A22-15): todos los GPIO del ESP32-S3 son internos de la placa. jwplc_pinMask() da, según el archivo que escribe la
// llamada (__FILE__, así vale también para lo que está en un .h), los GPIO que puede tocar: el core y las JWPLC_* todos, cada
// librería de apoyo solo los suyos y el sketch, los ejemplos y las librerías ajenas ninguno.
#include "jwplc_pin_guard.h"

constexpr char jwplc_pathChar(char c)
{
  return c == '\\' ? '/' : c;
}

constexpr bool jwplc_pathHas(const char *path, const char *piece)
{
  for (; *path != '\0'; ++path)
  {
    const char *a = path;
    const char *b = piece;
    while (*b != '\0' && jwplc_pathChar(*a) == *b)
    {
      ++a;
      ++b;
    }
    if (*b == '\0')
      return true;
  }
  return false;
}

constexpr uint64_t jwplc_pinMask(const char *file)
{
#if defined(ARDUINO_CORE_BUILD) || defined(JWPLC_RECOVERY_BUILD)
  return ~0ULL;
#else
  if (jwplc_pathHas(file, "/examples/"))
    return 0;
  if (jwplc_pathHas(file, "/cores/jwcontrol") || jwplc_pathHas(file, "/libraries/JWPLC_"))
    return ~0ULL;
  if (jwplc_pathHas(file, "/libraries/JW_MatrixButtons/")) // filas y columnas de la botonera
    return (1ULL << 1) | (1ULL << 2) | (1ULL << 4) | (1ULL << 5) | (1ULL << 6);
  if (jwplc_pathHas(file, "/libraries/JW_SD/")) // detección de tarjeta
    return 1ULL << 3;
  if (jwplc_pathHas(file, "/libraries/Adafruit_BusIO/")) // CS de la FRAM
    return 1ULL << 36;
  return 0;
#endif
}

constexpr bool jwplc_isForbiddenGpio(uint16_t pin, uint64_t mask)
{
  return pin < JWPLC_GPIO_COUNT && ((mask >> pin) & 1u) == 0;
}

// Dentro de __extension__({ }): error si el pin es una constante prohibida. Deja jwplc_p (pin) y jwplc_ok (se permite).
#define JWPLC_PIN_GUARD(pin, fn)                                                                    \
    constexpr uint64_t jwplc_m = jwplc_pinMask(__FILE__);                                           \
    static_assert(!(JWPLC_PIN_IS_CONST(pin) && jwplc_isForbiddenGpio((uint16_t)(pin), jwplc_m)),    \
                  "JWPLC Basic v3: ese GPIO es interno de la placa; use I0_x, Q0_x o AI0_x");       \
    const uint16_t jwplc_p = (uint16_t)(pin);                                                       \
    const bool jwplc_ok = !jwplc_isForbiddenGpio(jwplc_p, jwplc_m) || jwplcPinReject(jwplc_p, fn)

// PWM por LEDC: solo la luz de la pantalla y el buzzer, y solo desde el package (el sketch usa JWPLC_Buzzer).
#define ledcAttach(pin, ...) __extension__({ JWPLC_PIN_GUARD(pin, "ledcAttach()"); jwplc_ok ? ledcAttach((uint8_t)jwplc_p, __VA_ARGS__) : false; })
#define ledcAttachChannel(pin, ...) __extension__({ JWPLC_PIN_GUARD(pin, "ledcAttachChannel()"); jwplc_ok ? ledcAttachChannel((uint8_t)jwplc_p, __VA_ARGS__) : false; })
#define ledcWrite(pin, ...) __extension__({ JWPLC_PIN_GUARD(pin, "ledcWrite()"); jwplc_ok ? ledcWrite((uint8_t)jwplc_p, __VA_ARGS__) : false; })
#define ledcWriteTone(pin, ...) __extension__({ JWPLC_PIN_GUARD(pin, "ledcWriteTone()"); jwplc_ok ? ledcWriteTone((uint8_t)jwplc_p, __VA_ARGS__) : 0u; })
#define ledcWriteNote(pin, ...) __extension__({ JWPLC_PIN_GUARD(pin, "ledcWriteNote()"); jwplc_ok ? ledcWriteNote((uint8_t)jwplc_p, __VA_ARGS__) : 0u; })
#define ledcChangeFrequency(pin, ...) __extension__({ JWPLC_PIN_GUARD(pin, "ledcChangeFrequency()"); jwplc_ok ? ledcChangeFrequency((uint8_t)jwplc_p, __VA_ARGS__) : 0u; })
#define ledcOutputInvert(pin, ...) __extension__({ JWPLC_PIN_GUARD(pin, "ledcOutputInvert()"); jwplc_ok ? ledcOutputInvert((uint8_t)jwplc_p, __VA_ARGS__) : false; })
#define ledcFade(pin, ...) __extension__({ JWPLC_PIN_GUARD(pin, "ledcFade()"); jwplc_ok ? ledcFade((uint8_t)jwplc_p, __VA_ARGS__) : false; })
#define ledcDetach(pin) __extension__({ JWPLC_PIN_GUARD(pin, "ledcDetach()"); jwplc_ok ? ledcDetach((uint8_t)jwplc_p) : false; })
#else
#define JWPLC_PIN_GUARD(pin, fn)                 \
    const uint16_t jwplc_p = (uint16_t)(pin);    \
    const bool jwplc_ok = true
#endif

#undef pinMode
#define pinMode(pin, mode)                                                                     \
  __extension__({                                                                              \
    JWPLC_PIN_GUARD(pin, "pinMode()");                                                         \
    static_assert(!(JWPLC_PIN_IS_CONST(pin) && jwplc_isEnablePinValue((uint16_t)(pin))),       \
                  "JWPLC Basic: GPIO27 es EN_IO (habilita los reles) y lo maneja el core");    \
    static_assert(!(JWPLC_PIN_IS_CONST(pin) && __builtin_constant_p(mode) &&                   \
                    jwplc_isInputPinValue((uint16_t)(pin)) && (mode) == OUTPUT),               \
                  "JWPLC Basic: I0_x es una entrada; pinMode(I0_x, OUTPUT) no se permite");    \
    static_assert(!(JWPLC_PIN_IS_CONST(pin) && __builtin_constant_p(mode) &&                   \
                    jwplc_isOutputPinValue((uint16_t)(pin)) && (mode) != OUTPUT),              \
                  "JWPLC Basic: Q0_x es una salida; pinMode(Q0_x, INPUT) no se permite");      \
    if (jwplc_ok)                                                                              \
      jwplc_pinMode(jwplc_p, (mode));                                                          \
  })

#undef digitalWrite
#define digitalWrite(pin, val)                                                                 \
  __extension__({                                                                              \
    JWPLC_PIN_GUARD(pin, "digitalWrite()");                                                    \
    static_assert(!(JWPLC_PIN_IS_CONST(pin) && jwplc_isEnablePinValue((uint16_t)(pin))),       \
                  "JWPLC Basic: GPIO27 es EN_IO (habilita los reles) y lo maneja el core");    \
    static_assert(!(JWPLC_PIN_IS_CONST(pin) && jwplc_isInputPinValue((uint16_t)(pin))),        \
                  "JWPLC Basic: I0_x es una entrada; digitalWrite() solo acepta salidas Q0_x"); \
    if (jwplc_ok)                                                                              \
      jwplc_digitalWrite(jwplc_p, (val));                                                      \
  })

#undef digitalRead
#if defined(JWPLC_BASIC_V3)
#define digitalRead(pin) __extension__({ JWPLC_PIN_GUARD(pin, "digitalRead()"); jwplc_ok ? jwplc_digitalRead(jwplc_p) : LOW; })
#else
#define digitalRead(pin) jwplc_digitalRead((uint16_t)(pin))
#endif

#undef digitalReadBlock
#define digitalReadBlock(pins) \
  jwplc_digitalReadBlock((pins), (uint8_t)(sizeof(pins) / sizeof((pins)[0])))

#undef digitalWriteBlock
#define digitalWriteBlock(pins, bitmap) \
  jwplc_digitalWriteBlock((pins), (uint8_t)(sizeof(pins) / sizeof((pins)[0])), (uint8_t)(bitmap))

#if defined(JWPLC_BASIC_V3)
// v3 (A22): AI0_0..AI0_3 son las entradas analógicas aisladas de la Bottom (ADS1115). analogRead(AI0_x) da la
// escala S7 (27648 = 10 V) y analogReadMilliVolts(AI0_x) los mV del borne; otro pin va al ADC del ESP32-S3.
#include "peripherals/include/jwplc_analog.h"
// Identidad de fábrica (variante 0/2/4 AI, serie y revisiones de Top y Bottom): JWPLC_Identity.
#include "peripherals/include/jwplc_identity.h"
// Carga por USB protegida con el PIN y nombre del programa (A22-16). JWPLC_SKETCH lo pone boards.txt con el nombre del sketch;
// la definición es débil porque este archivo entra también en las demás pestañas y librerías, todas con el mismo valor.
#include "peripherals/include/jwplc_usb_guard.h"
#if defined(JWPLC_BASIC_V3) && defined(JWPLC_SKETCH) && !defined(ARDUINO_CORE_BUILD)
extern "C"
{
extern const char jwplcSketchName[] __attribute__((weak));
const char jwplcSketchName[] = JWPLC_SKETCH;
}
#endif
#undef analogRead
#define analogRead(pin) __extension__({ JWPLC_PIN_GUARD(pin, "analogRead()"); (uint16_t)(jwplc_ok ? jwplc_analogRead(jwplc_p) : 0); })
#undef analogReadMilliVolts
#define analogReadMilliVolts(pin) __extension__({ JWPLC_PIN_GUARD(pin, "analogReadMilliVolts()"); (uint32_t)(jwplc_ok ? jwplc_analogReadMilliVolts(jwplc_p) : 0); })
#endif

#endif

// The default is using Real Hardware random number generator
// But when randomSeed() is called, it turns to Psedo random
// generator, exactly as done in Arduino mainstream
long random(long);
long random(long, long);
// Calling randomSeed() will make random()
// using pseudo random like in Arduino
void randomSeed(unsigned long);
// Allow the Application to decide if the random generator
// will use Real Hardware random generation (true - default)
// or Pseudo random generation (false) as in Arduino MainStream
void useRealRandomGenerator(bool useRandomHW);
#endif
long map(long, long, long, long, long);

#ifdef __cplusplus
extern "C"
{
#endif

  void init(void);
  void initVariant(void);
  void initArduino(void);

  unsigned long pulseIn(uint8_t pin, uint8_t state, unsigned long timeout);
  unsigned long pulseInLong(uint8_t pin, uint8_t state, unsigned long timeout);

  uint8_t shiftIn(uint8_t dataPin, uint8_t clockPin, uint8_t bitOrder); // codespell:ignore shiftin
  void shiftOut(uint8_t dataPin, uint8_t clockPin, uint8_t bitOrder, uint8_t val);

#ifdef __cplusplus
}

#include <algorithm>
#include <cmath>

#include "WCharacter.h"
#include "WString.h"
#include "Stream.h"
#include "Printable.h"
#include "Print.h"
#include "IPAddress.h"
#include "Client.h"
#include "Server.h"
#include "Udp.h"
#include "HardwareSerial.h"
#include "Esp.h"
#include "freertos_stats.h"

// Use float-compatible stl abs() and round(), we don't use Arduino macros to avoid issues with the C++ libraries
using std::abs;
// picolibc declares isinf/isnan as C functions (int isinf(double)) in math.h
// which conflicts with C++ std:: versions. picolibc also provides them as
// __builtin_* macros, so the using declarations are not needed.
#if !defined(__PICOLIBC__)
using std::isinf;
using std::isnan;
#endif
using std::max;
using std::min;
using std::round;

uint16_t makeWord(uint16_t w);
uint16_t makeWord(uint8_t h, uint8_t l);

#define word(...) makeWord(__VA_ARGS__)

size_t getArduinoLoopTaskStackSize(void);
#define SET_LOOP_TASK_STACK_SIZE(sz)   \
  size_t getArduinoLoopTaskStackSize() \
  {                                    \
    return sz;                         \
  }

#define ESP32_USB_MIDI_DEFAULT_NAME "TinyUSB MIDI"
/**
 * @brief Set the current device name
 * 1. Name set via constructor (if any)
 * 2. Name set via SET_USB_MIDI_DEVICE_NAME() macro (if defined)
 * 3. Default name "TinyUSB MIDI"
 * If device name is set as "", it will be ignored
 */
#define SET_USB_MIDI_DEVICE_NAME(name)      \
  const char *getUSBMIDIDefaultDeviceName() \
  {                                         \
    if (!name || strlen(name) == 0)         \
    {                                       \
      return ESP32_USB_MIDI_DEFAULT_NAME;   \
    }                                       \
    return name;                            \
  }

bool shouldPrintChipDebugReport(void);
#define ENABLE_CHIP_DEBUG_REPORT        \
  bool shouldPrintChipDebugReport(void) \
  {                                     \
    return true;                        \
  }

// macro SET_TIME_BEFORE_STARTING_SKETCH_MS(time_ms) can set a time in milliseconds
// before the sketch would start its execution. It gives the user time to open the Serial Monitor
uint64_t getArduinoSetupWaitTime_ms(void);
#define SET_TIME_BEFORE_STARTING_SKETCH_MS(time_ms) \
  uint64_t getArduinoSetupWaitTime_ms()             \
  {                                                 \
    return (time_ms);                               \
  }

// allows user to bypass esp_spiram_test()
bool esp_psram_extram_test(void);
#define BYPASS_SPIRAM_TEST(bypass)    \
  bool testSPIRAM(void)               \
  {                                   \
    if (bypass)                       \
      return true;                    \
    else                              \
      return esp_psram_extram_test(); \
  }

unsigned long pulseIn(uint8_t pin, uint8_t state, unsigned long timeout = 1000000L);
unsigned long pulseInLong(uint8_t pin, uint8_t state, unsigned long timeout = 1000000L);

extern "C" bool getLocalTime(struct tm *info, uint32_t ms = 5000);
extern "C" void configTime(long gmtOffset_sec, int daylightOffset_sec, const char *server1, const char *server2 = nullptr, const char *server3 = nullptr);
extern "C" void configTzTime(const char *tz, const char *server1, const char *server2 = nullptr, const char *server3 = nullptr);

void setToneChannel(uint8_t channel = 0);
void tone(uint8_t _pin, unsigned int frequency, unsigned long duration = 0);
void noTone(uint8_t _pin);

#if defined(JWPLC_BASIC) && !defined(ARDUINO_CORE_BUILD) && (__INCLUDE_LEVEL__ <= 1)
#if defined(JWPLC_TFT_ESPI_DIAGNOSTIC_NO_DISPLAY_AUTOLOAD) || defined(JWPLC_RECOVERY_BUILD)
// Gate diagnostico H3E.1D: conserva el autoload de perifericos globales,
// pero evita enlazar JWPLC_Display/Adafruit para permitir un unico owner
// fisico de la TFT durante la calificacion de TFT_eSPI.
// JWPLC_RECOVERY_BUILD (A21, particion factory): mismo autoload reducido; la
// recuperacion dibuja con JWPLC_TFT y no necesita el motor de UI.
// El autoload normal permanece sin cambios cuando la macro no esta definida.
#include <JWPLC_GlobalPeripherals_Auto.h>
#else
#include <JWPLC_Display_Auto.h>
#endif
#endif

#endif /* __cplusplus */

// must be applied last as it overrides some of the above
#include "io_pin_remap.h"

#endif /* JWPLC_LIBRARY_DISCOVERY_PHASE */

#endif /* _ESP32_CORE_ARDUINO_H_ */
