// Colour Code : trouver un code de 4 couleurs (6 au choix, les répétitions permises) en 10 essais, en portrait.
// À deux : l'un cache le code, passe la liseuse, l'autre cherche ; seul : « Solo », un code au hasard. Après chaque
// essai, deux nombres : les bonnes couleurs à la bonne place (un rond plein) et les bonnes couleurs mal placées
// (un rond vide). « Play again » échange les rôles.
//
// Les couleurs : rouge, orange, jaune, vert, bleu, violet, franches (l'encre Kaleido est pâle), chacune avec une
// petite forme (triangle, losange, carré, croix, point, anneau) : le jeu se joue aussi en noir et blanc. Chaque
// zone redessinée en entier est préparée pour la couleur et affichée au propre (port_show : l'affichage choisi,
// jamais DU ni A2 sur des pions), sans flash ; un flash à l'ouverture et pour « Pass the reader »
// (seul : au début de chaque manche).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "games.h"
#include "lang.h"
#include "timing.h"

#define PEGS 4
#define COLOURS 6
#define TRIES 10

// De vraies couleurs, franches et saturées (l'encre Kaleido les pâlit), écrites dans chaque point pour son filtre
// (display_prepare, comme les couleurs des annotations des livres).
enum { RED, ORANGE, YELLOW, GREEN, BLUE, PURPLE };
static const uint32_t colours[COLOURS] = {RGB(220, 20, 30), RGB(255, 95, 0),   RGB(255, 215, 0),
                                          RGB(0, 160, 60),  RGB(20, 70, 220), RGB(140, 40, 180)};
static const char *const colour_names[COLOURS] = {"Red", "Orange", "Yellow", "Green", "Blue", "Purple"};

static int code[PEGS];
static int guesses[TRIES][PEGS]; // -1 : vide
static int exact[TRIES], near[TRIES];
static int row; // l'essai en cours

// ---------------------------------------------------------------------------
// Les pions
// ---------------------------------------------------------------------------

// Un pion de couleur c (-1 : une place vide) de rayon r, centré en (cx, cy), avec sa forme.
static void draw_peg(int cx, int cy, int r, int c) {
    if (c < 0) {
        ui_circle(cx, cy, r, 3, BLACK);
        ui_circle(cx, cy, 5, 0, BLACK);
        return;
    }
    ui_circle(cx, cy, r, 0, BLACK);
    ui_circle(cx, cy, r - 4, 0, colours[c]);
    uint32_t ink = c == YELLOW || c == ORANGE ? BLACK : WHITE;
    int s = r * 30 / 100, w = r / 9 + 2; // la forme, petite : la couleur d'abord

    switch (c) {
    case RED: { // un triangle
        int p[] = {cx, cy - s, cx + s, cy + s * 3 / 4, cx - s, cy + s * 3 / 4};
        ui_polygon(p, 3, ink);
        break;
    }
    case ORANGE: { // un losange
        int p[] = {cx, cy - s, cx + s, cy, cx, cy + s, cx - s, cy};
        ui_polygon(p, 4, ink);
        break;
    }
    case YELLOW: // un carré
        ui_fill((struct ui_rect){cx - s * 3 / 4, cy - s * 3 / 4, s * 3 / 2, s * 3 / 2}, ink);
        break;
    case GREEN: // une croix
        ui_line(cx - s, cy - s, cx + s, cy + s, w, ink);
        ui_line(cx - s, cy + s, cx + s, cy - s, w, ink);
        break;
    case BLUE: // un point
        ui_circle(cx, cy, s * 2 / 3, 0, ink);
        break;
    case PURPLE: // un anneau
        ui_circle(cx, cy, s, w, ink);
        break;
    }
}

// Les deux marques : plein (à sa place), vide (ailleurs), de rayon r.
static void draw_mark(int cx, int cy, int r, int placed) {
    ui_circle(cx, cy, r, placed ? 0 : 4, BLACK);
}

