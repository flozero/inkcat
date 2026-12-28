// Les jeux de mots en portrait : les cases, le clavier, le secret, « passe la liseuse », le résultat (wordkit.h).

#include <stdio.h>
#include <string.h>

#include "display.h"
#include "games.h"
#include "lang.h"
#include "wordkit.h"

#define W screen.width
#define H screen.height

const char *kit_player(int who) {
    return who == 0 ? tr("Player 1") : tr("Player 2");
}

void kit_header(const char *title) {
    ui_text(UI_MARGIN, 30, tr(title), 56, 1, BLACK);
    close_icon(PORT_CLOSE);
}

void kit_cell(struct ui_rect r, const char *label, int state, int size) {
    int radius = r.w < 110 ? 12 : 16;
    ui_fill(ui_inset(r, -4), WHITE);
    uint32_t ink = BLACK;
    if (state == PLACED) {
        ui_fill_round(r, radius, GREEN);
        ink = WHITE;
    } else if (state == ELSEWHERE) {
        ui_fill_round(r, radius, BLACK);
        ui_fill_round(ui_inset(r, 5), radius - 4, ORANGE);
        ui_circle(r.x + r.w - 17, r.y + 17, 8, 0, BLACK);
    } else if (state == ABSENT) {
        ui_frame_round(r, radius, UI_HAIRLINE, GREY);
        ink = GREY;
    } else if (state == TYPED || state == UNKNOWN) {
        ui_frame_round(r, radius, UI_STROKE, BLACK);
    } else { // EMPTY
        ui_frame_round(r, radius, UI_HAIRLINE, BLACK);
    }
    if (label && *label) ui_text_center(r, label, size, 1, ink);
}

// ---------------------------------------------------------------------------
// Le clavier
// ---------------------------------------------------------------------------

struct key {
    int kind;
    char ch;
    struct ui_rect r;
};
#define KEYS 28

// QWERTY, ou AZERTY en français ; la dernière rangée entre effacer (à gauche) et valider (à droite).
static int keys(struct key *out) {
    static const char *const qwerty[3] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
    static const char *const azerty[3] = {"AZERTYUIOP", "QSDFGHJKLM", "WXCVBN"};
    const char *const *rows = lang_french() ? azerty : qwerty;
    float unit = (W - 2 * KIT_KB_SIDE) / 100.0f; // un dixième de touche
    int n = 0, h = KIT_KEY_PITCH - KIT_KEY_GAP;
    for (int row = 0; row < 3; row++) {
        int len = (int)strlen(rows[row]);
        int start = (100 - 10 * len) / 2; // en dixièmes, au milieu
        int top = KIT_KB_TOP + row * KIT_KEY_PITCH;
        if (row == 2) out[n++] = (struct key){KIT_ERASE, 0, {KIT_KB_SIDE, top, (int)(15 * unit) - KIT_KEY_GAP, h}};
        for (int i = 0; i < len; i++) {
            int left = KIT_KB_SIDE + (int)((start + i * 10) * unit);
            out[n++] = (struct key){KIT_LETTER, rows[row][i], {left, top, (int)(10 * unit) - KIT_KEY_GAP, h}};
        }
        if (row == 2) {
            int left = KIT_KB_SIDE + (int)(85 * unit);
            out[n++] = (struct key){KIT_ENTER, 0, {left, top, (int)(15 * unit) - KIT_KEY_GAP, h}};
        }
    }
    return n;
}

static void draw_key(const struct key *k, const int *known) {
    if (k->kind == KIT_LETTER) {
        char label[2] = {k->ch, 0};
        kit_cell(k->r, label, known ? known[k->ch - 'A'] : UNKNOWN, UI_TEXT + 6);
    } else if (k->kind == KIT_ENTER) {
        ui_fill_round(k->r, UI_RADIUS, BLACK);
        ui_text_center(k->r, tr("Enter"), UI_TEXT_SMALL + 4, 1, WHITE);
    } else { // une étiquette avec une croix, comme le clavier de lib/ui
        ui_frame_round(k->r, UI_RADIUS, UI_STROKE, BLACK);
        int cx = k->r.x + k->r.w / 2, cy = k->r.y + k->r.h / 2;
        int tag[] = {cx - 40, cy, cx - 16, cy - 26, cx + 38, cy - 26, cx + 38, cy + 26, cx - 16, cy + 26};
        ui_polygon(tag, 5, BLACK);
        ui_line(cx - 2, cy - 11, cx + 20, cy + 11, 6, WHITE);
        ui_line(cx - 2, cy + 11, cx + 20, cy - 11, 6, WHITE);
    }
}

