// A battle in a realm: the party (up to three heroes) against the battle's creatures, turn by turn. Damage: the
// hero's level plus its weapon's roll (doubled against the element its weapon beats), less the defence.
// Choosing: D-pad cursor, X / Y next / previous hero, A a hero's menu, Start the battle menu.
#include "game.h"
#include "fx.h"
#include "portal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifdef PC_HOST
void battle_debug(void);
#endif
#define MAXCELLS (36 * 36)               // the biggest islands (the third fase's)
#define COLS (s_map.cols)
#define ROWS (s_map.rows)

typedef struct {
    const char *name;
    bool hero;
    hero_t *h;                       // heroes: their roster entry (stats, gear)
    int type, level;                 // enemies: E_*, its level
    foe_t foe;                       // enemies: name, art, stats
    int hp, hp_max, mp, mp_max;
    bool moved, acted, done, down;
    const fart_anim_t *attack, *death, *hit;
    int slot;                        // heroes: the party slot (result_t arrays)
    int range;                       // enemies: how far they attack (1: next to them)
    bool absent;                     // a boss not on the field yet: it drops in once its minions are down
    bool wave;                       // of the second wave (from the second fase): it teleports in after the first
    bool guard;                      // heroes: holding their ground (Guarda) until their next turn: half the damage
} fighter_t;

typedef enum { ST_CHOOSE, ST_MENU, ST_MOVE, ST_TARGET, ST_LIST, ST_BUSY, ST_ENEMY, ST_BATTLE, ST_OVER, ST_SUMMARY, ST_SHOW,
               ST_SCENE } state_t;
enum { ACT_ATTACK, ACT_SPELL, ACT_ITEM };
enum { M_MOVE, M_ATTACK, M_MAGIC, M_ITEMS, M_EQUIP, M_COUNTER, M_GUARD, M_WAIT, M_COUNT };
#define GUARD_LEVEL 5                // Guarda: from this level
enum { L_MAGIC, L_ITEMS, L_EQUIP, L_WEAPON, L_ARMOUR };

static iso_map_t s_map;
static fighter_t s_f[ISO_UNITS];
static int s_cc, s_cr;
static state_t s_st, s_after_busy;
static int s_sel;
static ui_menu_t s_menu, s_list, s_battle;
static int s_list_kind, s_act, s_act_what;
static int s_list_ids[UI_ITEMS];               // what each list line stands for
static int s_tlist[ISO_UNITS], s_tn, s_ti;      // the units an action can go to, the one chosen
static uint8_t s_dist[MAXCELLS], s_from[MAXCELLS];
static uint32_t s_summary_t;
static char s_banner[32];
static uint32_t s_banner_until;
static struct { int unit; char text[16]; uint32_t t; uint32_t rgb; int dy; } s_pop[6];
static int s_enemy_i;
static uint32_t s_enemy_wait;
static bool s_leave, s_ended;
// The heroes' showcase (battle_show): on, and done (back to the title).
static bool s_show, s_show_end;
// The campfires on the map (cells), for their sparks.
#define FIRES 6
static uint8_t s_fires[FIRES][2];
static int s_nfires, s_fire_light[FIRES];
// A portal on the map (the engine's), where its frame stands.
// Portals on the map: the showcase's (0), the island's growing has two (0 the shadow's, 1 the heroes').
#define PORTALS 2
static portal_t s_portal[PORTALS];
static int s_portal_c[PORTALS] = { -1, -1 }, s_portal_r[PORTALS];
static void draw_portal(iso_map_t *m, uint16_t *px, int w, int h);
static int s_show_i, s_show_step, s_show_k;
static uint32_t s_show_t;
static bool s_cam_fixed;                        // the PC host holds the camera still
static int s_boss_in = -1;                      // a boss arriving (its unit), and how far along
static bool s_grow_win;                          // won the last realm's first fase: the cheering, then the scene
static int s_test_hit;                           // the tests' "último golpe": setting the battle up (0: not)
static int32_t s_wave_t = -1;                   // the second wave coming: ms into it (-1: not now)
static uint32_t s_boss_t;
static int s_quake;                             // a spell's rocks shake the screen as they land (strength)
static int s_tier_force;                        // tests: every spell at this tier (0: by its caster's level)
uint32_t summary_length(void);
void summary_draw(const ui_t *u, uint32_t t);

static int unit_index(const iso_unit_t *u) { return u ? (int)(u - s_map.units) : -1; }
static void banner(const char *s, uint32_t ms) { strlcpy(s_banner, s, sizeof(s_banner)); s_banner_until = g_t + ms; }
static void clear_marks(void) { memset(s_map.mark, 0, COLS * ROWS); }

static void popup_at(int unit, const char *text, uint32_t rgb, int dy)
{
    for (int i = 0; i < 6; i++)
        if (!s_pop[i].text[0] || g_t - s_pop[i].t > 900) {
            s_pop[i].unit = unit;
            strlcpy(s_pop[i].text, text, sizeof(s_pop[i].text));
            s_pop[i].t = g_t;
            s_pop[i].rgb = rgb;
            s_pop[i].dy = dy;
            return;
        }
}
static void popup(int unit, const char *text, uint32_t rgb) { popup_at(unit, text, rgb, 0); }

// ── Setting up ──

static fighter_t *add_unit(const char *art, bool walk_is_run, int c, int r, int dir)
{
    char wn[24], in[24];
    snprintf(wn, sizeof(wn), "%s.%s", art, walk_is_run ? "run" : "walk");
    snprintf(in, sizeof(in), "%s.idle", art);
    iso_unit_t *u = iso_add_unit(&s_map, fart_anim(&g_art, wn), fart_anim(&g_art, in), c, r, dir);
    if (!u) return NULL;
    iso_cell(&s_map, c, r)->obj = ISO_NONE;
    fighter_t *f = &s_f[unit_index(u)];
    memset(f, 0, sizeof(*f));
    return f;
}

// What a hero wears and holds, onto its unit.
static void dress(int i)
{
    iso_unit_t *u = &s_map.units[i];
    const fighter_t *f = &s_f[i];
    u->wpn = -1;
    u->wpn_shade = NULL;
    u->cover = 0;
    u->ramp = NULL;
    if (!f->hero) return;
    int rest = 0;
    const char *art = weapon_art(f->h->weapon, &rest, &u->wpn_shade);
    if (art) {
        char n[24];
        snprintf(n, sizeof(n), "%s.0", art);
        u->wpn = fart_image(&g_art, n);
        u->wpn_rest = rest;
    }
    u->ramp = armour_look(f->h->armour, &u->cover);
}

// A step: on the ground the battle is on, a jump when the height changes.
static void footstep(const iso_map_t *m, const iso_unit_t *u, int from_h, int to_h)
{
    if (from_h != to_h) snd_play(from_h < to_h ? S_JUMP : S_LANDING, 150);
    else snd_play(g_battle.theme == THEME_ROCKS ? S_STEP_ROCK : S_STEP_GRASS, 150);
}

// Scenery changing: a crack as it breaks, a rumble as it rises or sinks, a thud where a drop lands.
static void scenery_sound(const iso_map_t *m, int c, int r, int fx, int event)
{
    (void)m, (void)c, (void)r;
    if (event == ISO_EV_START && (fx == ISO_FX_BREAK || fx == ISO_FX_DROP)) snd_play(fx == ISO_FX_BREAK ? S_HIT : S_WHOOSH, 180);
    else if (event == ISO_EV_START && fx == ISO_FX_RISE) snd_play(S_EARTH, 170);
    else if (event == ISO_EV_LAND) {
        snd_play(S_LANDING, 220);
        if (s_quake) fx_screen(FX_SCREEN_SHAKE, 260, s_quake);
    }
}

bool battle_enter(void)
{
    const battle_def_t *b = &g_battle;
    // The realm's creatures (assets/realm-KEY.fart: its crystal spirit, its big ones, its fase 2 spirit) beside the
    // rest of the art while the battle is on.
    char pack[96];
    snprintf(pack, sizeof(pack), "%s/assets/realm-%s.fart", fh1_app_dir(), g_realms[b->realm].key);
    if (!fart_extend(&g_art, pack)) fh1_log("no creatures pack %s", pack);
    if (!iso_init(&s_map, &g_art, b->cols, b->rows)) return false;
    uint8_t spots[PARTY_MAX][2], foes[FOES_MAX][2] = { { 0 } }, show_h[4][2], show_f[4][2];
    map_build(&s_map, b, spots, foes);
    if (b->show) show_spots(b, show_h, show_f);               // the showcase: all four heroes on its stage
    memset(&g_result, 0, sizeof(g_result));
    int slot = 0;
    const int cap = b->show ? ROSTER : party_cap(b->tier);    // (the first fase: the first three of the party)
    for (int i = 0; i < ROSTER && slot < cap; i++) {
        hero_t *h = &g_save.heroes[i];
        if (!h->in_party && !b->show) continue;
        const uint8_t *at = b->show ? show_h[slot] : spots[slot];
        fighter_t *f = add_unit(g_classes[h->cls].art, false, at[0], at[1], FART_NE);
        if (!f) break;
        f->name = h->name;
        f->hero = true;
        f->h = h;
        f->hp = f->hp_max = hero_hp_max(h);
        f->mp = f->mp_max = hero_mp_max(h);
        f->slot = slot;
        char an[32];                                             // knocked out: kneeling, head bowed (fh1art "kneel")
        snprintf(an, sizeof(an), "%s.down", g_classes[h->cls].art);
        f->death = fart_anim(&g_art, an);
        dress(unit_index(&s_map.units[s_map.nunits - 1]));
        if (slot < PARTY_MAX) g_result.hero[slot] = i;
        slot++;
    }
    g_result.nparty = slot < PARTY_MAX ? slot : PARTY_MAX;
    for (int k = 0; k < b->n; k++) {
        foe_t foe;
        foe_make(b->foes[k].type, b->realm, b->foes[k].level, b->foes[k].caster, &foe);
        const uint8_t *at = b->show && k < 4 ? show_f[k] : foes[k];
        fighter_t *f = add_unit(foe.art, true, at[0], at[1], FART_SW);
        if (!f) break;
        iso_unit_t *u = &s_map.units[s_map.nunits - 1];
        char an[32];
        f->foe = foe;
        f->name = f->foe.name;
        f->type = b->foes[k].type;
        f->level = b->foes[k].level;
        f->hp = f->hp_max = foe.hp;
        f->range = foe.range;
        u->shade = foe.shade;
        u->zoom = (uint8_t)foe.zoom;
        snprintf(an, sizeof(an), "%s.bite", foe.art);
        f->attack = fart_anim(&g_art, an);
        snprintf(an, sizeof(an), "%s.death", foe.art);
        f->death = fart_anim(&g_art, an);
        snprintf(an, sizeof(an), "%s.hit", foe.art);
        f->hit = fart_anim(&g_art, an);
    }
    // The second wave (from the second fase) waits off the field until the first is down.
    s_wave_t = -1;
    for (int i = 0, k = 0; i < s_map.nunits; i++) {
        if (s_f[i].hero) continue;
        if (b->n1 && k >= b->n1) {
            s_f[i].wave = s_f[i].absent = s_f[i].down = true;
            s_map.units[i].hidden = true;
        }
        k++;
    }
    // A boss with minions waits off the field: it drops in once they are all down.
    s_boss_in = -1;
    s_quake = 0;
    int minions = 0;
    for (int i = 0; i < s_map.nunits; i++) minions += !s_f[i].hero && !s_f[i].foe.boss && !s_f[i].wave;
    for (int i = 0; i < s_map.nunits && minions; i++)
        if (!s_f[i].hero && s_f[i].foe.boss && !s_f[i].wave) {
            s_f[i].absent = s_f[i].down = true;
            s_map.units[i].hidden = true;
        }
    // The water: a swell rolling along the shore, glints here and there on the deep water (lava in the fire realm:
    // the grade turns their frames too).
    iso_tile_anim(&s_map, fart_image(&g_art, "tile.88"), fart_anim(&g_art, "water.shallow"), ISO_TA_WAVE);
    iso_tile_anim(&s_map, fart_image(&g_art, "tile.94"), fart_anim(&g_art, "water.deep"), ISO_TA_SCATTER);
    // Props that move: a campfire's flames, a portal's vortex turning (the showcase's stage has them).
    iso_tile_anim(&s_map, fart_image(&g_art, "prop.campfire"), fart_anim(&g_art, "fire.flicker"), ISO_TA_SYNC);

    // A fire gives off light: the realm's grade leaves it in its own colours.
    iso_lit(&s_map, fart_image(&g_art, "prop.campfire"));

    // A portal's frame on the map: the engine's portal in it, in the realm's colour (opened by the showcase).
    s_portal_c[0] = s_portal_c[1] = -1;
    const int frame = fart_image(&g_art, "prop.portal.frame");
    for (int r = 0; r < s_map.rows; r++)
        for (int c = 0; c < s_map.cols; c++)
            if (frame >= 0 && iso_cell(&s_map, c, r)->obj == frame) s_portal_c[0] = c, s_portal_r[0] = r;
    if (s_portal_c[0] >= 0 && portal_load(&s_portal[0], &g_art, "portal.whirl")) {
        portal_colour(&s_portal[0], g_elements[g_realms[b->realm].element].rgb);
        portal_glow(&s_portal[0], fart_image(&g_art, "prop.portal.glow"));
    } else s_portal_c[0] = -1;
    s_map.on_scenery = draw_portal;
    // The campfires, for their sparks and their light.
    s_nfires = 0;
    const int fire = fart_image(&g_art, "prop.campfire");
    for (int r = 0; r < s_map.rows; r++)
        for (int c = 0; c < s_map.cols && s_nfires < FIRES; c++)
            if (fire >= 0 && iso_cell(&s_map, c, r)->obj == fire) s_fires[s_nfires][0] = (uint8_t)c, s_fires[s_nfires++][1] = (uint8_t)r;
    map_grade(&s_map, b->realm);
    if (!iso_build_layer(&s_map)) return false;
    memset(s_pop, 0, sizeof(s_pop));
    fx_reset();
    for (int i = 0; i < s_nfires; i++) s_fire_light[i] = fx_light(0, 0, 40, 0xfc40, 120, true);   // placed each frame
    s_sel = -1;
    s_leave = s_ended = false;
    s_grow_win = false;
    s_test_hit = g_test_lasthit ? 1 : 0;
    g_test_lasthit = false;
    s_cc = s_map.units[0].c;
    s_cr = s_map.units[0].r;
    for (int i = 0; i < s_map.nunits; i++) {
        s_f[i].moved = s_f[i].acted = s_f[i].done = false;
    }
    s_st = ST_CHOOSE;
    banner("Sua vez", 1200);
    s_show = b->show;
    s_show_end = false;
    if (s_show) {
        s_tier_force = 0;
        s_st = ST_SHOW;
        s_show_i = s_show_step = s_show_k = 0;
        s_show_t = 0;
        banner("Mostra dos Heróis", 1800);
        if (s_portal_c[0] >= 0) portal_open(&s_portal[0]);
    }
    s_map.on_step = footstep;
    s_map.on_change = scenery_sound;
    snd_play(S_ENCOUNTER, 200);
    return true;
}

void battle_leave(void)
{
    iso_free(&s_map);
    fart_shrink(&g_art);                                         // (the realm's creatures go with the battle)
}

// ── Rules ──

static int move_of(const fighter_t *f) { return f->hero ? g_classes[f->h->cls].move : f->foe.move; }
static int jump_of(const fighter_t *f) { return f->hero ? g_classes[f->h->cls].jump : f->foe.jump; }
static int element_of(const fighter_t *f) { return f->hero ? EL_NONE : f->foe.element; }

static int range_of(const fighter_t *f, int act, int what)
{
    if (act == ACT_ATTACK) return f->hero ? g_goods[f->h->weapon].extra : f->range > 1 ? f->range : 1;
    return act == ACT_SPELL ? g_spells[what].range : 4;            // items are thrown
}

static bool shoots(const fighter_t *f) { return f->hero ? weapon_is_bow(f->h->weapon) : f->range > 1; }

static int distance(int a, int b)
{
    return abs(s_map.units[a].c - s_map.units[b].c) + abs(s_map.units[a].r - s_map.units[b].r);
}

static int face_toward(const iso_unit_t *u, int c, int r)
{
    const int dc = c - u->c, dr = r - u->r;
    return abs(dc) >= abs(dr) ? (dc >= 0 ? FART_SE : FART_NW) : (dr >= 0 ? FART_SW : FART_NE);
}

// A creature down: its coins and XP for the party (the XP is shared out when the battle ends).
static void reward(int by, int target)
{
    const fighter_t *t = &s_f[target];
    if (t->hero || g_result.nkills >= (int)(sizeof(g_result.kills) / sizeof(g_result.kills[0]))) return;
    g_result.kills[g_result.nkills].type = (uint8_t)t->type;
    g_result.kills[g_result.nkills].level = (uint8_t)t->level;
    g_result.kills[g_result.nkills].coins = (uint16_t)t->foe.coins;
    g_result.kills[g_result.nkills].xp = (uint16_t)t->foe.xp;
    g_result.nkills++;
    g_result.coins += t->foe.coins;
}

static void hurt(int by, int target, int amount)
{
    char t[16];
    fighter_t *f = &s_f[target];
    if (amount < 0) {
        f->hp = f->hp - amount > f->hp_max ? f->hp_max : f->hp - amount;
        snprintf(t, sizeof(t), "+%d", -amount);
        popup(target, t, 0x80ff90);
        return;
    }
    if (s_show && !f->hero) {                                      // the showcase: every look of a hit, no damage
        s_map.units[target].flash = 360;
        snprintf(t, sizeof(t), "%d", amount);
        popup(target, t, 0xffffff);
        if (f->hit) iso_play(&s_map.units[target], f->hit, false);
        return;
    }
    if (f->guard) amount = (amount + 1) / 2;                     // holding its ground: half (rounded up)
    f->hp -= amount;
    if (f->hero) {                                               // a hero hit: a jolt, a heavy one when it falls
        if (f->hp <= 0) fx_rumble(220, 220, 450);
        else fx_rumble(f->guard ? 50 : 110, f->guard ? 30 : 80, 160);
    }
    s_map.units[target].flash = 360;
    snprintf(t, sizeof(t), "%d", amount);
    popup(target, t, f->guard ? 0x9fd8ff : 0xffffff);
    if (f->hp <= 0) {
        f->hp = 0;
        f->down = true;
        snd_play(S_DEATH, 220);
        // Its own death if it has one (wolves, slimes, the heroes' kneel), else it falls over; either way it stays down.
        if (f->death) iso_play(&s_map.units[target], f->death, true);
        else iso_fall(&s_map.units[target]);
        s_map.units[target].dim = true;
        s_map.units[target].still = true;                      // no more breathing: it lies still
        reward(by, target);
    } else if (f->hit) iso_play(&s_map.units[target], f->hit, false);
}

