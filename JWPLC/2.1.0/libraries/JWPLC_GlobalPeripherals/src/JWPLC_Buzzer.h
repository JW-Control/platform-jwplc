#ifndef JWPLC_BUZZER_H
#define JWPLC_BUZZER_H

#include <Arduino.h>

// =====================================================
// Buzzer integrado del JWPLC Basic (v2: GPIO26 · v3: IO7)
// =====================================================
// Objeto global JWPLC_Buzzer, disponible sin declararlo en el sketch.
// Todo es NO bloqueante: tone(), beep(), chord() y play() vuelven de
// inmediato y un esp_timer pasa de nota cuando toca. No hace falta llamar a
// ningún service() en loop() ni usar delay().
//
// Uso típico (en setup()):
//
//   JWPLC_Buzzer.setVolume(32);          // 0 = mudo ... 255 = máximo
//   JWPLC_Buzzer.beep();                 // pitido corto
//
// Volumen (duty PWM de 8 bits, misma escala que los ejemplos Tetris/Flappy):
//   0 apagado · 16 muy bajo · 32 bajo · 48 medio-bajo · 64 medio
//   96 medio-alto · 128 fuerte · 255 máximo
//
// Varias notas a la vez (hasta 4 voces):
//
//   JWPLC_Buzzer.chord(500, 262, 330, 392);   // acorde Do mayor, 500 ms
//   JWPLC_Buzzer.play(MELODIA, BAJO);         // dos voces que arrancan juntas
//   JWPLC_Buzzer.play(MELODIA, BAJO, ACORDE, true);   // tres voces en bucle
//
// Cada voz es un arreglo de JWPLC_BuzzerNote como el de una melodía normal.
// Un buzzer genera una sola onda, así que hay dos formas de oír varias notas:
//
//   JWPLC_BUZZER_ARPEGGIO (de fábrica en la v2): cambia de nota cada 20 ms
//     (setArpeggioMs). Suena "a consola de 8 bits". No gasta CPU.
//   JWPLC_BUZZER_MIX (de fábrica en la v3): mezcla real. Suma las ondas 16 000 veces por segundo y
//     las saca como PWM de 78 kHz; la bobina del buzzer filtra el PWM y suenan
//     las notas juntas. Usa un temporizador y una interrupción en el núcleo 0
//     solo mientras suena (el núcleo de loop() no se toca).
//
// Un tone()/beep()/chord() durante una melodía la tapa mientras dura; la
// melodía sigue su curso por debajo (sus voces no pierden el compás).

#define JWPLC_HAS_BUZZER_API 1
#define JWPLC_HAS_BUZZER_VOICES 1

// Voces simultáneas que admite play() y chord().
#define JWPLC_BUZZER_VOICES 4

struct JWPLC_BuzzerNote
{
    uint16_t freq;  // Hz; 0 = silencio
    uint16_t durMs; // duración total de la nota (incluye el corte final)
};

// Cómo suenan varias notas a la vez (setMode).
enum JWPLC_BuzzerMode : uint8_t
{
    JWPLC_BUZZER_ARPEGGIO = 0, // una nota a la vez, rotando rápido
    JWPLC_BUZZER_MIX = 1       // mezcla real por PWM rápido
};

class JWPLC_BuzzerClass
{
public:
    // Volumen 0..255 (0 = mudo). Se puede llamar antes del primer sonido.
    void setVolume(uint8_t level);
    uint8_t volume() const;

    // Silencio global sin perder el volumen configurado.
    void setEnabled(bool enabled);
    bool enabled() const;

    // Varias notas a la vez: JWPLC_BUZZER_MIX (de fábrica en la v3) o JWPLC_BUZZER_ARPEGGIO (v2).
    void setMode(JWPLC_BuzzerMode mode);
    JWPLC_BuzzerMode mode() const;

    // Arpegio: ms que suena cada nota antes de pasar a la siguiente (10..60, 20 por defecto).
    void setArpeggioMs(uint8_t ms);
    uint8_t arpeggioMs() const;

    // Nota única no bloqueante. durMs = 0 suena hasta stop().
    bool tone(uint16_t freq, uint16_t durMs);

    // Pitido corto (2 kHz por defecto).
    bool beep(uint16_t durMs = 60, uint16_t freq = 2000);

    // Acorde de 2 a 4 notas a la vez (Hz; 0 = sin nota). durMs = 0 suena hasta stop().
    bool chord(uint16_t durMs, uint16_t freq1, uint16_t freq2, uint16_t freq3 = 0, uint16_t freq4 = 0);

    // Melodía no bloqueante. notes debe seguir vivo mientras suene (const
    // global o static). speedPercent: 100 normal, 80 más lento, 120 más rápido.
    // Cada nota suena el 90 % de su duración y calla el 10 % restante.
    bool play(const JWPLC_BuzzerNote *notes, size_t count, bool loop = false, uint16_t speedPercent = 100);

    // Igual, sin contar las notas: JWPLC_Buzzer.play(MELODIA) o play(MELODIA, true).
    template <size_t A>
    bool play(const JWPLC_BuzzerNote (&v1)[A], bool loop = false, uint16_t speedPercent = 100)
    {
        return play(v1, A, loop, speedPercent);
    }

    // De 2 a 4 voces que arrancan juntas. Con loop, vuelven a empezar todas
    // cuando termina la más larga.
    template <size_t A, size_t B>
    bool play(const JWPLC_BuzzerNote (&v1)[A], const JWPLC_BuzzerNote (&v2)[B],
              bool loop = false, uint16_t speedPercent = 100)
    {
        const JWPLC_BuzzerNote *v[JWPLC_BUZZER_VOICES] = {v1, v2, nullptr, nullptr};
        const size_t n[JWPLC_BUZZER_VOICES] = {A, B, 0, 0};
        return playVoices(v, n, loop, speedPercent);
    }

    template <size_t A, size_t B, size_t C>
    bool play(const JWPLC_BuzzerNote (&v1)[A], const JWPLC_BuzzerNote (&v2)[B], const JWPLC_BuzzerNote (&v3)[C],
              bool loop = false, uint16_t speedPercent = 100)
    {
        const JWPLC_BuzzerNote *v[JWPLC_BUZZER_VOICES] = {v1, v2, v3, nullptr};
        const size_t n[JWPLC_BUZZER_VOICES] = {A, B, C, 0};
        return playVoices(v, n, loop, speedPercent);
    }

    template <size_t A, size_t B, size_t C, size_t D>
    bool play(const JWPLC_BuzzerNote (&v1)[A], const JWPLC_BuzzerNote (&v2)[B], const JWPLC_BuzzerNote (&v3)[C],
              const JWPLC_BuzzerNote (&v4)[D], bool loop = false, uint16_t speedPercent = 100)
    {
        const JWPLC_BuzzerNote *v[JWPLC_BUZZER_VOICES] = {v1, v2, v3, v4};
        const size_t n[JWPLC_BUZZER_VOICES] = {A, B, C, D};
        return playVoices(v, n, loop, speedPercent);
    }

    // Detiene la melodía y cualquier nota.
    void stop();

    bool isPlaying() const; // melodía en curso
    bool isBusy() const;    // melodía o nota sonando

    // Uso interno de play() con varias voces (las plantillas de arriba).
    bool playVoices(const JWPLC_BuzzerNote *const voices[JWPLC_BUZZER_VOICES],
                    const size_t counts[JWPLC_BUZZER_VOICES], bool loop, uint16_t speedPercent);
};

extern JWPLC_BuzzerClass JWPLC_Buzzer;

#endif // JWPLC_BUZZER_H
