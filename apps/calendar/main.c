// Calendar : un mois en grille (les semaines commencent le lundi), aujourd'hui dans un rond noir.
// Un point sous un jour : il a des événements ; le toucher ouvre ce jour (day.c).
// Le titre : « December 2026 ». Les boutons de page passent au mois suivant ou précédent ; « Today », à droite
// de la barre de titre quand un autre mois est affiché, revient au mois d'aujourd'hui. La flèche retour quitte.
//
// Pas de tuile sur l'accueil : on l'ouvre en touchant l'heure de la barre d'état (lib/status_bar.c), puis
// « Calendar », ou le prochain événement, sur l'accueil (« --day 2026-12-28 »). En quittant, on revient d'où l'on vient.
//
// Usage : ./run.sh apps/calendar (l'émulateur).

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "buttons.h"
#include "events.h"
#include "lang.h"
#include "screens.h"
#include "status.h"
#include "ui.h"

static const char *const months[] = {"January", "February", "March",     "April",   "May",      "June",
                                     "July",    "August",   "September", "October", "November", "December"};
static const char *const weekdays[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};

// La grille, entre les marges, sous la barre de titre : les jours de la semaine, puis 6 semaines au plus (1552 pixels en bas).
#define GRID_TOP (UI_BAR_HEIGHT + UI_GAP)
#define HEAD_HEIGHT UI_ROW_SMALL // « Mon Tue … »
#define WEEK_HEIGHT 200
#define TODAY_RADIUS 44 // le rond noir d'aujourd'hui
#define DOT_RADIUS 7    // un événement, sous le jour
#define DOTS 3          // au plus

static int year, month;       // le mois affiché (month : 0 à 11)
static struct tm today;       // aujourd'hui, relu chaque minute

static void read_today(void) {
    time_t now = time(NULL);
    localtime_r(&now, &today);
}

static int is_today_month(void) {
    return year == today.tm_year + 1900 && month == today.tm_mon;
}

static int days_in(int y, int m) {
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    return m == 1 && leap ? 29 : days[m];
}

// Le jour de la semaine du 1er du mois : 0 lundi … 6 dimanche.
static int first_weekday(int y, int m) {
    struct tm t = {.tm_year = y - 1900, .tm_mon = m, .tm_mday = 1, .tm_hour = 12};
    mktime(&t);
    return (t.tm_wday + 6) % 7;
}

static struct ui_rect full(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

// La case de la colonne c (0 lundi) dans la semaine w (0 la première).
static struct ui_rect day_rect(int c, int w) {
    int width = (screen.width - 2 * UI_MARGIN) / 7;
    return (struct ui_rect){UI_MARGIN + c * width, GRID_TOP + HEAD_HEIGHT + w * WEEK_HEIGHT, width, WEEK_HEIGHT};
}

// Sous le jour d, un point par événement.
static void draw_dots(struct ui_rect r, int d) {
    const struct event *events;
    int count = events_read(&events), here = 0;
    for (int i = 0; i < count; i++) here += events[i].year == year && events[i].month == month + 1 && events[i].day == d;
    if (here > DOTS) here = DOTS;
    for (int i = 0; i < here; i++) {
        ui_circle(r.x + r.w / 2 + (2 * i - here + 1) * 2 * DOT_RADIUS, r.y + r.h / 2 + TODAY_RADIUS + 20, DOT_RADIUS, 0, BLACK);
    }
}

// Le jour du mois sous (x, y), 0 si aucun.
static int day_at(int x, int y) {
    int first = first_weekday(year, month);
    for (int d = 1; d <= days_in(year, month); d++) {
        if (ui_inside(day_rect((first + d - 1) % 7, (first + d - 1) / 7), x, y)) return d;
    }
    return 0;
}

static void draw(void) {
    char title[32];
    snprintf(title, sizeof title, "%s %d", tr(months[month]), year);
    ui_clear();
    ui_title_bar(title, is_today_month() ? NULL : tr("Today"));

    for (int c = 0; c < 7; c++) {
        struct ui_rect r = day_rect(c, 0);
        ui_text_center((struct ui_rect){r.x, GRID_TOP, r.w, HEAD_HEIGHT}, tr(weekdays[c]), UI_TEXT_SMALL, 0, BLACK);
    }
    int first = first_weekday(year, month), count = days_in(year, month);
    int weeks = (first + count + 6) / 7;
    for (int w = 0; w < weeks; w++) { // un trait fin au-dessus de chaque semaine
        struct ui_rect r = day_rect(0, w);
        ui_fill((struct ui_rect){UI_MARGIN, r.y, screen.width - 2 * UI_MARGIN, UI_HAIRLINE}, BLACK);
    }
    for (int d = 1; d <= count; d++) {
        int i = first + d - 1;
        struct ui_rect r = day_rect(i % 7, i / 7);
        char text[4];
        snprintf(text, sizeof text, "%d", d);
        if (is_today_month() && d == today.tm_mday) {
            ui_circle(r.x + r.w / 2, r.y + r.h / 2, TODAY_RADIUS, 0, BLACK);
            ui_text_center(r, text, UI_TEXT, 1, WHITE);
        } else {
            ui_text_center(r, text, UI_TEXT, 0, BLACK);
        }
        draw_dots(r, d);
        ui_pressable(ui_inset(r, 8), UI_RADIUS);
    }
}

// Passe au mois d'à côté (step : -1 ou +1), ou revient à celui d'aujourd'hui (step 0).
static void go(int step) {
    if (step == 0) {
        year = today.tm_year + 1900, month = today.tm_mon;
    } else {
        month += step;
        if (month < 0) month = 11, year--;
        if (month > 11) month = 0, year++;
    }
    draw();
    ui_show(full());
}

int main(int argc, char **argv) {
    if (ui_open() < 0) return 1;
    read_today();
    year = today.tm_year + 1900, month = today.tm_mon;
    int day = 0;
    if (argc > 2 && !strcmp(argv[1], "--day") && sscanf(argv[2], "%d-%d-%d", &year, &month, &day) == 3) {
        day_screen(year, month--, day);
        return 0;
    }
    draw();
    ui_show_open();

    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, status_ms_to_next_minute());
        if (type == UI_TIMEOUT) { // minuit : aujourd'hui change de case
            int before = today.tm_yday;
            read_today();
            if (today.tm_yday != before) {
                draw();
                ui_show(full());
            }
            continue;
        }
        if (type == UI_BUTTON && e.down) { // seuls les boutons de page changent de mois
            go(e.button == BUTTON_FORWARD ? 1 : -1);
            continue;
        }
        if (type != UI_TAP) continue;
        int hit = ui_title_bar_hit(e.x, e.y);
        if (hit == UI_BACK) return 0; // vers l'app d'où l'on vient
        if (hit == UI_ACTION && !is_today_month()) go(0);
        if (!hit && (day = day_at(e.x, e.y))) {
            day_screen(year, month + 1, day);
            draw();
            ui_show(full());
        }
    }
}
