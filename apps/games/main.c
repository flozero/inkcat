// Les jeux à deux (Games). Le menu, en portrait : une grille de cartes (deux colonnes, huit jeux au plus), chacune
// avec son petit dessin, son nom et une ligne pour y jouer. Chaque jeu choisit son sens : en paysage ceux qui se
// jouent aux deux boutons de page (Snake, Crosswind : la liseuse tournée, un joueur de chaque côté), en portrait
// ceux qui se jouent au toucher ou au stylet (Hidden Word, Last Leaf, Doodle Duo, Sea Duel, Colour Code).
// La flèche retour : à l'accueil. Dans un jeu, la croix en haut à droite : retour au menu.
//
// Usage : ./run.sh apps/games (l'émulateur : ↓ → le bouton de gauche, ↑ ← celui de droite).

#include <stdlib.h>
#include <time.h>

#include "display.h"
#include "games.h"
#include "lang.h"
#include "timing.h"

struct game {
    const char *name, *howto; // le nom, une ligne pour jouer (sur deux lignes au plus dans la carte)
    int (*play)(void);
    void (*picture)(int cx, int cy); // le petit dessin, centré en (cx, cy), dans 360 × 150
};

// Le petit dessin de Snake : deux serpents et un fruit.
static void snake_picture(int cx, int cy) {
    for (int k = 0; k < 5; k++) ui_fill((struct ui_rect){cx - 150 + k * 28, cy - 40, 24, 24}, BLACK);
    for (int k = 0; k < 2; k++) ui_fill((struct ui_rect){cx - 38, cy - 12 + k * 28, 24, 24}, BLACK);
    for (int k = 0; k < 5; k++) ui_frame((struct ui_rect){cx + 10 + k * 28, cy + 30, 24, 24}, 6, BLACK);
    ui_circle(cx + 110, cy - 30, 10, 0, BLACK);
}

// Celui de Crosswind : une colline, un canon et la trajectoire de l'obus.
static void crosswind_picture(int cx, int cy) {
    int pts[] = {cx - 170, cy + 70, cx - 90, cy + 20, cx, cy - 10, cx + 90, cy + 30, cx + 170, cy + 60};
    for (int k = 0; k < 4; k++) ui_line(pts[2 * k], pts[2 * k + 1], pts[2 * k + 2], pts[2 * k + 3], 5, BLACK);
    ui_fill_round((struct ui_rect){cx - 150, cy + 20, 44, 18}, 6, BLACK);
    ui_line(cx - 128, cy + 22, cx - 104, cy - 2, 6, BLACK);
    for (int k = 1; k < 7; k++) {
        float t = k / 7.0f;
        ui_circle(cx - 104 + (int)(t * 230), cy - 2 - (int)(t * (1 - t) * 300), 4, 0, BLACK);
    }
}

// Celui de Hidden Word : trois cases, à sa place (pleine), ailleurs (un point), absente (le contour).
static void words_picture(int cx, int cy) {
    static const char *const letters[3] = {"W", "O", "R"};
    for (int k = 0; k < 3; k++) {
        struct ui_rect t = {cx - 165 + k * 115, cy - 50, 100, 100};
        uint32_t ink = BLACK;
        if (k == 0) {
            ui_fill_round(t, 14, BLACK);
            ink = WHITE;
        } else if (k == 1) {
            ui_frame_round(t, 14, 8, BLACK);
            ui_circle(t.x + t.w - 20, t.y + 20, 9, 0, BLACK);
        } else {
            ui_frame_round(t, 14, UI_HAIRLINE, BLACK);
        }
        ui_text_center(t, letters[k], 60, 1, ink);
    }
}

// Celui de Last Leaf : une branche, deux feuilles, une tombée.
static void leaf_picture(int cx, int cy) {
    ui_line(cx - 120, cy + 40, cx + 60, cy - 40, 10, BLACK);
    ui_circle(cx + 70, cy - 46, 26, 0, BLACK);
    ui_circle(cx - 20, cy - 14, 22, 0, BLACK);
    ui_line(cx - 150, cy + 66, cx + 150, cy + 66, UI_STROKE, BLACK);
    ui_circle(cx + 90, cy + 46, 18, UI_STROKE, BLACK);
}

static const struct game games[] = {
    {"Snake", "Sideways. Tap: turn right, hold: left.", snake2_play, snake_picture},
    {"Crosswind", "Sideways. Aim, fire, mind the wind.", crosswind_play, crosswind_picture},
    {"Hidden Word", "Hide a word, the other finds it in 10 tries.", words_play, words_picture},
    {"Last Leaf", "Find it letter by letter. A miss drops a leaf.", leaf_play, leaf_picture},
    {"Doodle Duo", "Draw the word, the other guesses aloud.", doodle_play, doodle_picture},
    {"Sea Duel", "Hide your fleet, then fire in turns.", seaduel_play, seaduel_picture},
    {"Colour Code", "Crack the 4-colour code in 10 tries.", colourcode_play, colourcode_picture},
};
#define GAMES (int)(sizeof games / sizeof games[0])

// La grille : deux colonnes, quatre lignes (huit jeux au plus), sous le titre.
#define COLUMNS 2
#define ROWS 4
#define GRID_Y (UI_BAR_HEIGHT + UI_GAP)

static struct ui_rect card_rect(int i) {
    int w = (screen.width - 2 * UI_MARGIN - (COLUMNS - 1) * UI_GAP) / COLUMNS;
    int h = (screen.height - GRID_Y - UI_GAP - (ROWS - 1) * UI_GAP) / ROWS;
    return (struct ui_rect){UI_MARGIN + i % COLUMNS * (w + UI_GAP), GRID_Y + i / COLUMNS * (h + UI_GAP), w, h};
}

static void draw_card(int i) {
    struct ui_rect r = card_rect(i);
    ui_fill(ui_inset(r, -4), WHITE);
    ui_frame_round(r, UI_RADIUS, UI_STROKE, BLACK);
    games[i].picture(r.x + r.w / 2, r.y + 94);
    ui_text_center((struct ui_rect){r.x, r.y + 176, r.w, UI_TEXT_TITLE}, tr(games[i].name), UI_TEXT_TITLE, 1, BLACK);
    ui_text_wrap((struct ui_rect){r.x + UI_PAD / 2 + 8, r.y + 234, r.w - UI_PAD - 16, 84}, tr(games[i].howto),
                 UI_TEXT_SMALL, 0, 2, BLACK);
    ui_pressable(r, UI_RADIUS);
}

static void draw_menu(void) {
    ui_clear();
    ui_title_bar(tr("Games"), NULL);
    for (int i = 0; i < GAMES; i++) draw_card(i);
}

// Le menu, avec un flash. Chaque carte préparée seule : en couleur (Auto) si son dessin l'est, même si le reste
// de l'écran est en noir et blanc.
static void show_menu(void) {
    draw_menu();
    for (int i = 0; i < GAMES; i++) {
        struct ui_rect r = card_rect(i);
        display_prepare(r.x, r.y, r.w, r.h);
    }
    screen_wait(screen_refresh_with(0, 0, screen.width, screen.height, WAVEFORM_GC16, FLASH, CFA_SKIP, 0));
    display_forget();
}

int main(void) {
    if (ui_open() < 0 || land_open() < 0) return 1;
    srand((unsigned)time(NULL));
    show_menu();
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) break;
        for (int i = 0; i < GAMES; i++) {
            if (!ui_inside(card_rect(i), e.x, e.y)) continue;
            games[i].play();
            ui_flush_input();
            show_menu();
            break;
        }
    }
    display_forget();
    return 0;
}
