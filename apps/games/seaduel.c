// Sea Duel : la bataille navale à deux, une liseuse qu'on se passe, en portrait. Chacun cache sa flotte (5 navires)
// sur une grille de 10 × 10 : toucher une case pose le navire suivant, toucher un navire le choisit, le toucher
// encore le tourne ; « Random » pose tout au hasard. Puis chacun à son tour tire sur la grille de l'autre (en
// grand) ; sa propre grille, en petit, montre les tirs reçus. Un tir par tour, puis « Pass the reader » : personne
// ne voit la flotte de l'autre. Le premier qui coule toute la flotte adverse gagne.
//
// L'encre : une case touchée, au propre sur sa petite zone (sans flash) ; un flash pour « Pass the reader »
// (aucune trace de la flotte d'avant) ; l'écran d'après au propre, sans flash.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "games.h"
#include "lang.h"
#include "timing.h"

#define N 10
#define SHIPS 5
static const int lengths[SHIPS] = {5, 4, 3, 3, 2};
static const char *const ship_names[SHIPS] = {"Carrier", "Cruiser", "Destroyer", "Submarine", "Patrol boat"};

enum { EMPTY, MISS, HIT };

struct ship {
    int x, y, vertical, placed;
};
struct board {
    struct ship ships[SHIPS];
    unsigned char shots[N][N]; // les tirs reçus : EMPTY, MISS, HIT
    int shots_fired;           // les tirs de ce joueur (pour la fin)
};
static struct board boards[2];

// La grande grille (placement, cible) et la petite (sa flotte, pendant le combat).
#define BIG 96
#define BIG_X ((1264 - N * BIG) / 2)
#define BIG_Y 220
#define SMALL 38
#define SMALL_X BIG_X
#define SMALL_Y 1250

struct grid {
    int x, y, cell;
};
static const struct grid big = {BIG_X, BIG_Y, BIG}, small = {SMALL_X, SMALL_Y, SMALL};

static struct ui_rect cell_rect(struct grid g, int x, int y) {
    return (struct ui_rect){g.x + x * g.cell, g.y + y * g.cell, g.cell, g.cell};
}

static struct ui_rect grid_rect(struct grid g) {
    return (struct ui_rect){g.x - 4, g.y - 4, N * g.cell + 8, N * g.cell + 8};
}

static struct ui_rect ship_rect(struct grid g, const struct ship *s, int length) {
    struct ui_rect r = cell_rect(g, s->x, s->y);
    if (s->vertical) r.h *= length;
    else r.w *= length;
    return r;
}

// La case (x, y) touchée sur la grille g : 1 si c'en est une.
static int cell_at(struct grid g, int px, int py, int *x, int *y) {
    if (px < g.x || py < g.y || px >= g.x + N * g.cell || py >= g.y + N * g.cell) return 0;
    *x = (px - g.x) / g.cell, *y = (py - g.y) / g.cell;
    return 1;
}

// ---------------------------------------------------------------------------
// La flotte
// ---------------------------------------------------------------------------

static int covers(const struct ship *s, int length, int x, int y) {
    if (!s->placed) return 0;
    if (s->vertical) return x == s->x && y >= s->y && y < s->y + length;
    return y == s->y && x >= s->x && x < s->x + length;
}

static int ship_at(const struct board *b, int x, int y) {
    for (int i = 0; i < SHIPS; i++)
        if (covers(&b->ships[i], lengths[i], x, y)) return i;
    return -1;
}

// Le navire i tient-il en (x, y), dans ce sens, sans toucher un autre ?
static int fits(const struct board *b, int i, int x, int y, int vertical) {
    int length = lengths[i];
    if (x < 0 || y < 0 || (vertical ? y + length > N || x >= N : x + length > N || y >= N)) return 0;
    for (int k = 0; k < length; k++) {
        int other = ship_at(b, vertical ? x : x + k, vertical ? y + k : y);
        if (other >= 0 && other != i) return 0;
    }
    return 1;
}

