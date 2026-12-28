#include "date_screen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "buttons.h"
#include "clock.h"
#include "events.h"
#include "lang.h"
#include "paths.h"
#include "status.h"
#include "ui.h"
#include "weather.h"
#include "wifi.h"

void date_screen_text(char *out, size_t size) {
    clock_zone_city(out, size);
    if (!out[0]) snprintf(out, size, "%s", tr("Not set"));
}

enum { ROW_ZONE, ROW_FORMAT, ROW_UPDATE, ROWS };

static struct ui_rect row_rect(int i) {
    return (struct ui_rect){UI_MARGIN, UI_BAR_HEIGHT + UI_GAP + i * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

static void draw_row(int i, const char *label, const char *detail) {
    struct ui_rect r = row_rect(i);
    int y = r.y + (r.h - UI_TEXT - UI_TEXT_SMALL - 8) / 2;
    ui_text(r.x, y, label, UI_TEXT, 1, BLACK);
    ui_text(r.x, y + UI_TEXT + 8, detail, UI_TEXT_SMALL, 0, BLACK);
    ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
    ui_pressable_row(r);
}

static void show(void) {
    char date[64], clock[CLOCK_TEXT], city[96], now[96];
    ui_clear();
    ui_title_bar(tr("Date and time"), NULL);
    date_screen_text(city, sizeof city);
    draw_row(ROW_ZONE, tr("Time zone"), city);
    ui_chevron(row_rect(ROW_ZONE));
    draw_row(ROW_FORMAT, tr("24-hour clock"), clock_12() ? "4:47 PM" : "16:47");
    ui_toggle(row_rect(ROW_FORMAT), !clock_12());
    status_date(date, sizeof date, clock, sizeof clock);
    snprintf(now, sizeof now, "%s, %s", date, clock);
    draw_row(ROW_UPDATE, tr("Set the time from the internet"), now);
    ui_chevron(row_rect(ROW_UPDATE));
    ui_show((struct ui_rect){0, 0, screen.width, screen.height});
}

static void choose_zone(void) {
    struct place p;
    if (weather_find_city(&p) != 1) return;
    if (clock_zone_set(p.timezone, p.name) < 0) ui_say(tr("The reader does not know this time zone"), 2000);
    else events_zone_changed();
}

static void update(void) {
    char name[64], path[600], command[700];
    if (wifi_current(name, sizeof name) != 1) {
        ui_say(tr("Turn on Wi-Fi first"), 2000);
        return;
    }
    ui_message(tr("Connecting…"));
    snprintf(path, sizeof path, "%s/clock.sh", path_root());
    snprintf(command, sizeof command, "sh '%s' > /dev/null 2>&1", path);
    int ok = access(path, R_OK) == 0 && system(command) == 0;
    ui_message_hide();
    if (!ok) ui_say(tr("Could not get the time"), 2000);
}

int date_screen(void) {
    show();
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, status_ms_to_next_minute());
        if (type == UI_HOME) return 1;
        if (type == UI_BUTTON && e.down && e.button == BUTTON_BACK) return 0;
        if (type == UI_TIMEOUT) show(); // une nouvelle minute
        if (type != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0;
        for (int i = 0; i < ROWS; i++) {
            if (!ui_inside(row_rect(i), e.x, e.y)) continue;
            if (i == ROW_ZONE) choose_zone();
            if (i == ROW_FORMAT) clock_set_12(!clock_12());
            if (i == ROW_UPDATE) update();
            show();
        }
    }
}
