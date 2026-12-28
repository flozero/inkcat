// Un événement : son titre, son jour, son heure ou toute la journée, et quand le rappeler. « Save » en haut à droite.
#include <stdio.h>
#include <time.h>

#include "clock.h"
#include "lang.h"
#include "screens.h"
#include "status.h"
#include "ui.h"

#define ROWS_TOP (UI_BAR_HEIGHT + UI_GAP / 2)
#define STEP 5 // les minutes, de 5 en 5
#define NUMBER_SIZE 200

enum { ROW_TITLE, ROW_DAY, ROW_ALL_DAY };
enum { HOURS, MINUTES };

static struct event event;
static int time_kept; // l'heure, gardée pendant « All day »

static const int reminders[] = {EVENT_NO_REMINDER, 0, 15, 60, 24 * 60};
static const char *const reminder_names[] = {"reminder|None", "On time", "15 min", "1 hour", "1 day"};
#define REMINDERS 5

static struct ui_rect row_rect(int row) {
    return (struct ui_rect){UI_MARGIN, ROWS_TOP + row * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

// Le jour d'avant (-1) ou d'après (+1) : deux boutons au bout de la ligne.
static struct ui_rect day_button(int step) {
    struct ui_rect r = row_rect(ROW_DAY);
    return (struct ui_rect){r.x + r.w - (step > 0 ? UI_TOUCH : 2 * UI_TOUCH + UI_GAP), r.y + (r.h - UI_BUTTON_HEIGHT) / 2, UI_TOUCH, UI_BUTTON_HEIGHT};
}

// L'heure : + au-dessus de chaque nombre, − dessous.
static struct ui_rect number_rect(int which) {
    return (struct ui_rect){screen.width / 2 + (which == HOURS ? -360 : 60), 824, 300, 220};
}

static struct ui_rect step_rect(int which, int step) {
    struct ui_rect r = number_rect(which);
    return (struct ui_rect){r.x, step > 0 ? r.y - UI_BUTTON_HEIGHT - 8 : r.y + r.h + 8, r.w, UI_BUTTON_HEIGHT};
}

#define TIME_RECT ((struct ui_rect){0, 700, screen.width, 470})
#define REMINDER_TOP (event.minutes == EVENT_ALL_DAY ? 730 : 1220) // sans l'heure, il remonte

// Toute la journée : None, 9 h ce jour-là, ou la veille.
static int reminder_shown(int i) {
    return event.minutes != EVENT_ALL_DAY || (reminders[i] != 15 && reminders[i] != 60);
}

static struct ui_rect reminder_rect(int i) {
    int shown = 0, place = 0;
    for (int k = 0; k < REMINDERS; k++) {
        if (k == i) place = shown;
        shown += reminder_shown(k);
    }
    int width = (screen.width - 2 * UI_MARGIN) / shown;
    return (struct ui_rect){UI_MARGIN + place * width, REMINDER_TOP + UI_TEXT + UI_GAP, width, UI_BUTTON_HEIGHT};
}

static struct ui_rect delete_rect(void) {
    return (struct ui_rect){UI_MARGIN, screen.height - UI_GAP - UI_BUTTON_HEIGHT, screen.width - 2 * UI_MARGIN, UI_BUTTON_HEIGHT};
}

static void draw_line(int row, const char *name) {
    struct ui_rect r = row_rect(row);
    ui_text(r.x, r.y + (r.h - UI_TEXT) / 2, name, UI_TEXT, 0, BLACK);
    ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
}

static void draw_time(void) {
    ui_fill(TIME_RECT, WHITE);
    if (event.minutes == EVENT_ALL_DAY) return;
    int hour = event.minutes / 60, values[] = {hour, event.minutes % 60};
    if (clock_12()) values[HOURS] = hour % 12 ? hour % 12 : 12;
    for (int which = HOURS; which <= MINUTES; which++) {
        char text[8];
        snprintf(text, sizeof text, "%02d", values[which]);
        ui_button(step_rect(which, 1), "+", UI_PLAIN);
        ui_text_center(number_rect(which), text, NUMBER_SIZE, 1, BLACK);
        ui_button(step_rect(which, -1), "−", UI_PLAIN);
    }
    struct ui_rect r = number_rect(HOURS);
    ui_text_center((struct ui_rect){screen.width / 2 - 60, r.y - 16, 120, r.h}, ":", NUMBER_SIZE, 1, BLACK);
    if (clock_12()) ui_text_center((struct ui_rect){screen.width / 2 - 60, step_rect(HOURS, -1).y, 120, UI_BUTTON_HEIGHT}, hour < 12 ? "AM" : "PM", UI_TEXT, 1, BLACK);
}

static void draw(int index) {
    ui_clear();
    ui_title_bar(index < 0 ? tr("New event") : tr("Event"), tr("Save"));
    draw_line(ROW_TITLE, tr("Title"));
    struct ui_rect r = row_rect(ROW_TITLE);
    int room = r.w - 260 - UI_ICON, width = ui_text_width(event.title, UI_TEXT, 1);
    if (width > room) width = room;
    ui_text_fit(r.x + r.w - UI_ICON - width, r.y + (r.h - UI_TEXT) / 2, room, event.title, UI_TEXT, 1, BLACK);
    ui_chevron(r);
    ui_pressable_row(r);

    char day[64];
    status_day(event.year, event.month, event.day, 1, day, sizeof day);
    draw_line(ROW_DAY, day);
    ui_button(day_button(-1), "−", UI_PLAIN);
    ui_button(day_button(1), "+", UI_PLAIN);

    draw_line(ROW_ALL_DAY, tr("All day"));
    ui_toggle(row_rect(ROW_ALL_DAY), event.minutes == EVENT_ALL_DAY);
    ui_pressable_row(row_rect(ROW_ALL_DAY));
    draw_time();

    ui_text(UI_MARGIN, REMINDER_TOP, tr("Reminder"), UI_TEXT, 1, BLACK);
    for (int i = 0; i < REMINDERS; i++) {
        if (!reminder_shown(i)) continue;
        int morning = event.minutes == EVENT_ALL_DAY && reminders[i] == 0;
        char clock[CLOCK_TEXT], at[32];
        snprintf(at, sizeof at, tr("At %s"), clock_text(EVENT_MORNING / 60, 0, clock, sizeof clock));
        ui_option(reminder_rect(i), morning ? at : tr(reminder_names[i]), event.remind == reminders[i]);
    }
    if (index >= 0) ui_button(delete_rect(), tr("Delete"), UI_PLAIN);
}

static void move_day(int step) {
    struct tm t = {.tm_year = event.year - 1900, .tm_mon = event.month - 1, .tm_mday = event.day + step, .tm_hour = 12, .tm_isdst = -1};
    mktime(&t);
    event.year = t.tm_year + 1900, event.month = t.tm_mon + 1, event.day = t.tm_mday;
}

static void toggle_all_day(void) {
    if (event.minutes == EVENT_ALL_DAY) {
        event.minutes = time_kept;
        return;
    }
    time_kept = event.minutes;
    event.minutes = EVENT_ALL_DAY;
    if (event.remind == 15 || event.remind == 60) event.remind = 0;
}

// Un toucher : 1 si quelque chose a changé.
static int change(int x, int y) {
    if (ui_inside(row_rect(ROW_TITLE), x, y)) return ui_keyboard(tr("Title"), event.title, sizeof event.title);
    for (int step = -1; step <= 1; step += 2) {
        if (ui_inside(day_button(step), x, y)) {
            move_day(step);
            return 1;
        }
        if (event.minutes == EVENT_ALL_DAY) continue;
        int hours = event.minutes / 60, minutes = event.minutes % 60;
        if (ui_inside(step_rect(HOURS, step), x, y)) hours = (hours + step + 24) % 24;
        else if (ui_inside(step_rect(MINUTES, step), x, y)) minutes = (minutes + step * STEP + 60) % 60;
        else continue;
        event.minutes = hours * 60 + minutes;
        return 1;
    }
    if (ui_inside(row_rect(ROW_ALL_DAY), x, y)) {
        toggle_all_day();
        return 1;
    }
    for (int i = 0; i < REMINDERS; i++) {
        if (!reminder_shown(i) || !ui_inside(reminder_rect(i), x, y)) continue;
        event.remind = reminders[i];
        return 1;
    }
    return 0;
}

void event_screen(int index, struct event start) {
    event = start;
    time_kept = event.minutes == EVENT_ALL_DAY ? 9 * 60 : event.minutes;
    if (index < 0 && (!ui_keyboard(tr("New event"), event.title, sizeof event.title) || !event.title[0])) return;
    struct ui_rect all = {0, 0, screen.width, screen.height};
    draw(index);
    ui_show(all);
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        int hit = ui_title_bar_hit(e.x, e.y);
        if (hit == UI_BACK) return;
        if (hit == UI_ACTION && event.title[0]) {
            if (events_put(index, &event) < 0) ui_say(tr("Could not save the event"), 2000);
            return;
        }
        if (index >= 0 && ui_inside(delete_rect(), e.x, e.y) && ui_confirm(tr("Delete this event?"), tr("Delete"), tr("Keep"))) {
            events_remove(index);
            return;
        }
        if (change(e.x, e.y)) {
            draw(index);
            ui_show(all);
        }
    }
}
