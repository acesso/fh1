// Each user's own settings follow them: the theme, the language, the system sounds and the volume are kept in their
// folder (/int/users/<id>/prefs) and put back when they become player 1 (the interface's user: a controller of
// theirs connecting, Play as player 1); changed while they play, saved for them within a couple of seconds. They
// travel with the user's backup (their folder). With no users the settings are the unit's, as before.
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "lvgl.h"
#include "esp_log.h"
#include "fh1_users.h"
#include "fh1_ui.h"
#include "fh1_i18n.h"
#include "fh1_audio.h"
#include "fh1_storage.h"
#include "apps_priv.h"

static const char *TAG = "prefs";
static char s_who[FH1_USER_ID_LEN + 1];     // whose settings are on now ("" none)
static char s_last[96];                     // what was last written for them

static void snapshot(char *out, size_t n)
{
    snprintf(out, n, "theme=%s\nlang=%s\nsound_level=%d\nvolume=%u\n", fh1_ui_theme(), fh1_lang(), fh1_ui_sound_level(),
             (unsigned)fh1_audio_master_volume());
}

static void path_of(const char *id, char *out, size_t n) { snprintf(out, n, FH1_INT_PATH "/users/%s/prefs", id); }

static void save_for(const char *id)
{
    char now[96], path[64];
    snapshot(now, sizeof(now));
    if (!strcmp(now, s_last)) return;
    path_of(id, path, sizeof(path));
    FILE *f = fopen(path, "w");
    if (!f) return;
    fputs(now, f);
    fclose(f);
    strlcpy(s_last, now, sizeof(s_last));
}

// Their settings back on (false: they have none yet).
static bool apply_for(const char *id)
{
    char path[64], line[48];
    path_of(id, path, sizeof(path));
    FILE *f = fopen(path, "r");
    if (!f) return false;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *v = strchr(line, '=');
        if (!v) continue;
        *v++ = 0;
        if (!strcmp(line, "theme") && strcmp(v, fh1_ui_theme())) fh1_ui_set_theme(v);
        else if (!strcmp(line, "lang") && strcmp(v, fh1_lang())) fh1_set_lang(v);
        else if (!strcmp(line, "sound_level") && atoi(v) != fh1_ui_sound_level()) fh1_ui_set_sound_level(atoi(v));
        else if (!strcmp(line, "sounds") && (atoi(v) ? 2 : 0) != fh1_ui_sound_level())   // before levels: on was high
            fh1_ui_set_sound_level(atoi(v) ? 2 : 0);
        else if (!strcmp(line, "volume") && atoi(v) != fh1_audio_master_volume()) fh1_audio_set_master_volume((uint8_t)atoi(v));
    }
    fclose(f);
    snapshot(s_last, sizeof(s_last));
    ESP_LOGI(TAG, "settings of user %s put back", id);
    return true;
}

static void tick(lv_timer_t *t)
{
    fh1_user_t u;
    const char *id = fh1_users_player(0, &u) ? u.id : "";
    if (strcmp(id, s_who) != 0) {                  // another user at the interface: theirs on, the last one's kept
        if (s_who[0]) save_for(s_who);
        strlcpy(s_who, id, sizeof(s_who));
        s_last[0] = 0;
        if (id[0] && !apply_for(id)) save_for(id); // none yet: the settings as they are become theirs
        return;
    }
    if (id[0]) save_for(id);                       // written only when something changed
}

void prefs_init(void) { lv_timer_create(tick, 2000, NULL); }