void kit_keyboard(const int *known, int with_edit) {
    struct key k[KEYS];
    int n = keys(k);
    ui_fill(KIT_KB_RECT, WHITE);
    for (int i = 0; i < n; i++) {
        if (with_edit || k[i].kind == KIT_LETTER) draw_key(&k[i], known);
    }
}

int kit_key_at(int x, int y, int with_edit, char *letter, struct ui_rect *r) {
    struct key k[KEYS];
    int n = keys(k);
    for (int i = 0; i < n; i++) {
        if (!with_edit && k[i].kind != KIT_LETTER) continue;
        if (!ui_inside(ui_inset(k[i].r, -KIT_KEY_GAP / 2), x, y)) continue;
        *letter = k[i].ch;
        if (r) *r = k[i].r;
        return k[i].kind;
    }
    return -1;
}

void kit_message(const char *text, int bold) {
    ui_fill(KIT_MSG_RECT, WHITE);
    ui_text_center(KIT_MSG_RECT, text, UI_TEXT, bold, BLACK);
}

int kit_wait_tap(int *x, int *y) {
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_inside(PORT_CLOSE, e.x, e.y)) return 1;
        *x = e.x;
        *y = e.y;
        return 0;
    }
}

// ---------------------------------------------------------------------------
// Les cases d'un texte
// ---------------------------------------------------------------------------

int kit_layout(const char *text, int top, int tile, int pitch, int line_pitch, int centred, struct ui_rect *rects) {
    int per_line = (W - 2 * KIT_KB_SIDE + (pitch - tile)) / pitch;
    int len = (int)strlen(text), lines = 0, i = 0;
    while (i < len) {
        // Une ligne : autant de mots entiers qu'il en tient (un mot trop long est coupé).
        int start = i, end = i;
        while (end < len) {
            int word_end = end;
            while (word_end < len && text[word_end] != ' ') word_end++;
            if (word_end - start > per_line) {
                if (end == start) end = start + per_line; // un mot plus long qu'une ligne
                break;
            }
            end = word_end;
            if (end < len) end++; // l'espace après le mot
        }
        int shown = end - start;
        while (shown > 0 && text[start + shown - 1] == ' ') shown--;
        int x = centred ? (W - (shown * pitch - (pitch - tile))) / 2 : (W - per_line * pitch + (pitch - tile)) / 2;
        int y = top + lines * line_pitch;
        for (int k = start; k < end; k++) {
            rects[k] = (struct ui_rect){x + (k - start) * pitch, y, text[k] == ' ' ? 0 : tile, tile};
        }
        lines++;
        i = end;
    }
    return lines;
}

// ---------------------------------------------------------------------------
// Le secret
// ---------------------------------------------------------------------------

#define SECRET_TOP 420
#define WORD_PITCH 120
#define WORD_TILE 104
#define PHRASE_PITCH 80
#define PHRASE_TILE 70

struct entry {
    int phrase, max, shown;
    char *text;
};

static struct ui_rect secret_rect(const struct entry *e) {
    if (e->phrase) return (struct ui_rect){0, SECRET_TOP - 10, W, 3 * 90 + 20};
    int width = e->max * WORD_PITCH - (WORD_PITCH - WORD_TILE);
    return (struct ui_rect){(W - width) / 2 - 6, SECRET_TOP - 6, width + 12, WORD_TILE + 12};
}

static struct ui_rect show_rect(const struct entry *e) {
    struct ui_rect s = secret_rect(e);
    int left = e->phrase ? W / 2 - 340 : W / 2 - 160;
    return (struct ui_rect){left, s.y + s.h + 50, 320, UI_BUTTON_HEIGHT};
}

