// Tones for games that beeped: a buzzer's note (a frequency for some milliseconds), a slide, a melody, made into
// samples (22050 Hz, in PSRAM) and played through fh1_sfx_play, so a ported game keeps its sounds as they were.
// The same note asked again plays the same samples (kept: up to 32); tone_free at the game's end lets them go.
#pragma once
#include <stdint.h>

enum { TONE_SQUARE, TONE_PULSE, TONE_TRIANGLE, TONE_NOISE };

typedef struct { uint16_t hz, ms; } tone_note_t;      // hz 0: a rest

// The wave and loudness of what follows (square, 110 at first). volume 0..255 as fh1_sfx_play's.
void tone_set(int wave, uint8_t volume);
// A note (a buzzer's playSound(hz, ms)): the voice playing it, or -1.
int tone_play(int hz, int ms);
// A slide from hz0 to hz1.
int tone_slide(int hz0, int hz1, int ms);
// A melody as one sound, gap_ms of silence after each note (the notes stay apart). notes must stay put (a static
// table): it is how the melody is known again.
int tone_melody(const tone_note_t *notes, int n, int gap_ms);
// Everything stopped and let go (at the game's end, from its closed callback).
void tone_free(void);
