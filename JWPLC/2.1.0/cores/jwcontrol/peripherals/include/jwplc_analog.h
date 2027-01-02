#ifndef JWPLC_ANALOG_H
#define JWPLC_ANALOG_H

// Entradas analógicas de la JWPLC Basic v3: ADS1115 aislado (ISO1540) en la Bottom, I2C 0x48.
// Hoja AI_Cuad (ALTIUM v3.0.0): 4 canales 0–12,3 V (divisor 100k/20k); 4–20 mA con shunt externo
// (500 Ω por defecto, 20 mA = 10 V; con 250 Ω, 5 V). El ADS1115 va siempre en ±2,048 V: la calibración de tensión
// vale también para corriente.
//
// AI0_0..AI0_3 = primera a cuarta entrada del borne AI = señales AI_B2, AI_A2, AI_B1, AI_A1 = AIN3..AIN0 del
// ADS1115 (al revés que el chip; medido en placa el 30/12). Con 2 AI: AI0_0 y AI0_1 = AIN3 y AIN2.
//
// El core convierte en segundo plano (jwplcSystemTask): un canal cada 5 ms a 250 SPS, o sea cada entrada se
// muestrea cada 20 ms. Cada muestra pasa por un promedio móvil (filtro por canal, como el S7-1200).
//
// Uso desde el sketch (solo «.»):
//   JWPLC_AI.mode(AI0_1, AI_4_20MA);  JWPLC_AI.shunt(AI0_1, AI_SHUNT_250);  JWPLC_AI.filter(AI0_1, AI_FILTER_MEDIUM);
//   JWPLC_AI.scale(AI0_1, 0.0, 10.0);  JWPLC_AI.value(AI0_1);  JWPLC_AI.fault(AI0_1);
// analogRead(AI0_x) = JWPLC_AI.read(AI0_x) (escala S7, 27648 = 100 %) y analogReadMilliVolts(AI0_x) = mV del borne.

#include <stdint.h>
#include <stdbool.h>

#define JWPLC_AI_CHANNELS 4
#define JWPLC_AI_PIN_BASE 0x4800u  // 0x48 = dirección I2C del ADS1115; byte bajo = canal

// Modo de medida
#define AI_0_10V  0
#define AI_0_20MA 1
#define AI_4_20MA 2

// Filtro (promedio móvil de N muestras de 20 ms, como el alisado del S7-1200)
#define AI_FILTER_NONE 0  // 1 muestra
#define AI_FILTER_LOW   1  // 4 muestras (~80 ms), por defecto
#define AI_FILTER_MEDIUM   2  // 16 muestras (~320 ms)
#define AI_FILTER_HIGH  3  // 32 muestras (~640 ms)

// Rechazo del ruido de la red eléctrica, común a todas las entradas (comparten el ADS1115). Con 60 o 50 Hz un temporizador
// arranca 8 conversiones repartidas en un ciclo de red (4 por entrada con 2 AI, 2 con 4 AI) y cada muestra del filtro es el
// promedio de un ciclo completo: los 60 (o 50) Hz se anulan. Con AI_MAINS_FAST las conversiones van una tras otra, sin sincronizar.
#define AI_MAINS_FAST 0
#define AI_MAINS_60HZ 1
#define AI_MAINS_50HZ 2
// De fábrica. Provisional: AI_MAINS_FAST hasta medir el modo sincronizado en placa; después, AI_MAINS_60HZ (aprobado 31/12).
#ifndef JWPLC_AI_MAINS_DEFAULT
#define JWPLC_AI_MAINS_DEFAULT AI_MAINS_FAST
#endif