static struct ui_rect space_rect(const struct entry *e) {
    struct ui_rect s = show_rect(e);
    return (struct ui_rect){W / 2 + 20, s.y, 320, UI_BUTTON_HEIGHT};
}

// Un mot : max cases, la suivante bordée en gras. Une phrase : ses cases en lignes, puis la suivante.
static void draw_secret(const struct entry *e) {
    struct ui_rect area = secret_rect(e);
    ui_fill(area, WHITE);
    int len = (int)strlen(e->text);
    struct ui_rect rects[64];
    if (e->phrase) {
        char padded[64];
        snprintf(padded, sizeof padded, "%s%s", e->text, len < e->max ? "_" : ""); // la case suivante
        kit_layout(padded, SECRET_TOP, PHRASE_TILE, PHRASE_PITCH, 90, 0, rects);
    } else {
        for (int i = 0; i < e->max; i++) {
            rects[i] = (struct ui_rect){area.x + 6 + i * WORD_PITCH, area.y + 6, WORD_TILE, WORD_TILE};
        }
    }
    int count = e->phrase ? len + (len < e->max) : e->max;
    for (int i = 0; i < count; i++) {
        struct ui_rect r = rects[i];
        if (!r.w) continue; // une espace
        char label[2] = {e->shown && i < len ? e->text[i] : 0, 0};
        kit_cell(r, label, i <= len ? TYPED : EMPTY, e->phrase ? 44 : 64);
        if (i < len && !e->shown) ui_circle(r.x + r.w / 2, r.y + r.h / 2, e->phrase ? 11 : 16, 0, BLACK);
    }
}

int kit_choose_secret(const char *title, int setter, int phrase, int min, int max, char *out) {
    char text[64] = "";
    struct entry e = {phrase, max, 0, text};
    char line[80];
    ui_clear();
    kit_header(title);
    snprintf(line, sizeof line, phrase ? tr("%s, choose a secret word or phrase") : tr("%s, choose a secret word"), kit_player(setter));
    ui_text_center((struct ui_rect){0, 200, W, UI_TEXT_TITLE}, line, UI_TEXT_TITLE, 1, BLACK);
    if (phrase) snprintf(line, sizeof line, tr("Up to %d letters. %s looks away."), max, kit_player(!setter));
    else snprintf(line, sizeof line, tr("%d to %d letters. %s looks away."), min, max, kit_player(!setter));
    ui_text_center((struct ui_rect){0, 280, W, UI_TEXT}, line, UI_TEXT, 0, BLACK);
    draw_secret(&e);
    ui_button(show_rect(&e), tr("Show"), UI_PLAIN);
    if (phrase) ui_button(space_rect(&e), tr("Space"), UI_PLAIN);
    kit_message(tr("Press Enter when it is done."), 0);
    kit_keyboard(NULL, 1);
    ui_show_open(); // une nouvelle partie : au propre (l'écran d'avant est souvent en paysage)

    for (;;) {
        int x, y;
        if (kit_wait_tap(&x, &y)) return 1;
        int len = (int)strlen(text);
        if (ui_inside(show_rect(&e), x, y)) {
            e.shown = !e.shown;
            ui_button(show_rect(&e), e.shown ? tr("Hide") : tr("Show"), e.shown ? UI_FILLED : UI_PLAIN);
            draw_secret(&e);
            ui_show_fast(show_rect(&e));
            ui_show(secret_rect(&e));
            continue;
        }
        char letter = 0;
        int kind = kit_key_at(x, y, 1, &letter, NULL);
        if (phrase && ui_inside(space_rect(&e), x, y)) {
            if (len == 0 || text[len - 1] == ' ' || len >= max) continue; // pas d'espace au début ni deux
            text[len] = ' ';
            text[len + 1] = 0;
        } else if (kind == KIT_LETTER && len < max) {
            text[len] = letter;
            text[len + 1] = 0;
        } else if (kind == KIT_ERASE && len > 0) {
            text[len - 1] = 0;
        } else if (kind == KIT_ENTER) {
            while (len > 0 && text[len - 1] == ' ') text[--len] = 0; // l'espace de la fin ne compte pas
            int letters = 0;
            for (int i = 0; i < len; i++) letters += text[i] != ' ';
            if (letters >= min) break;
            snprintf(line, sizeof line, tr("At least %d letters."), min);
            kit_message(line, 1);
            ui_show(KIT_MSG_RECT);
            continue;
        } else {
            continue;
        }
        draw_secret(&e);
        // Une phrase peut passer à la ligne : toute la zone, au propre ; un mot : vite.
        if (phrase) ui_show(secret_rect(&e));
        else ui_show_fast(secret_rect(&e));
    }
    memcpy(out, text, (size_t)max + 1);
    out[max] = 0;
    return 0;
}

