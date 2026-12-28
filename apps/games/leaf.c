// Last Leaf : un jeu de lettres à deux, en se passant la liseuse, tenue droite. Un joueur choisit en secret un
// mot ou une courte phrase, passe la liseuse ; l'autre touche une lettre à la fois sur le clavier. Une lettre du
// secret apparaît partout où elle est (verte) ; une lettre qui n'y est pas fait tomber une feuille de l'arbre.
// Il y a 9 feuilles : la dernière tombée, c'est perdu, et le secret se montre (en gris). Les touches déjà
// jouées gardent leur couleur (verte : trouvée, grise : absente). À la partie suivante, les rôles s'échangent.
//
// L'encre (les écrans communs : wordkit.h) : à chaque lettre, la zone qui change (les cases, ou l'arbre) et sa
// touche sont redessinées en entier, préparées pour la couleur et affichées au propre, sans flash. Un flash au
// choix du secret, quand la recherche commence et sur le résultat.

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "display.h"
#include "games.h"
#include "lang.h"
#include "wordkit.h"

#define MIN_LETTERS 3
#define MAX_CHARS 24
#define LEAVES 9
#define TITLE "Last Leaf"

#define W screen.width
// L'arbre en haut, les cases du secret dessous.
#define TREE_RECT ((struct ui_rect){0, KIT_TOP - 8, W, 520})
#define GROUND_Y (KIT_TOP + 470)
#define BOARD_TOP (KIT_TOP + 540)
#define BOARD_RECT ((struct ui_rect){0, BOARD_TOP - 8, W, KIT_MSG_RECT.y - BOARD_TOP})
#define TILE 80
#define PITCH 90
#define LINE_PITCH 100
#define BROWN RGB(110, 70, 30)

static struct {
    char secret[MAX_CHARS + 1];
    int known[26];
    int fallen;    // les feuilles tombées
    int setter;    // qui choisit : 0 (Player 1) ou 1 (Player 2)
    int score[2];  // les secrets trouvés par chaque joueur
} g;

// ---------------------------------------------------------------------------
// L'arbre
// ---------------------------------------------------------------------------

// Les feuilles sur l'arbre (par rapport au haut du tronc), et leur pente ; elles tombent dans cet ordre.
static const int crown[LEAVES][3] = {
    {-250, 150, 30}, {250, 160, -30}, {-170, 60, 50}, {180, 70, -50}, {0, 0, 90},
    {-90, 120, 70},  {95, 125, -70},  {-60, 20, 110}, {70, 30, 70},
};

// Une feuille : une lentille de demi-longueur len, tournée de angle degrés, bordée de noir, une nervure.
static void leaf(int cx, int cy, int len, int angle, uint32_t fill) {
    float a = angle * (float)M_PI / 180, ca = cosf(a), sa = sinf(a);
    int points[2][40];
    for (int border = 0; border < 2; border++) {
        float l = len - border * 5, w = len * 0.5f - border * 5;
        for (int i = 0; i < 10; i++) { // un côté, de la pointe à la queue, puis l'autre
            float t = -1 + 2 * i / 9.0f, h = w * sqrtf(1 - t * t);
            float x1 = t * l, y1 = -h, x2 = -t * l, y2 = h;
            points[border][2 * i] = cx + (int)(x1 * ca - y1 * sa);
            points[border][2 * i + 1] = cy + (int)(x1 * sa + y1 * ca);
            points[border][20 + 2 * i] = cx + (int)(x2 * ca - y2 * sa);
            points[border][20 + 2 * i + 1] = cy + (int)(x2 * sa + y2 * ca);
        }
    }
    ui_polygon(points[0], 20, BLACK);
    ui_polygon(points[1], 20, fill);
    ui_line(cx - (int)(len * 0.8f * ca), cy - (int)(len * 0.8f * sa), cx + (int)(len * 0.8f * ca),
            cy + (int)(len * 0.8f * sa), 3, BLACK);
}

static void draw_tree(void) {
    struct ui_rect area = TREE_RECT;
    ui_fill(area, WHITE);
    int cx = W / 2, top = KIT_TOP + 110; // le haut du tronc
    ui_line(UI_MARGIN + 60, GROUND_Y, W - UI_MARGIN - 60, GROUND_Y, UI_STROKE, BLACK); // le sol
    ui_line(cx, GROUND_Y, cx, top + 170, 26, BROWN);
    ui_line(cx, top + 260, cx - 210, top + 150, 12, BROWN);
    ui_line(cx, top + 240, cx + 210, top + 160, 12, BROWN);
    ui_line(cx, top + 200, cx - 120, top + 60, 10, BROWN);
    ui_line(cx, top + 190, cx + 130, top + 70, 10, BROWN);
    ui_line(cx, top + 180, cx, top + 30, 10, BROWN);
    for (int i = 0; i < LEAVES; i++) {
        if (i >= g.fallen) {
            leaf(cx + crown[i][0], top + crown[i][1], 56, crown[i][2], GREEN);
        } else { // tombée : couchée sur le sol, orange
            int x = cx + (i < 4 ? -(110 + (3 - i) * 100) : 110 + (i - 4) * 100); // 4 à gauche du tronc, 5 à droite
            leaf(x, GROUND_Y - 22, 44, i % 2 ? 8 : -8, ORANGE);
        }
    }
    char count[32];
    snprintf(count, sizeof count, "%d / %d", LEAVES - g.fallen, LEAVES);
    ui_text(UI_MARGIN, KIT_TOP + 10, count, UI_TEXT_TITLE, 1, BLACK);
}

