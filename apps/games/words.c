// Hidden Word : un jeu de mots à deux, en se passant la liseuse, tenue droite (en portrait : le clavier y est
// plus grand). Un joueur choisit en secret un mot de 3 à 9 lettres, passe la liseuse ; l'autre a 10 essais pour
// le trouver, chacun un mot de la même longueur. Chaque lettre essayée dit ce qu'elle est : à sa place (vert,
// plein), ailleurs dans le mot (orange, bordé de noir, un point dans le coin), absente (le contour seul, la
// lettre en gris). Une lettre répétée n'est dite « ailleurs » qu'autant de fois qu'elle reste dans le mot.
// Le clavier garde ce qu'on sait de chaque lettre. Pas de dictionnaire : c'est un humain qui a choisi le mot.
// À la partie suivante, les rôles s'échangent.
//
// L'encre (les écrans communs : wordkit.h) : on dessine directement dans l'écran. Une lettre tapée
// s'affiche en DU sur sa case ; un essai validé, sa rangée et le clavier sont préparés pour la couleur
// (display_prepare) et affichés au propre, sans flash (display_show). Un flash au début de la partie (le choix du
// secret), quand la recherche commence (aucune trace du secret) et sur le résultat (le clavier s'en va).


#include <stdio.h>
#include <string.h>

#include "display.h"
#include "games.h"
#include "lang.h"
#include "wordkit.h"

#define MIN_LEN 3
#define MAX_LEN 9
#define TRIES 10
#define TITLE "Hidden Word"

#define W screen.width
// La grille : 10 rangées entre la barre du haut et les messages.
#define PITCH 106
#define TILE 94

static struct {
    char secret[MAX_LEN + 1];
    int len;
    char guesses[TRIES][MAX_LEN + 1];
    int marks[TRIES][MAX_LEN];
    int count;                // les essais validés
    char typing[MAX_LEN + 1]; // l'essai en cours
    int known[26];            // pour le clavier
    int setter;               // qui choisit le mot : 0 (Player 1) ou 1 (Player 2)
    int score[2];             // les mots trouvés par chaque joueur
} g;

static struct ui_rect board_row(int row) {
    int width = g.len * PITCH - (PITCH - TILE);
    return (struct ui_rect){(W - width) / 2 - 6, KIT_TOP + row * PITCH - 6, width + 12, TILE + 12};
}

static struct ui_rect tile_rect(int row, int i) {
    struct ui_rect r = board_row(row);
    return (struct ui_rect){r.x + 6 + i * PITCH, r.y + 6, TILE, TILE};
}

static void draw_tile(int row, int i) {
    char label[2] = {0, 0};
    int state = EMPTY;
    if (row < g.count) {
        label[0] = g.guesses[row][i];
        state = g.marks[row][i];
    } else if (row == g.count && g.typing[i]) {
        label[0] = g.typing[i];
        state = TYPED;
    }
    kit_cell(tile_rect(row, i), label, state, 60);
}

static void draw_row(int row) {
    ui_fill(board_row(row), WHITE);
    for (int i = 0; i < g.len; i++) draw_tile(row, i);
}

// Ce que dit chaque lettre de l'essai : d'abord celles à leur place, puis « ailleurs » tant qu'il reste dans le
// mot une même lettre pas encore trouvée.
static void judge(const char *guess, int *marks) {
    int left[26] = {0};
    for (int i = 0; i < g.len; i++) {
        marks[i] = guess[i] == g.secret[i] ? PLACED : ABSENT;
        if (marks[i] != PLACED) left[g.secret[i] - 'A']++;
    }
    for (int i = 0; i < g.len; i++) {
        if (marks[i] == PLACED || !left[guess[i] - 'A']) continue;
        marks[i] = ELSEWHERE;
        left[guess[i] - 'A']--;
    }
}

static void status_line(void) {
    char line[64];
    snprintf(line, sizeof line, tr("%s: try %d of %d"), kit_player(!g.setter), g.count + 1, TRIES);
    kit_message(line, 0);
}

// Une recherche : 0 pour rejouer, 1 pour le menu.
static int guess_word(void) {
    g.count = 0;
    g.typing[0] = 0;
    memset(g.known, 0, sizeof g.known);
    ui_clear();
    kit_header(TITLE);
    for (int row = 0; row < TRIES; row++) draw_row(row);
    status_line();
    kit_keyboard(g.known, 1);
    ui_show_open(); // un flash : le secret et l'écran d'avant ne laissent aucune trace

    int won = 0;
    while (!won && g.count < TRIES) {
        int x, y;
        if (kit_wait_tap(&x, &y)) return 1;
        char letter = 0;
        int kind = kit_key_at(x, y, 1, &letter, NULL);
        int len = (int)strlen(g.typing);
        if (kind == KIT_LETTER && len < g.len) {
            g.typing[len] = letter;
            g.typing[len + 1] = 0;
            draw_tile(g.count, len);
            ui_show_fast(ui_inset(tile_rect(g.count, len), -4));
        } else if (kind == KIT_ERASE && len > 0) {
            g.typing[len - 1] = 0;
            draw_tile(g.count, len - 1);
            ui_show_fast(ui_inset(tile_rect(g.count, len - 1), -4));
        } else if (kind == KIT_ENTER) {
            if (len < g.len) {
                char line[64];
                snprintf(line, sizeof line, tr("The word has %d letters."), g.len);
                kit_message(line, 1);
                ui_show(KIT_MSG_RECT);
                continue;
            }
            int row = g.count++;
            memcpy(g.guesses[row], g.typing, sizeof g.typing);
            judge(g.typing, g.marks[row]);
            g.typing[0] = 0;
            won = 1;
            for (int i = 0; i < g.len; i++) {
                int c = g.guesses[row][i] - 'A';
                if (g.marks[row][i] > g.known[c]) g.known[c] = g.marks[row][i];
                won &= g.marks[row][i] == PLACED;
            }
            draw_row(row);
            port_show(board_row(row));
            if (won || g.count == TRIES) break;
            kit_keyboard(g.known, 1);
            port_show(KIT_KB_RECT);
            status_line();
            ui_show(KIT_MSG_RECT);
        }
    }
    char line[80];
    if (won) {
        g.score[!g.setter]++;
        snprintf(line, sizeof line, tr_count(g.count, "%s found it in %d try!", "%s found it in %d tries!"), kit_player(!g.setter), g.count);
        return kit_end(line, NULL, g.score);
    }
    return kit_end(tr("Out of tries. The word was"), g.secret, g.score);
}

int words_play(void) {
    display_forget(); // le menu s'est affiché sans lib/display (la toile en paysage)
    ui_flush_input();
    memset(&g, 0, sizeof g);
    for (;;) {
        if (kit_choose_secret(TITLE, g.setter, 0, MIN_LEN, MAX_LEN, g.secret)) return 0;
        g.len = (int)strlen(g.secret);
        char line[64];
        snprintf(line, sizeof line, tr("A word of %d letters. %d tries to find it."), g.len, TRIES);
        if (kit_pass(TITLE, !g.setter, line, tr("Green: right place.   Orange with a dot: elsewhere."),
                     tr("Outline only: not in the word."))) {
            return 0;
        }
        if (guess_word()) return 0;
        g.setter = !g.setter; // les rôles s'échangent
    }
}