int kit_pass(const char *title, int guesser, const char *line, const char *help1, const char *help2) {
    struct ui_rect start = {W / 2 - 200, 900, 400, UI_BUTTON_HEIGHT + 16};
    char head[64];
    ui_clear();
    kit_header(title);
    snprintf(head, sizeof head, tr("Pass the reader to %s"), kit_player(guesser));
    ui_text_center((struct ui_rect){0, 500, W, 64}, head, 64, 1, BLACK);
    ui_text_center((struct ui_rect){0, 640, W, UI_TEXT}, line, UI_TEXT, 0, BLACK);
    if (help1) ui_text_center((struct ui_rect){0, 1120, W, UI_TEXT_SMALL}, help1, UI_TEXT_SMALL, 0, BLACK);
    if (help2) ui_text_center((struct ui_rect){0, 1170, W, UI_TEXT_SMALL}, help2, UI_TEXT_SMALL, 0, BLACK);
    ui_button(start, tr("Start"), UI_FILLED);
    ui_show((struct ui_rect){0, 0, W, H});
    for (;;) {
        int x, y;
        if (kit_wait_tap(&x, &y)) return 1;
        if (ui_inside(start, x, y)) return 0;
    }
}

int kit_end(const char *line, const char *reveal, const int score[2]) {
    struct ui_rect area = {0, KIT_MSG_RECT.y, W, H - KIT_MSG_RECT.y};
    struct ui_rect again = {W / 2 - 20 - 400, H - 60 - UI_BUTTON_HEIGHT, 400, UI_BUTTON_HEIGHT};
    struct ui_rect menu = {W / 2 + 20, again.y, 400, UI_BUTTON_HEIGHT};
    char text[80];
    ui_fill(area, WHITE);
    ui_fill((struct ui_rect){UI_MARGIN, area.y + 8, W - 2 * UI_MARGIN, UI_STROKE}, BLACK);
    if (reveal) {
        ui_text_center((struct ui_rect){0, area.y + 50, W, UI_TEXT_TITLE}, line, UI_TEXT_TITLE, 0, BLACK);
        int len = (int)strlen(reveal), width = len * 100 - 12, x = (W - width) / 2;
        for (int i = 0; i < len; i++) {
            char label[2] = {reveal[i], 0};
            kit_cell((struct ui_rect){x + i * 100, area.y + 130, 88, 88}, label, PLACED, 56);
        }
    } else {
        ui_text_center((struct ui_rect){0, area.y + 60, W, 64}, line, 64, 1, BLACK);
    }
    snprintf(text, sizeof text, tr("Words found   %s: %d   %s: %d"), kit_player(0), score[0], kit_player(1), score[1]);
    ui_text_center((struct ui_rect){0, area.y + 260, W, UI_TEXT}, text, UI_TEXT, 0, BLACK);
    ui_button(again, tr("Play again"), UI_FILLED);
    ui_button(menu, tr("Menu"), UI_PLAIN);
    // Le clavier fait place au résultat : un grand changement, au propre avec un flash (la partie est finie).
    display_prepare(area.x, area.y, area.w, area.h);
    ui_show_open();
    for (;;) {
        int x, y;
        if (kit_wait_tap(&x, &y)) return 1;
        if (ui_inside(again, x, y)) return 0;
        if (ui_inside(menu, x, y)) return 1;
    }
}