// ---------------------------------------------------------------------------
// Le secret
// ---------------------------------------------------------------------------

// reveal : les lettres pas trouvées se montrent (en gris : la fin perdue).
static void draw_board(int reveal) {
    struct ui_rect rects[MAX_CHARS + 1];
    ui_fill(BOARD_RECT, WHITE);
    kit_layout(g.secret, BOARD_TOP, TILE, PITCH, LINE_PITCH, 1, rects);
    for (int i = 0; g.secret[i]; i++) {
        if (!rects[i].w) continue;
        char label[2] = {g.secret[i], 0};
        int found = g.known[g.secret[i] - 'A'] == PLACED;
        if (found) kit_cell(rects[i], label, PLACED, 52);
        else if (reveal) kit_cell(rects[i], label, ABSENT, 52);
        else kit_cell(rects[i], "", EMPTY, 52);
    }
}

static int all_found(void) {
    for (int i = 0; g.secret[i]; i++) {
        if (g.secret[i] != ' ' && g.known[g.secret[i] - 'A'] != PLACED) return 0;
    }
    return 1;
}

static void status_line(void) {
    char line[64];
    snprintf(line, sizeof line, tr("%s: pick a letter"), kit_player(!g.setter));
    kit_message(line, 0);
}

// Une recherche : 0 pour rejouer, 1 pour le menu.
static int guess_letters(void) {
    g.fallen = 0;
    memset(g.known, 0, sizeof g.known);
    ui_clear();
    kit_header(TITLE);
    draw_tree();
    draw_board(0);
    status_line();
    kit_keyboard(g.known, 0);
    display_prepare(0, 0, W, screen.height);
    ui_show_open(); // un flash : le secret et l'écran d'avant ne laissent aucune trace

    while (!all_found() && g.fallen < LEAVES) {
        int x, y;
        if (kit_wait_tap(&x, &y)) return 1;
        char letter = 0;
        struct ui_rect key;
        if (kit_key_at(x, y, 0, &letter, &key) != KIT_LETTER || g.known[letter - 'A'] != UNKNOWN) continue;
        int hit = strchr(g.secret, letter) != NULL;
        g.known[letter - 'A'] = hit ? PLACED : ABSENT;
        if (hit) {
            draw_board(0);
            port_show(BOARD_RECT);
        } else {
            g.fallen++;
            draw_tree();
            port_show(TREE_RECT);
        }
        struct ui_rect r = ui_inset(key, -4);
        ui_fill(r, WHITE);
        char label[2] = {letter, 0};
        kit_cell(key, label, g.known[letter - 'A'], UI_TEXT + 6);
        port_show(r);
    }
    char line[80];
    if (all_found()) {
        g.score[!g.setter]++;
        int left = LEAVES - g.fallen;
        snprintf(line, sizeof line, tr_count(left, "%s found it! %d leaf left.", "%s found it! %d leaves left."), kit_player(!g.setter), left);
        return kit_end(line, NULL, g.score);
    }
    draw_board(1);
    display_prepare(BOARD_RECT.x, BOARD_RECT.y, BOARD_RECT.w, BOARD_RECT.h);
    return kit_end(tr("The last leaf fell!"), NULL, g.score);
}

int leaf_play(void) {
    display_forget(); // le menu s'est affiché sans lib/display (la toile en paysage)
    ui_flush_input();
    memset(&g, 0, sizeof g);
    for (;;) {
        if (kit_choose_secret(TITLE, g.setter, 1, MIN_LETTERS, MAX_CHARS, g.secret)) return 0;
        int words = 1, letters = 0;
        for (int i = 0; g.secret[i]; i++) {
            words += g.secret[i] == ' ';
            letters += g.secret[i] != ' ';
        }
        char line[80];
        snprintf(line, sizeof line, tr_count(words, "%d word, %d letters. Each wrong letter drops a leaf.",
                                             "%d words, %d letters. Each wrong letter drops a leaf."), words, letters);
        if (kit_pass(TITLE, !g.setter, line, tr("9 leaves on the tree. Find the secret before the last one falls."),
                     NULL)) {
            return 0;
        }
        if (guess_letters()) return 0;
        g.setter = !g.setter; // les rôles s'échangent
    }
}
