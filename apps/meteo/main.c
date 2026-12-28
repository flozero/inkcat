// Météo : le temps qu'il fait et qu'il fera, sur un seul écran, comme la météo de l'iPhone en noir et blanc.
//   En haut : la ville (la toucher pour en changer) et « Refresh ».
//   Maintenant : une grande icône, la température, le temps en mots, ressenti, vent et pluie.
//   Les prochaines heures en rangée, puis les 7 jours en lignes (icône, pluie, min–max sur une barre).
//
// Les données viennent d'Open-Meteo (forecast.c) : à l'ouverture, avec « Refresh », et toutes seules
// quand elles ont plus de 30 minutes. Sans réseau : les dernières gardées, avec leur heure.
//
// Usage : ./run.sh apps/meteo (l'émulateur), ou la tuile « Weather » de l'accueil.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "clock.h"
#include "forecast.h"
#include "lang.h"
#include "weather_icons.h"
#include "net.h"
#include "timing.h"
#include "ui.h"
#include "weather.h"

#define REFRESH_AFTER (30 * 60) // les données sont vieilles après 30 minutes
#define RETRY_AFTER (5 * 60)    // sans réseau, on réessaie toutes les 5 minutes
#define TICK_MS 60000           // on regarde l'heure chaque minute

// L'écran, de haut en bas (1264 × 1680).
#define NOW_TOP (UI_BAR_HEIGHT + UI_GAP)
#define NOW_ICON 260
#define TEMP_SIZE 180
#define HOURS_TOP (NOW_TOP + 360)
#define HOURS 8     // les colonnes
#define HOUR_STEP 2 // une colonne toutes les 2 heures
#define HOUR_ICON 84
#define DAYS_TOP (HOURS_TOP + 280)
#define DAY_HEIGHT 90
#define DAY_ICON 70

static struct place place;
static int have_place;
static struct forecast forecast;
static int have_forecast;
static int offline;         // la dernière mise à jour n'a pas eu de réseau
static int drawn_hour = -1; // la première heure affichée (pour redessiner quand une heure passe)

