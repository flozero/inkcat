// Calendar : un mois en grille (les semaines commencent le lundi), aujourd'hui dans un rond noir.
// Le titre : « December 2026 ». Les boutons de page passent au mois suivant ou précédent ; « Today », à droite
// de la barre de titre quand un autre mois est affiché, revient au mois d'aujourd'hui. La flèche retour quitte.
//
// Pas de tuile sur l'accueil : on l'ouvre en touchant l'heure de la barre d'état (lib/status_bar.c), puis
// « Calendar ». En quittant, on revient à l'app d'où l'on vient.
//
// Usage : ./run.sh apps/calendar (l'émulateur).

#include <stdio.h>
#include <time.h>

#include "buttons.h"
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

static void draw(void) {
    char title[32];
    snprintf(title, sizeof title, "%s %d", months[month], year);
    ui_clear();
    ui_title_bar(title, is_today_month() ? NULL : "Today");

    for (int c = 0; c < 7; c++) {
        struct ui_rect r = day_rect(c, 0);
        ui_text_center((struct ui_rect){r.x, GRID_TOP, r.w, HEAD_HEIGHT}, weekdays[c], UI_TEXT_SMALL, 0, BLACK);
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

int main(void) {
    if (ui_open() < 0) return 1;
    read_today();
    year = today.tm_year + 1900, month = today.tm_mon;
    draw();
    ui_show_open();

    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, status_ms_to_next_minute());
        if (type == UI_TIMEOUT) { // minuit : aujourd'hui change de case
            int day = today.tm_yday;
            read_today();
            if (today.tm_yday != day) {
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
    }
}