// Pose le navire i près de (x, y) : recule le long de son axe s'il dépasse ; l'autre sens si rien ne va.
static int place(struct board *b, int i, int x, int y, int vertical) {
    for (int turn = 0; turn < 2; turn++, vertical = !vertical) {
        for (int back = 0; back < lengths[i]; back++) {
            int sx = vertical ? x : x - back, sy = vertical ? y - back : y;
            if (!fits(b, i, sx, sy, vertical)) continue;
            b->ships[i] = (struct ship){sx, sy, vertical, 1};
            return 1;
        }
    }
    return 0;
}

static void random_fleet(struct board *b) {
    memset(b->ships, 0, sizeof b->ships);
    for (int i = 0; i < SHIPS; i++) {
        int vertical, x, y;
        do {
            vertical = rand() % 2;
            x = rand() % N, y = rand() % N;
        } while (!fits(b, i, x, y, vertical));
        b->ships[i] = (struct ship){x, y, vertical, 1};
    }
}

static int hits_on(const struct board *b, int i) {
    const struct ship *s = &b->ships[i];
    int hits = 0;
    for (int k = 0; k < lengths[i]; k++) hits += b->shots[s->vertical ? s->y + k : s->y][s->vertical ? s->x : s->x + k] == HIT;
    return hits;
}

static int sunk(const struct board *b, int i) {
    return hits_on(b, i) == lengths[i];
}

static int all_sunk(const struct board *b) {
    for (int i = 0; i < SHIPS; i++)
        if (!sunk(b, i)) return 0;
    return 1;
}

// ---------------------------------------------------------------------------
// Le dessin
// ---------------------------------------------------------------------------

// La grille vide, avec ses repères (A à J à gauche, 1 à 10 en haut) si labels.
static void draw_grid(struct grid g, int labels) {
    ui_fill(grid_rect(g), WHITE);
    for (int k = 1; k < N; k++) {
        ui_fill((struct ui_rect){g.x + k * g.cell - 1, g.y, 2, N * g.cell}, BLACK);
        ui_fill((struct ui_rect){g.x, g.y + k * g.cell - 1, N * g.cell, 2}, BLACK);
    }
    ui_frame(grid_rect(g), 4, BLACK);
    if (!labels) return;
    for (int k = 0; k < N; k++) {
        char text[4];
        snprintf(text, sizeof text, "%c", 'A' + k);
        ui_text_center((struct ui_rect){g.x - 64, g.y + k * g.cell, 56, g.cell}, text, UI_TEXT_SMALL, 1, BLACK);
        snprintf(text, sizeof text, "%d", k + 1);
        ui_text_center((struct ui_rect){g.x + k * g.cell, g.y - 52, g.cell, 44}, text, UI_TEXT_SMALL, 1, BLACK);
    }
}

// Un navire : une barre noire arrondie ; choisi : une ligne blanche au milieu.
static void draw_ship(struct grid g, const struct ship *s, int length, int chosen) {
    int pad = g.cell / 8;
    struct ui_rect r = ui_inset(ship_rect(g, s, length), pad);
    ui_fill_round(r, g.cell / 3, BLACK);
    if (!chosen) return;
    struct ui_rect in = ui_inset(r, g.cell / 4);
    if (s->vertical) in = (struct ui_rect){r.x + r.w / 2 - 5, in.y, 10, in.h};
    else in = (struct ui_rect){in.x, r.y + r.h / 2 - 5, in.w, 10};
    ui_fill_round(in, 5, WHITE);
}

// Un tir sur une case : un point (manqué) ou une croix (touché), en blanc sur un navire.
static void draw_shot(struct grid g, int x, int y, int shot, int on_ship) {
    struct ui_rect r = cell_rect(g, x, y);
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    uint32_t ink = on_ship ? WHITE : BLACK;
    if (shot == MISS) {
        ui_circle(cx, cy, g.cell / 7 + 2, 0, ink);
    } else if (shot == HIT) {
        int d = g.cell / 4 + 2, w = g.cell / 9 + 3;
        ui_line(cx - d, cy - d, cx + d, cy + d, w, ink);
        ui_line(cx - d, cy + d, cx + d, cy - d, w, ink);
    }
}

