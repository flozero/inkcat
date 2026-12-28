#include "sleep_screen.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "buttons.h"
#include "display.h"
#include "draw.h"
#include "image.h"
#include "lang.h"
#include "paths.h"
#include "sleep.h"
#include "sleep_image.h"
#include "ui.h"

static const int delays[] = {60, 300, 600, 1800, 0}; // en secondes ; 0 : jamais
#define DELAYS 5

#define COLUMNS 4
#define PER_PAGE (2 * COLUMNS)
#define PICTURES_MOST 200
#define CHOSEN 10 // le cadre épais de l'image choisie

static char names[PICTURES_MOST][256]; // names[0] : "", le chat
static int count, page;

static void delay_text(int seconds, char *out, size_t size) {
    if (seconds <= 0) snprintf(out, size, "%s", tr("Never"));
    else snprintf(out, size, tr("%d min"), (seconds + 59) / 60);
}

void sleep_screen_text(char *out, size_t size) {
    delay_text(sleep_after(), out, size);
}

static struct ui_rect delay_rect(int i) {
    int width = (screen.width - 2 * UI_MARGIN) / DELAYS;
    return (struct ui_rect){UI_MARGIN + i * width, UI_BAR_HEIGHT + UI_GAP + UI_TEXT + UI_GAP / 2, width, UI_BUTTON_HEIGHT};
}

// Les images : de la forme de l'écran.
static struct ui_rect picture_rect(int place) {
    int width = (screen.width - 2 * UI_MARGIN - (COLUMNS - 1) * UI_GAP) / COLUMNS, height = width * 4 / 3;
    int top = delay_rect(0).y + UI_BUTTON_HEIGHT + 2 * UI_GAP + UI_TEXT + UI_GAP;
    return (struct ui_rect){UI_MARGIN + place % COLUMNS * (width + UI_GAP), top + place / COLUMNS * (height + UI_GAP), width, height};
}

static int by_name(const void *a, const void *b) {
    return strcasecmp(a, b);
}

static void load(void) {
    char folder[600], path[900];
    count = 1;
    DIR *d = opendir(sleep_image_folder(folder, sizeof folder));
    struct dirent *e;
    while (d && (e = readdir(d)) && count < PICTURES_MOST) {
        snprintf(path, sizeof path, "%s/%s", folder, e->d_name);
        if (e->d_name[0] != '.' && sleep_image_ok(path)) snprintf(names[count++], sizeof names[0], "%s", e->d_name);
    }
    if (d) closedir(d);
    qsort(names[1], (size_t)count - 1, sizeof names[0], by_name);
}

static void draw_delays(void) {
    int now = sleep_after();
    for (int i = 0; i < DELAYS; i++) {
        char text[24];
        delay_text(delays[i], text, sizeof text);
        ui_fill(delay_rect(i), WHITE);
        ui_option(delay_rect(i), text, now == delays[i]);
    }
}

// Le cadre : épais et noir autour de l'image choisie.
static void draw_marks(void) {
    char chosen[256];
    sleep_image_name(chosen, sizeof chosen);
    for (int k = 0; k < PER_PAGE && page * PER_PAGE + k < count; k++) {
        int here = !strcmp(names[page * PER_PAGE + k], chosen);
        ui_frame(ui_inset(picture_rect(k), -CHOSEN), CHOSEN - 2, here ? BLACK : WHITE);
    }
}

static void draw_picture(int k) {
    const char *name = names[page * PER_PAGE + k];
    char folder[600], path[900];
    struct ui_rect r = picture_rect(k);
    if (name[0]) snprintf(path, sizeof path, "%s/%s", sleep_image_folder(folder, sizeof folder), name);
    else path_join(path, sizeof path, "images", "sleep-cat.png");
    int w, h;
    uint8_t *rgb = image_load(path, &w, &h);
    if (rgb) {
        draw_image(name[0] ? r : ui_inset(r, 40), rgb, w, h, name[0] ? DRAW_FILL : DRAW_FIT);
        image_free(rgb);
        display_prepare(r.x, r.y, r.w, r.h);
    }
    ui_frame(r, 2, BLACK);
    ui_pressable_cover(r, r);
}

static void show(void) {
    struct ui_rect all = {0, 0, screen.width, screen.height};
    ui_clear();
    ui_title_bar(tr("Sleep"), NULL);
    ui_text(UI_MARGIN, UI_BAR_HEIGHT + UI_GAP, tr("Sleep after"), UI_TEXT, 1, BLACK);
    draw_delays();
    ui_text(UI_MARGIN, picture_rect(0).y - UI_GAP - UI_TEXT, tr("Picture"), UI_TEXT, 1, BLACK);
    for (int k = 0; k < PER_PAGE && page * PER_PAGE + k < count; k++) draw_picture(k);
    draw_marks();
    struct ui_rect last = picture_rect(PER_PAGE - 1);
    if (count <= COLUMNS) last = picture_rect(0);
    ui_text_wrap((struct ui_rect){UI_MARGIN, last.y + last.h + UI_GAP, screen.width - 2 * UI_MARGIN, 120},
                 tr("To add one, open Files, then From phone, and touch Sleep picture on the phone. Or copy it to the Sleep folder over USB."),
                 UI_TEXT_SMALL, 0, 2, BLACK);
    ui_pager(page, (count + PER_PAGE - 1) / PER_PAGE, 0);
    ui_show(all);
}

int sleep_screen(void) {
    page = 0;
    load();
    show();
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_HOME) return 1;
        int turn = ui_pager_turn(&e);
        if (turn && page + turn >= 0 && (page + turn) * PER_PAGE < count) {
            page += turn;
            show();
            continue;
        }
        if (type == UI_BUTTON && e.down && e.button == BUTTON_BACK && page == 0) return 0;
        if (type != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0;
        for (int i = 0; i < DELAYS; i++) {
            if (!ui_inside(delay_rect(i), e.x, e.y)) continue;
            sleep_set_after(delays[i]);
            draw_delays();
            ui_show((struct ui_rect){0, delay_rect(0).y, screen.width, UI_BUTTON_HEIGHT});
        }
        for (int k = 0; k < PER_PAGE && page * PER_PAGE + k < count; k++) {
            if (!ui_inside(picture_rect(k), e.x, e.y)) continue;
            sleep_image_choose(names[page * PER_PAGE + k]);
            draw_marks();
            ui_show((struct ui_rect){0, picture_rect(0).y - CHOSEN, screen.width, 2 * picture_rect(0).h + UI_GAP + 2 * CHOSEN});
        }
    }
}
