// L'onglet Timer : choisir une durée, puis le temps qui reste.
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "countdown.h"
#include "lang.h"
#include "timer.h"

static struct countdown shown; // l'état dessiné
static int minutes;            // la durée choisie

// ---------------------------------------------------------------------------
// Choisir : les heures et les minutes, chacune entre + et −, des durées toutes faites, Start
// ---------------------------------------------------------------------------

static const int presets[] = {1, 3, 5, 10, 15, 20, 30, 60};
#define PRESETS 8
#define NUMBER_SIZE 360
#define PRESETS_RECT ((struct ui_rect){UI_MARGIN, 1080, screen.width - 2 * UI_MARGIN, 2 * UI_BUTTON_HEIGHT + UI_GAP})
#define START_RECT ((struct ui_rect){UI_MARGIN, screen.height - UI_GAP - UI_BUTTON_HEIGHT, screen.width - 2 * UI_MARGIN, UI_BUTTON_HEIGHT})

enum { HOURS, MINUTES };

// La colonne des heures ou des minutes, de haut en bas : +, le nombre, son nom, −.
static struct ui_rect number_rect(int which) {
    return (struct ui_rect){screen.width / 2 + (which == HOURS ? -480 : 80), 520, 400, 280};
}

static struct ui_rect step_rect(int which, int step) {
    struct ui_rect r = number_rect(which);
    return (struct ui_rect){r.x + 60, step > 0 ? 400 : 872, r.w - 120, UI_BUTTON_HEIGHT};
}

static struct ui_rect preset_rect(int i) {
    struct ui_rect row = PRESETS_RECT;
    row.y += i / 4 * (UI_BUTTON_HEIGHT + UI_GAP), row.h = UI_BUTTON_HEIGHT;
    return column(row, i % 4, 4);
}

// Ce qui change avec la durée : les deux nombres, le bouton choisi, Start.
static void draw_duration(void) {
    char text[16];
    snprintf(text, sizeof text, "%d", minutes / 60);
    ui_fill(number_rect(HOURS), WHITE);
    ui_text_center(number_rect(HOURS), text, NUMBER_SIZE, 1, BLACK);
    snprintf(text, sizeof text, "%02d", minutes % 60);
    ui_fill(number_rect(MINUTES), WHITE);
    ui_text_center(number_rect(MINUTES), text, NUMBER_SIZE, 1, BLACK);
    for (int i = 0; i < PRESETS; i++) {
        if (presets[i] < 60) snprintf(text, sizeof text, tr("%d min"), presets[i]);
        else snprintf(text, sizeof text, "%d h", presets[i] / 60);
        ui_button(preset_rect(i), text, presets[i] == minutes ? UI_FILLED : UI_PLAIN);
    }
    ui_button(START_RECT, tr("Start"), minutes ? UI_FILLED : UI_DISABLED);
}

static void draw_choice(void) {
    static const char *const names[] = {"hours", "minutes"};
    for (int which = HOURS; which <= MINUTES; which++) {
        struct ui_rect r = number_rect(which);
        ui_button(step_rect(which, 1), "+", UI_PLAIN);
        ui_button(step_rect(which, -1), "−", UI_PLAIN);
        ui_text_center((struct ui_rect){r.x, r.y + r.h, r.w, UI_TEXT}, tr(names[which]), UI_TEXT_SMALL, 0, BLACK);
    }
    draw_duration();
}

static int choose(const struct ui_event *e) {
    int chosen = minutes;
    for (int step = -1; step <= 1; step += 2) { // après 59, 0 : les heures ne bougent pas
        if (ui_inside(step_rect(HOURS, step), e->x, e->y)) chosen = (minutes / 60 + step + 24) % 24 * 60 + minutes % 60;
        if (ui_inside(step_rect(MINUTES, step), e->x, e->y)) chosen = minutes / 60 * 60 + (minutes % 60 + step + 60) % 60;
    }
    for (int i = 0; i < PRESETS; i++) {
        if (ui_inside(preset_rect(i), e->x, e->y)) chosen = presets[i];
    }
    if (minutes && ui_inside(START_RECT, e->x, e->y)) {
        countdown_start(minutes * 60L);
        return 1;
    }
    if (chosen == minutes) return 0;
    minutes = chosen;
    draw_duration();
    ui_show((struct ui_rect){0, number_rect(HOURS).y, screen.width, screen.height - number_rect(HOURS).y});
    return 0;
}

// ---------------------------------------------------------------------------
// En marche ou en pause : ce qui reste, l'heure de fin, Cancel et Pause (Resume)
// ---------------------------------------------------------------------------

static void left_text(char *out, size_t size) {
    long left = shown.end ? countdown_left_ms() : shown.left;
    time_text(out, size, (left + 999) / 1000);
}

static void draw_running(void) {
    char text[64], duration[32];
    left_text(text, sizeof text);
    digits_draw(text);
    minutes_text(duration, sizeof duration, shown.total / 60);
    if (shown.end) {
        time_t end = (time_t)(shown.end / 1000);
        struct tm t;
        localtime_r(&end, &t);
        snprintf(text, sizeof text, tr("%s timer, ends at %02d:%02d"), duration, t.tm_hour, t.tm_min);
    } else {
        snprintf(text, sizeof text, tr("%s timer, paused"), duration);
    }
    struct ui_rect digits = DIGITS_RECT;
    ui_text_center((struct ui_rect){digits.x, digits.y + digits.h, digits.w, UI_TEXT}, text, UI_TEXT, 0, BLACK);
    ui_button(column(BUTTONS_RECT, 0, 2), tr("Cancel"), UI_PLAIN);
    ui_button(column(BUTTONS_RECT, 1, 2), shown.end ? tr("Pause") : tr("Resume"), UI_FILLED);
}

// ---------------------------------------------------------------------------

static void draw(void) {
    shown = countdown_read();
    if (shown.end || shown.left) {
        draw_running();
        return;
    }
    minutes = (int)(shown.total / 60);
    draw_choice();
}

static int wait_ms(void) {
    long left = countdown_left_ms();
    return left < 0 ? -1 : (int)(left % 1000) + 5; // un peu après la seconde
}

static int event(const struct ui_event *e) {
    struct countdown now = countdown_read();
    if (now.end != shown.end || now.left != shown.left) return 1; // finie, ou changée ailleurs
    if (!now.end && !now.left) return e->type == UI_TAP ? choose(e) : 0;
    if (e->type == UI_TAP && ui_inside(column(BUTTONS_RECT, 0, 2), e->x, e->y)) {
        countdown_cancel();
        return 1;
    }
    if (e->type == UI_TAP && ui_inside(column(BUTTONS_RECT, 1, 2), e->x, e->y)) {
        if (now.end) countdown_pause();
        else countdown_resume();
        return 1;
    }
    char text[16];
    left_text(text, sizeof text);
    digits_update(text);
    return 0;
}

const struct tab countdown_tab = {"Timer", draw, wait_ms, event};
