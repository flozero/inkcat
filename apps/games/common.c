// Ce qui sert aux trois jeux : la toile en paysage, les deux boutons, l'écran « Prêts ? ».
//
// Le sens : la liseuse tournée d'un quart de tour dans le sens des aiguilles d'une montre, les boutons de page
// en bas. Le haut de l'écran en portrait passe à droite : un point (x, y) de la toile est le point
// (y, LAND_W - 1 - x) de l'écran. Le bouton du haut (BUTTON_BACK) est alors à droite, l'autre à gauche.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "buttons.h"
#include "display.h"
#include "games.h"
#include "lang.h"
#include "paths.h"
#include "timing.h"

static uint32_t *canvas;
static struct screen saved; // l'écran, pendant qu'on dessine sur la toile

int land_open(void) {
    canvas = malloc((size_t)LAND_W * LAND_H * 4);
    return canvas ? 0 : -1;
}

void land_begin(void) {
    saved = screen;
    screen = (struct screen){LAND_W, LAND_H, LAND_W, canvas};
}

void land_end(void) {
    ui_pressable_none(); // ses places sont en paysage, le doigt est en portrait
    screen = saved;
}

// Les affichages demandés, pas encore attendus.
#define TICKETS 32
static uint32_t tickets[TICKETS];
static int ticket_count;

void land_wait(void) {
    for (int i = 0; i < ticket_count; i++) screen_wait(tickets[i]);
    ticket_count = 0;
}

static struct ui_rect clip(struct ui_rect r) {
    if (r.x < 0) r.w += r.x, r.x = 0;
    if (r.y < 0) r.h += r.y, r.y = 0;
    if (r.x + r.w > LAND_W) r.w = LAND_W - r.x;
    if (r.y + r.h > LAND_H) r.h = LAND_H - r.y;
    return r;
}

// Recopie la zone de la toile dans screen.pixels, tournée ; rend la zone de l'écran.
static struct ui_rect copy_rotated(struct ui_rect r) {
    struct ui_rect s = {r.y, LAND_W - r.x - r.w, r.h, r.w};
    for (int py = s.y; py < s.y + s.h; py++) {
        const uint32_t *from = &canvas[LAND_W - 1 - py]; // la colonne x = LAND_W - 1 - py de la toile
        uint32_t *to = &screen.pixels[(size_t)py * screen.pixels_per_line];
        for (int px = s.x; px < s.x + s.w; px++) to[px] = from[(size_t)px * LAND_W];
    }
    return s;
}

// Demande l'affichage d'une zone de l'écran ; rend le ticket.
static uint32_t refresh(struct ui_rect s, int waveform) {
    // GL16 partiel : sans flash (une mise à jour complète flasherait).
    if (waveform == LAND_CLEAN) return screen_refresh_with(s.x, s.y, s.w, s.h, WAVEFORM_GL16, NO_FLASH, CFA_SKIP, 0);
    if (waveform == LAND_FLASH) return screen_refresh_with(s.x, s.y, s.w, s.h, WAVEFORM_GC16, FLASH, CFA_SKIP, 0);
    return screen_refresh_with(s.x, s.y, s.w, s.h, waveform, NO_FLASH, CFA_SKIP, 0);
}

void land_push(struct ui_rect r, int waveform) {
    r = clip(r);
    if (r.w <= 0 || r.h <= 0) return;
    uint32_t t = refresh(copy_rotated(r), waveform);
    if (waveform == LAND_CLEAN) return; // lent : le jeu n'attend pas
    if (ticket_count == TICKETS) land_wait();
    tickets[ticket_count++] = t;
}

void land_show_all(int waveform) {
    land_wait();
    screen_wait(refresh(copy_rotated((struct ui_rect){0, 0, LAND_W, LAND_H}), waveform));
    display_forget(); // l'état des points n'est plus celui que lib/display connaît
}

void close_icon(struct ui_rect r) {
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2, d = UI_ICON / 2 - 6;
    ui_fill(r, WHITE);
    ui_line(cx - d, cy - d, cx + d, cy + d, UI_STROKE + 2, BLACK);
    ui_line(cx - d, cy + d, cx + d, cy - d, UI_STROKE + 2, BLACK);
    ui_pressable(r, UI_RADIUS);
}

void text_mid(int cx, int y, const char *text, int size, int bold, uint32_t color) {
    ui_text(cx - ui_text_width(text, size, bold) / 2, y, text, size, bold, color);
}

// ---------------------------------------------------------------------------
// Les côtés
// ---------------------------------------------------------------------------

static int swapped = -1;

static char *sides_path(char *out, size_t size) {
    char dir[512];
    snprintf(out, size, "%s/sides", path_data(dir, sizeof dir, "games"));
    return out;
}

// Les côtés échangés (le bouton de gauche joue à droite), gardé dans data/games.
static int sides_swapped(void) {
    if (swapped < 0) {
        char path[600];
        FILE *f = fopen(sides_path(path, sizeof path), "r");
        swapped = f && fgetc(f) == '1';
        if (f) fclose(f);
    }
    return swapped;
}

