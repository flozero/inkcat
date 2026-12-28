#include "update_row.h"

#include <stdio.h>

#include "json_file.h"
#include "lang.h"
#include "update.h"
#include "version.h"

static int shown; // la ligne est dessinée

struct ui_rect update_row_rect(void) {
    return (struct ui_rect){UI_MARGIN, screen.height - UI_GAP - UI_ROW_SMALL, screen.width - 2 * UI_MARGIN, UI_ROW_SMALL};
}

void update_row_draw(void) {
    struct ui_rect r = update_row_rect();
    shown = update_state() == UPDATE_READY;
    ui_fill(r, WHITE);
    if (!shown) return;
    cJSON *release = update_release();
    char title[100], date[UPDATE_VERSION_SIZE];
    update_short(json_text(release, "version"), date, sizeof date);
    snprintf(title, sizeof title, tr("Update available  ·  %s"), date);
    cJSON_Delete(release);
    ui_fill((struct ui_rect){r.x, r.y - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
    ui_row(r, title, NULL);
}

void update_row_tick(void) {
    version_tick();
    if (shown == (update_state() == UPDATE_READY)) return;
    update_row_draw();
    struct ui_rect r = update_row_rect();
    ui_show((struct ui_rect){r.x, r.y - UI_HAIRLINE, r.w, r.h + UI_HAIRLINE});
}

int update_row_tap(int x, int y) {
    if (!shown || !ui_inside(update_row_rect(), x, y)) return 0;
    version_window(VERSION_OFFER);
    return 1;
}