// La flotte de b sur la grille g, avec les tirs reçus. hidden : la grille de l'adversaire (seuls ses navires
// coulés se voient, les touchés sont des croix noires).
static void draw_board(struct grid g, const struct board *b, int hidden, int chosen) {
    draw_grid(g, g.cell == BIG);
    for (int i = 0; i < SHIPS; i++) {
        if (!b->ships[i].placed || (hidden && !sunk(b, i))) continue;
        draw_ship(g, &b->ships[i], lengths[i], i == chosen);
    }
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            int s = ship_at(b, x, y);
            int visible = s >= 0 && (!hidden || sunk(b, s));
            draw_shot(g, x, y, b->shots[y][x], visible);
        }
}

static void draw_title(const char *title) {
    ui_fill((struct ui_rect){0, 0, screen.width - UI_TOUCH, 140}, WHITE);
    ui_text_fit(UI_MARGIN, 40, screen.width - 2 * UI_MARGIN - UI_TOUCH, title, 56, 1, BLACK);
    close_icon(PORT_CLOSE);
}

// Une ligne de texte dans la zone r (effacée avant).
static void draw_line(struct ui_rect r, const char *text, int size, int bold) {
    ui_fill(r, WHITE);
    ui_text_fit(r.x, r.y + (r.h - size) / 2, r.w, text, size, bold, BLACK);
}

// ---------------------------------------------------------------------------
// Le placement
// ---------------------------------------------------------------------------

enum { RANDOM, CLEAR, DONE, PLACE_BUTTONS };
static const char *const place_labels[PLACE_BUTTONS] = {"Random", "game|Clear", "Done"};

static struct ui_rect place_button(int i) {
    int w = (screen.width - 2 * UI_MARGIN - 2 * UI_GAP) / 3;
    return (struct ui_rect){UI_MARGIN + i * (w + UI_GAP), screen.height - 120 - UI_MARGIN, w, 120};
}

static struct ui_rect hint_rect(void) {
    return (struct ui_rect){UI_MARGIN, BIG_Y + N * BIG + 40, screen.width - 2 * UI_MARGIN, 120};
}

static int next_unplaced(const struct board *b) {
    for (int i = 0; i < SHIPS; i++)
        if (!b->ships[i].placed) return i;
    return -1;
}

static void draw_hint(const struct board *b, int chosen) {
    struct ui_rect r = hint_rect();
    ui_fill(r, WHITE);
    int next = next_unplaced(b);
    char line[96];
    if (next >= 0) snprintf(line, sizeof line, tr("Tap a square: place the %s (%d)."), tr(ship_names[next]), lengths[next]);
    else snprintf(line, sizeof line, tr("Fleet ready. Tap Done, or move ships."));
    ui_text_fit(r.x, r.y, r.w, line, UI_TEXT, 1, BLACK);
    ui_text_fit(r.x, r.y + 64, r.w,
                chosen >= 0 ? tr("Tap the chosen ship to turn it, a square to move it.") : tr("Tap a ship to choose it."),
                UI_TEXT_SMALL, 0, BLACK);
}

static void draw_place_buttons(const struct board *b) {
    for (int i = 0; i < PLACE_BUTTONS; i++) {
        int style = i == DONE ? (next_unplaced(b) < 0 ? UI_FILLED : UI_DISABLED) : UI_PLAIN;
        ui_button(place_button(i), tr(place_labels[i]), style);
    }
}

