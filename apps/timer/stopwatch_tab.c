// L'onglet Stopwatch : le temps écoulé, et les tours (le dernier en haut).
#include <stdio.h>

#include "stopwatch.h"
#include "lang.h"
#include "timer.h"
#include "timing.h"

static struct stopwatch s;
static int page;

#define LIST_TOP 996
#define ROWS ((screen.height - UI_PAGER_HEIGHT - LIST_TOP) / UI_ROW_SMALL)

static int pages(void) {
    return s.count ? (s.count + ROWS - 1) / ROWS : 1;
}

// Un temps au dixième : « 01:23.4 ».
static void lap_text(char *out, size_t size, long long ms) {
    char text[16];
    time_text(text, sizeof text, ms / 1000);
    snprintf(out, size, "%s.%d", text, (int)(ms / 100 % 10));
}

// Le tour i : son numéro, sa durée, le temps depuis le début.
static void draw_lap(int i, int y) {
    struct ui_rect r = {UI_MARGIN, y, screen.width - 2 * UI_MARGIN, UI_ROW_SMALL};
    int top = r.y + (r.h - UI_TEXT) / 2;
    char text[32];
    snprintf(text, sizeof text, tr("Lap %d"), i + 1);
    ui_text(r.x, top, text, UI_TEXT, 0, BLACK);
    lap_text(text, sizeof text, s.laps[i] - (i ? s.laps[i - 1] : 0));
    ui_text_center(r, text, UI_TEXT, 1, BLACK);
    lap_text(text, sizeof text, s.laps[i]);
    ui_text(r.x + r.w - ui_text_width(text, UI_TEXT, 0), top, text, UI_TEXT, 0, BLACK);
    ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
}

static void draw(void) {
    stopwatch_read(&s);
    char text[16];
    long long ms = stopwatch_ms(&s);
    time_text(text, sizeof text, ms / 1000);
    digits_draw(text);
    // À gauche : Lap en marche, Reset en pause.
    int full = s.count == STOPWATCH_LAPS;
    ui_button(column(BUTTONS_RECT, 0, 2), s.start ? tr("Lap") : tr("Reset"), (s.start ? !full : ms > 0) ? UI_PLAIN : UI_DISABLED);
    ui_button(column(BUTTONS_RECT, 1, 2), s.start ? tr("Pause") : ms ? tr("Resume") : tr("Start"), UI_FILLED);
    if (page >= pages()) page = pages() - 1;
    for (int row = 0; row < ROWS && page * ROWS + row < s.count; row++) {
        draw_lap(s.count - 1 - page * ROWS - row, LIST_TOP + row * UI_ROW_SMALL);
    }
    ui_pager(page, pages(), 0);
}

static int wait_ms(void) {
    return s.start ? 1000 - (int)(stopwatch_ms(&s) % 1000) + 5 : -1; // un peu après la seconde
}

static int event(const struct ui_event *e) {
    int turn = ui_pager_turn(e);
    if (turn && page + turn >= 0 && page + turn < pages()) {
        page += turn;
        return 1;
    }
    long long ms = stopwatch_ms(&s);
    if (e->type == UI_TAP && ui_inside(column(BUTTONS_RECT, 0, 2), e->x, e->y)) {
        if (!s.start) s = (struct stopwatch){0};
        else if (s.count < STOPWATCH_LAPS) s.laps[s.count++] = ms;
        page = 0;
        stopwatch_write(&s);
        return 1;
    }
    if (e->type == UI_TAP && ui_inside(column(BUTTONS_RECT, 1, 2), e->x, e->y)) {
        s.before = ms;
        s.start = s.start ? 0 : clock_ms();
        stopwatch_write(&s);
        return 1;
    }
    char text[16];
    time_text(text, sizeof text, ms / 1000);
    digits_update(text);
    return 0;
}

const struct tab stopwatch_tab = {"Stopwatch", draw, wait_ms, event};