// Le code au hasard (Solo).
static void random_code(void) {
    for (int i = 0; i < PEGS; i++) code[i] = rand() % COLOURS;
}

// Les deux nombres d'un essai : à sa place, et ailleurs (chaque couleur comptée autant de fois qu'elle est dans
// le code, au plus).
static void score(const int *guess, int *placed, int *elsewhere) {
    int in_code[COLOURS] = {0}, in_guess[COLOURS] = {0};
    *placed = 0;
    for (int i = 0; i < PEGS; i++) {
        if (guess[i] == code[i]) (*placed)++;
        in_code[code[i]]++;
        in_guess[guess[i]]++;
    }
    int common = 0;
    for (int c = 0; c < COLOURS; c++) common += in_code[c] < in_guess[c] ? in_code[c] : in_guess[c];
    *elsewhere = common - *placed;
}

// ---------------------------------------------------------------------------
// La palette et les boutons, en bas (communs au choix du code et à la recherche)
// ---------------------------------------------------------------------------

#define PALETTE_Y 1400
#define PALETTE_R 64

static int palette_x(int c) {
    return screen.width / 2 + (2 * c - (COLOURS - 1)) * 95;
}

static struct ui_rect palette_rect(void) {
    return (struct ui_rect){0, PALETTE_Y - PALETTE_R - 8, screen.width, 2 * PALETTE_R + 16};
}

static int palette_at(int x, int y) {
    for (int c = 0; c < COLOURS; c++) {
        int dx = x - palette_x(c), dy = y - PALETTE_Y;
        if (dx * dx + dy * dy <= (PALETTE_R + 20) * (PALETTE_R + 20)) return c;
    }
    return -1;
}

static void draw_palette(void) {
    ui_fill(palette_rect(), WHITE);
    for (int c = 0; c < COLOURS; c++) draw_peg(palette_x(c), PALETTE_Y, PALETTE_R, c);
}

enum { LEFT_BUTTON, RIGHT_BUTTON };

static struct ui_rect bottom_button(int i) {
    int w = (screen.width - 2 * UI_MARGIN - UI_GAP) / 2;
    return (struct ui_rect){UI_MARGIN + i * (w + UI_GAP), screen.height - UI_MARGIN - 112, w, 112};
}

static void draw_header(const char *title) {
    ui_fill((struct ui_rect){0, 0, screen.width, 120}, WHITE);
    ui_text_fit(UI_MARGIN, 36, screen.width - 2 * UI_MARGIN - UI_TOUCH, title, 56, 1, BLACK);
    close_icon(PORT_CLOSE);
}

// ---------------------------------------------------------------------------
// Le code caché par un joueur
// ---------------------------------------------------------------------------

#define SECRET_Y 640
#define SECRET_R 84

static int secret_x(int i) {
    return screen.width / 2 + (2 * i - (PEGS - 1)) * 120;
}

static struct ui_rect secret_rect(void) {
    return (struct ui_rect){0, SECRET_Y - SECRET_R - 8, screen.width, 2 * SECRET_R + 16};
}

static void draw_secret_row(const int *pegs) {
    ui_fill(secret_rect(), WHITE);
    for (int i = 0; i < PEGS; i++) draw_peg(secret_x(i), SECRET_Y, SECRET_R, pegs[i]);
}

static int filled(const int *pegs) {
    int n = 0;
    for (int i = 0; i < PEGS; i++) n += pegs[i] >= 0;
    return n;
}

static void draw_secret_buttons(const int *pegs) {
    ui_button(bottom_button(LEFT_BUTTON), tr("game|Clear"), UI_PLAIN);
    ui_button(bottom_button(RIGHT_BUTTON), tr("Hide it"), filled(pegs) == PEGS ? UI_FILLED : UI_DISABLED);
}