// ── Actions, played out: a pose, maybe something flying, then the effect at the moment of impact ──

enum { K_MELEE, K_BITE, K_SHOT, K_CAST, K_THROW };
typedef struct {
    int actor, target, act, what, kind, amount, mp;
    uint32_t t, impact, len;
    int proj;
    bool landed, counter, weak, resist, strong;
    bool top;                        // the roll at its top (the luck above the base shown): a hero's is felt harder
    int element;                     // the attack's (an elemental weapon, a spell, a realm's creature)
    // The button lights (SDK 0.12). A hero's spell is cast level by level: level k is k lights in a row (a face button
    // at random each, the next lit once the last was answered), up to the caster's top level (or what their PM pays
    // for): a level 3 spell is 1 + 2 + 3 lights. A light missed casts the last level completed (none: level 0, the
    // weakest). Its power and PM are that level's share of the spell's. A strike's critical and a bite's defence:
    // one light at the blow.
    int tier;                        // a spell's level as cast (its caster's top, then the level reached)
    uint8_t stages, stage, step, reached;   // the levels it may reach; the one being built, its lights answered; done
    bool chain, cueing, cue_named, crit, guard, guarded;
    uint32_t light, hold;            // the light asked for; the time held while the lights are answered
    int aura;                        // the caster's glow while the levels rise (fx_light id, -1: none)
} action_t;
#define QUEUE 4
static action_t s_q[QUEUE];
static int s_nq;

// What an action would do to a unit: damage lo..hi (> 0) or healing (< 0), PM restored, and whether it hits a
// weakness (an element that beats the target's: the weapon's or the spell's addition counts twice).
typedef struct { int lo, hi, mp, element; bool weak, resist, strong; } effect_t;   // strong: the target resists it

// The weapon's (or spell's) addition against a target of element `target`: twice against the element it beats
// ("Fraco!" over the target), half against its own (the target "Resiste").
static void element_mod(effect_t *e, int target, int *lo, int *hi)
{
    if (!e->element || !target) return;
    if (el_beats(e->element) == target) {
        e->weak = true;
        *lo *= 2;
        *hi *= 2;
    } else if (e->element == target) {
        e->strong = true;
        *lo /= 2;
        *hi /= 2;
    }
}

static bool predict(int a, int act, int what, int b, effect_t *e)
{
    const fighter_t *f = &s_f[a];
    memset(e, 0, sizeof(*e));
    if (b < 0) return false;
    const bool revive = act == ACT_ITEM && g_goods[what].revive;
    if (s_f[b].down && !revive) return false;
    // No friendly fire: attacks and harmful spells only on the other side, healing and items only on one's own.
    const bool foe = s_f[b].hero != f->hero;
    const int guard = s_f[b].hero ? hero_defence(s_f[b].h) : s_f[b].foe.def;
    if (act == ACT_ATTACK) {
        if (!foe) return false;
        if (f->hero) {
            int wlo, whi;
            weapon_roll(f->h->weapon, &wlo, &whi);
            e->element = g_goods[f->h->weapon].element;
            element_mod(e, element_of(&s_f[b]), &wlo, &whi);
            e->lo = f->h->level + wlo - guard;
            e->hi = f->h->level + whi - guard;
        } else {
            e->element = f->foe.element;
            e->lo = f->foe.atk - guard;
            e->hi = e->lo + 1;
        }
    } else if (act == ACT_SPELL) {
        const spell_t *sp = &g_spells[what];
        if (sp->heal ? foe : !foe) return false;
        e->element = sp->element;
        int wlo, whi;
        spell_roll(f->h, what, &wlo, &whi);
        if (sp->heal) e->lo = e->hi = -(8 + 2 * f->h->level + wlo);
        else {
            element_mod(e, element_of(&s_f[b]), &wlo, &whi);
            e->lo = f->h->level + wlo - guard;
            e->hi = f->h->level + whi - guard;
        }
    } else {
        if (foe) return false;
        e->lo = e->hi = -g_goods[what].power;
        e->mp = g_goods[what].extra;
    }
    // An elemental armour: half the damage of its element.
    if (e->hi > 0 && s_f[b].hero && e->element && g_goods[s_f[b].h->armour].element == e->element) {
        e->resist = true;
        e->lo /= 2;
        e->hi /= 2;
    }
    if (e->hi > 0) {                                                // a hit does at least 1
        if (e->lo < 1) e->lo = 1;
        if (e->hi < 1) e->hi = 1;
    }
    return true;
}

static void impact(action_t *q);

static int spell_tier(int a);

// ── The button lights in battle: windows by difficulty, a face button at random ──

static uint32_t cue_window(bool strike)
{
    static const uint16_t spell[DIFFS] = { 1500, 1100, 800 }, blow[DIFFS] = { 320, 220, 150 };
    return strike ? blow[g_diff] : spell[g_diff];
}
static uint32_t face_light(void) { return 1u << (rand() % 4); }
static bool lights_on(void) { return fh1_lights_available() != 0; }

// A spell's PM at level L (0..T, T its caster's top level): (L + 1) / (T + 1) of the spell's cost, rounded up (all
// of it at the top).
static int spell_cost(int spell, int L, int T)
{
    return (g_spells[spell].mp * (L + 1) + T) / (T + 1);
}

// A spell's next light: the first a moment after the weapon goes up, the next soon after the last was answered (a
// little longer when a level was just reached).
static void chain_cue(action_t *q)
{
    q->light = face_light();
    const bool first = !q->reached && !q->step;
    fh1_lights_cue(q->light, first ? 380 + rand() % 220 : q->step ? 140 + rand() % 120 : 280 + rand() % 160, cue_window(false));
    q->cueing = true;
    q->cue_named = false;
}

// A level reached: the caster's glow grows (wider and brighter at each), sparks burst round them, the level said.
static void level_up(action_t *q, float hx, float hy)
{
    const int L = q->reached, el = g_spells[q->what].element;
    const uint16_t c1 = el ? el_565(el, false) : 0x87f0, c2 = el ? el_565(el, true) : 0xffff;
    if (q->aura >= 0) fx_light_off(q->aura);
    q->aura = fx_light(hx, hy + 10, 26 + 18 * L, c1, 90 + 50 * L, true);
    fx_burst(hx, hy - 12, c1, c2, 10 + 10 * L, 30 + 14 * L);
    if (L >= q->tier) return;                                    // the top: "Perfeito!" says it
    char t[16];
    snprintf(t, sizeof(t), "Nível %d", L);
    popup_at(q->actor, t, L >= 2 ? 0xffffff : 0x9fd8ff, -8);   // (under the colour named)
}

// The chain over: the spell is cast at the level it reached (0 when none was), paying that level's PM; its power the
// level's share of the full spell's ((L + 1) / (T + 1)), a bonus when every level of the caster's was reached.
static void chain_done(action_t *q)
{
    q->chain = false;
    if (q->aura >= 0) fx_light_off(q->aura);
    q->aura = -1;
    const int T = q->tier, L = q->reached, a = q->amount;
    s_f[q->actor].mp -= spell_cost(q->what, L, T);
    if (L >= T) {
        q->amount = a + (a > 0 ? (a + 3) / 4 : -((-a + 3) / 4));
        popup_at(q->actor, T == 1 ? "Bônus!" : "Perfeito!", 0xffd040, -11);
        fh1_lights_blink(0x0F, 2, 90, 60);
    } else {
        q->amount = a * (L + 1) / (T + 1);
        if (!q->amount && a) q->amount = a > 0 ? 1 : -1;
        if (!L) popup_at(q->actor, "Nível 0", 0x9fb0d0, -8);
    }
    q->tier = L > 0 ? L : 1;                                     // (its looks: the smallest at level 0)
}

// Starts an action of unit a on the unit at (c, r): false if it cannot go there.
static bool start_action(int a, int act, int what, int c, int r, bool counter)
{
    const int b = unit_index(iso_unit_at(&s_map, c, r));
    fighter_t *f = &s_f[a];
    iso_unit_t *u = &s_map.units[a];
    effect_t e;
    if (s_nq >= QUEUE || !predict(a, act, what, b, &e)) return false;
    if (!counter && abs(c - u->c) + abs(r - u->r) > range_of(f, act, what)) return false;
    action_t *q = &s_q[s_nq++];
    const int amount = e.lo + (e.hi > e.lo ? rand() % (e.hi - e.lo + 1) : 0);
    *q = (action_t){ .actor = a, .target = b, .act = act, .what = what, .amount = amount, .mp = e.mp, .proj = -1,
                     .counter = counter, .weak = e.weak, .resist = e.resist, .strong = e.strong, .element = e.element,
                     .aura = -1, .top = e.hi > e.lo && e.lo > 0 && amount == e.hi };
    if (b != a) {
        u->dir = face_toward(u, c, r);
        u->aim = (int8_t)iso_aim8(u, c, r);                      // drawn facing the target, off the axes too
    }
    if (act == ACT_ATTACK) {
        if (shoots(f)) {                                         // an archer: an arrow, a counter too
            q->kind = K_SHOT;
            q->impact = 0xFFFFFFFF;                              // when the arrow arrives
            q->len = 0xFFFFFFFF;
        } else if (!f->hero) {                                   // a bite: the animal's own animation, or a lunge
            q->kind = K_BITE;
            q->len = f->attack ? (uint32_t)f->attack->frames * f->attack->ms : 520;
            q->impact = q->len * 2 / 5;
            if (f->attack) iso_play(u, f->attack, false);
            snd_play(rand() & 1 ? S_BITE : S_CLAW, 220);
        } else {
            q->kind = K_MELEE;
            q->impact = 260;
            q->len = 460;
        }
    } else if (act == ACT_SPELL) {
        q->kind = K_CAST;
        q->tier = spell_tier(a);
        if (f->hero && !s_show && !s_tier_force) {            // cast level by level (the lights), paid at the end
            q->chain = true;
            int top = q->tier;                                   // as high as their PM pays for
            while (top > 0 && spell_cost(what, top, q->tier) > f->mp) top--;
            q->stages = (uint8_t)top;
            q->stage = 1;
            if (!top) chain_done(q);                             // PM for level 0 only: cast so, no lights
        } else
            f->mp -= g_spells[what].mp;
        q->impact = 780;
        q->len = 1250;
        if (g_spells[what].element == EL_EARTH) {                // the rock has to land first
            q->impact = 980;
            q->len = 1500;
        }
    } else {
        q->kind = K_THROW;
        if (!s_show) g_save.bag[what]--;                         // the showcase's Elixirs cost nothing
        q->impact = 0xFFFFFFFF;
        q->len = 0xFFFFFFFF;
    }
    return true;
}

static void rest_pose(iso_unit_t *u)
{
    u->under = -1;
    u->wpn_angle = ISO_POSE_REST;
    u->hand_dx = u->hand_dy = 0;
    u->lunge_x = u->lunge_y = 0;
}

// The point a projectile aims at: the target's chest.
static void chest(int i, float *x, float *y)
{
    int fx, fy;
    iso_feet(&s_map, &s_map.units[i], &fx, &fy);
    *x = fx;
    *y = fy - 16;
}

// An element's sparks: its burst on a hit, its kind of aura.
static void el_burst(int el, float x, float y, int n)
{
    if (el) fx_burst(x, y, el_565(el, false), el_565(el, true), n, 50);
}
static int el_aura_kind(int el) { return el == EL_FIRE ? FX_RISE : el == EL_WATER ? FX_DRIP : el == EL_EARTH ? FX_DUST : FX_SWIRL; }

// How grand a spell looks: by its caster's level (1: up to 4, 2: up to 9, 3: from 10).
static int spell_tier(int a)
{
    if (s_tier_force) return s_tier_force;
    const int lv = s_f[a].hero ? s_f[a].h->level : s_f[a].level;
    return 1 + (lv >= 5) + (lv >= 10);
}

// A spell striking, grander at each tier: more sparks, then the whole screen (heat and water waves, lightning's
// negative flash, the ground shaking). Earth drops rocks that shatter: one, then more round the target, cracking
// the ground (looks only).
static void cast_visual(int tc, int tr, int seed, int el, int tier, float tx, float ty)
{
    static const int8_t dc[4] = { 1, 0, -1, 0 }, dr[4] = { 0, 1, 0, -1 };
    if (el == EL_FIRE) {
        fx_burst(tx, ty + 8, 0xfa20, 0xfd60, 30 * tier, 60 + 20 * tier);
        fx_burst(tx, ty, 0xf800, 0xffe0, 16 * tier, 30 + 10 * tier);
        if (tier >= 2) {
            for (int k = 0; k < 10 * tier; k++) fx_aura(tx, ty + 6, 8 + 5 * tier, 0xf800, 0xffe0, FX_RISE);
            fx_screen(FX_SCREEN_WAVE, 300 + 150 * tier, tier - 1);
        }
        if (tier >= 3) fx_screen(FX_SCREEN_SHAKE, 300, 1);
    } else if (el == EL_WATER) {                                  // a splash, drops falling; then the screen waves
        fx_burst(tx, ty + 6, 0x3c9e, 0xaf9f, 34 * tier, 50 + 15 * tier);
        for (int k = 0; k < 14 * tier; k++) fx_aura(tx, ty, 12 + 4 * tier, 0x5d1f, 0xffff, FX_DRIP);
        if (tier >= 2) fx_screen(FX_SCREEN_WAVE, 400 + 200 * tier, tier);
    } else if (el == EL_EARTH) {
        const int rock = fart_image(&g_art, "tile.65");
        iso_drop_on(&s_map, tc, tr, rock, 0);
        for (int k = 0; tier >= 2 && k < (tier == 2 ? 2 : 4); k++) {
            const int c = tc + dc[(k + seed) % 4], r = tr + dr[(k + seed) % 4];
            if (iso_inside(&s_map, c, r)) iso_drop_on(&s_map, c, r, rock, 80 + 70 * k);
        }
        if (tier >= 2) iso_crack(&s_map, tc, tr, tier, 300);
        for (int k = 0; tier >= 3 && k < 4; k++)
            if (iso_inside(&s_map, tc + dc[k], tr + dr[k])) iso_crack(&s_map, tc + dc[k], tr + dr[k], 2, 340);
        s_quake = tier - 1;
    } else if (el == EL_AIR) {
        fx_bolt(tx, ty + 10);
        if (tier >= 2) fx_screen(FX_SCREEN_NEGATIVE, 140 + 90 * tier, tier);
        if (tier >= 3) fx_screen(FX_SCREEN_SHAKE, 360, 2);
    } else fx_sparkle(tx, ty + 10, 0x87f0, 20 + 14 * tier);
    // The effect pack's animation over it, in the element's colours: a flame pillar, an ice burst, dust when the
    // rock lands, lightning crackling out, a lotus growing (rising from the feet, or round the chest).
    static const char *const anim[EL_COUNT] = { "fx.heal", "fx.fire", "fx.water", "fx.earth", "fx.air" };
    static const bool feet[EL_COUNT] = { true, true, false, true, false };
    fx_play(fart_anim(&g_art, anim[el]), tx, feet[el] ? ty + 16 : ty, false, el == EL_EARTH ? 300 : 0);
}

