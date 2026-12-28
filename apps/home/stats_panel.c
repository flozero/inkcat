#include "stats_panel.h"

#include <stdio.h>
#include <time.h>

#include "lang.h"
#include "stats.h"
#include "ui.h"

#define DAYS 7
#define FIGURES 4
#define FIGURE_HEIGHT (UI_TEXT_TITLE + 12 + UI_TEXT_SMALL)
#define BARS_HEIGHT 320
#define BAR_WIDTH 72

// « 35 min », « 4 h 10 ».
static void time_text(int seconds, char *out, size_t size) {
    int minutes = (seconds + 30) / 60;
    if (minutes < 60) snprintf(out, size, tr("%d min"), minutes);
    else snprintf(out, size, "%d h %02d", minutes / 60, minutes % 60);
}

static void draw_figure(int i, int y, const char *value, const char *label) {
    int x = UI_MARGIN + i * (screen.width - 2 * UI_MARGIN) / FIGURES;
    ui_text(x, y, value, UI_TEXT_TITLE, 1, BLACK);
    ui_text(x, y + UI_TEXT_TITLE + 12, label, UI_TEXT_SMALL, 0, BLACK);
}

// Une barre par jour, aujourd'hui à droite ; le temps écrit sur la plus haute et sur aujourd'hui.
static void draw_bars(int top, const struct stats_day *days) {
    static const char *const names[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    time_t now = time(NULL);
    int today = localtime(&now)->tm_wday, base = top + BARS_HEIGHT, longest = 0;
    int column = (screen.width - 2 * UI_MARGIN) / DAYS, room = BARS_HEIGHT - UI_TEXT_SMALL - 12;
    for (int i = 0; i < DAYS; i++) {
        if (stats_total(&days[i]) > stats_total(&days[longest])) longest = i;
    }
    int most = stats_total(&days[longest]);
    for (int i = 0; i < DAYS; i++) {
        int total = stats_total(&days[i]), height = most ? (int)((long long)total * room / most) : 0;
        struct ui_rect r = {UI_MARGIN + i * column, base - height, column, height};
        struct ui_rect bar = {r.x + (column - BAR_WIDTH) / 2, r.y, BAR_WIDTH, height};
        if (height > 2 * 8) ui_fill_round(bar, 8, BLACK);
        if (height > 0) ui_fill((struct ui_rect){bar.x, height > 16 ? base - 16 : bar.y, bar.w, height > 16 ? 16 : height}, BLACK);
        if (total && (i == longest || i == DAYS - 1)) {
            char text[32];
            time_text(total, text, sizeof text);
            ui_text_center((struct ui_rect){r.x, r.y - 12 - UI_TEXT_SMALL, column, UI_TEXT_SMALL}, text, UI_TEXT_SMALL, 1, BLACK);
        }
        ui_text_center((struct ui_rect){r.x, base + 16, column, UI_TEXT_SMALL}, tr(names[(today + 1 + i) % 7]), UI_TEXT_SMALL, i == DAYS - 1, BLACK);
    }
    ui_fill((struct ui_rect){UI_MARGIN, base, screen.width - 2 * UI_MARGIN, UI_HAIRLINE}, BLACK);
}

void stats_panel_draw(int top) {
    struct stats_day days[DAYS], week = {0};
    int streak = stats_read(days, DAYS);
    for (int i = 0; i < DAYS; i++) {
        for (int k = 0; k < STATS_KINDS; k++) week.seconds[k] += days[i].seconds[k];
        week.chapters += days[i].chapters;
    }
    ui_fill((struct ui_rect){UI_MARGIN, top, screen.width - 2 * UI_MARGIN, UI_HAIRLINE}, BLACK);
    int y = top + 2 * UI_GAP;
    if (!stats_total(&week)) {
        ui_text(UI_MARGIN, y, tr("Your reading time will show here"), UI_TEXT, 0, BLACK);
        return;
    }
    char text[4][40];
    time_text(stats_total(&days[DAYS - 1]), text[0], sizeof text[0]);
    draw_figure(0, y, text[0], tr("Today"));
    time_text(stats_total(&week), text[0], sizeof text[0]);
    draw_figure(1, y, text[0], tr("Last 7 days"));
    snprintf(text[0], sizeof text[0], tr_count(streak, "%d day", "%d days"), streak);
    draw_figure(2, y, text[0], tr("In a row"));
    snprintf(text[0], sizeof text[0], "%d", week.chapters);
    draw_figure(3, y, text[0], tr("Chapters, 7 days"));
    y += FIGURE_HEIGHT + 2 * UI_GAP;
    draw_bars(y, days);
    y += BARS_HEIGHT + 16 + UI_TEXT_SMALL + UI_GAP + UI_GAP / 2;
    char line[200];
    for (int k = 0; k < STATS_KINDS; k++) time_text(week.seconds[k], text[k], sizeof text[k]);
    snprintf(line, sizeof line, tr("Manga %s  ·  Books %s  ·  Audio %s"), text[STATS_MANGA], text[STATS_BOOK], text[STATS_AUDIO]);
    ui_text(UI_MARGIN, y, line, UI_TEXT_SMALL, 0, BLACK);
}
