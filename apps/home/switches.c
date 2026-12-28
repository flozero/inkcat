#include "switches.h"

#include <stdio.h>

#include "buttons.h"
#include "lang.h"
#include "settings.h"
#include "ui.h"

// Un réglage oui/non de settings.json ; absent : allumé. off : sa valeur quand il est éteint.
struct row {
    const char *label, *detail, *key;
    int off;
};
static const struct row apps[] = {
    {"Manga", NULL, "hide_mangas", 1}, {"Books", NULL, "hide_livres", 1}, {"Audio", NULL, "hide_audiobooks", 1},
    {"Words", NULL, "hide_words", 1},  {"Drawing", NULL, "hide_notes", 1}, {"Files", NULL, "hide_files", 1},
    {"Games", NULL, "hide_games", 1},  {"Timer", NULL, "hide_timer", 1},  {"Weather", NULL, "hide_meteo", 1},
    {"Calendar", NULL, "hide_calendar", 1},
};
static const struct row automatic[] = {
    {"Download new chapters", "Once a day, for the series in your library", "auto_download", 0},
    {"Look for updates", "Once an hour. You choose when to install", "update_check", 0},
};
static const struct {
    const char *title;
    const struct row *rows;
    int count, height;
} screens[] = {
    {"Apps", apps, sizeof apps / sizeof *apps, UI_ROW_SMALL},
    {"Automatic", automatic, sizeof automatic / sizeof *automatic, UI_ROW_HEIGHT},
};

static int is_on(const struct row *row) {
    cJSON *json = settings_read();
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(json, row->key);
    int off = row->off ? cJSON_IsTrue(value) : cJSON_IsFalse(value);
    cJSON_Delete(json);
    return !off;
}

static struct ui_rect row_rect(int which, int i) {
    int height = screens[which].height;
    return (struct ui_rect){UI_MARGIN, UI_BAR_HEIGHT + UI_GAP + i * height, screen.width - 2 * UI_MARGIN, height};
}

static void draw_row(int which, int i) {
    const struct row *row = &screens[which].rows[i];
    struct ui_rect r = row_rect(which, i);
    ui_fill(r, WHITE);
    int y = r.y + (r.h - UI_TEXT - (row->detail ? UI_TEXT_SMALL + 8 : 0)) / 2;
    ui_text(r.x, y, tr(row->label), UI_TEXT, row->detail != NULL, BLACK);
    if (row->detail) ui_text(r.x, y + UI_TEXT + 8, tr(row->detail), UI_TEXT_SMALL, 0, BLACK);
    ui_toggle(r, is_on(row));
    ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
    ui_pressable_row(r);
}

void switches_text(int which, char *out, size_t size) {
    int off = 0;
    for (int i = 0; i < screens[which].count; i++) off += !is_on(&screens[which].rows[i]);
    if (off) snprintf(out, size, tr("%d off"), off);
    else snprintf(out, size, "%s", tr("All on"));
}

int switches_screen(int which) {
    ui_clear();
    ui_title_bar(tr(screens[which].title), NULL);
    for (int i = 0; i < screens[which].count; i++) draw_row(which, i);
    ui_show((struct ui_rect){0, 0, screen.width, screen.height});
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_HOME) return 1;
        if (type == UI_BUTTON && e.down && e.button == BUTTON_BACK) return 0;
        if (type != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0;
        for (int i = 0; i < screens[which].count; i++) {
            if (!ui_inside(row_rect(which, i), e.x, e.y)) continue;
            const struct row *row = &screens[which].rows[i];
            settings_set_bool(row->key, is_on(row) ? row->off : !row->off);
            draw_row(which, i);
            ui_show(row_rect(which, i));
        }
    }
}