static void play_action(action_t *q, uint32_t dt)
{
    iso_unit_t *u = &s_map.units[q->actor];
    q->t += dt;
    const bool right = iso_oct_right(iso_unit_oct(&s_map, u));    // swings go by how it faces on screen
    int hx, hy;
    float tx, ty;
    chest(q->target, &tx, &ty);
    switch (q->kind) {
    case K_MELEE: {                                              // raise, swing through, step in, back
        const int up = right ? 125 : 55, down = right ? -35 : 215;
        if (q->t >= 150 && q->t - dt < 150) snd_play(S_SLASH, 220);
        if (q->element && q->t >= 120 && q->t < 320) {           // an elemental blade leaves sparks along the swing
            iso_hand(&s_map, u, &hx, &hy);
            fx_aura(hx, hy - 6, 6, el_565(q->element, false), el_565(q->element, true), el_aura_kind(q->element));
        }
        if (q->t < 150) u->wpn_angle = up;
        else if (q->t < 300) u->wpn_angle = up + (down - up) * (int)(q->t - 150) / 150;
        else u->wpn_angle = down;
        const int push = q->t < 180 ? 0 : q->t < 300 ? (int)(q->t - 180) / 20 : q->t < 380 ? 6 : 0;
        const iso_unit_t *v = &s_map.units[q->target];
        u->lunge_x = (int8_t)((v->c - u->c) - (v->r - u->r) > 0 ? push : -push);
        u->lunge_y = (int8_t)(((v->c - u->c) + (v->r - u->r)) > 0 ? push / 2 : -push / 2);
        break;
    }
    case K_SHOT: {
        // Aim, loose, wait for it to land. An archer's arrow takes its bow's element: fire burns along its flight,
        // water flies as an ice needle, earth makes a rock spike burst under the target, air is a tempest arrow (wind
        // wound round it, after-images) ending in a whirlwind. A creature casts its realm's element: a fireball, an
        // ice needle, a rock spike, lightning.
        iso_hand(&s_map, u, &hx, &hy);
        const bool cast = !s_f[q->actor].hero;
        const int el = q->element;
        int feet_x, feet_y;
        iso_feet(&s_map, &s_map.units[q->target], &feet_x, &feet_y);
        const float fx_ = feet_x, fy_ = feet_y;
        if (cast) {
            hy -= 8 * (u->zoom > 1);
            if (q->t < 300) fx_aura(hx, hy, 8, el_565(el, false), el_565(el, true), el_aura_kind(el));
        } else u->wpn_angle = (int)(atan2f(-(ty - hy), tx - hx) * 57.2958f) + 45;
        if (q->t >= 300 && q->proj < 0 && !q->landed) {
            static const snd_t sound[EL_COUNT] = { S_WHOOSH, S_FIRE, S_WATER, S_EARTH, S_THUNDER };
            snd_play(cast ? sound[el] : S_WHOOSH, 220);
            if (cast && (el == EL_EARTH || el == EL_AIR)) {     // no flight: it strikes where the target stands
                if (el == EL_EARTH) fx_spike(fx_, fy_);
                else fx_bolt(tx, ty + 10);
                q->landed = true;
                q->impact = q->t + 140;
                q->len = q->t + 520;
            } else {
                const float d = sqrtf((tx - hx) * (tx - hx) + (ty - hy) * (ty - hy));
                const bool needle = el == EL_WATER;
                const float arc = needle ? d * 0.04f : cast ? d * 0.1f : d * 0.18f;
                const uint32_t ms = 150 + (uint32_t)(d * (needle ? 1.4f : cast ? 3.0f : el == EL_AIR ? 3.2f : 2.2f));
                q->proj = fx_shoot(cast && !needle ? -1 : fart_image(&g_art, "arrow.0"), true, false, hx, hy, tx, ty, arc, ms);
                if (needle) fx_style(q->proj, FX_NEEDLE);
                if (el == EL_AIR) fx_style(q->proj, FX_TEMPEST);
                if (el && el != EL_AIR) fx_trail(q->proj, el_565(el, false), el_565(el, true));
            }
        }
        if (q->proj >= 0 && fx_landed(q->proj) && !q->landed) {
            q->landed = true;
            q->impact = q->t;
            q->len = q->t + 200;
            if (el == EL_EARTH) {                                // the arrow strikes; the ground answers
                fx_spike(fx_, fy_);
                q->len = q->t + 520;
            } else if (el == EL_AIR) {
                fx_vortex(fx_, fy_);
                q->len = q->t + 900;
            } else if (el == EL_WATER) fx_burst(tx, ty, 0xffff, 0x9f1f, 18, 50);   // the needle shatters
            else el_burst(el, tx, ty, cast ? 26 : 14);
        }
        break;
    }
    case K_BITE:                                                 // no bite of its own: a lunge at the target
        if (!s_f[q->actor].attack) {
            const iso_unit_t *v = &s_map.units[q->target];
            const int push = q->t < 140 ? 0 : q->t < 220 ? (int)(q->t - 140) / 10 : q->t < 320 ? 8 - (int)(q->t - 220) / 13 : 0;
            u->lunge_x = (int8_t)((v->c - u->c) - (v->r - u->r) > 0 ? push : -push);
            u->lunge_y = (int8_t)(((v->c - u->c) + (v->r - u->r)) > 0 ? push / 2 : -push / 2);
        }
        break;
    case K_CAST: {                                               // the weapon held high, sparks gathering
        u->hand_dy = -14;
        u->hand_dx = right ? -2 : 2;
        u->wpn_angle = 90;
        iso_hand(&s_map, u, &hx, &hy);
        const int el = g_spells[q->what].element;
        if (q->chain && q->t >= 300) {                           // held, gathering, while the lights are answered
            q->t = 300;
            q->hold += dt;
            if (!q->cueing) chain_cue(q);
            int off;
            const int r = fh1_lights_cue_result(&off);
            if (r == FH1_CUE_OPEN && !lights_on() && !q->cue_named) {   // no lights: the colour said above the caster
                static const char *const names[4] = { "Vermelho", "Amarelo", "Azul", "Verde" };
                static const uint32_t rgb[4] = { 0xe5302c, 0xf4c21f, 0x2f6fe8, 0x2fb36a };
                const int k = __builtin_ctz(q->light);
                popup_at(q->actor, names[k], rgb[k], -30);
                q->cue_named = true;
            }
            if (r >= FH1_CUE_HIT) {
                q->cueing = false;
                if (r == FH1_CUE_HIT) {                          // a light of this level; all of them: a level more
                    snd_play(S_CONFIRM, 140 + 20 * q->stage);
                    fx_glow(hx, hy - 12, el ? el_565(el, true) : 0xffff);
                    if (++q->step >= q->stage) {
                        q->reached = q->stage;
                        level_up(q, hx, hy);
                        if (q->reached >= q->stages) chain_done(q);
                        else {
                            q->stage++;
                            q->step = 0;
                            fh1_lights_blink(0x0F, 1, 120, 0);
                        }
                    }
                } else {                                         // missed: cast as it stands
                    snd_play(S_DENIED, 170);
                    chain_done(q);
                }
            }
            // The aura round the caster, fuller at each level reached.
            const uint16_t c1 = el ? el_565(el, false) : 0x87f0, c2 = el ? el_565(el, true) : 0xffff;
            for (int k = 0; k < q->reached; k++) fx_aura(hx, hy - 4, 8 + 7 * q->reached, c1, c2, el == EL_WATER ? FX_DRIP : el == EL_EARTH ? FX_DUST : el == EL_AIR ? FX_SWIRL : FX_RISE);
            if ((q->hold / 40) % 2) fx_glow(hx, hy - 12, c1);
        }
        if (q->t < 700 && (q->t / 30) % 2) fx_glow(hx, hy - 12, el ? el_565(el, false) : 0x87f0);
        {                                                        // a circle in the element's colours at its feet
            static const char *const circle[EL_COUNT] = { "fx.circle.0", "fx.circle.1", "fx.circle.2", "fx.circle.3", "fx.circle.4" };
            const fart_anim_t *c = fart_anim(&g_art, circle[el]);
            const uint32_t f = c && c->ms ? q->t / c->ms : 0;
            u->under = c && f < c->frames ? (int16_t)c->idx[f] : -1;
        }
        if (q->t >= 650 && q->t - dt < 650) {
            static const snd_t sound[EL_COUNT] = { S_HEAL, S_FIRE, S_WATER, S_EARTH, S_THUNDER };
            snd_play(sound[el], 230);
            cast_visual(s_map.units[q->target].c, s_map.units[q->target].r, q->actor, el, q->tier, tx, ty);
        }
        break;
    }
    case K_THROW: {                                              // up into the sky, down onto the target
        u->hand_dy = q->t < 260 ? -(int)q->t / 20 : -12;
        iso_hand(&s_map, u, &hx, &hy);
        if (q->t >= 260 && q->proj < 0 && !q->landed) {
            char n[16];
            snprintf(n, sizeof(n), "icon.%d", g_goods[q->what].icon);
            const float d = sqrtf((tx - hx) * (tx - hx) + (ty - hy) * (ty - hy));
            q->proj = fx_shoot(fart_image(&g_art, n), false, true, hx, hy - 6, tx, ty - 4, 60 + d * 0.3f, 520 + (uint32_t)(d * 1.5f));
            snd_play(S_USE_ITEM, 200);
        }
        if (q->proj >= 0 && fx_landed(q->proj) && !q->landed) {
            q->landed = true;
            q->impact = q->t;
            q->len = q->t + 450;
            static const uint16_t c[3] = { 0xf9a6, 0x5f3f, 0x87f0 };
            const int k = !strcmp(g_goods[q->what].name, "Éter") ? 1 : !strcmp(g_goods[q->what].name, "Elixir") ? 2 : 0;
            fx_sparkle(tx, ty + 10, c[k], 22);
            fx_play(fart_anim(&g_art, "fx.heal"), tx, ty + 16, false, 0);
            snd_play(g_goods[q->what].revive && s_f[q->target].down ? S_REVIVE : S_HEAL, 210);
        }
        break;
    }
    default:
        break;
    }
    // A bite on a hero from level 5: a light comes on as it lands; answered in time, half the harm (defence).
    const bool guard_ok = q->kind == K_BITE && !s_f[q->actor].hero && s_f[q->target].hero && s_f[q->target].h->level >= 5 &&
                          q->amount > 0 && lights_on() && !s_show;
    if (guard_ok && !q->guard && !q->guarded && q->impact != 0xFFFFFFFF) {
        const uint32_t w = cue_window(true);
        if (q->t + w / 2 >= q->impact) {
            fh1_lights_cue(face_light(), 0, w);
            q->guard = true;
        }
    }
    if (q->t >= q->impact && q->impact != 0xFFFFFFFF) {
        if (q->guard) {                                      // the blow waits for the answer
            const int r = fh1_lights_cue_result(NULL);
            if (r < FH1_CUE_HIT) {
                if (q->len < q->t + 20) q->len = q->t + 20;
                return;
            }
            q->guard = false;
            q->guarded = true;
            if (r == FH1_CUE_HIT) {
                q->amount = (q->amount + 1) / 2;
                popup_at(q->target, "Defesa!", 0x9fd8ff, -22);
            }
        }
        impact(q);
        q->impact = 0xFFFFFFFF;
        // A hero's strike from level 5: a light as it lands; answered in time, a critical (half again).
        if (q->kind == K_MELEE && s_f[q->actor].hero && s_f[q->actor].h->level >= 5 && q->amount > 0 && lights_on() &&
            !s_show && !s_f[q->target].down) {
            const uint32_t w = cue_window(true);
            fh1_lights_cue(face_light(), 0, w);
            q->crit = true;
            if (q->len < q->t + w + 180) q->len = q->t + w + 180;
        }
    }
    if (q->crit) {
        const int r = fh1_lights_cue_result(NULL);
        if (r >= FH1_CUE_HIT) {
            q->crit = false;
            if (r == FH1_CUE_HIT && !s_f[q->target].down) {
                popup_at(q->target, "Crítico!", 0xffd040, -22);
                snd_play(S_HIT, 240);
                hurt(q->actor, q->target, q->amount / 2 > 0 ? q->amount / 2 : 1);
            }
        }
    }
}

static void impact(action_t *q)
{
    fighter_t *t = &s_f[q->target];
    if (q->act == ACT_ITEM && t->down && g_goods[q->what].revive) {
        t->down = false;
        s_map.units[q->target].once = NULL;
        s_map.units[q->target].dim = false;
        s_map.units[q->target].still = false;
        iso_rise(&s_map.units[q->target]);
    }
    if (q->act == ACT_ATTACK) {
        snd_play(S_HIT, 230);
        float x, y;
        chest(q->target, &x, &y);
        if (q->kind == K_MELEE && q->element) el_burst(q->element, x, y, 18);
        // The effect pack's hit: a blade's slash (the way it swung), an arrow's burst, a creature's claw marks.
        const bool left = !iso_oct_right(iso_unit_oct(&s_map, &s_map.units[q->actor]));
        if (q->kind == K_MELEE) fx_play(fart_anim(&g_art, "fx.slash"), x, y, left, 0);
        else if (q->kind == K_SHOT && !q->element) fx_play(fart_anim(&g_art, "fx.burst"), x, y, false, 0);
        else if (q->kind == K_BITE) fx_play(fart_anim(&g_art, "fx.claw"), x, y, left, 0);
    }
    if (q->weak) popup_at(q->target, "Fraco!", 0xffb040, -11);
    if (q->resist || q->strong) popup_at(q->target, "Resiste", 0x9fd8ff, -11);
    // Felt in the hands: a hero's blow lands (harder at the top of its roll), a hero is hit (hurt() below).
    if (q->amount > 0 && s_f[q->actor].hero && !s_f[q->target].hero && !s_show)
        fx_rumble(q->top ? 150 : 60, q->top ? 120 : 0, q->top ? 170 : 90);
    if (q->amount) hurt(q->actor, q->target, q->amount);
    if (q->mp) {
        char m[16];
        t->mp = t->mp + q->mp > t->mp_max ? t->mp_max : t->mp + q->mp;
        snprintf(m, sizeof(m), "+%d PM", q->mp);
        popup(q->target, m, 0x9fd8ff);
    }
    // A counter, once: attacked while ready and still standing. In close combat it strikes back; an archer shoots
    // back at any attacker its bow reaches, near or far.
    iso_unit_t *tu = &s_map.units[q->target];
    const int d = distance(q->actor, q->target);
    const bool reach = shoots(t) ? d >= 1 && d <= range_of(t, ACT_ATTACK, 0) : d == 1;
    if (q->act == ACT_ATTACK && !q->counter && tu->counter && !t->down && !s_f[q->actor].down && reach) {
        tu->counter = false;
        popup(q->target, "Reage!", 0xffe060);
        start_action(q->target, ACT_ATTACK, 0, s_map.units[q->actor].c, s_map.units[q->actor].r, true);
    }
}

static bool actions_update(uint32_t dt)
{
    if (!s_nq) return false;
    action_t *q = &s_q[0];
    play_action(q, dt);
    if (q->t >= q->len) {
        if (q->chain || q->crit || q->guard) fh1_lights_cue_cancel();
        if (q->aura >= 0) fx_light_off(q->aura);
        rest_pose(&s_map.units[q->actor]);
        memmove(&s_q[0], &s_q[1], (size_t)(s_nq - 1) * sizeof(action_t));
        s_nq--;
    }
    return true;
}

static bool side_left(bool heroes)
{
    for (int i = 0; i < s_map.nunits; i++)
        if (s_f[i].hero == heroes && !s_f[i].down) return true;
    return false;
}

static void finish(bool won)
{
    g_result.won = won;
    if (!won) g_result.coins /= 2;                    // a defeat keeps half of what was won
    g_save.coins += g_result.coins;
    // The next battle of the fase opens; the fase's last one clears it (the next fase opens, the shop grows).
    uint8_t *done = &g_save.won[g_battle.realm][g_battle.tier];
    if (won && g_battle.index == *done) {
        (*done)++;
        g_result.cleared = *done >= g_tier_len[g_battle.tier];
    }
    // The heroes standing at the end learn from every creature down; less from creatures below its level (a quarter
    // less a level, down to a quarter). A knocked-out hero learns nothing: its share goes to the ones standing (each
    // gets party / standing times its own), so a defeat with every hero down teaches nothing; leaving, half.
    int standing = 0;
    for (int i = 0; i < s_map.nunits; i++)
        if (s_f[i].hero && s_f[i].slot < g_result.nparty) {
            g_result.down[s_f[i].slot] = s_f[i].down;
            standing += !s_f[i].down;
        }
    for (int s = 0; s < g_result.nparty; s++) {
        hero_t *h = &g_save.heroes[g_result.hero[s]];
        int xp = g_result.xp[s];                                  // (0, or what a dev command added)
        for (int k = 0; k < g_result.nkills; k++) {
            const int gap = h->level - g_result.kills[k].level, quarters = gap <= 0 ? 4 : gap >= 3 ? 1 : 4 - gap;
            xp += g_result.kills[k].xp * quarters / 4;
        }
        if (!won) xp /= 2;                                        // a defeat with heroes standing (leaving): half
        g_result.xp[s] = g_result.down[s] || !standing ? 0 : xp * g_result.nparty / standing;
        g_result.level_before[s] = h->level;
        g_result.xp_before[s] = h->xp;
        g_result.levelled[s] = hero_gain(h, g_result.xp[s]);
    }
    game_store();
    s_st = ST_OVER;
    clear_marks();
    // The last realm's first fase cleared: they cheer until a button is pressed, then the summary, then the scene.
    s_grow_win = won && g_result.cleared && g_battle.tier == 0 && !g_battle.show && tier_open(0, 1);
    banner(s_grow_win ? "Finalmente vencemos!" : won ? "Vitória!" : "Derrota", 100000);
}

// ── Heroes ──

static void cursor_to(int i)
{
    s_cc = s_map.units[i].c;
    s_cr = s_map.units[i].r;
}

static int next_hero(int step)
{
    const int here = unit_index(iso_unit_at(&s_map, s_cc, s_cr));
    for (int k = 1; k <= s_map.nunits; k++) {
        const int i = ((here < 0 ? (step > 0 ? -1 : 0) : here) + step * k + s_map.nunits * 2) % s_map.nunits;
        if (s_f[i].hero && !s_f[i].done && !s_f[i].down) return i;
    }
    return -1;
}

static void open_menu(int i)
{
    static const char *items[M_COUNT] = { "Mover", "Atacar", "Magia", "Itens", "Equipar", "Reagir", "Guarda", "Esperar" };
    s_sel = i;
    cursor_to(i);
    memset(&s_menu, 0, sizeof(s_menu));
    s_menu.title = s_f[i].name;
    s_menu.n = M_COUNT;
    for (int k = 0; k < M_COUNT; k++) s_menu.items[k] = items[k];
    s_menu.notes[M_COUNTER] = "1x";
    const fighter_t *f = &s_f[i];
    s_menu.off = (f->moved ? 1u << M_MOVE : 0) |
                 (f->acted ? (1u << M_ATTACK) | (1u << M_MAGIC) | (1u << M_ITEMS) | (1u << M_COUNTER) | (1u << M_GUARD) : 0);
    if (f->h->level < GUARD_LEVEL) {                             // Guarda comes at level 5
        s_menu.off |= 1u << M_GUARD;
        s_menu.notes[M_GUARD] = "Nv5";
    }
    if (!g_classes[f->h->cls].spells) s_menu.off |= 1u << M_MAGIC;
    while (s_menu.off & (1u << s_menu.sel)) s_menu.sel++;
    s_st = ST_MENU;
}

