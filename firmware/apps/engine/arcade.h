// What arcade games share: the pause menu, the end-of-run box, scores kept per user (player 1's user's eight best
// runs, in their saved state "arcade"), and the system's sounds for their moments (fh1_sound, SDK 0.15). Drawn with
// ui.h's boxes and menus over the game's last frame.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "ui.h"

#define ARCADE_RECORDS 8

// At the start: the engine's menus then sound as the system does (ui_sound goes to fh1_sound), and player 1's
// user's records are read.
void arcade_init(void);
// A game event's sound (FH1_SND_*: START, PAUSE, SCORE, LEVEL, WIN, LOSE, HIT, ERROR...).
void arcade_sound(int what);

// What the table keeps: points (more is better, the default) or times in milliseconds (less is better, shown as
// m:ss.cc): a race's lap, a level's run. Set once, before the first score.
enum { ARCADE_POINTS, ARCADE_TIME };
void arcade_kind(int kind);
// A score as the table shows it ("1234", "1:02.35"): the HUD's and the game's own screens'.
void arcade_format(int32_t score, char *out, int n);

// A run's score: kept when it is among player 1's user's eight best. ARCADE_BEST: their best yet; ARCADE_RECORD:
// in their table (0: neither). The user who plays may change between runs: the table follows them.
enum { ARCADE_RECORD = 1, ARCADE_BEST = 2 };
int arcade_score(int32_t score);
int32_t arcade_best(void);                      // 0: none yet
int arcade_records(int32_t out[ARCADE_RECORDS]);   // best first; how many

// The pause menu (Continue, Restart, Leave): open it when Start is pressed (the pause sound plays), give it each key
// pressed while it is open, draw it over the frame. arcade_pause_key: what was chosen (Start or yellow: continue).
enum { ARCADE_NONE, ARCADE_RESUME, ARCADE_RESTART, ARCADE_EXIT };
void arcade_pause_open(void);
bool arcade_paused(void);
int arcade_pause_key(int key);
void arcade_pause_draw(const ui_t *u, uint32_t now_ms);

// The end of a run: a box with the title (its colour), up to six lines (stats), the score with what arcade_score
// said of it, the user's best; hints: red again, yellow leave. arcade_end_key: ARCADE_RESTART, ARCADE_EXIT or
// ARCADE_NONE.
typedef struct {
    const char *title;
    uint32_t title_rgb;
    const char *lines[6];
    int n;
    int32_t score;
    int flags;                                  // arcade_score's
    const char *score_label;                    // what the score is ("Pontos", "Tempo" when NULL)
} arcade_end_t;
void arcade_end_draw(const ui_t *u, const arcade_end_t *e, uint32_t now_ms);
int arcade_end_key(int key);

// The user's table in a box with its top-left at (x, y), 0 for the middle of the screen (a title screen's).
void arcade_records_draw(const ui_t *u, int x, int y);

// The frame dimmed (behind a box).
void arcade_dim(const ui_t *u);