// Le joueur setter choisit le code. 0 : fait, 1 : la croix.
static int choose_code(int setter) {
    int pegs[PEGS] = {-1, -1, -1, -1};
    char title[64];
    snprintf(title, sizeof title, tr("Player %d: hide a code"), setter + 1);
    ui_clear();
    draw_header(title);
    ui_text_wrap((struct ui_rect){UI_MARGIN, 220, screen.width - 2 * UI_MARGIN, 200},
                 tr("Pick 4 colours below, repeats allowed. Tap a slot to empty it."), UI_TEXT, 0, 3, BLACK);
    draw_secret_row(pegs);
    draw_palette();
    draw_secret_buttons(pegs);
    port_show(PORT_SCREEN); // après « Pass the reader », qui a flashé
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_inside(PORT_CLOSE, e.x, e.y)) return 1;
        int c = palette_at(e.x, e.y), changed = 0;
        if (c >= 0) {
            for (int i = 0; i < PEGS && !changed; i++)
                if (pegs[i] < 0) pegs[i] = c, changed = 1;
        } else if (ui_inside(secret_rect(), e.x, e.y)) {
            int i = (e.x - (secret_x(0) - 120)) / 240;
            if (i >= 0 && i < PEGS && pegs[i] >= 0) pegs[i] = -1, changed = 1;
        } else if (ui_inside(bottom_button(LEFT_BUTTON), e.x, e.y) && filled(pegs)) {
            port_press(bottom_button(LEFT_BUTTON), tr("game|Clear"));
            for (int i = 0; i < PEGS; i++) pegs[i] = -1;
            changed = 1;
        } else if (ui_inside(bottom_button(RIGHT_BUTTON), e.x, e.y) && filled(pegs) == PEGS) {
            port_press(bottom_button(RIGHT_BUTTON), tr("Hide it"));
            memcpy(code, pegs, sizeof code);
            return 0;
        }
        if (!changed) continue;
        draw_secret_row(pegs);
        draw_secret_buttons(pegs);
        port_show(secret_rect());
        port_show(ui_union(bottom_button(LEFT_BUTTON), bottom_button(RIGHT_BUTTON)));
    }
}

// ---------------------------------------------------------------------------
// La recherche
// ---------------------------------------------------------------------------

#define BOARD_Y 210
#define ROW_H 112
#define PEG_R 42

static struct ui_rect row_rect(int r) {
    return (struct ui_rect){UI_MARGIN - 16, BOARD_Y + r * ROW_H, screen.width - 2 * UI_MARGIN + 32, ROW_H};
}

static int slot_x(int i) {
    return 260 + i * 120;
}

// Une rangée : son numéro, ses pions, et ses deux nombres une fois vérifiée ; la rangée en cours encadrée.
static void draw_row(int r) {
    struct ui_rect box = row_rect(r);
    ui_fill(box, WHITE);
    if (r == row) ui_frame_round(ui_inset(box, 4), UI_RADIUS, UI_STROKE, BLACK);
    char number[16];
    snprintf(number, sizeof number, "%d", r + 1);
    ui_text_center((struct ui_rect){box.x + 16, box.y, 90, box.h}, number, UI_TEXT, r == row, BLACK);
    int cy = box.y + box.h / 2;
    for (int i = 0; i < PEGS; i++) draw_peg(slot_x(i), cy, PEG_R, r <= row ? guesses[r][i] : -1);
    if (r >= row) return;
    char text[16];
    int x = 800;
    draw_mark(x, cy, 18, 1);
    snprintf(text, sizeof text, "%d", exact[r]);
    ui_text(x + 34, cy - 26, text, 52, 1, BLACK);
    x += 150;
    draw_mark(x, cy, 18, 0);
    snprintf(text, sizeof text, "%d", near[r]);
    ui_text(x + 34, cy - 26, text, 52, 1, BLACK);
}

// La légende des deux marques, sous le titre.
static struct ui_rect legend_rect(void) {
    return (struct ui_rect){0, 128, screen.width, 64};
}