static void open_list(int kind)
{
    static char notes[UI_ITEMS][32];
    const fighter_t *f = &s_f[s_sel];
    memset(&s_list, 0, sizeof(s_list));
    s_list_kind = kind;
    int n = 0;
    if (kind == L_MAGIC) {
        // Magic's level is the weapon's: the title says it; each spell in its element's colour, its cost and what the
        // weapon adds (gold when the staff is of the spell's element and doubles it).
        static char title[24];
        snprintf(title, sizeof(title), "Magia Nv %d", g_goods[f->h->weapon].level);
        s_list.title = title;
        for (int k = 0; k < g_nspells && n < UI_ITEMS; k++) {
            if (!(g_classes[f->h->cls].spells & (1u << k))) continue;
            int lo, hi;
            spell_roll(f->h, k, &lo, &hi);
            s_list.items[n] = g_spells[k].name;
            s_list.colors[n] = g_spells[k].element ? g_elements[g_spells[k].element].rgb : 0x80ff90;
            // Its PM: the first level's to the top's (a level's share each; the levels reached are paid); its power's base (the roll above: hidden).
            const int T = spell_tier(f - s_f), lo_mp = s_show || s_tier_force ? g_spells[k].mp : spell_cost(k, 0, T);
            if (lo_mp < g_spells[k].mp) snprintf(notes[n], sizeof(notes[n]), "%d-%dPM +%d", lo_mp, g_spells[k].mp, lo);
            else snprintf(notes[n], sizeof(notes[n]), "%dPM +%d", g_spells[k].mp, lo);
            s_list.notes[n] = notes[n];
            s_list.note_colors[n] = spell_attuned(f->h, k) ? 0xffd040 : 0x9fd8ff;
            if (f->mp < lo_mp) s_list.off |= 1u << n;
            s_list_ids[n++] = k;
        }
    } else if (kind == L_ITEMS) {
        s_list.title = "Itens";
        for (int k = 0; k < g_ngoods && n < UI_ITEMS; k++) {
            if (g_goods[k].kind != KIND_ITEM) continue;
            s_list.items[n] = g_goods[k].name;
            snprintf(notes[n], sizeof(notes[n]), "x%d", g_save.bag[k]);
            s_list.notes[n] = notes[n];
            if (!g_save.bag[k]) s_list.off |= 1u << n;
            s_list_ids[n++] = k;
        }
    } else if (kind == L_EQUIP) {
        s_list.title = "Equipar";
        s_list.items[0] = "Arma";
        s_list.notes[0] = g_goods[f->h->weapon].name;               // (names fit: the list is beside the menu)
        s_list.items[1] = "Armadura";
        s_list.notes[1] = g_goods[f->h->armour].name;
        n = 2;
    } else {
        // The class's own gear in the bag; what needs a higher level greyed, with the level it needs.
        const int want = kind == L_WEAPON ? KIND_WEAPON : KIND_ARMOUR;
        const int worn = kind == L_WEAPON ? f->h->weapon : f->h->armour;
        s_list.title = kind == L_WEAPON ? "Arma" : "Armadura";
        for (int k = 0; k < g_ngoods && n < UI_ITEMS; k++) {
            int need;
            if (g_goods[k].kind != want || (k != worn && !g_save.bag[k])) continue;
            const bool ok = hero_can_use(f->h, k, &need);
            if (!ok && f->h->level >= need) continue;               // another class's
            s_list.items[n] = g_goods[k].name;
            if (k == worn) snprintf(notes[n], sizeof(notes[n]), "usando");
            else if (!ok) snprintf(notes[n], sizeof(notes[n]), "Nv %d", need);
            else snprintf(notes[n], sizeof(notes[n]), "x%d", g_save.bag[k]);
            s_list.notes[n] = notes[n];
            if (!ok) s_list.off |= 1u << n;
            if (k == worn) s_list.sel = n;
            s_list_ids[n++] = k;
        }
    }
    s_list.n = n;
    while (s_list.sel < s_list.n - 1 && (s_list.off & (1u << s_list.sel))) s_list.sel++;
    s_st = ST_LIST;
}

static void wear(hero_t *h, int goods)
{
    uint8_t *slot = g_goods[goods].kind == KIND_WEAPON ? &h->weapon : &h->armour;
    if (*slot == goods) return;
    if (*slot != WEAPON_NONE && *slot != ARMOUR_NONE) g_save.bag[*slot]++;    // (nothing worn: nothing back)
    g_save.bag[goods]--;
    *slot = goods;
}

static void start_move(void)
{
    const fighter_t *f = &s_f[s_sel];
    iso_reach(&s_map, &s_map.units[s_sel], move_of(f), jump_of(f), s_dist, s_from);
    clear_marks();
    for (int i = 0; i < COLS * ROWS; i++)
        if (s_dist[i] != 255 && s_dist[i] > 0) s_map.mark[i] = ISO_MARK_MOVE;
    s_st = ST_MOVE;
}

static void start_target(int act, int what)
{
    const iso_unit_t *u = &s_map.units[s_sel];
    const int range = range_of(&s_f[s_sel], act, what);
    s_act = act;
    s_act_what = what;
    clear_marks();
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++) {
            const int d = abs(c - u->c) + abs(r - u->r);
            if (d <= range && (d > 0 || act != ACT_ATTACK) && iso_cell(&s_map, c, r)->h > 0)
                s_map.mark[r * COLS + c] = ISO_MARK_ACT;
        }
    // The units it can go to, nearest first: Left and Right cycle through them (no tile cursor: nothing aims at a
    // tile yet).
    s_tn = 0;
    for (int i = 0; i < s_map.nunits; i++) {
        effect_t e;
        const iso_unit_t *v = &s_map.units[i];
        if (!s_map.mark[v->r * COLS + v->c] || !predict(s_sel, act, what, i, &e)) continue;
        if (act == ACT_ATTACK && i == s_sel) continue;
        int k = s_tn++;
        while (k > 0 && distance(s_sel, s_tlist[k - 1]) > distance(s_sel, i)) {
            s_tlist[k] = s_tlist[k - 1];
            k--;
        }
        s_tlist[k] = i;
    }
    if (!s_tn) {
        clear_marks();
        banner("Sem alvo ao alcance", 1100);
        return;                                                   // stays in its menu
    }
    s_ti = 0;
    cursor_to(s_tlist[0]);
    s_st = ST_TARGET;
}

static void enemy_phase(void)
{
    s_sel = -1;
    clear_marks();
    s_st = ST_ENEMY;
    s_enemy_i = 0;
    s_enemy_wait = 0;
    banner("Vez do inimigo", 1200);
}

static void hero_done(void)
{
    s_f[s_sel].done = true;
    s_map.units[s_sel].dim = true;
    s_sel = -1;
    clear_marks();
    const int n = next_hero(1);
    if (n >= 0) {
        cursor_to(n);
        s_st = ST_CHOOSE;
    } else enemy_phase();
}

static void new_round(void)
{
    for (int i = 0; i < s_map.nunits; i++) {
        if (s_f[i].hero) s_map.units[i].counter = false;
        if (s_f[i].guard) {                                      // its turn again: it stands up
            s_f[i].guard = false;
            if (!s_f[i].down) s_map.units[i].once = NULL;
        }
        s_f[i].moved = s_f[i].acted = s_f[i].done = false;
        if (!s_f[i].down) s_map.units[i].dim = false;
    }
    const int n = next_hero(1);
    if (n >= 0) cursor_to(n);
    s_st = ST_CHOOSE;
    banner("Sua vez", 1200);
}

// ── Enemies: bite the weakest hero within reach this turn; otherwise close in on the nearest ──

static int s_enemy_target = -1;

static void enemy_step(void)
{
    while (s_enemy_i < s_map.nunits && (s_f[s_enemy_i].hero || s_f[s_enemy_i].down)) s_enemy_i++;
    if (s_enemy_i >= s_map.nunits) {
        new_round();
        return;
    }
    const int e = s_enemy_i++;
    iso_unit_t *u = &s_map.units[e];
    cursor_to(e);
    // One that strikes from afar (an Elemental) stays where it is when a hero is already in its reach.
    if (s_f[e].range > 1)
        for (int i = 0; i < s_map.nunits; i++)
            if (s_f[i].hero && !s_f[i].down && distance(e, i) <= s_f[e].range) {
                s_enemy_target = i;
                s_f[e].acted = false;
                s_after_busy = ST_ENEMY;
                s_st = ST_BUSY;
                return;
            }
    iso_reach(&s_map, u, move_of(&s_f[e]), jump_of(&s_f[e]), s_dist, s_from);
    // The hero worth biting: reachable (a free cell next to it within the move), the lowest PV; its cell to bite from.
    int best = -1, best_hp = 1 << 30, from = -1;
    for (int i = 0; i < s_map.nunits; i++) {
        if (!s_f[i].hero || s_f[i].down) continue;
        static const int8_t dc[4] = { 1, 0, -1, 0 }, dr[4] = { 0, 1, 0, -1 };
        for (int d = 0; d < 4; d++) {
            const int c = s_map.units[i].c + dc[d], r = s_map.units[i].r + dr[d];
            if (!iso_inside(&s_map, c, r) || s_dist[r * COLS + c] == 255) continue;
            const int score = s_f[i].hp * 16 + s_dist[r * COLS + c];     // weakest first, then nearest
            if (score < best_hp) {
                best_hp = score;
                best = i;
                from = r * COLS + c;
            }
        }
    }
    if (best < 0) {                          // nobody in reach: walk toward the nearest hero
        int near = -1, nd = 1 << 30;
        for (int i = 0; i < s_map.nunits; i++)
            if (s_f[i].hero && !s_f[i].down && distance(e, i) < nd) {
                nd = distance(e, i);
                near = i;
            }
        if (near >= 0) {
            int bd = nd;
            for (int i = 0; i < COLS * ROWS; i++) {
                if (s_dist[i] == 255) continue;
                const int d = abs(i % COLS - s_map.units[near].c) + abs(i / COLS - s_map.units[near].r);
                if (d < bd) {
                    bd = d;
                    from = i;
                }
            }
        }
    }
    s_enemy_target = best;
    uint8_t path[ISO_PATH];
    const int n = from >= 0 ? iso_path_to(&s_map, u, s_dist, s_from, from % COLS, from / COLS, path) : 0;
    if (n) iso_walk(u, path, n);
    s_f[e].acted = false;
    s_after_busy = ST_ENEMY;
    s_st = ST_BUSY;
}

// ── Input ──

// One cell along a map facing. Choosing where to move (reach), only onto the cells the hero can reach: past one it
// cannot, on to the next it can that way, else nowhere.
static void move_cursor(int dir, bool reach)
{
    static const int8_t dc[4] = { 1, 0, -1, 0 }, dr[4] = { 0, 1, 0, -1 };
    for (int c = s_cc + dc[dir], r = s_cr + dr[dir]; iso_inside(&s_map, c, r); c += dc[dir], r += dr[dir])
        if (!reach || s_dist[r * COLS + c] != 255) {
            s_cc = c;
            s_cr = r;
            return;
        }
}

static void scene_start(void);
static void scene_skip(void);

static void input(void)
{
    const int dir = g_keys.dir;
    switch (s_st) {
    case ST_CHOOSE: {
        if (dir >= 0) move_cursor(iso_map_dir(&s_map, dir), false);      // the D-pad as on screen, whatever the view
        if (g_keys.turn) iso_turn(&s_map, g_keys.turn, s_cc, s_cr);
        const int n = key(FH1_KEY_BLUE) ? next_hero(1) : key(FH1_KEY_GREEN) ? next_hero(-1) : -1;
        if (n >= 0) cursor_to(n);
        if (key(FH1_KEY_RED)) {
            const int i = unit_index(iso_unit_at(&s_map, s_cc, s_cr));
            if (i >= 0 && s_f[i].hero && !s_f[i].done && !s_f[i].down) open_menu(i);
        }
        if (key(FH1_KEY_START) || key(FH1_KEY_MENU)) {
            memset(&s_battle, 0, sizeof(s_battle));
            s_battle.title = "Batalha";
            s_battle.items[0] = "Encerrar turno";
            s_battle.items[1] = g_info ? "Esconder tempos" : "Mostrar tempos";
            s_battle.items[2] = "Desistir";
            s_battle.items[3] = "Sair do jogo";
            s_battle.notes[3] = "sem salvar";
            s_battle.n = 4;
            s_st = ST_BATTLE;
            snd_play(S_PAUSE, 200);
        }
        break;
    }
    case ST_SHOW:                                                // only the menu: the show plays itself
        if (key(FH1_KEY_START) || key(FH1_KEY_MENU) || key(FH1_KEY_YELLOW)) {
            memset(&s_battle, 0, sizeof(s_battle));
            s_battle.title = "Mostra";
            s_battle.items[0] = "Continuar";
            s_battle.items[1] = "Voltar ao título";
            s_battle.items[2] = "Sair do jogo";
            s_battle.n = 3;
            s_st = ST_BATTLE;
            snd_play(S_PAUSE, 200);
        }
        break;
    case ST_BATTLE: {
        const int r = ui_menu_key(&s_battle, menu_key());
        if (s_show) {
            if (r == 0 || r == UI_BACK) {
                s_st = ST_SHOW;
                snd_play(S_UNPAUSE, 200);
            } else if (r == 1) s_show_end = true;
            else if (r == 2) s_leave = true;
            break;
        }
        if (r == 0) {
            for (int i = 0; i < s_map.nunits; i++)
                if (s_f[i].hero) s_f[i].done = true;
            enemy_phase();
        } else if (r == 1) {
            g_info = !g_info;
            s_st = ST_CHOOSE;
        } else if (r == 2) finish(false);
        else if (r == 3) s_leave = true;
        else if (r == UI_BACK) {
            s_st = ST_CHOOSE;
            snd_play(S_UNPAUSE, 200);
        }
        break;
    }
    case ST_MENU: {
        if (key(FH1_KEY_GREEN) && s_menu.sel != M_WAIT) {        // the west button (Square, X on an Xbox pad): to Esperar
            s_menu.sel = M_WAIT;
            snd_play(S_HOVER, 160);
        }
        const int r = ui_menu_key(&s_menu, menu_key());
        if (r == UI_BACK) {
            s_st = ST_CHOOSE;
            s_sel = -1;
        } else if (r == M_MOVE) start_move();
        else if (r == M_ATTACK) start_target(ACT_ATTACK, 0);
        else if (r == M_MAGIC) open_list(L_MAGIC);
        else if (r == M_ITEMS) open_list(L_ITEMS);
        else if (r == M_EQUIP) open_list(L_EQUIP);
        else if (r == M_COUNTER) {
            s_map.units[s_sel].counter = true;
            s_f[s_sel].acted = true;
            hero_done();
        } else if (r == M_GUARD) {                                // kneeling, holding its ground until its next turn
            fighter_t *g = &s_f[s_sel];
            g->guard = true;
            g->acted = true;
            if (g->death) iso_play(&s_map.units[s_sel], g->death, true);
            popup(s_sel, "Guarda", 0x9fd8ff);
            float x, y;
            chest(s_sel, &x, &y);
            fx_sparkle(x, y, 0x9fff, 8);
            snd_play(S_EQUIP, 200);
            hero_done();
        } else if (r == M_WAIT) hero_done();
        break;
    }
    case ST_LIST: {
        const int r = ui_menu_key(&s_list, menu_key());
        if (r == UI_BACK) {
            if (s_list_kind == L_WEAPON || s_list_kind == L_ARMOUR) open_list(L_EQUIP);
            else open_menu(s_sel);
        } else if (r >= 0) {
            if (s_list_kind == L_MAGIC) start_target(ACT_SPELL, s_list_ids[r]);
            else if (s_list_kind == L_ITEMS) start_target(ACT_ITEM, s_list_ids[r]);
            else if (s_list_kind == L_EQUIP) open_list(r == 0 ? L_WEAPON : L_ARMOUR);
            else {
                fighter_t *f = &s_f[s_sel];
                snd_play(S_EQUIP, 220);
                wear(f->h, s_list_ids[r]);
                dress(s_sel);
                f->mp_max = hero_mp_max(f->h);
                if (f->mp > f->mp_max) f->mp = f->mp_max;
                open_list(L_EQUIP);
            }
        }
        break;
    }
    case ST_MOVE:
        if (dir >= 0) move_cursor(iso_map_dir(&s_map, dir), true);      // the D-pad as on screen, whatever the view
        if (g_keys.turn) iso_turn(&s_map, g_keys.turn, s_cc, s_cr);
        if (key(FH1_KEY_RED)) {
            uint8_t path[ISO_PATH];
            const int n = iso_path_to(&s_map, &s_map.units[s_sel], s_dist, s_from, s_cc, s_cr, path);
            if (n) {
                iso_walk(&s_map.units[s_sel], path, n);
                s_f[s_sel].moved = true;
                clear_marks();
                s_after_busy = ST_MENU;
                s_st = ST_BUSY;
            }
        }
        if (key(FH1_KEY_YELLOW)) {
            clear_marks();
            open_menu(s_sel);
        }
        break;
    case ST_TARGET:
        if (dir == FART_SE || dir == FART_SW) s_ti = (s_ti + 1) % s_tn;      // Right / Down: the next
        if (dir == FART_NW || dir == FART_NE) s_ti = (s_ti + s_tn - 1) % s_tn;   // Left / Up: the previous
        if (dir >= 0) cursor_to(s_tlist[s_ti]);
        if (key(FH1_KEY_RED) && start_action(s_sel, s_act, s_act_what, s_cc, s_cr, false)) {
            s_f[s_sel].acted = true;
            clear_marks();
            s_after_busy = ST_MENU;
            s_st = ST_BUSY;
        }
        if (key(FH1_KEY_YELLOW)) {
            clear_marks();
            if (s_act == ACT_ATTACK) open_menu(s_sel);
            else open_list(s_act == ACT_SPELL ? L_MAGIC : L_ITEMS);
        }
        break;
    case ST_OVER:
        if ((key(FH1_KEY_RED) || (s_grow_win && g_keys.edge)) && g_t > s_banner_until - 100000 + 800) {
            s_st = ST_SUMMARY;
            s_summary_t = 0;
            for (int i = 0; i < s_map.nunits; i++) s_map.units[i].lunge_y = 0;   // (the cheering over)
        }
        break;
    case ST_SUMMARY:
        if (key(FH1_KEY_RED)) {
            if (s_summary_t < summary_length()) s_summary_t = summary_length();   // A skips the counting
            else if (s_grow_win) scene_start();                  // the
            // last realm's first fase cleared: the island grows, the fourth hero comes
            else s_ended = true;
        }
        break;
    case ST_SCENE:                                                // red: straight to the dark
        if (key(FH1_KEY_RED) || key(FH1_KEY_START)) scene_skip();
        break;
    default:
        break;
    }
}

