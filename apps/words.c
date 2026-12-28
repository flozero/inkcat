// Words : le carnet de mots. Chaque mot trouvé dans le dictionnaire de Books (un appui long dans un livre en anglais)
// y entre tout seul, avec sa traduction et sa phrase (lib/words.h).
//   La liste : ceux à apprendre, ceux déjà connus ; toucher un mot ouvre sa carte.
//   Review : les mots à apprendre un par un, mélangés ; le mot et sa phrase, puis sa traduction.
//
// Usage : la tuile « Words » de Reading, sur l'accueil.

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "ui.h"
#include "lang.h"
#include "words.h"

enum { LEARNING, KNOWN, TABS };

#define TAB_RECT ((struct ui_rect){UI_MARGIN, UI_BAR_HEIGHT + UI_GAP, screen.width - 2 * UI_MARGIN, UI_BUTTON_HEIGHT})
#define LIST_TOP (UI_BAR_HEIGHT + UI_GAP + UI_BUTTON_HEIGHT + UI_GAP)
#define ROWS ((screen.height - UI_PAGER_HEIGHT - LIST_TOP) / UI_ROW_HEIGHT)
#define BUTTONS_TOP (screen.height - UI_GAP - UI_BUTTON_HEIGHT)
#define WORD_SIZE 88

static struct word *words;
static int word_count;
static int *shown; // les mots de l'onglet (indices de words)
static int shown_count, tab, page;

