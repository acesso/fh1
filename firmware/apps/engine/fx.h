// Effects over the battlefield, in world pixels: projectiles (arrows, thrown items, anything that flies from a
// point to a point in an arc), particles (bursts, rising sparkles, glows) and lightning from the sky.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "fart.h"

void fx_reset(void);
void fx_update(uint32_t dt_ms);
void fx_draw(const fart_t *art, uint16_t *px, int w, int h, int camx, int camy);
bool fx_busy(void);

// A projectile from (x0, y0) to (x1, y1) in ms, rising arc pixels at its middle. img: an image; rot: img is the
// first of 16 rotations and the projectile turns to follow its path (an arrow); spin: it tumbles (a thrown item).
// Returns its id; fx_landed(id) is true once it arrives.
int fx_shoot(int img, bool rot, bool spin, float x0, float y0, float x1, float y1, float arc, uint32_t ms);
bool fx_landed(int id);
// Sparks left behind by a projectile (an elemental arrow; with no image, a ball of light: a blast).
void fx_trail(int id, uint16_t c1, uint16_t c2);
// How a projectile looks besides its image: an ice needle (a bright streak along its path, no image), a tempest
// arrow (its image with fading after-images and two spirals of wind wound round its path).
enum { FX_PLAIN, FX_NEEDLE, FX_TEMPEST };
void fx_style(int id, int style);
// A rock spike bursting out of the ground at (x, y) (its foot), and sinking back: earth.
void fx_spike(float x, float y);
// A small whirlwind rising from (x, y), crackling: the tempest arrow's landing.
void fx_vortex(float x, float y);

// An animation from the art played once at (x, y) (its anchor there), over the scene: a hit's slash or burst, a
// spell's flames. mirror: flipped left to right; delay: ms before it starts. The battle waits for it (fx_busy).
void fx_play(const fart_anim_t *a, float x, float y, bool mirror, uint32_t delay_ms);

void fx_burst(float x, float y, uint16_t c1, uint16_t c2, int n, float speed);   // an explosion of sparks
void fx_sparkle(float x, float y, uint16_t c, int n);                            // sparkles rising (healing)
void fx_glow(float x, float y, uint16_t c);                                      // a few sparks around a point
void fx_bolt(float x, float y);                                                  // lightning striking (x, y)
// Decoration the battle does not wait for: a spark or two round (x, y) within r, each call (an Elemental's aura,
// an elemental weapon's glow). Kinds: rising (fire), dripping (water), dust (earth), swirling (air).
enum { FX_RISE, FX_DRIP, FX_DUST, FX_SWIRL };
void fx_aura(float x, float y, float r, uint16_t c1, uint16_t c2, int kind);

// Lights: a glow added over the scene round a point on the ground (a fire, a lantern), an ellipse r pixels wide
// (half as tall: the ground seen slanted), strength 0..255 at its middle, flickering if asked (a flame's). They stay
// until fx_reset or fx_light_off; fx_light_move follows the point (the view turned). Returns its id, or -1.
int fx_light(float x, float y, int r, uint16_t c, int strength, bool flicker);
void fx_light_move(int id, float x, float y);
void fx_light_off(int id);
// The same glow drawn now, at (x, y) on screen (for many lights at once: a town's windows at night), flickering as a
// flame's when flicker_seed is not 0 (each seed its own flicker).
void fx_glow_draw(uint16_t *px, int w, int h, int x, int y, int r, uint16_t c, int strength, uint32_t flicker_seed);
// Night over a frame: darker and bluer by level (0 none .. 256 full night: half the light left, never dark).
void fx_night(uint16_t *px, int w, int h, int level);

// The whole screen, for strong moments (a high spell, a boss landing): a flash to the negative that fades back, a
// wave running through the rows (heat, water), a shake (the camera's: fx_screen_offset, added to it while drawing).
// strength 1..3; each kind's newest call wins. fx_screen_apply draws the negative and the wave over a frame.
enum { FX_SCREEN_NEGATIVE, FX_SCREEN_WAVE, FX_SCREEN_SHAKE, FX_SCREENS };
void fx_screen(int kind, uint32_t ms, int strength);
void fx_screen_offset(int *dx, int *dy);
// Rumble (SDK 0.11): every local player's controller that has motors, weak (high, light) and strong (low, heavy)
// 0-255 for ms. A shake (fx_screen) rumbles by itself, by its strength, up to 1.5 s.
void fx_rumble(int weak, int strong, int ms);
void fx_screen_apply(uint16_t *px, int w, int h);