// ── A boss arriving: its minions down, it comes onto the field (dropping from the sky, or descending glowing for an
// Elemental), the ground cracking where it lands (looks only) ──

#define BOSS_WAIT 700                                             // its shadow growing, the ground rumbling

static int waiting_boss(void)
{
    for (int i = 0; i < s_map.nunits; i++)
        if (s_f[i].absent && !s_f[i].wave) return i;
    return -1;
}

// Where it lands: its own cell, or the nearest free one (no unit, no object, not water).
static void boss_spot(int i)
{
    iso_unit_t *u = &s_map.units[i];
    int best = -1, bd = 1 << 30;
    for (int r = 0; r < ROWS; r++)
        for (int c = 0; c < COLS; c++) {
            const iso_cell_t *cl = iso_cell(&s_map, c, r);
            if (cl->h == 0 || cl->obj != ISO_NONE || iso_unit_at(&s_map, c, r) || iso_changing(&s_map, c, r)) continue;
            const int d = abs(c - u->c) + abs(r - u->r);
            if (d < bd) {
                bd = d;
                best = r * COLS + c;
            }
        }
    if (best >= 0) u->c = u->fc = best % COLS, u->r = u->fr = best / COLS;
}

static void boss_enter(int i)
{
    boss_spot(i);
    s_boss_in = i;
    s_boss_t = 0;
    cursor_to(i);
    banner("Algo se aproxima...", BOSS_WAIT + 300);
    fx_screen(FX_SCREEN_SHAKE, BOSS_WAIT, 1);
    snd_play(S_EARTH, 200);
}

// How high above its cell the arriving boss is (pixels), and whether it has landed.
static int boss_height(int i, bool *landed)
{
    const bool descends = s_f[i].type == E_ELEMENTAL;
    const uint32_t t = s_boss_t > BOSS_WAIT ? s_boss_t - BOSS_WAIT : 0, fall = descends ? 1100 : 400;
    *landed = t >= fall;
    if (*landed) return 0;
    const float k = (float)t / fall;
    return descends ? (int)(110 * (1 - k * k * (3 - 2 * k))) : (int)(128 * (1 - k * k));   // eased, or falling
}

static void boss_step(uint32_t dt)
{
    const int i = s_boss_in;
    iso_unit_t *u = &s_map.units[i];
    fighter_t *f = &s_f[i];
    bool was;
    boss_height(i, &was);
    s_boss_t += dt;
    bool landed;
    const int up = boss_height(i, &landed);
    u->hidden = s_boss_t < BOSS_WAIT;
    u->lunge_y = (int8_t)(up > 127 ? -127 : -up);
    const bool descends = f->type == E_ELEMENTAL;
    int hx, hy;
    iso_feet(&s_map, u, &hx, &hy);
    if (descends && !landed && s_boss_t >= BOSS_WAIT) fx_aura(hx, hy - 16, 18, el_565(f->foe.element, false), el_565(f->foe.element, true), FX_SWIRL);
    if (landed && !was) {                                         // the impact
        static const int8_t dc[4] = { 1, 0, -1, 0 }, dr[4] = { 0, 1, 0, -1 };
        iso_crack(&s_map, u->c, u->r, descends ? 1 : 3, 0);
        for (int k = 0; k < 4 && !descends; k++)
            if (iso_inside(&s_map, u->c + dc[k], u->r + dr[k])) iso_crack(&s_map, u->c + dc[k], u->r + dr[k], 2, 40 + 30 * k);
        fx_screen(FX_SCREEN_SHAKE, descends ? 300 : 520, descends ? 1 : 3);
        if (descends) {
            fx_screen(FX_SCREEN_NEGATIVE, 220, 1);
            fx_burst(hx, hy - 10, el_565(f->foe.element, false), el_565(f->foe.element, true), 40, 90);
        } else fx_burst(hx, hy, 0x8a85, 0xd5ac, 30, 80);
        snd_play(S_LANDING, 240);
        snd_play(descends ? S_THUNDER : S_HIT, 220);
        banner(f->name, 1600);
    }
    if (f->type == E_KING && landed && s_boss_t < BOSS_WAIT + 400 + 360) {   // a king slime bounces once
        const uint32_t b = s_boss_t - BOSS_WAIT - 400;
        u->lunge_y = (int8_t)(-14 * sinf(3.1415926f * b / 360));
    }
    if (landed && s_boss_t >= BOSS_WAIT + (descends ? 1100 : 400) + 800) {   // on the field: the battle goes on
        u->lunge_y = 0;
        f->absent = f->down = false;
        u->hidden = false;
        s_boss_in = -1;
    }
}

// The arriving boss's shadow on its cell, growing as it comes.
static void boss_shadow(const ui_t *ui)
{
    if (s_boss_in < 0) return;
    bool landed;
    const int up = boss_height(s_boss_in, &landed);
    if (landed) return;
    int x, y;
    iso_world(&s_map, s_map.units[s_boss_in].c, s_map.units[s_boss_in].r, &x, &y);
    x -= s_map.camx;
    y -= s_map.camy;
    const float k = s_boss_t < BOSS_WAIT ? (float)s_boss_t / BOSS_WAIT * 0.6f : 1.0f - up / 260.0f;
    const int rx = 3 + (int)(13 * k), ry = rx / 2 > 1 ? rx / 2 : 1;
    for (int dy = -ry; dy <= ry; dy++)
        for (int dx = -rx; dx <= rx; dx++) {
            if (dx * dx * ry * ry + dy * dy * rx * rx > rx * rx * ry * ry) continue;
            const int X = x + dx, Y = y + dy;
            if (X >= 0 && Y >= 0 && X < ui->w && Y < ui->h) ui->px[Y * ui->w + X] = (uint16_t)((ui->px[Y * ui->w + X] >> 1) & 0x7BEF);
        }
}

// ── The heroes' showcase: each hero in turn steps up to the creature facing it and shows every skill it has (its
// attack, then each spell its class knows; the creatures take no damage, everything else plays: effects, numbers),
// takes one hit and kneels, is revived with an Elixir by the hero beside it, cheers, and steps back into line. Then
// victory, and back to the title. Heroes are units 0..3, the creature facing hero i is unit 4 + i.

enum { SH_IN, SH_ACTS, SH_HIT, SH_REVIVE, SH_CHEER, SH_BACK, SH_NEXT, SH_END };

// The spells hero i knows; the mage shows them at each tier in turn (1, 2, 3), the others once, at their own.
static int show_spells(int i)
{
    int n = 0;
    for (int s = 0; s < g_nspells; s++) n += (g_classes[s_f[i].h->cls].spells >> s) & 1;
    return n;
}
static int show_tiers(int i) { return s_f[i].h->cls == CLS_MAGE ? 3 : 1; }
static int show_acts(int i) { return 1 + show_spells(i) * show_tiers(i); }

static void show_act(int i, int k)
{
    fighter_t *f = &s_f[i];
    const iso_unit_t *foe = &s_map.units[4 + i];
    s_tier_force = 0;
    if (k == 0) {
        start_action(i, ACT_ATTACK, 0, foe->c, foe->r, false);
        return;
    }
    const int n = show_spells(i), at = (k - 1) % n;
    if (show_tiers(i) > 1) {                                      // the mage: every spell at tier 1, then 2, then 3
        s_tier_force = 1 + (k - 1) / n;
        if (at == 0) {
            static const char *const tier[3] = { "Magias: nível 1", "Magias: nível 2", "Magias: nível 3" };
            banner(tier[s_tier_force - 1], 1200);
        }
    }
    for (int s = 0, m = 0; s < g_nspells; s++)
        if (((g_classes[f->h->cls].spells >> s) & 1) && m++ == at) {
            f->mp = f->mp_max;                                    // the show never runs out of PM
            const iso_unit_t *t = g_spells[s].heal ? &s_map.units[i] : foe;
            start_action(i, ACT_SPELL, s, t->c, t->r, false);
            return;
        }
}

static void show_update(uint32_t dt)
{
    const int i = s_show_i < 4 ? s_show_i : 3, j = i < 3 ? i + 1 : i - 1;   // j: the hero beside it, who revives it
    iso_unit_t *u = &s_map.units[i];
    s_show_t += dt;
    if (s_show_step != SH_CHEER && s_show_step != SH_END) {      // each step once everything before it is done
        bool busy = s_nq > 0 || fx_busy();
        for (int k = 0; k < s_map.nunits; k++) busy |= iso_busy(&s_map.units[k]);
        if (busy) {
            s_show_t = 0;
            return;
        }
    }
    s_cc = u->c;                                                  // the camera on the hero showing
    s_cr = u->r;
    static const uint8_t ahead[2] = { FART_NE, FART_NE }, back[2] = { FART_SW, FART_SW };
    switch (s_show_step) {
    case SH_IN:
        if (s_show_t < 500) return;
        banner(s_f[i].name, 1400);
        iso_walk(u, ahead, 2);
        s_show_step = SH_ACTS;
        s_show_k = 0;
        break;
    case SH_ACTS:
        if (s_show_t < (s_show_k ? 900u : 300u)) return;        // a breath between skills
        if (s_show_k < show_acts(i)) show_act(i, s_show_k++);
        else s_show_step = SH_HIT;
        break;
    case SH_HIT:                                                  // one hit, as much as it has: it kneels
        s_tier_force = 0;
        if (s_show_t < 700) return;
        if (start_action(4 + i, ACT_ATTACK, 0, u->c, u->r, false)) s_q[s_nq - 1].amount = s_f[i].hp;
        s_show_step = SH_REVIVE;
        break;
    case SH_REVIVE: {
        if (s_show_t < 900) return;
        const int elixir = item_named("Elixir");
        if (elixir >= 0) start_action(j, ACT_ITEM, elixir, u->c, u->r, false);
        s_show_step = SH_CHEER;
        break;
    }
    case SH_CHEER: {                                              // two hops, sparks at the top of each
        if (s_nq > 0) {                                           // the Elixir still on its way
            s_show_t = 0;
            return;
        }
        const int p = (int)(s_show_t % 600);
        u->lunge_y = (int8_t)(p < 300 ? -(p * (300 - p)) / 1800 : 0);   // up to 12 px
        if (p >= 150 && p - (int)dt < 150) {
            int x, y;
            iso_feet(&s_map, u, &x, &y);
            fx_sparkle((float)x, (float)y - 30, 0xffe0, 14);
            snd_play(S_CONFIRM, 160);
        }
        if (s_show_t < 1200) return;
        u->lunge_y = 0;
        s_map.units[j].dir = FART_NE;                             // the helper faces the creatures again
        s_map.units[j].aim = -1;
        s_show_step = SH_BACK;
        break;
    }
    case SH_BACK:
        iso_walk(u, back, 2);
        s_show_step = SH_NEXT;
        break;
    case SH_NEXT:
        u->dir = FART_NE;                                         // back in line, turning to face its creature
        u->aim = -1;
        if (s_show_t < 400) return;
        if (++s_show_i < 4) {
            s_show_step = SH_IN;
            break;
        }
        banner("Vitória!", 2800);
        snd_play(S_ENCOUNTER, 200);
        s_show_step = SH_END;
        if (s_portal_c[0] >= 0) portal_close(&s_portal[0]);
        break;
    case SH_END:
        if (s_show_t >= 3000) s_show_end = true;
        return;
    }
    s_show_t = 0;
}

// Sparks rising from the campfires, a few at a time (decoration: the battle does not wait for them).
// The portal (on the layer, under the units): its vortex where its frame stands, the frame's front bits over it.
static void draw_portal(iso_map_t *m, uint16_t *px, int w, int h)
{
    for (int k = 0; k < PORTALS; k++) {
        if (s_portal_c[k] < 0) continue;
        int x, y;
        iso_world(m, s_portal_c[k], s_portal_r[k], &x, &y);
        x -= m->camx;
        y -= m->camy + ISO_STEP;                                 // objects stand one level up
        const fart_clip_t clip = { 0, 0, w, h };
        const bool mirror = m->view & 1;
        portal_draw(&s_portal[k], &g_art, px, w, &clip, x, y, mirror);
        const int front = fart_image(&g_art, "prop.portal.front");
        if (front >= 0 && portal_shown(&s_portal[k])) fart_draw(px, w, &clip, &g_art.img[front], x, y, mirror);
    }
}

static void fire_sparks(uint32_t dt)
{
    static uint32_t acc;
    for (int k = 0; k < PORTALS; k++)
        if (s_portal_c[k] >= 0) portal_update(&s_portal[k], dt);
    for (int i = 0; i < s_nfires; i++) {                         // their light, where the view puts them
        int x, y;
        iso_world(&s_map, s_fires[i][0], s_fires[i][1], &x, &y);
        fx_light_move(s_fire_light[i], (float)x, (float)y - ISO_STEP);
    }
    if ((acc += dt) < 70) return;
    acc = 0;
    for (int i = 0; i < s_nfires; i++) {
        int x, y;
        iso_world(&s_map, s_fires[i][0], s_fires[i][1], &x, &y);
        fx_aura((float)x, (float)y - ISO_STEP - 8, 4, 0xfb00, 0xffe0, FX_RISE);
    }
}

// ── The second wave (from the second fase): the first down, the island grows to the fase's size and the rest of
// the battle's creatures teleport in, one by one, on the new land farthest from the heroes that can be walked to ──

// The island grows to size round what it is: the new land rising out of the sea (the cursor and the campfires moved
// with the map). Returns how many cells rise.
static int grow_island(int size)
{
    static uint16_t cells[36 * 36], delay[36 * 36];
    const int d = (size - s_map.cols) / 2;
    const int n = map_grow(&s_map, &g_battle, size, cells, delay, size * size);
    if (!n) return 0;
    s_cc += d, s_cr += d;
    for (int i = 0; i < s_nfires; i++) s_fires[i][0] += d, s_fires[i][1] += d;
    map_grade(&s_map, g_battle.realm);
    const iso_cell_t sea = *iso_cell(&s_map, 0, 0);
    iso_emerge(&s_map, cells, delay, n, 650, &sea);
    iso_build_layer(&s_map);
    return n;
}

static bool wave_waiting(void)
{
    for (int i = 0; i < s_map.nunits; i++)
        if (s_f[i].wave && s_f[i].absent) return true;
    return false;
}

#define WAVE_GAP 380                                              // between two arriving
static uint8_t s_wave_spot[FOES_MAX][2];
static int s_wave_n;
static int8_t s_wave_ord[ISO_UNITS];                              // each one's turn to come in (-1: not of it)
static int s_wave_hc, s_wave_hr;                                  // the heroes' middle: where they look

// Where they come in: from the heroes, over ground a step at most a level high (any hero can walk it), the free
// cell farthest away, then the free cells nearest it.
static void wave_spots(void)
{
    static uint8_t dist[MAXCELLS];
    static uint16_t q[MAXCELLS];
    memset(dist, 255, sizeof(dist));
    int head = 0, tail = 0, far = -1, nh = 0;
    s_wave_hc = s_wave_hr = 0;
    for (int i = 0; i < s_map.nunits; i++)
        if (s_f[i].hero && !s_f[i].down) {
            s_wave_hc += s_map.units[i].c, s_wave_hr += s_map.units[i].r, nh++;
            const int k = s_map.units[i].r * COLS + s_map.units[i].c;
            if (dist[k] == 255) dist[k] = 0, q[tail++] = (uint16_t)k;
        }
    while (head < tail) {
        const int k = q[head++], c = k % COLS, r = k / COLS;
        static const int8_t dc[4] = { 1, 0, -1, 0 }, dr[4] = { 0, 1, 0, -1 };
        for (int d = 0; d < 4; d++) {
            const int nc = c + dc[d], nr = r + dr[d], j = nr * COLS + nc;
            if (!iso_inside(&s_map, nc, nr) || dist[j] != 255) continue;
            const iso_cell_t *a = iso_cell(&s_map, c, r), *b = iso_cell(&s_map, nc, nr);
            if (!b->h || b->obj != ISO_NONE || b->bob || abs((int)a->h - (int)b->h) > 1) continue;
            dist[j] = (uint8_t)(dist[k] < 254 ? dist[k] + 1 : 254);
            q[tail++] = (uint16_t)j;
            if (!iso_unit_at(&s_map, nc, nr) && (far < 0 || dist[j] > dist[far])) far = j;
        }
    }
    if (nh) s_wave_hc /= nh, s_wave_hr /= nh;
    s_wave_n = 0;
    for (int i = 0, k = 0; i < s_map.nunits; i++) s_wave_ord[i] = (int8_t)(s_f[i].wave && s_f[i].absent ? k++ : -1);
    if (far < 0) return;
    const int fc = far % COLS, fr = far / COLS;
    for (int rad = 0; rad < COLS + ROWS && s_wave_n < FOES_MAX; rad++)
        for (int k = 0; k < tail && s_wave_n < FOES_MAX; k++) {
            const int j = q[k], c = j % COLS, r = j / COLS;
            if (abs(c - fc) + abs(r - fr) != rad || iso_unit_at(&s_map, c, r)) continue;
            s_wave_spot[s_wave_n][0] = (uint8_t)c, s_wave_spot[s_wave_n][1] = (uint8_t)r;
            s_wave_n++;
        }
}

static void wave_start(void)
{
    grow_island(g_battle.grow);
    s_wave_t = 0;
    s_wave_n = -1;                                                // (the spots once the land is up)
    banner("A ilha cresce!", 1800);
    fx_screen(FX_SCREEN_SHAKE, 1600, 1);
    snd_play(S_EARTH, 210);
}