static void draw_legend(void) {
    struct ui_rect r = legend_rect();
    ui_fill(r, WHITE);
    int cy = r.y + r.h / 2;
    draw_mark(UI_MARGIN + 14, cy, 14, 1);
    ui_text(UI_MARGIN + 40, cy - UI_TEXT_SMALL / 2 - 4, tr("right colour, right place"), UI_TEXT_SMALL, 0, BLACK);
    draw_mark(UI_MARGIN + 560, cy, 14, 0);
    ui_text(UI_MARGIN + 586, cy - UI_TEXT_SMALL / 2 - 4, tr("right colour, wrong place"), UI_TEXT_SMALL, 0, BLACK);
}

static void draw_search_buttons(void) {
    ui_button(bottom_button(LEFT_BUTTON), tr("Undo"), filled(guesses[row]) ? UI_PLAIN : UI_DISABLED);
    ui_button(bottom_button(RIGHT_BUTTON), tr("Check"), filled(guesses[row]) == PEGS ? UI_FILLED : UI_DISABLED);
}

static struct ui_rect buttons_rect(void) {
    return ui_union(bottom_button(LEFT_BUTTON), bottom_button(RIGHT_BUTTON));
}

// La recherche (flash : seul, le début d'une manche ; à deux, après « Pass the reader », qui a flashé).
// 1 si le code est trouvé, 0 sinon, -1 : la croix.
static int search(const char *title, int flash) {
    for (int r = 0; r < TRIES; r++)
        for (int i = 0; i < PEGS; i++) guesses[r][i] = -1;
    row = 0;
    ui_clear();
    draw_header(title);
    draw_legend();
    for (int r = 0; r < TRIES; r++) draw_row(r);
    draw_palette();
    draw_search_buttons();
    if (flash) port_show_flash();
    else port_show(PORT_SCREEN);
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_inside(PORT_CLOSE, e.x, e.y)) return -1;
        int *g = guesses[row];
        int c = palette_at(e.x, e.y), changed = 0;
        if (c >= 0) {
            for (int i = 0; i < PEGS && !changed; i++)
                if (g[i] < 0) g[i] = c, changed = 1;
        } else if (ui_inside(row_rect(row), e.x, e.y)) { // un pion de la rangée : retiré
            for (int i = 0; i < PEGS; i++)
                if (abs(e.x - slot_x(i)) <= 60 && g[i] >= 0) g[i] = -1, changed = 1;
        } else if (ui_inside(bottom_button(LEFT_BUTTON), e.x, e.y) && filled(g)) {
            port_press(bottom_button(LEFT_BUTTON), tr("Undo"));
            for (int i = PEGS - 1; i >= 0 && !changed; i--)
                if (g[i] >= 0) g[i] = -1, changed = 1;
        } else if (ui_inside(bottom_button(RIGHT_BUTTON), e.x, e.y) && filled(g) == PEGS) {
            port_press(bottom_button(RIGHT_BUTTON), tr("Check"));
            score(g, &exact[row], &near[row]);
            row++;
            draw_row(row - 1);
            port_show(row_rect(row - 1));
            if (exact[row - 1] == PEGS) return 1;
            if (row == TRIES) return 0;
            draw_row(row);
            draw_search_buttons();
            port_show(row_rect(row));
            port_show(buttons_rect());
            continue;
        }
        if (!changed) continue;
        draw_row(row);
        draw_search_buttons();
        port_show(row_rect(row));
        port_show(buttons_rect());
    }
}

// Le code, montré à la fin.
static void draw_code(struct ui_rect area) {
    ui_text_center((struct ui_rect){area.x, area.y + 40, area.w, UI_TEXT}, tr("The code"), UI_TEXT, 1, BLACK);
    for (int i = 0; i < PEGS; i++)
        draw_peg(area.x + area.w / 2 + (2 * i - (PEGS - 1)) * 110, area.y + 220, 80, code[i]);
    char names[64] = "";
    for (int i = 0; i < PEGS; i++) {
        strcat(names, tr(colour_names[code[i]]));
        if (i < PEGS - 1) strcat(names, ", ");
    }
    ui_text_center((struct ui_rect){area.x, area.y + 340, area.w, UI_TEXT_SMALL}, names, UI_TEXT_SMALL, 0, BLACK);
}