static void sides_set_swapped(int on) {
    swapped = on;
    char path[600];
    FILE *f = fopen(sides_path(path, sizeof path), "w");
    if (f) {
        fputc(on ? '1' : '0', f);
        fclose(f);
    }
}

// ---------------------------------------------------------------------------
// Les boutons
// ---------------------------------------------------------------------------

void pads_reset(struct pads *p) {
    memset(p, 0, sizeof *p);
}

void pads_clear(struct pads *p) {
    for (int i = 0; i < 2; i++) p->presses[i] = p->releases[i] = 0;
    p->tapped = 0;
}

int pads_pump(struct pads *p, long until) {
    for (;;) {
        long left = until - now_ms();
        struct ui_event e;
        int type = ui_wait(&e, left > 0 ? (int)left : 0);
        if (type == UI_TIMEOUT) return 0;
        if (type == UI_BUTTON) {
            int who = (e.button == BUTTON_FORWARD ? LEFT : RIGHT) ^ sides_swapped();
            if (e.down && !p->held[who]) {
                p->held[who] = 1;
                p->presses[who]++;
                p->down_ms[who] = e.time_ms;
            } else if (!e.down && p->held[who]) {
                p->held[who] = 0;
                p->releases[who]++;
                p->held_for[who] = e.time_ms - p->down_ms[who];
            }
            return 0;
        } else if (type == UI_TAP) {
            int x = LAND_W - 1 - e.y, y = e.x; // en paysage
            if (ui_inside(LAND_CLOSE, x, y)) return 1;
            p->tapped = 1;
            p->tap_x = x;
            p->tap_y = y;
            return 0;
        }
    }
}

// ---------------------------------------------------------------------------
// « Prêts ? »
// ---------------------------------------------------------------------------

static struct ui_rect ready_box(int who) {
    int w = 560, h = 200, y = LAND_H - h - 120;
    return (struct ui_rect){who == LEFT ? 160 : LAND_W - 160 - w, y, w, h};
}

static void draw_ready_box(int who, int ready) {
    struct ui_rect r = ready_box(who);
    ui_fill(ui_inset(r, -8), WHITE);
    if (ready) ui_fill_round(r, UI_RADIUS, BLACK);
    else ui_frame_round(r, UI_RADIUS, UI_STROKE, BLACK);
    uint32_t ink = ready ? WHITE : BLACK;
    const char *name = who == LEFT ? tr("Left player") : tr("Right player");
    ui_text_center((struct ui_rect){r.x, r.y + 36, r.w, UI_TEXT_TITLE}, name, UI_TEXT_TITLE, 1, ink);
    ui_text_center((struct ui_rect){r.x, r.y + 116, r.w, UI_TEXT}, ready ? tr("Ready") : tr("Press your button"),
                   UI_TEXT, 0, ink);
}

// « Swap sides » : si le bouton de gauche noircit la case de droite.
static struct ui_rect swap_rect(void) {
    return (struct ui_rect){LAND_W / 2 - 190, 720, 380, UI_BUTTON_HEIGHT};
}

int ready_screen(const char *title, const char *line1, const char *line2) {
    land_begin();
    ui_clear();
    close_icon(LAND_CLOSE);
    text_mid(LAND_W / 2, 220, title, 112, 1, BLACK);
    if (line1) text_mid(LAND_W / 2, 400, line1, UI_TEXT_TITLE, 0, BLACK);
    if (line2) text_mid(LAND_W / 2, 480, line2, UI_TEXT_TITLE, 0, BLACK);
    draw_ready_box(LEFT, 0);
    draw_ready_box(RIGHT, 0);
    ui_button(swap_rect(), tr("Swap sides"), UI_PLAIN);
    text_mid(LAND_W / 2, 840, tr("Wrong box lit up? Swap sides."), UI_TEXT_SMALL, 0, BLACK);
    land_end();
    land_show_all(LAND_FLASH); // entre deux manches : au propre

    struct pads p;
    pads_reset(&p);
    ui_flush_input(); // les appuis de la fin de la manche ne comptent pas
    int ready[2] = {0, 0};
    while (!(ready[LEFT] && ready[RIGHT])) {
        pads_clear(&p);
        if (pads_pump(&p, now_ms() + 1000)) return 1;
        if (p.tapped && ui_inside(swap_rect(), p.tap_x, p.tap_y)) { // les côtés échangés, on recommence
            sides_set_swapped(!sides_swapped());
            pads_reset(&p);
            ready[LEFT] = ready[RIGHT] = 0;
            land_begin();
            draw_ready_box(LEFT, 0);
            draw_ready_box(RIGHT, 0);
            land_end();
            land_push(ui_union(ui_inset(ready_box(LEFT), -8), ui_inset(ready_box(RIGHT), -8)), WAVEFORM_DU);
            continue;
        }
        for (int who = 0; who < 2; who++) {
            if (!p.presses[who] || ready[who]) continue;
            ready[who] = 1;
            land_begin();
            draw_ready_box(who, 1);
            land_end();
            land_push(ui_inset(ready_box(who), -8), WAVEFORM_DU);
        }
    }
    land_wait();
    sleep_ms(400);
    return 0;
}