static void wave_step(uint32_t dt)
{
    s_wave_t += (int32_t)dt;
    if (iso_emerging(&s_map) && s_wave_t < 9000) return;
    if (s_wave_n < 0) {
        wave_spots();
        s_wave_t = 0;
        if (s_wave_n > 0) {
            s_cc = s_wave_spot[0][0], s_cr = s_wave_spot[0][1];  // the camera to where they come
            banner("Reforços!", 1600);
        }
    }
    const int el = g_realms[g_battle.realm].element;
    int pending = 0;
    for (int i = 0; i < s_map.nunits; i++) {
        if (!s_f[i].wave || !s_f[i].absent || s_wave_ord[i] < 0) continue;
        const int k = s_wave_ord[i];
        if (k >= s_wave_n) {                                      // nowhere to stand: it stays away (not counted)
            s_f[i].wave = false;
            continue;
        }
        pending++;
        const int32_t at = 500 + k * WAVE_GAP;
        iso_unit_t *u = &s_map.units[i];
        int x, y;
        iso_world(&s_map, s_wave_spot[k][0], s_wave_spot[k][1], &x, &y);
        if (s_wave_t >= at - 350 && s_wave_t - (int32_t)dt < at - 350) {   // a circle of its element first
            char an[16];
            snprintf(an, sizeof(an), "fx.circle.%d", el);
            fx_play(fart_anim(&g_art, an), (float)x, (float)y, false, 0);
        }
        if (s_wave_t >= at) {                                     // then it is there
            u->c = u->fc = s_wave_spot[k][0];
            u->r = u->fr = s_wave_spot[k][1];
            u->aim = (int8_t)iso_aim8(u, s_wave_hc, s_wave_hr);
            u->hidden = false;
            s_f[i].absent = s_f[i].down = false;
            fx_burst((float)x, (float)y - 12, el_565(el, false), el_565(el, true), 16, 1.0f);
            fx_sparkle((float)x, (float)y - 10, el_565(el, true), 10);
            snd_play(S_ENCOUNTER, 150);
            pending--;
        }
    }
    if (!pending && s_wave_t >= 500 + s_wave_n * WAVE_GAP + 600) s_wave_t = -1;   // all here: the battle goes on
}

static void update(uint32_t dt)
{
    fire_sparks(dt);
    if (s_st == ST_SHOW) {
        show_update(dt);
        return;
    }
    // The creatures on the field are seen (not a boss still to come, nor a wave not arrived, nor the island scene's
    // summoned ones): named ahead from now on.
    if (s_st != ST_SCENE)
        for (int i = 0; i < s_map.nunits; i++)
            if (!s_f[i].hero && !s_f[i].absent) foe_see(g_battle.realm, s_f[i].type);
    if (s_boss_in >= 0) {
        boss_step(dt);
        return;
    }
    if (s_wave_t >= 0) {
        wave_step(dt);
        return;
    }
    if (s_st == ST_BUSY) {
        bool busy = s_nq > 0 || fx_busy();
        for (int i = 0; i < s_map.nunits; i++) busy |= iso_busy(&s_map.units[i]);
        if (busy) return;
        if (!side_left(false)) {
            if (wave_waiting()) {                                 // the first wave down: the island grows, more come
                wave_start();
                return;
            }
            const int boss = waiting_boss();                     // its minions down: the boss comes
            if (boss >= 0) boss_enter(boss);
            else finish(true);
            return;
        }
        if (!side_left(true)) {
            finish(false);
            return;
        }
        if (s_after_busy == ST_MENU && (s_sel < 0 || !s_f[s_sel].hero)) s_st = ST_CHOOSE;   // nobody's menu to go back to
        else if (s_after_busy == ST_MENU) {
            const fighter_t *f = &s_f[s_sel];
            if (f->moved && f->acted) hero_done();
            else open_menu(s_sel);
        } else if (s_after_busy == ST_ENEMY) {
            const int e = s_enemy_i - 1;
            if (!s_f[e].acted) {
                s_f[e].acted = true;
                // Its target if in reach now, else the weakest hero in reach.
                const int reach = s_f[e].range > 1 ? s_f[e].range : 1;
                int t = s_enemy_target >= 0 && !s_f[s_enemy_target].down && distance(e, s_enemy_target) <= reach ? s_enemy_target : -1;
                for (int i = 0; i < s_map.nunits; i++)
                    if (t < 0 && s_f[i].hero && !s_f[i].down && distance(e, i) <= reach) t = i;
                    else if (t >= 0 && t != s_enemy_target && s_f[i].hero && !s_f[i].down && distance(e, i) <= reach &&
                             s_f[i].hp < s_f[t].hp) t = i;
                if (t >= 0) start_action(e, ACT_ATTACK, 0, s_map.units[t].c, s_map.units[t].r, false);
                return;
            }
            s_st = ST_ENEMY;
            s_enemy_wait = 0;
        } else s_st = s_after_busy;                               // (a development command's: back where it was)
    } else if (s_st == ST_ENEMY && g_t > s_banner_until) {
        s_enemy_wait += dt;
        if (s_enemy_wait > 300) enemy_step();
    }
}

// ── Drawing ──

// Decoration: an Elemental's aura, the glow of elemental weapons.
static void ambient(uint32_t dt)
{
    static uint32_t acc;
    acc += dt;
    const bool tick = acc >= 90;
    if (tick) acc = 0;
    for (int i = 0; i < s_map.nunits; i++) {
        const fighter_t *f = &s_f[i];
        if (f->down) continue;
        int x, y;
        if (!f->hero && f->type == E_ELEMENTAL) {
            const int el = f->foe.element;
            iso_feet(&s_map, &s_map.units[i], &x, &y);
            for (int k = 0; k < 2; k++) fx_aura(x, y - 20, 22, el_565(el, false), el_565(el, true), el_aura_kind(el));
        } else if (!f->hero && f->foe.caster && tick) {         // a caster: its element flickering over it
            const int el = f->foe.element;
            iso_feet(&s_map, &s_map.units[i], &x, &y);
            fx_aura(x, y - 26, 5, el_565(el, false), el_565(el, true), el_aura_kind(el));
        } else if (f->hero && tick && g_goods[f->h->weapon].element) {
            const int el = g_goods[f->h->weapon].element;
            iso_hand(&s_map, &s_map.units[i], &x, &y);
            fx_aura(x, y - 5, 5, el_565(el, false), el_565(el, true), el_aura_kind(el));
        }
    }
}

static void draw_panel(const ui_t *u, int i, int x, int y)
{
    if (i < 0 || i >= s_map.nunits || (uintptr_t)s_f[i].name < 0x10000u) {
        static uint32_t told;
        if (g_t - told > 2000) {
            told = g_t;
            fh1_log("panel: unit %d of %d, name %p, sel %d, st %d, enemy %d, cursor %d,%d", i, s_map.nunits,
                    (i >= 0 && i < ISO_UNITS) ? (const void *)s_f[i].name : NULL, s_sel, s_st, s_enemy_i, s_cc, s_cr);
        }
        return;
    }
    const fighter_t *f = &s_f[i];
#ifdef PC_HOST
    if (!f->name || (uintptr_t)f->name < 4096) { printf("BAD NAME unit %d of %d, state %d, enemy_i %d\n", i, s_map.nunits, s_st, s_enemy_i); battle_debug(); abort(); }
#endif
    char line[40];
    ui_box(u, x, y, 140, f->hero ? 50 : 40);
    ui_text(u, x + 6, y + 5, f->name, f->hero ? 0x9fd8ff : f->foe.boss ? 0xffd060 : 0xff9c8a);
    if (f->hero) {
        if (f->down) ui_text(u, x + 92, y + 5, "caído", 0xff7060);
        else if (f->done) ui_text(u, x + 92, y + 5, "pronto", 0x909cb0);
        else {
            snprintf(line, sizeof(line), "Nv %d", f->h->level);
            ui_text(u, x + 92, y + 5, line, 0xc8c8d0);
        }
    } else {                                                     // its element (its colour) and level
        const int el = f->foe.element;
        ui_text(u, x + 6, y + 28, g_elements[el].name, g_elements[el].rgb);
        snprintf(line, sizeof(line), "Nv %d", f->level);
        ui_text(u, x + 6 + 8 * 6, y + 28, line, 0xc8c8d0);
        if (f->absent) ui_text(u, x + 100, y + 28, "vindo", 0xffd060);
        else if (f->down) ui_text(u, x + 92, y + 28, "caído", 0xff7060);
        else if (f->foe.boss) ui_text(u, x + 92, y + 28, "chefe", 0xffd060);
        else if (f->foe.caster) ui_text(u, x + 100, y + 28, "mago", 0xd8a0ff);
    }
    snprintf(line, sizeof(line), "PV %3d", f->hp);
    ui_text(u, x + 6, y + 17, line, 0xf0f0f0);
    ui_bar(u, x + 62, y + 19, 70, f->hp, f->hp_max, 0x58d068);
    if (f->hero) {
        snprintf(line, sizeof(line), "PM %3d", f->mp);
        ui_text(u, x + 6, y + 27, line, 0xf0f0f0);
        ui_bar(u, x + 62, y + 29, 70, f->mp, f->mp_max, 0x5890f0);
        const int w = f->h->weapon;
        ui_text(u, x + 6, y + 38, g_goods[w].name, g_goods[w].element ? g_elements[g_goods[w].element].rgb : 0xc8c8d0);
    }
}

// A unit's card with an action's effect shown on its bars: the PV it would lose blinking red, the PV or PM it
// would gain blinking green, the number over the bar; "-" when the action cannot go there.
static void draw_preview(const ui_t *u, int i, int x, int y, bool ok, const effect_t *e)
{
    draw_panel(u, i, x, y);
    const fighter_t *f = &s_f[i];
    char l[16];
    if (!ok) {
        ui_text(u, x + 104, y + 17, "-", 0x8a96b0);
        return;
    }
    const bool blink = (g_t / 220) % 2;
    // Damage shows its base only (the roll's luck above it stays hidden); healing, what it restores.
    const int amount = e->hi > 0 ? e->lo : e->hi, mp = e->mp;
    if (amount) {
        const int after = f->hp - amount < 0 ? 0 : f->hp - amount > f->hp_max ? f->hp_max : f->hp - amount;
        const int lo = after < f->hp ? after : f->hp, hi = after < f->hp ? f->hp : after;
        const int x0 = x + 62 + lo * 70 / f->hp_max, x1 = x + 62 + hi * 70 / f->hp_max;
        const uint16_t c = amount > 0 ? (blink ? 0xf800 : 0xfd20) : (blink ? 0x87f0 : 0xbff7);
        for (int yy = y + 20; yy < y + 22; yy++)
            for (int xx = x0; xx < x1 + (x1 == x0); xx++)
                if (xx >= 0 && xx < u->w && yy < u->h) u->px[yy * u->w + xx] = c;
        if (amount > 999 || amount < -999) snprintf(l, sizeof(l), "tudo");
        else snprintf(l, sizeof(l), amount > 0 ? "-%d" : "+%d", amount > 0 ? amount : -amount);
        ui_text(u, x + 136 - 8 * (int)strlen(l), y + 5, l, amount > 0 ? 0xff7060 : 0x80ff90);
        if (amount > 0 && after == 0) ui_text(u, x + 62, y + 5, "cai", 0xff7060);
        if (e->weak) ui_text(u, x + 92, y + 28, "Fraco!", blink ? 0xffb040 : 0xffe080);
        else if (e->strong) ui_text(u, x + 84, y + 28, "Resiste", 0x9fd8ff);
    }
    if (mp && f->hero) {
        const int after = f->mp + mp > f->mp_max ? f->mp_max : f->mp + mp;
        const int x0 = x + 62 + f->mp * 70 / (f->mp_max ? f->mp_max : 1), x1 = x + 62 + after * 70 / (f->mp_max ? f->mp_max : 1);
        for (int yy = y + 30; yy < y + 32; yy++)
            for (int xx = x0; xx < x1; xx++)
                if (xx >= 0 && xx < u->w && yy < u->h) u->px[yy * u->w + xx] = blink ? 0x5f3f : 0xbfff;
        snprintf(l, sizeof(l), "+%d PM", mp);
        ui_text(u, x + 92, y + 27, l, 0x9fd8ff);
    }
}

static ui_t s_last_ui;                                            // the screen battle_frame drew last (bench)

// ── The island growing: the end of the last realm's first fase, the first time. The heroes cheer ("Finalmente
// vencemos!") until a button is pressed; the summary; then the battle comes back out of the dark: the ground shakes
// ("O que está acontecendo????"), the arena's island grows out of the sea in waves; a portal opens on the new land
// and a shadow steps out of it (a pause), claims the island and calls a creature of each realm's second fase (their
// big ones) onto it; back on the heroes ("Oh não, estamos perdidos..."; a pause) the creatures come at them; a portal
// opens by the heroes, the hero left out of the party steps out ("Sigam-me!!!") and they all walk into it, the one
// who came last; dark, then the party, four strong. Red or Start skips to the dark. ──

#define GROW_SIZE 24
enum { SC_DAWN, SC_QUAKE, SC_RISE, SC_PORTAL, SC_SHADOW, SC_SPEAK, SC_SUMMON, SC_TAUNT, SC_LOST, SC_DOOR, SC_RESCUER,
       SC_WALK, SC_FADE };
// The creatures it calls: each realm's big one, first seen in its second fase.
static const uint8_t s_sc_foes[REALMS] = { E_GOLEM_FOGO, E_TITA_GELO, E_GOLEM, E_TITA_VENTO };
static struct {
    int step;
    uint32_t t;                      // ms into the step
    int vp[2], vf[2];                // the shadow's portal and the cell before it
    int hp[2], hf[2];                // the heroes' portal and the cell before it
    int shadow, rescuer, nsum, sum[REALMS];
    int walker;                      // the hero walking into the portal (-1: none yet)
    int aura, power;                 // the shadow's glow as it powers up (fx_light, -1: none), the levels reached
    bool fresh;                      // the step has just begun
    bool packs;                      // the other realms' creatures loaded
    int hc, hr;                      // the heroes' middle
} s_sc;

static bool sc_free(int c, int r)
{
    if (!iso_inside(&s_map, c, r)) return false;
    const iso_cell_t *x = iso_cell(&s_map, c, r);
    return x->h > 0 && x->h <= 4 && x->obj == ISO_NONE && !x->bob && !x->base && !iso_unit_at(&s_map, c, r);
}

// A portal's cell and the one before it (toward the heroes), as near as can be to dist steps from them; on the new
// land when away (far), else round them; away: on the heroes' far side from the shadow's portal (their way out).
static bool sc_portal_spot(int dist, bool away, int out[2], int front[2])
{
    const int vd = abs(s_sc.hc - s_sc.vp[0]) + abs(s_sc.hr - s_sc.vp[1]);
    int best = 1 << 30;
    for (int r = 1; r < s_map.rows - 1; r++)
        for (int c = 1; c < s_map.cols - 1; c++) {
            const int dc = s_sc.hc - c, dr = s_sc.hr - r, d = abs(dc) + abs(dr);
            int f0 = c, f1 = r;                                  // a step toward the heroes, along the longer way
            if (abs(dc) >= abs(dr)) f0 += dc > 0 ? 1 : -1;
            else f1 += dr > 0 ? 1 : -1;
            if (abs(d - dist) >= best || !sc_free(c, r) || !sc_free(f0, f1)) continue;
            if (away && abs(c - s_sc.vp[0]) + abs(r - s_sc.vp[1]) <= vd) continue;
            best = abs(d - dist);
            out[0] = c, out[1] = r, front[0] = f0, front[1] = f1;
        }
    return best < (1 << 30);
}

static void sc_go(int step)
{
    s_sc.step = step;
    s_sc.t = 0;
    s_sc.fresh = true;
}

static void sc_focus(int c, int r)
{
    s_cc = c;
    s_cr = r;
}

static int sc_unit(const char *art, bool walk_is_run, int c, int r)
{
    fighter_t *f = add_unit(art, walk_is_run, c, r, FART_SW);
    if (!f) return -1;
    const int i = s_map.nunits - 1;
    s_map.units[i].hidden = true;
    s_map.units[i].aim = (int8_t)iso_aim8(&s_map.units[i], s_sc.hc, s_sc.hr);
    return i;
}

static void sc_appear(int i, uint16_t c1, uint16_t c2)
{
    if (i < 0) return;
    int x, y;
    iso_feet(&s_map, &s_map.units[i], &x, &y);
    s_map.units[i].hidden = false;
    fx_burst((float)x, (float)y - 12, c1, c2, 18, 1.0f);
}

static void sc_vanish(int i)
{
    if (i < 0 || s_map.units[i].hidden) return;
    int x, y;
    iso_feet(&s_map, &s_map.units[i], &x, &y);
    s_map.units[i].hidden = true;
    fx_sparkle((float)x, (float)y - 10, 0xffff, 14);
    snd_play(S_HEAL, 150);
}

// Unit i walks toward (c, r), at most steps cells, to the reachable cell nearest it but not nearer than keep
// (0: onto it when it can).
static bool sc_walk(int i, int c, int r, int steps, int keep)
{
    iso_unit_t *u = &s_map.units[i];
    iso_reach(&s_map, u, steps, 4, s_dist, s_from);
    const int here = abs(u->c - c) + abs(u->r - r);
    int best = -1, bd = here > keep ? here - keep : 0;
    for (int k = 0; k < COLS * ROWS; k++) {
        if (s_dist[k] == 255 || !s_dist[k]) continue;
        const int d = abs(k % COLS - c) + abs(k / COLS - r);
        if (d < keep) continue;
        if (d - keep < bd) bd = d - keep, best = k;
    }
    if (best < 0) return false;
    uint8_t path[64];
    const int n = iso_path_to(&s_map, u, s_dist, s_from, best % COLS, best / COLS, path);
    if (n > 0) iso_walk(u, path, n);
    return n > 0;
}

static void sc_door(int k, const int at[2])
{
    if (k == 1 && !portal_load(&s_portal[1], &g_art, "portal.whirl")) return;
    if (k == 1) {
        portal_colour(&s_portal[1], 0xf0d070);                   // the heroes' way out: golden
        portal_glow(&s_portal[1], fart_image(&g_art, "prop.portal.glow"));
    } else {
        if (!portal_load(&s_portal[0], &g_art, "portal.whirl")) return;
        portal_colour(&s_portal[0], 0x7a3cc8);                   // the shadow's: violet
        portal_glow(&s_portal[0], fart_image(&g_art, "prop.portal.glow"));
    }
    iso_set_obj(&s_map, at[0], at[1], fart_image(&g_art, "prop.portal.frame"), ISO_FX_TELEPORT);
    s_portal_c[k] = at[0], s_portal_r[k] = at[1];
}

