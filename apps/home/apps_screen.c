#include "apps_screen.h"

#include <stdio.h>

#include "buttons.h"
#include "settings.h"
#include "ui.h"

static const struct {
    const char *label, *program;
} apps[] = {
    {"Manga", "mangas"},  {"Books", "livres"}, {"Audio", "audiobooks"}, {"Words", "words"},      {"Drawing", "notes"},
    {"Files", "files"},   {"Games", "games"},  {"Timer", "timer"},      {"Weather", "meteo"},   {"Calendar", "calendar"},
};
#define APPS (int)(sizeof apps / sizeof *apps)

static struct ui_rect row_rect(int i) {
    return (struct ui_rect){UI_MARGIN, UI_BAR_HEIGHT + UI_GAP + i * UI_ROW_SMALL, screen.width - 2 * UI_MARGIN, UI_ROW_SMALL};
}

static void draw_row(int i) {
    struct ui_rect r = row_rect(i);
    ui_fill(r, WHITE);
    ui_text(r.x, r.y + (r.h - UI_TEXT) / 2, apps[i].label, UI_TEXT, 0, BLACK);
    ui_toggle(r, !app_hidden(apps[i].program));
    ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
    ui_pressable_row(r);
}

void apps_screen_text(char *out, size_t size) {
    int off = 0;
    for (int i = 0; i < APPS; i++) off += app_hidden(apps[i].program);
    if (off) snprintf(out, size, "%d off", off);
    else snprintf(out, size, "All on");
}

int apps_screen(void) {
    ui_clear();
    ui_title_bar("Apps", NULL);
    for (int i = 0; i < APPS; i++) draw_row(i);
    ui_show((struct ui_rect){0, 0, screen.width, screen.height});
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_HOME) return 1;
        if (type == UI_BUTTON && e.down && e.button == BUTTON_BACK) return 0;
        if (type != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0;
        for (int i = 0; i < APPS; i++) {
            if (!ui_inside(row_rect(i), e.x, e.y)) continue;
            app_hide(apps[i].program, !app_hidden(apps[i].program));
            draw_row(i);
            ui_show(row_rect(i));
        }
    }
}