// ---------------------------------------------------------------------------
// Le choix : à deux ou seul
// ---------------------------------------------------------------------------

static struct ui_rect mode_button(int solo) {
    return (struct ui_rect){UI_MARGIN, 900 + solo * 160, screen.width - 2 * UI_MARGIN, 128};
}

// 0 : à deux, 1 : seul, -1 : la croix.
static int choose_mode(void) {
    ui_clear();
    close_icon(PORT_CLOSE);
    ui_text(UI_MARGIN, 180, tr("Colour Code"), 112, 1, BLACK);
    ui_text_wrap((struct ui_rect){UI_MARGIN, 340, screen.width - 2 * UI_MARGIN, 200},
                 tr("Find the hidden code of 4 colours in 10 tries. Repeats are allowed."), UI_TEXT, 0, 3, BLACK);
    for (int c = 0; c < COLOURS; c++) {
        int cx = palette_x(c);
        draw_peg(cx, 620, PALETTE_R, c);
        ui_text_center((struct ui_rect){cx - 90, 700, 180, UI_TEXT_SMALL}, tr(colour_names[c]), UI_TEXT_SMALL, 0, BLACK);
    }
    ui_button(mode_button(0), tr("Two players"), UI_FILLED);
    ui_button(mode_button(1), tr("Solo (random code)"), UI_PLAIN);
    port_show_flash();
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_inside(PORT_CLOSE, e.x, e.y)) return -1;
        for (int solo = 0; solo < 2; solo++) {
            if (!ui_inside(mode_button(solo), e.x, e.y)) continue;
            port_press(mode_button(solo), solo ? tr("Solo (random code)") : tr("Two players"));
            return solo;
        }
    }
}

int colourcode_play(void) {
    int solo = choose_mode();
    if (solo < 0) return 0;
    int setter = 0;
    for (;;) {
        int breaker = !setter;
        char title[64], line[96], line2[64];
        if (solo) {
            random_code();
        } else {
            snprintf(title, sizeof title, tr("Player %d: hide a code"), setter + 1);
            snprintf(line, sizeof line, tr("Pass the reader to Player %d. Player %d, look away."), setter + 1, breaker + 1);
            if (pass_screen(title, line) || choose_code(setter)) return 0;
            snprintf(title, sizeof title, tr("Player %d: crack the code"), breaker + 1);
            snprintf(line, sizeof line, tr("Pass the reader to Player %d."), breaker + 1);
            if (pass_screen(title, line)) return 0;
        }
        if (solo) snprintf(title, sizeof title, tr("Crack the code"));
        else snprintf(title, sizeof title, tr("Player %d: crack the code"), breaker + 1);
        int found = search(title, solo);
        if (found < 0) return 0;
        if (found) {
            if (solo) snprintf(title, sizeof title, tr("You cracked it!"));
            else snprintf(title, sizeof title, tr("Player %d cracks it!"), breaker + 1);
            snprintf(line2, sizeof line2, tr_count(row, "In %d try.", "In %d tries."), row);
        } else {
            if (solo) snprintf(title, sizeof title, tr("Out of tries"));
            else snprintf(title, sizeof title, tr("Player %d wins!"), setter + 1);
            snprintf(line2, sizeof line2, "%s", solo ? tr("Better luck next time.") : tr("The code held for 10 tries."));
        }
        sleep_ms(800); // le temps de voir le dernier essai
        if (end_screen(title, line2, NULL, draw_code)) return 0;
        if (!solo) setter = breaker; // les rôles échangés
    }
}

// Le petit dessin du menu : quatre pions et les deux marques.
void colourcode_picture(int cx, int cy) {
    for (int i = 0; i < PEGS; i++) draw_peg(cx - 150 + i * 80, cy, 34, (int[]){RED, BLUE, YELLOW, GREEN}[i]);
    draw_mark(cx + 160, cy - 20, 12, 1);
    draw_mark(cx + 160, cy + 20, 12, 0);
}