static void heroes_middle(void);
static void sc_camera(uint32_t dt);

// The heroes cheering (the win before the scene): hops, each its own, sparks at the top; the camera on them.
static void cheer(uint32_t dt)
{
    heroes_middle();
    sc_focus(s_sc.hc, s_sc.hr);
    sc_camera(dt);
    for (int i = 0; i < s_map.nunits; i++) {
        iso_unit_t *u = &s_map.units[i];
        if (!s_f[i].hero || s_f[i].down || u->hidden) continue;
        const int p = (int)((g_t + (uint32_t)i * 230) % 720);
        u->lunge_y = (int8_t)(p < 300 ? -(p * (300 - p)) / 1800 : 0);
        if (p >= 150 && p < 150 + 40 && (g_t / 40) % 2 == 0) {
            int x, y;
            iso_feet(&s_map, u, &x, &y);
            fx_sparkle((float)x, (float)y - 30, 0xffe0, 4);
        }
    }
}

static void scene_start(void)
{
    memset(&s_sc, 0, sizeof(s_sc));
    s_sc.shadow = s_sc.rescuer = s_sc.walker = s_sc.aura = -1;
    s_st = ST_SCENE;
    s_sel = -1;
    clear_marks();
    s_banner[0] = 0;
    sc_go(SC_DAWN);
}

static void scene_done(void)
{
    for (int i = 0; i < ROSTER; i++) g_save.heroes[i].in_party = true;   // the one who came back joins them
    game_store();
    s_ended = true;
}

static void heroes_middle(void)
{
    int nh = 0;
    s_sc.hc = s_sc.hr = 0;
    for (int i = 0; i < s_map.nunits; i++)
        if (s_f[i].hero && !s_map.units[i].hidden) s_sc.hc += s_map.units[i].c, s_sc.hr += s_map.units[i].r, nh++;
    if (nh) s_sc.hc /= nh, s_sc.hr /= nh;
    else s_sc.hc = s_map.cols / 2, s_sc.hr = s_map.rows / 2;
}

// The camera eases to the cell in focus, two thirds down the screen (below the banners).
static void sc_camera(uint32_t dt)
{
    int x, y;
    iso_world(&s_map, s_cc, s_cr, &x, &y);
    const int tx = x - s_last_ui.w / 2, ty = y - s_last_ui.h * 2 / 3;
    float k = dt / 450.0f;
    if (k > 1) k = 1;
    s_map.camx += (int)((tx - s_map.camx) * k);
    s_map.camy += (int)((ty - s_map.camy) * k);
}

static void scene_update(uint32_t dt)
{
    const bool fresh = s_sc.fresh;                               // (the step's first frame)
    s_sc.fresh = false;
    sc_camera(dt);
    s_sc.t += dt;
    const uint32_t t = s_sc.t;
    char line[40];
    if (s_sc.shadow >= 0 && !s_map.units[s_sc.shadow].hidden && t % 700 < dt) {   // its eyes: a red glint now and then
        int x, y;
        iso_feet(&s_map, &s_map.units[s_sc.shadow], &x, &y);
        fx_glow((float)x, (float)y - 24, 0xf800);
    }
    switch (s_sc.step) {
    case SC_DAWN:                                                // out of the dark (the other realms' creatures load)
        if (!s_sc.packs && t > 0) {
            s_sc.packs = true;
            char pack[96];
            for (int r = 0; r < REALMS; r++) {
                if (r == g_battle.realm) continue;
                snprintf(pack, sizeof(pack), "%s/assets/realm-%s.fart", fh1_app_dir(), g_realms[r].key);
                if (!fart_extend_more(&g_art, pack)) fh1_log("scene: no creatures pack %s", pack);
            }
            heroes_middle();
            sc_focus(s_sc.hc, s_sc.hr);
            s_sc.t = 0;                                          // (the loading took its time: the fade from now)
        }
        if (s_sc.packs && t >= 900) sc_go(SC_QUAKE);
        break;
    case SC_QUAKE:                                               // the ground shakes before anything is seen
        if (fresh) {
            banner("O que está acontecendo????", 3000);
            fx_screen(FX_SCREEN_SHAKE, 3000, 2);
            snd_play(S_EARTH, 230);
        }
        if (t >= 3000) sc_go(SC_RISE);
        break;
    case SC_RISE:                                                // the island grows; then to where the portal opens
        if (fresh) {
            grow_island(GROW_SIZE);                              // the arena in the middle of an island of the second fase's
            heroes_middle();
            sc_focus(s_sc.hc, s_sc.hr);
            banner("A ilha desperta...", 2600);
            fx_screen(FX_SCREEN_SHAKE, 3200, 2);
            snd_play(S_EARTH, 230);
        }
        if (t > 400 && (!iso_emerging(&s_map) || t > 9000)) {
            if (sc_portal_spot(11, false, s_sc.vp, s_sc.vf)) {
                sc_focus(s_sc.vf[0], s_sc.vf[1]);
                sc_go(SC_PORTAL);
            } else {
                sc_go(SC_FADE);
            }
        }
        break;
    case SC_PORTAL:
        if (t >= 700 && s_portal_c[0] < 0) sc_door(0, s_sc.vp);
        if (t >= 1500 && s_portal_c[0] >= 0 && !portal_shown(&s_portal[0])) portal_open(&s_portal[0]);
        if (t >= 2600) sc_go(SC_SHADOW);
        break;
    case SC_SHADOW:                                              // the shadow steps out; then a silence
        if (s_sc.shadow < 0) {
            s_sc.shadow = sc_unit(g_classes[CLS_PALADIN].art, false, s_sc.vf[0], s_sc.vf[1]);
            if (s_sc.shadow >= 0) s_map.units[s_sc.shadow].shade = villain_shade();
            sc_appear(s_sc.shadow, 0x380c, 0x7a1f);
            banner("Uma sombra surge...", 2200);
            snd_play(S_THUNDER, 200);
        }
        if (t >= 4200) sc_go(SC_SPEAK);
        break;
    case SC_SPEAK:                                               // its words, long enough to read, then a moment clear
        if (fresh) banner("A ilha é minha!", 3200);
        if (t >= 3800) sc_go(SC_SUMMON);
        break;
    case SC_SUMMON: {                                            // a creature of each realm, on circles of its element
        // First it powers up as a hero's spell chained to its third level, perfect: three rises of a violet glow, a
        // flash; the creatures come after (POWER ms), the glow on it until it speaks again.
        enum { POWER = 2400 };
        static const uint16_t v1 = 0x79f9, v2 = 0xb49f;          // the shadow's violet, dark and light
        if (s_sc.shadow >= 0) {
            int x, y;
            iso_feet(&s_map, &s_map.units[s_sc.shadow], &x, &y);
            const float fx_ = (float)x, fy_ = (float)y;
            for (int L = 1; L <= 3; L++)
                if (t >= 300 + 600 * (uint32_t)(L - 1) && s_sc.power < L) {
                    s_sc.power = L;
                    if (s_sc.aura >= 0) fx_light_off(s_sc.aura);
                    s_sc.aura = fx_light(fx_, fy_ + 10, 26 + 18 * L, v1, 90 + 50 * L, true);
                    fx_burst(fx_, fy_ - 24, v1, v2, 10 + 10 * L, 30 + 14 * L);
                    snd_play(S_CONFIRM, 140 + 20 * L);
                }
            if (t >= 2100 && t - dt < 2100) {                    // perfect: the flash
                fx_burst(fx_, fy_ - 24, v2, 0xffff, 60, 90);
                fx_screen(FX_SCREEN_NEGATIVE, 160, 1);
                snd_play(S_THUNDER, 200);
            }
            for (int k = 0; k < s_sc.power; k++) fx_aura(fx_, fy_ - 16, 8 + 7 * s_sc.power, v1, v2, FX_SWIRL);
        }
        if (fresh) {
            s_banner[0] = 0;                                     // (nothing over them while they come)
            const int ring[8][2] = { { -2, 0 }, { 0, -2 }, { 2, 0 }, { 0, 2 }, { -2, -2 }, { 2, -2 }, { 2, 2 }, { -2, 2 } };
            for (int k = 0; k < 8 && s_sc.nsum < REALMS; k++) {
                const int c = s_sc.vf[0] + ring[k][0], r = s_sc.vf[1] + ring[k][1];
                if (!sc_free(c, r)) continue;
                const int realm = s_sc.nsum;
                foe_t foe;
                foe_make(s_sc_foes[realm], realm, 5, false, &foe);
                const int i = sc_unit(foe.art, true, c, r);
                if (i < 0) break;
                s_map.units[i].shade = foe.shade;
                s_f[i].foe = foe;
                s_f[i].name = s_f[i].foe.name;
                s_sc.sum[s_sc.nsum++] = i;
                int x, y;
                iso_world(&s_map, c, r, &x, &y);
                char an[16];
                snprintf(an, sizeof(an), "fx.circle.%d", g_realms[realm].element);
                fx_play(fart_anim(&g_art, an), (float)x, (float)y, false, POWER + 600 * (uint32_t)realm);
            }
        }
        for (int k = 0; k < s_sc.nsum; k++)
            if (t >= POWER + 800 + 600 * (uint32_t)k && s_map.units[s_sc.sum[k]].hidden) {
                const int e = g_realms[k].element;
                sc_appear(s_sc.sum[k], el_565(e, false), el_565(e, true));
                snd_play(S_ENCOUNTER, 150);
            }
        if (t >= POWER + 800 + 600 * REALMS + 1400) sc_go(SC_TAUNT);   // a look at them all before it speaks again
        break;
    }
    case SC_TAUNT:
        if (fresh) {
            banner("Acabem com eles!", 3000);
            if (s_sc.aura >= 0) fx_light_off(s_sc.aura);       // (its power spent)
            s_sc.aura = -1;
        }
        if (t >= 3400) {
            heroes_middle();
            sc_focus(s_sc.hc, s_sc.hr);
            sc_go(SC_LOST);
        }
        break;
    case SC_LOST:                                                // back on the heroes; a silence; the creatures come
        if (fresh) banner("Oh não, estamos perdidos...", 2600);
        if (t >= 3800 && t - dt < 3800) {
            for (int k = 0; k < s_sc.nsum; k++) sc_walk(s_sc.sum[k], s_sc.hc, s_sc.hr, 5, 3);   // (not onto them)
            snd_play(S_ENCOUNTER, 170);
        }
        if (t >= 5400) {
            if (!sc_portal_spot(2, true, s_sc.hp, s_sc.hf) && !sc_portal_spot(2, false, s_sc.hp, s_sc.hf)) {
                sc_go(SC_FADE);
                break;
            }
            sc_go(SC_DOOR);
        }
        break;
    case SC_DOOR:                                                // a golden portal by the heroes
        if (t >= 300 && s_portal_c[1] < 0) sc_door(1, s_sc.hp);
        if (t >= 900 && s_portal_c[1] >= 0 && !portal_shown(&s_portal[1])) portal_open(&s_portal[1]);
        if (t >= 1800) sc_go(SC_RESCUER);
        break;
    case SC_RESCUER:                                             // the hero left out steps out of it, then aside
        if (s_sc.rescuer < 0) {
            int who = -1;
            for (int i = 0; i < ROSTER && who < 0; i++)
                if (!g_save.heroes[i].in_party) who = i;
            if (who < 0) {
                sc_go(SC_WALK);
                break;
            }
            hero_t *h = &g_save.heroes[who];
            s_sc.rescuer = sc_unit(g_classes[h->cls].art, false, s_sc.hf[0], s_sc.hf[1]);
            if (s_sc.rescuer >= 0) {
                s_f[s_sc.rescuer].hero = true;
                s_f[s_sc.rescuer].h = h;
                s_f[s_sc.rescuer].slot = PARTY_MAX;              // (not one of the battle's party)
                dress(s_sc.rescuer);
                sc_appear(s_sc.rescuer, 0xffe0, 0xffff);
            }
            snprintf(line, sizeof(line), "%s: Sigam-me!!!", h->name);
            banner(line, 2400);
            snd_play(S_REVIVE, 200);
        }
        if (t >= 1600 && t - dt < 1600 && s_sc.rescuer >= 0) {   // out of the way of the portal
            static const int8_t dc[4] = { 1, 0, -1, 0 }, dr[4] = { 0, 1, 0, -1 };
            for (int d = 0; d < 4; d++) {
                const int c = s_sc.hf[0] + dc[d], r = s_sc.hf[1] + dr[d];
                if ((c != s_sc.hp[0] || r != s_sc.hp[1]) && sc_free(c, r)) {
                    sc_walk(s_sc.rescuer, c, r, 1, 0);
                    break;
                }
            }
        }
        if (t >= 2600) sc_go(SC_WALK);
        break;
    case SC_WALK: {                                              // one by one into the portal, the rescuer last
        if (s_sc.walker >= 0) {
            iso_unit_t *u = &s_map.units[s_sc.walker];
            if (iso_busy(u) && t < 6000) break;                  // still on the way
            sc_vanish(s_sc.walker);                              // there (or as near as it got): into the light
            s_sc.walker = -1;
            s_sc.t = 0;
            break;
        }
        if (t < 250) break;
        int next = -1;
        for (int i = 0; i < s_map.nunits && next < 0; i++)
            if (s_f[i].hero && i != s_sc.rescuer && !s_map.units[i].hidden) next = i;
        if (next < 0 && s_sc.rescuer >= 0 && !s_map.units[s_sc.rescuer].hidden) next = s_sc.rescuer;
        if (next < 0) {                                          // all gone: the portal closes
            if (s_portal_c[1] >= 0 && portal_shown(&s_portal[1])) portal_close(&s_portal[1]);
            sc_go(SC_FADE);
            break;
        }
        if (s_f[next].down) {                                    // a fallen hero: the light takes it where it lies
            sc_vanish(next);
            s_sc.t = 0;
            break;
        }
        s_sc.walker = next;
        sc_focus(s_sc.hf[0], s_sc.hf[1]);
        if (!sc_walk(next, s_sc.hf[0], s_sc.hf[1], 30, 0)) s_sc.t = 6000;   // no way there: at once
        else s_sc.t = 0;
        break;
    }
    case SC_FADE:
        if (t >= 1200) scene_done();
        break;
    }
}

static void scene_skip(void)
{
    if (s_sc.aura >= 0) fx_light_off(s_sc.aura);
    s_sc.aura = -1;
    if (s_sc.step != SC_FADE && s_sc.t > 300) sc_go(SC_FADE);
}

// The dark: coming out of it at the start, going into it at the end (a fade over the whole screen).
static void scene_draw(const ui_t *u)
{
    int k;
    if (s_sc.step == SC_DAWN) k = s_sc.packs ? (int)(s_sc.t * 256 / 900) : 0;
    else if (s_sc.step == SC_FADE) k = 256 - (int)(s_sc.t * 256 / 900);
    else return;
    if (k < 0) k = 0;
    if (k > 256) k = 256;
    for (int i = 0; i < u->w * u->h; i++) {
        const uint16_t v = u->px[i];
        u->px[i] = (uint16_t)(((((v >> 11) * k) >> 8) << 11) | (((((v >> 5) & 63) * k) >> 8) << 5) | (((v & 31) * k) >> 8));
    }
}

// The tests' "último golpe" (the last realm's first fase, its boss battle): the creatures but the boss fall, the boss
// comes, is left at 1 PV with a hero beside it, on the heroes' turn: one blow wins and the scene follows.
void battle_host_kill(int i);
void battle_host_place(int i, int c, int r, int dir);
static void test_hit_update(void)
{
    if (!s_test_hit || s_st != ST_CHOOSE || s_boss_in >= 0) return;
    int boss = -1;
    for (int i = 0; i < s_map.nunits; i++)
        if (!s_f[i].hero && s_f[i].foe.boss && !s_f[i].down && !s_f[i].absent) boss = i;
    if (s_test_hit == 1) {                                       // the others fall
        s_test_hit = 2;
        battle_host_kill(-1);
        return;
    }
    if (boss < 0) {                                              // the boss called in
        const int b = waiting_boss();
        if (b >= 0) boss_enter(b);
        return;
    }
    s_f[boss].hp = 1;
    int hero = -1;
    for (int i = 0; i < s_map.nunits && hero < 0; i++)
        if (s_f[i].hero && !s_f[i].down && !shoots(&s_f[i])) hero = i;
    static const int8_t dc[4] = { 1, 0, -1, 0 }, dr[4] = { 0, 1, 0, -1 };
    for (int d = 0; d < 4 && hero >= 0; d++) {
        const int c = s_map.units[boss].c + dc[d], r = s_map.units[boss].r + dr[d];
        if (!sc_free(c, r)) continue;
        battle_host_place(hero, c, r, (d + 2) & 3);
        s_map.units[hero].dir = face_toward(&s_map.units[hero], s_map.units[boss].c, s_map.units[boss].r);
        cursor_to(hero);
        break;
    }
    banner("Teste: o último golpe", 2500);
    s_test_hit = 0;
}