// Le joueur who cache sa flotte. 0 : finie, 1 : la croix.
static int place_fleet(int who) {
    struct board *b = &boards[who];
    memset(b, 0, sizeof *b);
    int chosen = -1;
    char title[64];
    snprintf(title, sizeof title, tr("Player %d: hide your fleet"), who + 1);
    ui_clear();
    draw_title(title);
    draw_board(big, b, 0, chosen);
    draw_hint(b, chosen);
    draw_place_buttons(b);
    port_show(PORT_SCREEN); // après « Pass the reader », qui a flashé
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_inside(PORT_CLOSE, e.x, e.y)) return 1;
        struct ui_rect dirty = {0, 0, 0, 0};
        int x, y;
        if (cell_at(big, e.x, e.y, &x, &y)) {
            int s = ship_at(b, x, y), target = -1;
            if (s >= 0 && s == chosen) { // le tourner, autour de sa première case
                struct ship old = b->ships[s];
                dirty = ship_rect(big, &old, lengths[s]);
                b->ships[s].placed = 0;
                if (!place(b, s, old.x, old.y, !old.vertical) || b->ships[s].vertical == old.vertical) b->ships[s] = old;
                dirty = ui_union(dirty, ship_rect(big, &b->ships[s], lengths[s]));
            } else if (s >= 0) {
                if (chosen >= 0) dirty = ship_rect(big, &b->ships[chosen], lengths[chosen]);
                chosen = s;
                dirty = ui_union(dirty, ship_rect(big, &b->ships[s], lengths[s]));
            } else {
                target = next_unplaced(b);
                if (target < 0) target = chosen;
            }
            if (target >= 0) {
                struct ship old = b->ships[target];
                if (old.placed) dirty = ship_rect(big, &old, lengths[target]);
                if (chosen >= 0 && chosen != target) dirty = ui_union(dirty, ship_rect(big, &b->ships[chosen], lengths[chosen]));
                b->ships[target].placed = 0;
                if (!place(b, target, x, y, old.vertical)) b->ships[target] = old;
                if (b->ships[target].placed) {
                    chosen = target;
                    dirty = ui_union(dirty, ship_rect(big, &b->ships[target], lengths[target]));
                }
            }
        } else if (ui_inside(place_button(RANDOM), e.x, e.y) || ui_inside(place_button(CLEAR), e.x, e.y)) {
            int random = ui_inside(place_button(RANDOM), e.x, e.y);
            port_press(place_button(random ? RANDOM : CLEAR), tr(place_labels[random ? RANDOM : CLEAR]));
            if (random) random_fleet(b);
            else memset(b->ships, 0, sizeof b->ships);
            chosen = -1;
            dirty = grid_rect(big);
        } else if (ui_inside(place_button(DONE), e.x, e.y) && next_unplaced(b) < 0) {
            port_press(place_button(DONE), tr(place_labels[DONE]));
            return 0;
        } else {
            continue;
        }
        if (dirty.w <= 0) continue;
        draw_board(big, b, 0, chosen);
        draw_hint(b, chosen);
        draw_place_buttons(b);
        port_show(ui_inset(dirty, -4));
        port_show(hint_rect());
        port_show(ui_union(place_button(RANDOM), place_button(DONE)));
    }
}

// ---------------------------------------------------------------------------
// Le combat
// ---------------------------------------------------------------------------

static struct ui_rect message_rect(void) {
    return (struct ui_rect){SMALL_X + N * SMALL + 60, SMALL_Y - 50, screen.width - SMALL_X - N * SMALL - 60 - UI_MARGIN, 80};
}

static struct ui_rect fleet_rect(void) {
    struct ui_rect m = message_rect();
    return (struct ui_rect){m.x, m.y + 100, m.w, 5 * 54};
}

// La flotte adverse : ses navires, rayés une fois coulés.
static void draw_enemy_fleet(const struct board *b) {
    struct ui_rect r = fleet_rect();
    ui_fill(r, WHITE);
    for (int i = 0; i < SHIPS; i++) {
        char line[40];
        snprintf(line, sizeof line, "%s (%d)", tr(ship_names[i]), lengths[i]);
        int y = r.y + i * 54;
        ui_text(r.x, y, line, UI_TEXT_SMALL, 0, BLACK);
        if (sunk(b, i)) ui_fill((struct ui_rect){r.x - 4, y + 18, ui_text_width(line, UI_TEXT_SMALL, 0) + 8, 4}, BLACK);
    }
}

static void draw_battle(int who) {
    const struct board *enemy = &boards[!who];
    char title[64];
    snprintf(title, sizeof title, tr("Player %d: fire!"), who + 1);
    ui_clear();
    draw_title(title);
    draw_board(big, enemy, 1, -1);
    ui_text(SMALL_X, SMALL_Y - 56, tr("Your fleet"), UI_TEXT_SMALL, 1, BLACK);
    draw_board(small, &boards[who], 0, -1);
    draw_line(message_rect(), tr("Tap a square to fire."), UI_TEXT, 1);
    draw_enemy_fleet(enemy);
}