// Estado de la entrada
#define AI_OK            0
#define AI_NO_MODULE    1  // no responde el ADS1115 (Bottom v3 ausente) o aún sin muestras
// Shunts de corriente habituales (JWPLC_AI.shunt); se puede pasar también el valor medido, con decimales.
#define AI_SHUNT_250 250.0f
#define AI_SHUNT_500 500.0f
#define AI_OPEN_LOOP  2  // 4–20 mA por debajo de 3,8 mA (NE43): cable cortado o sin shunt
#define AI_OVERRANGE    3  // > 20,5 mA (NE43) o tensión desde 12,00 V (el ADC llega a 12,288 V)

// Calibración de cada entrada (CONFIG › AJUSTES DEL PLC › ENTRADAS ANALOGICAS › CALIBRAR). Una tabla para tensión y otra para corriente por
// canal, con los puntos que se pudieron generar: 0-2-4-6-8-10 V o 0-4-8-12-16-20 mA. Entre dos puntos registrados se
// interpola; fuera de ellos sigue la recta de los dos más cercanos. Con un solo punto se corrige el desvío y sin puntos vale el
// cálculo de fábrica. La tabla de corriente vale solo para el shunt con el que se tomó. Se guarda en la NVS ("jwcal").
#define JWPLC_AI_CAL_POINTS 6
#define JWPLC_AI_CAL_V  0
#define JWPLC_AI_CAL_MA 1
#define JWPLC_AI_CAL_MIN_POINTS 2 // con uno solo se corrige el desvío pero no la ganancia: no se guarda ni se aplica

typedef struct
{
    uint8_t  mask;                       // bit i = punto i registrado
    uint8_t  reserved;
    uint16_t shunt;                      // Ω al registrar (solo corriente)
    int32_t  real[JWPLC_AI_CAL_POINTS];  // valor real: mV o µA
    int32_t  raw[JWPLC_AI_CAL_POINTS];   // lo que midió el ADC: µV del borne sin corregir
} JWPLC_AICalTable;

// Lo que elige CONFIG › AJUSTES DEL PLC › ENTRADAS ANALOGICAS. NVS, espacio propio «jwai», clave «cfg»: no comparte nada con la calibración («jwcal»).
typedef struct
{
    uint8_t mains;                      // AI_MAINS_*
    uint8_t filter[JWPLC_AI_CHANNELS];  // AI_FILTER_*
} JWPLC_AIConfig;