screen_t battle_frame(const ui_t *u, uint32_t dt)
{
    s_last_ui = *u;
    input();
    if (s_ended) {
        battle_leave();
        return SCR_PARTY;                                         // back to the party (the shop is there)
    }
    if (s_show_end) {                                             // the showcase over or left: the title, no summary
        s_tier_force = 0;
        battle_leave();
        return SCR_TITLE;
    }
    if (s_leave) return SCR_QUIT;                                 // the loop's closing frees the battle
    if (s_st == ST_SUMMARY) s_summary_t += dt;
    if (s_st == ST_SCENE) scene_update(dt);
    if (s_st == ST_OVER && s_grow_win) cheer(dt);
    test_hit_update();
    actions_update(dt);
    ambient(dt);
    fx_update(dt);
    update(dt);
    iso_update(&s_map, dt);
    int cx, cy;
    iso_world(&s_map, s_cc, s_cr, &cx, &cy);
    if (!s_cam_fixed && s_st != ST_SCENE && !(s_st == ST_OVER && s_grow_win)) iso_follow(&s_map, cx, cy, u->w, u->h, dt);   // (a scene moves its own)
    const bool show_cursor = s_st == ST_CHOOSE || s_st == ST_MOVE;
    int shx, shy;                                                 // the screen shaking: the camera, while drawing
    fx_screen_offset(&shx, &shy);
    s_map.camx += shx;
    s_map.camy += shy;
    iso_draw(&s_map, u->px, u->w, u->h, show_cursor ? s_cc : -1, s_cr, g_t);
    boss_shadow(u);
    fx_draw(&g_art, u->px, u->w, u->h, s_map.camx, s_map.camy);
    s_map.camx -= shx;
    s_map.camy -= shy;
    fx_screen_apply(u->px, u->w, u->h);

    for (int i = 0; i < 6; i++) {
        if (!s_pop[i].text[0]) continue;
        const uint32_t age = g_t - s_pop[i].t;
        if (age > 900) {
            s_pop[i].text[0] = 0;
            continue;
        }
        int x, y;
        iso_world(&s_map, s_map.units[s_pop[i].unit].c, s_map.units[s_pop[i].unit].r, &x, &y);
        ui_text(u, x - s_map.camx - 6, y - s_map.camy - 44 + s_pop[i].dy - (int)age / 30, s_pop[i].text, s_pop[i].rgb);
    }
    if (s_st == ST_TARGET) {                                    // the chosen target: a pointer over it
        int x, y;
        iso_feet(&s_map, &s_map.units[s_tlist[s_ti]], &x, &y);
        ui_text(u, x - s_map.camx - 3, y - s_map.camy - 54 - (int)((g_t / 120) % 3), "v", 0xff6050);
        char l[16];
        snprintf(l, sizeof(l), "%d/%d", s_ti + 1, s_tn);
        ui_text(u, u->w - 40, 30, l, 0xc8c8d0);
    }
    if (s_sel >= 0 && s_st != ST_BUSY) {
        int x, y;
        iso_world(&s_map, s_map.units[s_sel].c, s_map.units[s_sel].r, &x, &y);
        ui_text(u, x - s_map.camx - 3, y - s_map.camy - 52 - (int)((g_t / 150) % 3), "v", 0xffe060);
    }
    const int shown = s_sel >= 0 ? s_sel : unit_index(iso_unit_at(&s_map, s_cc, s_cr));
    if (shown >= 0 && s_st != ST_OVER && s_st != ST_SUMMARY && s_st != ST_SCENE) draw_panel(u, shown, 4, u->h - 54);
    if (s_st == ST_TARGET) {                                    // the target's card, with what the action would do
        const int b = unit_index(iso_unit_at(&s_map, s_cc, s_cr));
        effect_t e;
        if (b >= 0 && b != s_sel) {
            const bool ok = predict(s_sel, s_act, s_act_what, b, &e) && s_map.mark[s_cr * COLS + s_cc];
            draw_preview(u, b, u->w - 144, u->h - 54, ok, &e);
        } else if (b == s_sel) {
            if (predict(s_sel, s_act, s_act_what, b, &e)) draw_preview(u, b, 4, u->h - 54, true, &e);
        }
    }
    if (s_st == ST_MENU || s_st == ST_LIST) {
        int bw, bh;
        ui_menu_size(&s_menu, &bw, &bh);
        ui_menu_draw(u, &s_menu, u->w - bw - 4, 4, g_t);
        if (s_st == ST_LIST) {
            int lw, lh;
            ui_menu_size(&s_list, &lw, &lh);
            ui_menu_draw(u, &s_list, u->w - bw - lw - 2, 22, g_t);
        }
    } else if (s_st == ST_BATTLE) {
        int bw, bh;
        ui_menu_size(&s_battle, &bw, &bh);
        ui_menu_draw(u, &s_battle, (u->w - bw) / 2, (u->h - bh) / 2, g_t);
    } else if (s_st == ST_CHOOSE) {                               // the map turns with Select (R1 / L1 on a pad)
        const int hw = ui_hints_width("{s} girar");
        ui_box(u, u->w - hw - 16, 4, hw + 12, 22);
        ui_hints(u, u->w - hw - 10, 11, "{s} girar", 0xf0f0f0);
    } else if (s_st == ST_SHOW) {
        const int hw = ui_hints_width("{YELLOW} menu");
        ui_box(u, u->w - hw - 16, 4, hw + 12, 22);
        ui_hints(u, u->w - hw - 10, 11, "{YELLOW} menu", 0xf0f0f0);
    } else if (s_st == ST_MOVE || s_st == ST_TARGET) {
        ui_box(u, u->w - 172, 4, 168, 22);
        if (s_st == ST_MOVE) ui_hints(u, u->w - 166, 11, "Mover para onde? {RED}", 0xf0f0f0);
        else ui_hints(u, u->w - 166, 11, "Alvo: {LR} {RED} {YELLOW}", 0xf0f0f0);
    }
    if (s_banner[0] && (g_t < s_banner_until || s_st == ST_OVER) && s_st != ST_SUMMARY) ui_banner(u, s_banner, 0xf8d870);
    if (s_st == ST_OVER) {
        ui_box(u, (u->w - 120) / 2, u->h / 2, 120, 22);
        ui_hints(u, (u->w - 120) / 2 + 12, u->h / 2 + 7, "{RED} continuar", 0xf0f0f0);
    }
    if (s_st == ST_SUMMARY) summary_draw(u, s_summary_t);
    if (s_st == ST_SCENE) scene_draw(u);
    return SCR_BATTLE;
}

#ifdef PC_HOST
void battle_debug(void)
{
    printf("state %d sel %d enemy_i %d |", s_st, s_sel, s_enemy_i);
    for (int i = 0; i < s_map.nunits; i++)
        printf(" %s(%d,%d) hp%d%s%s", s_f[i].name, s_map.units[i].c, s_map.units[i].r, s_f[i].hp, s_f[i].down ? " down" : "",
               iso_busy(&s_map.units[i]) ? " busy" : "");
    printf("\n");
}
#endif

// Development hooks (dev_command in taticas.c: the PC host's scripts and the FH1's console): stage a scene, play
// an action, end the battle, to look at it without playing to it.
void battle_host_place(int i, int c, int r, int dir)
{
    if (i < 0 || i >= s_map.nunits) return;
    s_map.units[i].c = s_map.units[i].fc = c;
    s_map.units[i].r = s_map.units[i].fr = r;
    s_map.units[i].dir = dir;
    s_map.units[i].aim = s_map.units[i].face = -1;
    s_cc = c;
    s_cr = r;
}
void battle_host_act(int a, int act, int what, int b)
{
    clear_marks();
    if (start_action(a, act, what, s_map.units[b].c, s_map.units[b].r, false)) {
        s_sel = s_f[a].hero ? a : -1;
        s_after_busy = s_f[a].hero ? ST_MENU : ST_ENEMY;
        s_st = ST_BUSY;
    }
}
void battle_host_counter(int i) { s_map.units[i].counter = true; }
void battle_host_guard(int i)
{
    if (i < 0 || i >= s_map.nunits || !s_f[i].hero) return;
    s_f[i].guard = true;
    if (s_f[i].death) iso_play(&s_map.units[i], s_f[i].death, true);
}
void battle_host_hp(int i, int hp) { if (i >= 0 && i < s_map.nunits) s_f[i].hp = hp; }
void battle_host_log(void)
{
    char l[200];
    int n = snprintf(l, sizeof(l), "state %d:", s_st);
    for (int i = 0; i < s_map.nunits && n < (int)sizeof(l) - 24; i++)
        n += snprintf(l + n, sizeof(l) - n, " %d %s(%d,%d) %d%s", i, s_f[i].name, s_map.units[i].c, s_map.units[i].r, s_f[i].hp,
                      s_f[i].down ? "x" : "");
    fh1_log("%s", l);
}
// Ends the battle as if fought: won (every enemy knocked out by the first hero) or lost (every hero down).
void battle_host_end(bool won)
{
    for (int i = 0; i < s_map.nunits && won; i++)                // a boss still waiting goes down with the rest
        if (s_f[i].absent) {
            s_f[i].absent = s_f[i].down = false;
            s_map.units[i].hidden = false;
        }
    for (int i = 0; i < s_map.nunits; i++)
        if (s_f[i].hero != won && !s_f[i].down) hurt(won ? 0 : i, i, 999);
    s_after_busy = ST_MENU;
    s_st = ST_BUSY;
}
void battle_host_ranged(int i, int range) { s_f[i].range = range; }
// XP the battle will give each hero on top of what its creatures give (shared out at the end, per creature down).
void battle_host_xp(int slot, int xp) { if (slot >= 0 && slot < PARTY_MAX) g_result.xp[slot] += xp; }
// Turns the view a quarter (by: +1 / -1) round the cursor, as Select does; view: one of the four at once.
void battle_host_turn(int by) { iso_turn(&s_map, by, s_cc, s_cr); }
void battle_host_view(int view) { iso_set_view(&s_map, view); }
// The cutaway (units seen through the scenery in front of them) on or off, to compare.
void battle_host_cutaway(bool on) { s_map.cutaway = on; }
// What the view and the scenery animations cost here: a layer rebuild (a turn's half way) and every animated cell
// redrawn at once (the most a frame change can ask), in ms, to the log.
// Scenery changes (dev commands obj, height, top): a tile by its number in the pack (tile.N; -1 none), fx ISO_FX_*.
static int dev_tile(int n) { char t[16]; snprintf(t, sizeof(t), "tile.%d", n); return n < 0 ? ISO_NONE : fart_image(&g_art, t); }

void battle_host_bench(void)
{
    uint32_t t0 = fh1_millis();
    for (int k = 0; k < 4; k++) iso_set_view(&s_map, s_map.view + 1);
    const uint32_t build = fh1_millis() - t0;
    t0 = fh1_millis();
    for (int k = 0; k < 4; k++) iso_redraw_animated(&s_map);
    const uint32_t anim = fh1_millis() - t0;
    // A spinning frame (a quarter of the way into a turn) against a still one, drawn into the screen's buffer (the
    // frame after this draws it again).
    uint32_t spin = 0, still = 0;
    if (s_last_ui.px) {
        const iso_map_t keep = s_map;
        s_map.turn_style = ISO_TURN_SPIN;
        s_map.turn_len = ISO_SPIN_MS;
        s_map.turn_ms = ISO_SPIN_MS / 4;
        s_map.turn_by = 1;
        s_map.turned = false;
        s_map.turn_c = (int16_t)s_cc;
        s_map.turn_r = (int16_t)s_cr;
        t0 = fh1_millis();
        for (int k = 0; k < 4; k++) iso_draw(&s_map, s_last_ui.px, s_last_ui.w, s_last_ui.h, -1, 0, g_t);
        spin = fh1_millis() - t0;
        s_map.turn_ms = 0;
        t0 = fh1_millis();
        for (int k = 0; k < 4; k++) iso_draw(&s_map, s_last_ui.px, s_last_ui.w, s_last_ui.h, -1, 0, g_t);
        still = fh1_millis() - t0;
        s_map.turn_ms = keep.turn_ms;
        s_map.turn_len = keep.turn_len;
        s_map.turn_style = keep.turn_style;
    }
    // Four scenery changes at once, half way (two columns rising, a rock dropping, a top shattering), then the map
    // as it was.
    uint32_t chg = 0;
    if (s_last_ui.px) {
        iso_cell_t was[4];
        const int cs[4][2] = { { s_cc + 1, s_cr }, { s_cc, s_cr + 1 }, { s_cc + 1, s_cr + 1 }, { s_cc + 2, s_cr } };
        int ok = 0;
        for (int k = 0; k < 4; k++) {
            if (!iso_inside(&s_map, cs[k][0], cs[k][1])) continue;
            const iso_cell_t *cl = iso_cell(&s_map, cs[k][0], cs[k][1]);
            was[k] = *cl;
            ok += k < 2 ? iso_set_height(&s_map, cs[k][0], cs[k][1], cl->h + 2, ISO_FX_RISE)
                : k == 2 ? iso_set_obj(&s_map, cs[k][0], cs[k][1], dev_tile(65), ISO_FX_DROP)
                         : iso_set_top(&s_map, cs[k][0], cs[k][1], dev_tile(11), ISO_FX_BREAK);
        }
        for (int k = 0; k < ISO_CHANGES; k++)
            if (s_map.chg[k].len) s_map.chg[k].t = s_map.chg[k].len / 3;
        t0 = fh1_millis();
        for (int k = 0; k < 4; k++) iso_draw(&s_map, s_last_ui.px, s_last_ui.w, s_last_ui.h, -1, 0, g_t);
        chg = (fh1_millis() - t0) / 4;
        for (int k = 0; k < ISO_CHANGES; k++) s_map.chg[k].len = 0;
        memset(s_map.chg_of, 0, (size_t)s_map.cols * s_map.rows);
        for (int k = 0; k < 4; k++)
            if (iso_inside(&s_map, cs[k][0], cs[k][1])) *iso_cell(&s_map, cs[k][0], cs[k][1]) = was[k];
        iso_build_layer(&s_map);
        fh1_log("bench: %d scenery changes running, a frame %u ms", ok, (unsigned)chg);
    }
    fh1_log("bench: layer %u x %u, rebuild %u ms; %d animated cells, all redrawn %u ms; a frame %u ms, spinning %u ms",
            (unsigned)s_map.lw, (unsigned)s_map.lh, (unsigned)(build / 4), s_map.nacells, (unsigned)(anim / 4),
            (unsigned)(still / 4), (unsigned)(spin / 4));
}
void battle_host_scenery(const char *what, int c, int r, int v, int fx)
{
    const bool ok = !strcmp(what, "obj") ? iso_set_obj(&s_map, c, r, dev_tile(v), fx)
                  : !strcmp(what, "height") ? iso_set_height(&s_map, c, r, v, fx)
                  : iso_set_top(&s_map, c, r, dev_tile(v), fx);
    if (!ok) fh1_log("dev: %s %d %d: no change", what, c, r);
}
// The layer built again from scratch (checks that changes left it as a full build would).
void battle_host_relayer(void) { iso_build_layer(&s_map); }
// The layer under the camera against a fresh build: "check: layer ok" or "check: layer differs" (tests grep it).
void battle_host_checklayer(void)
{
    if (!s_last_ui.px) return;
    int box[4];
    const int n = iso_check_layer(&s_map, s_last_ui.w, s_last_ui.h, box);
    if (n == 0) fh1_log("check: layer ok");
    else fh1_log("check: layer differs: %d pixels in %d,%d..%d,%d", n, box[0], box[1], box[2], box[3]);
}
// Spells at a tier for tests (0: by the caster's level), and a spell's looks played at a cell (no caster, no damage).
void battle_host_tier(int tier) { s_tier_force = tier < 0 ? 0 : tier > 3 ? 3 : tier; }
void battle_host_cast(int el, int tier, int c, int r)
{
    if (!iso_inside(&s_map, c, r) || el < 0 || el >= EL_COUNT) return;
    int x, y;
    iso_world(&s_map, c, r, &x, &y);
    static const snd_t sound[EL_COUNT] = { S_HEAL, S_FIRE, S_WATER, S_EARTH, S_THUNDER };
    snd_play(sound[el], 230);
    cast_visual(c, r, c + r, el, tier < 1 ? 1 : tier > 3 ? 3 : tier, (float)x, (float)y - 14);
}
// Looks only: a cell's top cracking, an image (a tile's number) dropped onto a cell to shatter.
void battle_host_crack(int c, int r, int power) { iso_crack(&s_map, c, r, power, 0); }
void battle_host_dropon(int c, int r, int tile) { iso_drop_on(&s_map, c, r, dev_tile(tile), 0); }
// A cell floating (base) and bobbing (group, 0: still).
void battle_host_float(int c, int r, int base, int bob) { iso_set_float(&s_map, c, r, base, bob); }
// A unit knocked out at once (its minions down, a waiting boss comes), and a waiting boss called in now.
void battle_host_kill(int i)
{
    if (i < 0) {                                                  // -1: every creature on the field but bosses
        for (int k = 0; k < s_map.nunits; k++)
            if (!s_f[k].hero && !s_f[k].foe.boss && !s_f[k].down) battle_host_kill(k);
        return;
    }
    if (i >= s_map.nunits || s_f[i].down) return;
    int by = 0;
    while (by < s_map.nunits && !s_f[by].hero) by++;
    hurt(by < s_map.nunits ? by : i, i, s_f[i].hp);
    if (s_st != ST_BUSY) {
        s_after_busy = s_st;
        s_st = ST_BUSY;
    }
}
void battle_host_boss(void)
{
    const int b = waiting_boss();
    if (b >= 0 && s_boss_in < 0) boss_enter(b);
}
// The whole screen: kind (0 negative, 1 wave, 2 shake), ms, strength.
void battle_host_screen(int kind, int ms, int strength) { fx_screen(kind, (uint32_t)ms, strength); }
// How the view turns: 0 spinning, 1 narrowing.
void battle_host_turnstyle(int style) { s_map.turn_style = (uint8_t)(style ? ISO_TURN_NARROW : ISO_TURN_SPIN); }
void battle_host_cam(int x, int y)
{
    s_cam_fixed = true;
    s_map.camx = x;
    s_map.camy = y;
}
void battle_host_target(int a, int act, int what, int c, int r)
{
    s_sel = a;
    start_target(act, what);                     // the real list of targets, then the one at (c, r)
    for (int k = 0; k < s_tn; k++)
        if (s_map.units[s_tlist[k]].c == c && s_map.units[s_tlist[k]].r == r) {
            s_ti = k;
            cursor_to(s_tlist[k]);
        }
}
void battle_host_gear(int i, int weapon, int armour)
{
    if (!s_f[i].hero) return;
    s_f[i].h->weapon = weapon;
    s_f[i].h->armour = armour;
    dress(i);
}