static struct ui_rect full(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

// La moitié side (0 : à gauche, 1 : à droite) de la ligne r.
static struct ui_rect half(struct ui_rect r, int side) {
    int width = (r.w - UI_GAP) / 2;
    return (struct ui_rect){r.x + side * (width + UI_GAP), r.y, width, r.h};
}

static struct ui_rect button_rect(int side) {
    return half((struct ui_rect){UI_MARGIN, BUTTONS_TOP, screen.width - 2 * UI_MARGIN, UI_BUTTON_HEIGHT}, side);
}

static struct ui_rect row_rect(int row) {
    return (struct ui_rect){UI_MARGIN, LIST_TOP + row * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

// Les mots connus (known 1) ou à apprendre dans shown. Rend leur nombre.
static int select_words(int known) {
    shown_count = 0;
    for (int i = 0; i < word_count; i++) {
        if (words[i].known == known) shown[shown_count++] = i;
    }
    return shown_count;
}

// ---------------------------------------------------------------------------
// Une carte
// ---------------------------------------------------------------------------

enum { CARD_BACK, CARD_LEFT, CARD_RIGHT };

static void draw_card(const struct word *w, const char *title, int revealed, const char *left, const char *right) {
    ui_clear();
    ui_title_bar(title, NULL);
    int width = screen.width - 2 * UI_MARGIN, size = WORD_SIZE;
    while (size > UI_TEXT && ui_text_width(w->word, size, 1) > width) size -= 4;
    ui_text_center((struct ui_rect){UI_MARGIN, 380, width, WORD_SIZE}, w->word, size, 1, BLACK);
    int y = 580;
    if (w->sentence[0]) y += ui_text_wrap((struct ui_rect){UI_MARGIN, y, width, 5 * UI_TEXT * 4 / 3}, w->sentence, UI_TEXT, 0, 5, BLACK) + UI_GAP / 2;
    if (w->book[0]) ui_text_fit(UI_MARGIN, y, width, w->book, UI_TEXT_SMALL, 0, BLACK);
    if (!revealed) {
        ui_button((struct ui_rect){UI_MARGIN, BUTTONS_TOP, width, UI_BUTTON_HEIGHT}, tr("Show"), UI_FILLED);
        return;
    }
    ui_fill((struct ui_rect){UI_MARGIN, 960, width, UI_HAIRLINE}, BLACK);
    ui_text_wrap((struct ui_rect){UI_MARGIN, 960 + UI_GAP, width, 7 * UI_TEXT_TITLE * 4 / 3}, w->meaning, UI_TEXT_TITLE, 0, 7, BLACK);
    ui_button(button_rect(0), left, UI_PLAIN);
    ui_button(button_rect(1), right, UI_FILLED);
}

// Montre la carte de w jusqu'à un choix. hidden 1 : sa traduction seulement après « Show ».
static int card(const struct word *w, const char *title, int hidden, const char *left, const char *right) {
    int revealed = !hidden;
    draw_card(w, title, revealed, left, right);
    ui_show(full());
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return CARD_BACK;
        if (revealed && ui_inside(button_rect(0), e.x, e.y)) return CARD_LEFT;
        if (revealed && ui_inside(button_rect(1), e.x, e.y)) return CARD_RIGHT;
        if (revealed || e.y < UI_BAR_HEIGHT) continue;
        revealed = 1;
        draw_card(w, title, revealed, left, right);
        ui_show(full());
    }
}

static void set_known(struct word *w, int known) {
    if (w->known == known) return;
    w->known = known;
    words_save(words, word_count);
}

static void review(void) {
    int count = select_words(0);
    for (int i = count - 1; i > 0; i--) { // mélangés
        int j = rand() % (i + 1), k = shown[i];
        shown[i] = shown[j], shown[j] = k;
    }
    for (int i = 0; i < count; i++) {
        char title[32];
        snprintf(title, sizeof title, tr("%d of %d"), i + 1, count);
        int choice = card(&words[shown[i]], title, 1, tr("Again"), tr("I know it"));
        if (choice == CARD_BACK) return;
        if (choice == CARD_RIGHT) set_known(&words[shown[i]], 1);
    }
}

// ---------------------------------------------------------------------------
// La liste
// ---------------------------------------------------------------------------

static int pages(void) {
    return shown_count ? (shown_count + ROWS - 1) / ROWS : 1;
}

static void draw_list(void) {
    char names[TABS][32];
    snprintf(names[KNOWN], sizeof names[KNOWN], tr("Known (%d)"), select_words(1));
    snprintf(names[LEARNING], sizeof names[LEARNING], tr("To learn (%d)"), select_words(0));
    int learning = shown_count;
    select_words(tab == KNOWN);
    if (page >= pages()) page = pages() - 1;
    ui_clear();
    ui_title_bar(tr("Words"), learning ? tr("Review") : NULL);
    for (int i = 0; i < TABS; i++) ui_option(half(TAB_RECT, i), names[i], i == tab);
    if (!shown_count) {
        struct ui_rect r = {UI_MARGIN, LIST_TOP + 200, screen.width - 2 * UI_MARGIN, UI_TEXT_TITLE};
        ui_text_center(r, tab == KNOWN ? tr("No known word yet") : tr("No word to learn"), UI_TEXT_TITLE, 1, BLACK);
        r.y += 100, r.h = UI_TEXT;
        ui_text_center(r, tr("Hold a word in an English book to look it up"), UI_TEXT, 0, BLACK);
        return;
    }
    for (int row = 0; row < ROWS && page * ROWS + row < shown_count; row++) {
        const struct word *w = &words[shown[page * ROWS + row]];
        ui_row(row_rect(row), w->word, w->meaning);
    }
    ui_pager(page, pages(), 0);
}

static void show_list(void) {
    draw_list();
    ui_show(full());
}

int main(void) {
    if (ui_open() < 0) return 1;
    srand(time(NULL));
    words = words_load(&word_count);
    shown = calloc(word_count + 1, sizeof *shown);
    if (!words || !shown) return 1;
    draw_list();
    ui_show_open();
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1), turn = ui_pager_turn(&e);
        if (turn && page + turn >= 0 && page + turn < pages()) {
            page += turn;
            show_list();
        }
        if (turn || type != UI_TAP) continue;
        int hit = ui_title_bar_hit(e.x, e.y), learning = select_words(0);
        select_words(tab == KNOWN);
        if (hit == UI_BACK) return 0;
        if (hit == UI_ACTION && learning) {
            review();
            show_list();
        }
        for (int i = 0; !hit && i < TABS; i++) {
            if (i == tab || !ui_inside(half(TAB_RECT, i), e.x, e.y)) continue;
            tab = i, page = 0;
            show_list();
            break;
        }
        for (int row = 0; !hit && row < ROWS && page * ROWS + row < shown_count; row++) {
            if (!ui_inside(row_rect(row), e.x, e.y)) continue;
            struct word *w = &words[shown[page * ROWS + row]];
            int choice = card(w, tr("Words"), 0, tr("To learn"), tr("I know it"));
            if (choice != CARD_BACK) set_known(w, choice == CARD_RIGHT);
            show_list();
            break;
        }
    }
}