#ifdef __cplusplus
extern "C" {
#endif

// Uso interno de CONFIG: lo guardado (o lo de fábrica), guardar y aplicar, y si el programa fijó el valor (manda el programa).
void jwplcAnalogConfigGet(JWPLC_AIConfig *out);
bool jwplcAnalogConfigSave(const JWPLC_AIConfig *cfg);
bool jwplcAnalogMainsFixed(void);
bool jwplcAnalogFilterFixed(uint8_t channel);
// Shunt de una entrada en Ω (el vigente lo da JWPLC_AI.shunt()): guardarlo («jwai», clave «shunt») y si lo fijó el programa.
bool jwplcAnalogShuntSave(uint8_t channel, float ohm);
bool jwplcAnalogShuntFixed(uint8_t channel);
// mA que da una tensión del borne sin tabla de corriente: calibración de tensión y el shunt exacto, como los lee el programa.
float jwplcAnalogShuntMilliamps(uint8_t channel, int32_t uv);

// Uso interno de CONFIG (JWPLC_SysScreen).
// Media y variación pico a pico (µV del borne, sin corregir) de los últimos 640 ms. false si faltan muestras.
bool jwplcAnalogCalSample(uint8_t channel, int32_t *uv, int32_t *peakToPeak);
// Tabla vigente: la del usuario o, si no hay (o es de otro shunt), la de fábrica.
void jwplcAnalogCalGet(uint8_t channel, uint8_t kind, JWPLC_AICalTable *out);
bool jwplcAnalogCalIsFactory(uint8_t channel, uint8_t kind);  // la vigente es la de fábrica
bool jwplcAnalogCalHasFactory(uint8_t channel, uint8_t kind);
bool jwplcAnalogCalSave(uint8_t channel, uint8_t kind, const JWPLC_AICalTable *table);  // tabla del usuario; mask = 0 la borra
// Solo la herramienta de fábrica de JW Control: guarda las tablas vigentes como calibración de fábrica y borra las del
// usuario. Las entradas sin puntos conservan su tabla de fábrica anterior. false si no hay nada que guardar o falla la NVS.
bool jwplcAnalogCalSetFactory(void);
// Solo herramientas de JW Control (Identidad_V3 y el grabador): leer la tabla de fábrica o la del usuario de una entrada, y
// devolver a la placa una tabla de fábrica guardada en el registro de equipos. false si no hay o falla la NVS.
bool jwplcAnalogCalGetStored(uint8_t channel, uint8_t kind, bool factory, JWPLC_AICalTable *out);
bool jwplcAnalogCalWriteFactory(uint8_t channel, uint8_t kind, const JWPLC_AICalTable *table);
static inline uint8_t jwplcAnalogCalCount(const JWPLC_AICalTable *table)
{
    return (uint8_t)__builtin_popcount(table->mask);
}
int32_t jwplcAnalogCalApply(const JWPLC_AICalTable *table, uint8_t kind, uint16_t shunt, int32_t uv);
uint16_t jwplcAnalogShunt(uint8_t channel);

static inline bool jwplc_isAnalogPinValue(uint16_t pin)
{
    return (pin & 0xFF00u) == JWPLC_AI_PIN_BASE && (pin & 0x00FFu) < JWPLC_AI_CHANNELS;
}

// Servicio del core (jwplcSystemTask). No bloquea: como máximo una lectura y un arranque de conversión I2C.
void jwplcAnalogTick(void);

// Wrappers de analogRead()/analogReadMilliVolts() (Arduino.h): AI0_x va al ADS1115 y cualquier otro pin al ADC
// del ESP32-S3.
uint16_t jwplc_analogRead(uint16_t pin);
uint32_t jwplc_analogReadMilliVolts(uint16_t pin);

#ifdef __cplusplus
}

class JWPLC_AIClass
{
public:
    // Configuración por entrada (AI0_0..AI0_3, o 0..3).
    void mode(uint16_t entrada, uint8_t modo);
    uint8_t mode(uint16_t entrada);        // modo configurado (AI_0_10V por defecto)
    // Shunt de corriente en Ω: AI_SHUNT_250, AI_SHUNT_500 o el valor medido con el multímetro (p. ej. 249.6).
    void shunt(uint16_t entrada, float ohm);        // si el programa lo fija, CONFIG no lo cambia
    float shunt(uint16_t entrada);                  // el vigente (500 si nadie lo cambió)
    void filter(uint16_t entrada, uint8_t filtro);  // si el programa lo fija, CONFIG no lo cambia
    uint8_t filter(uint16_t entrada);
    void mains(uint8_t red);                        // AI_MAINS_60HZ, AI_MAINS_50HZ o AI_MAINS_FAST, para todas las entradas
    uint8_t mains();
    void scale(uint16_t entrada, float minimo, float maximo);

    // Lecturas.
    long  read(uint16_t entrada);          // escala S7: 0..27648 = 0..100 % del rango (hasta 32767)
    float value(uint16_t entrada);         // en las unidades de scale() (por defecto 0..100 %)
    float volts(uint16_t entrada);         // tensión en el borne
    float milliamps(uint16_t entrada);     // corriente por el shunt
    long  millivolts(uint16_t entrada);
    uint8_t fault(uint16_t entrada);       // AI_OK, AI_NO_MODULE, AI_OPEN_LOOP, AI_OVERRANGE
    bool  present();                       // el ADS1115 responde
    bool  calibrated(uint16_t entrada);    // tiene calibración para su modo y su shunt
};

extern JWPLC_AIClass JWPLC_AI;
#endif

#endif // JWPLC_ANALOG_H