static struct ui_rect full(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

// « −5° » dans l'unité choisie (°C ou °F, lib/weather.h).
static char *degrees(char *out, size_t size, int value) {
    return weather_degrees(out, size, value);
}

// Le jour de la semaine d'une date « 2026-12-19 » (0 : dimanche), méthode de Sakamoto.
static int weekday(const char *date) {
    static const int offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    int y = 0, m = 1, d = 1;
    sscanf(date, "%d-%d-%d", &y, &m, &d);
    if (m < 3) y--;
    return (y + y / 4 - y / 100 + y / 400 + offsets[(m + 11) % 12] + d) % 7;
}

// ---------------------------------------------------------------------------
// Dessin
// ---------------------------------------------------------------------------

// La barre de titre : la ville, et un petit chevron ⌄ après elle (on peut en changer).
static void draw_bar(void) {
    const char *title = have_place ? place.name : tr("Weather");
    ui_title_bar(title, tr("Refresh"));
    int width = ui_text_width(title, UI_TEXT_TITLE, 1);
    int x = UI_BACK_WIDTH + width + UI_GAP, y = UI_STATUS_HEIGHT + UI_TITLE_HEIGHT / 2 + 4;
    int action = screen.width - UI_MARGIN - ui_text_width(tr("Refresh"), UI_TEXT, 1);
    if (x + 30 < action - UI_GAP) {
        ui_line(x - 12, y - 7, x, y + 5, UI_STROKE, BLACK);
        ui_line(x, y + 5, x + 12, y - 7, UI_STROKE, BLACK);
    }
    int left = UI_BACK_WIDTH + UI_GAP / 2, right = x + 30 < action - UI_GAP ? x + UI_GAP : action - UI_GAP;
    ui_pressable_as((struct ui_rect){left, UI_STATUS_HEIGHT, screen.width * 2 / 3 - left, UI_TITLE_HEIGHT},
                    (struct ui_rect){UI_BACK_WIDTH - 12, UI_STATUS_HEIGHT + 16, right - UI_BACK_WIDTH + 12, UI_TITLE_HEIGHT - 32}, UI_RADIUS);
}

// Maintenant : l'icône à gauche ; la température, le temps en mots et les détails à droite.
static void draw_now(void) {
    const struct forecast *f = &forecast;
    weather_icon(UI_MARGIN + NOW_ICON / 2, NOW_TOP + NOW_ICON / 2 - 10, NOW_ICON, f->code, f->day);
    int x = UI_MARGIN + NOW_ICON + 56;
    char text[160], a[16];
    ui_text(x, NOW_TOP, degrees(a, sizeof a, f->temperature), TEMP_SIZE, 1, BLACK);
    ui_text_fit(x, NOW_TOP + TEMP_SIZE + 4, screen.width - UI_MARGIN - x, weather_condition(f->code), UI_TEXT_TITLE, 0,
                BLACK);
    snprintf(text, sizeof text, tr("Feels %s  ·  Wind %d km/h  ·  Rain %d%%"), degrees(a, sizeof a, f->feels_like), f->wind,
             f->rain);
    ui_text_fit(x, NOW_TOP + TEMP_SIZE + 4 + UI_TEXT_TITLE + 24, screen.width - UI_MARGIN - x, text, UI_TEXT_SMALL, 0,
                BLACK);
}

static void separator(int y) {
    ui_fill((struct ui_rect){UI_MARGIN, y, screen.width - 2 * UI_MARGIN, 2}, BLACK);
}

// Les prochaines heures : l'heure, l'icône, la température, en colonnes.
static void draw_hours(void) {
    separator(HOURS_TOP - 30);
    int first = forecast_first_hour(&forecast);
    int width = (screen.width - 2 * UI_MARGIN) / HOURS;
    for (int c = 0; c < HOURS; c++) {
        int i = first + c * HOUR_STEP;
        if (i >= forecast.hour_count) break;
        const struct hour *h = &forecast.hours[i];
        struct ui_rect column = {UI_MARGIN + c * width, HOURS_TOP, width, 0};
        char label[CLOCK_TEXT], a[16];
        clock_text(atoi(h->time + 11), 0, label, sizeof label);
        ui_text_center((struct ui_rect){column.x, HOURS_TOP, width, UI_TEXT_SMALL}, c == 0 ? tr("Now") : label,
                       UI_TEXT_SMALL, c == 0, BLACK);
        weather_icon(column.x + width / 2, HOURS_TOP + UI_TEXT_SMALL + 20 + HOUR_ICON / 2, HOUR_ICON, h->code, h->day);
        ui_text_center((struct ui_rect){column.x, HOURS_TOP + UI_TEXT_SMALL + 40 + HOUR_ICON, width, UI_TEXT},
                       degrees(a, sizeof a, h->temperature), UI_TEXT, 1, BLACK);
    }
    separator(DAYS_TOP - 30);
}

// Les jours : le nom, l'icône, la pluie (à partir de 10 %), puis min et max autour d'une barre
// qui montre où ils sont dans la semaine ; aujourd'hui, un rond marque la température actuelle.
static void draw_days(void) {
    static const char *names[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    int first = forecast_first_day(&forecast);
    int low = 1000, high = -1000;
    for (int i = first; i < forecast.day_count; i++) {
        if (forecast.days[i].low < low) low = forecast.days[i].low;
        if (forecast.days[i].high > high) high = forecast.days[i].high;
    }
    if (high <= low) high = low + 1;
    int right = screen.width - UI_MARGIN;
    int bar_left = UI_MARGIN + 600, bar_right = right - 120;
    for (int i = first; i < forecast.day_count; i++) {
        const struct day *d = &forecast.days[i];
        int y = DAYS_TOP + (i - first) * DAY_HEIGHT, middle = y + DAY_HEIGHT / 2;
        char a[16];
        if (i > first) ui_fill((struct ui_rect){UI_MARGIN, y, right - UI_MARGIN, 2}, BLACK);
        ui_text(UI_MARGIN, middle - UI_TEXT / 2, i == first ? tr("Today") : tr(names[weekday(d->date)]), UI_TEXT, i == first,
                BLACK);
        weather_icon(UI_MARGIN + 250, middle, DAY_ICON, d->code, 1);
        if (d->rain >= 10) {
            snprintf(a, sizeof a, "%d%%", d->rain);
            ui_text(UI_MARGIN + 320, middle - UI_TEXT_SMALL / 2, a, UI_TEXT_SMALL, 0, BLACK);
        }
        degrees(a, sizeof a, d->low);
        ui_text(bar_left - 28 - ui_text_width(a, UI_TEXT, 0), middle - UI_TEXT / 2, a, UI_TEXT, 0, BLACK);
        degrees(a, sizeof a, d->high);
        ui_text(right - ui_text_width(a, UI_TEXT, 1), middle - UI_TEXT / 2, a, UI_TEXT, 1, BLACK);
        // La barre : un rail fin, et en noir la part de la semaine que couvre ce jour.
        int span = bar_right - bar_left;
        struct ui_rect rail = {bar_left, middle - 8, span, 16};
        ui_frame_round(rail, 8, 2, BLACK);
        int from = bar_left + span * (d->low - low) / (high - low);
        int to = bar_left + span * (d->high - low) / (high - low);
        if (to - from < 16) to = from + 16;
        ui_fill_round((struct ui_rect){from, rail.y, to - from, rail.h}, 8, BLACK);
        if (i == first) {
            int now = forecast.temperature < low ? low : forecast.temperature > high ? high : forecast.temperature;
            int x = bar_left + span * (now - low) / (high - low);
            ui_circle(x, middle, 15, 0, BLACK);
            ui_circle(x, middle, 9, 0, WHITE);
        }
    }
}

// « Updated 18:07 », en bas.
static void draw_updated(void) {
    char text[64], clock[CLOCK_TEXT];
    struct tm t;
    localtime_r(&forecast.updated, &t);
    clock_text(t.tm_hour, t.tm_min, clock, sizeof clock);
    snprintf(text, sizeof text, tr("Updated %s"), clock);
    if (time(NULL) - forecast.updated > 20 * 3600) { // pas d'aujourd'hui : la date aussi
        static const char *months[] = {"Jan", "Feb", "Mar", "Apr", "month|May", "Jun",
                                       "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        snprintf(text, sizeof text, tr("Updated %s %d, %s"), tr(months[t.tm_mon]), t.tm_mday, clock);
    }
    ui_text_center((struct ui_rect){0, screen.height - UI_MARGIN - UI_TEXT_SMALL, screen.width, UI_TEXT_SMALL}, text,
                   UI_TEXT_SMALL, 0, BLACK);
}

static void draw(void) {
    ui_clear();
    draw_bar();
    if (have_forecast) {
        draw_now();
        draw_hours();
        draw_days();
        draw_updated();
        drawn_hour = forecast_first_hour(&forecast);
    }
}

// Rien à montrer : pourquoi, au milieu (pas de ville trouvée, ou pas de réseau).
static void draw_empty(void) {
    const char *title = offline ? tr("No connection") : tr("No city");
    const char *hint = offline ? tr("Tap Refresh to try again") : tr("Tap the title to choose one");
    ui_text_center((struct ui_rect){0, 560, screen.width, UI_TEXT_TITLE}, title, UI_TEXT_TITLE, 1, BLACK);
    ui_text_center((struct ui_rect){0, 560 + UI_TEXT_TITLE + 30, screen.width, UI_TEXT}, hint, UI_TEXT, 0, BLACK);
}

// ---------------------------------------------------------------------------
// Les données
// ---------------------------------------------------------------------------

static time_t last_try;

// Va chercher les prévisions. quiet : sans message (la mise à jour toute seule). 1 si elles sont arrivées.
static int update(int quiet) {
    last_try = time(NULL);
    long start = now_ms();
    if (!quiet) ui_message(tr("Loading…"));
    int found = have_place ? 1 : place_default(&place);
    have_place = found == 1;
    int ok = have_place && forecast_fetch(&place, &forecast);
    offline = !ok && found != 0;
    if (!quiet) ui_message_hide();
    printf("meteo : mise à jour %s en %ld ms\n", ok ? "ok" : "ratée", now_ms() - start);
    fflush(stdout);
    if (ok) {
        have_forecast = 1;
        draw();
        ui_show(full());
    } else if (!quiet) {
        if (!have_forecast) {
            draw();
            draw_empty();
            ui_show(full());
        } else {
            ui_say(tr("No connection"), 1500);
        }
    }
    return ok;
}

int main(void) {
    long start = now_ms();
    if (ui_open() < 0) return 1;
    net_set_timeout(8000);
    have_place = place_load(&place);
    have_forecast = have_place && forecast_load(&forecast);
    draw();
    ui_show_open();
    printf("meteo : écran (gardé : %s) en %ld ms\n", have_forecast ? "oui" : "non", now_ms() - start);
    update(0);
    printf("meteo : à jour en %ld ms depuis l'ouverture\n", now_ms() - start);
    fflush(stdout);

    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, TICK_MS);
        if (type == UI_TIMEOUT) {
            // Les données sont vieilles : on réessaie (sans réseau, pas plus de toutes les 5 minutes).
            time_t now = time(NULL);
            if (have_place && now - forecast.updated >= REFRESH_AFTER && now - last_try >= RETRY_AFTER &&
                update(1)) {
                continue;
            }
            // Une heure est passée : les colonnes avancent.
            if (have_forecast && forecast_first_hour(&forecast) != drawn_hour) {
                draw();
                ui_show(full());
            }
            continue;
        }
        if (type != UI_TAP) continue; // les boutons de page ne font rien ici
        int hit = ui_title_bar_hit(e.x, e.y);
        if (hit == UI_BACK) return 0; // vers l'accueil
        if (hit == UI_ACTION) {
            update(0);
        } else if (e.y >= UI_STATUS_HEIGHT && e.y < UI_BAR_HEIGHT) { // le titre : changer de ville
            int chosen = weather_choose_city(&place);
            if (chosen >= 0) {
                if (chosen) have_place = 1, have_forecast = 0;
                draw();
                if (!chosen && !have_forecast) draw_empty();
                ui_show(full());
            }
            if (chosen == 1) update(0);
        }
    }
}