// Le tour de who : un tir. 0 : tiré, 1 : la croix.
static int fire(int who) {
    struct board *enemy = &boards[!who];
    draw_battle(who);
    port_show(PORT_SCREEN); // après « Pass the reader », qui a flashé
    int x, y;
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_inside(PORT_CLOSE, e.x, e.y)) return 1;
        if (cell_at(big, e.x, e.y, &x, &y) && enemy->shots[y][x] == EMPTY) break;
    }
    boards[who].shots_fired++;
    int s = ship_at(enemy, x, y);
    enemy->shots[y][x] = s >= 0 ? HIT : MISS;
    char line[64];
    struct ui_rect dirty = cell_rect(big, x, y);
    if (s >= 0 && sunk(enemy, s)) {
        snprintf(line, sizeof line, tr("Sunk: %s!"), tr(ship_names[s]));
        dirty = ship_rect(big, &enemy->ships[s], lengths[s]);
    } else {
        snprintf(line, sizeof line, "%s", s >= 0 ? tr("Hit!") : tr("Miss."));
    }
    draw_board(big, enemy, 1, -1);
    draw_line(message_rect(), line, 56, 1);
    draw_enemy_fleet(enemy);
    port_show(ui_inset(dirty, -4));
    port_show(message_rect());
    port_show(fleet_rect());
    ui_show_wait();
    sleep_ms(1500);
    ui_flush_input();
    return 0;
}

// La fin : les deux flottes, avec tous les tirs.
static void draw_both(struct ui_rect area) {
    for (int who = 0; who < 2; who++) {
        struct grid g = {area.x + 40 + who * (area.w / 2), area.y + 80, 44};
        char name[32];
        snprintf(name, sizeof name, tr("Player %d"), who + 1);
        ui_text(g.x, area.y, name, UI_TEXT, 1, BLACK);
        draw_board(g, &boards[who], 0, -1);
    }
}

int seaduel_play(void) {
    int first = 0;
    for (;;) {
        char title[64], line[128];
        for (int k = 0; k < 2; k++) {
            int who = first ^ k;
            snprintf(title, sizeof title, tr("Player %d: hide your fleet"), who + 1);
            snprintf(line, sizeof line, tr("Pass the reader to Player %d. Player %d, look away."), who + 1, 2 - who);
            if (pass_screen(title, line) || place_fleet(who)) return 0;
        }
        int who = first;
        for (;;) {
            snprintf(title, sizeof title, tr("Player %d's turn"), who + 1);
            snprintf(line, sizeof line, tr("Pass the reader to Player %d."), who + 1);
            if (pass_screen(title, line) || fire(who)) return 0;
            if (all_sunk(&boards[!who])) break;
            who = !who;
        }
        snprintf(title, sizeof title, tr("Player %d wins!"), who + 1);
        snprintf(line, sizeof line, tr("The whole fleet sunk in %d shots."), boards[who].shots_fired);
        if (end_screen(title, line, NULL, draw_both)) return 0;
        first = !first; // l'autre commence
    }
}

// Le petit dessin du menu : un bout de grille, un navire, un tir manqué et un touché.
void seaduel_picture(int cx, int cy) {
    struct grid g = {cx - 150, cy - 60, 40};
    for (int k = 0; k <= 7; k++) ui_fill((struct ui_rect){g.x + k * 40 - 1, g.y, 2, 120}, BLACK);
    for (int k = 0; k <= 3; k++) ui_fill((struct ui_rect){g.x, g.y + k * 40 - 1, 280, 2}, BLACK);
    struct ship s = {1, 1, 0, 1};
    draw_ship(g, &s, 4, 0);
    draw_shot(g, 2, 1, HIT, 1);
    draw_shot(g, 6, 0, MISS, 0);
    draw_shot(g, 5, 2, MISS, 0);
}
