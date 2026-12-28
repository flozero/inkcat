// Un jour : ses événements, « Add » en haut à droite. Toucher un événement le modifie.
#include <stdio.h>

#include "buttons.h"
#include "clock.h"
#include "lang.h"
#include "screens.h"
#include "status.h"
#include "ui.h"

#define TOP (UI_BAR_HEIGHT + UI_GAP / 2)

static int year, month, day, page;
static int shown[EVENTS_MAX], count; // les événements du jour : leur index dans events_read

static int per_page(void) {
    return (ui_pager_rect().y - TOP) / UI_ROW_HEIGHT;
}

static struct ui_rect row_rect(int row) {
    return (struct ui_rect){UI_MARGIN, TOP + row * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

static const char *remind_text(const struct event *e) {
    static char morning[48];
    char clock[CLOCK_TEXT];
    if (e->remind == EVENT_NO_REMINDER) return "";
    if (e->remind == 0 && e->minutes == EVENT_ALL_DAY) {
        snprintf(morning, sizeof morning, tr(" · reminder at %s"), clock_text(EVENT_MORNING / 60, 0, clock, sizeof clock));
        return morning;
    }
    if (e->remind == 0) return tr(" · reminder");
    if (e->remind == 15) return tr(" · reminder 15 min before");
    if (e->remind == 60) return tr(" · reminder 1 hour before");
    return tr(" · reminder 1 day before");
}

static void draw(void) {
    const struct event *events;
    int all = events_read(&events);
    count = 0;
    for (int i = 0; i < all; i++) {
        if (events[i].year == year && events[i].month == month && events[i].day == day) shown[count++] = i;
    }
    int pages = (count + per_page() - 1) / per_page();
    if (page >= pages) page = pages ? pages - 1 : 0;

    char title[64];
    status_day(year, month, day, 1, title, sizeof title);
    ui_clear();
    ui_title_bar(title, tr("Add"));
    if (!count) {
        ui_text_center((struct ui_rect){0, 420, screen.width, UI_TEXT_TITLE}, tr("Nothing this day"), UI_TEXT_TITLE, 1, BLACK);
    }
    for (int row = 0; row < per_page() && page * per_page() + row < count; row++) {
        const struct event *e = &events[shown[page * per_page() + row]];
        char when[32], text[96];
        event_time(e, when, sizeof when);
        snprintf(text, sizeof text, "%s%s", when, remind_text(e));
        ui_row(row_rect(row), e->title, text);
    }
    ui_pager(page, pages, 0);
}

static void show(void) {
    draw();
    ui_show((struct ui_rect){0, 0, screen.width, screen.height});
}

void day_screen(int y, int m, int d) {
    year = y, month = m, day = d, page = 0;
    show();
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1), turn = ui_pager_turn(&e);
        if (turn) {
            if (page + turn >= 0 && (page + turn) * per_page() < count) page += turn, show();
            continue;
        }
        if (type != UI_TAP) continue;
        int hit = ui_title_bar_hit(e.x, e.y);
        if (hit == UI_BACK) return;
        if (hit == UI_ACTION) {
            event_screen(-1, (struct event){.year = year, .month = month, .day = day, .minutes = 9 * 60});
            show();
            continue;
        }
        for (int row = 0; row < per_page() && page * per_page() + row < count; row++) {
            if (!ui_inside(row_rect(row), e.x, e.y)) continue;
            const struct event *events;
            int index = shown[page * per_page() + row];
            events_read(&events);
            event_screen(index, events[index]);
            show();
            break;
        }
    }
}
