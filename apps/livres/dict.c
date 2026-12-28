#include "dict.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lang.h"
#include "paths.h"
#include "timing.h"
#include "words.h"

#define MAX_WORD 64
#define MAX_LINE 400  // une ligne du fichier (230 octets au plus)
#define MAX_ENTRIES 3 // les mots du dictionnaire pour une même forme (« left » : leave, left)
#define ENGLISH 5     // une page est en anglais si 5 % de ses mots sont « the », « and »… (en vrai ~15 à 20 %)

struct entry {
    char line[MAX_LINE]; // découpée : key, word et meaning sont dedans
    const char *key, *word, *meaning;
};

// ---------------------------------------------------------------------------
// Chercher dans le fichier
// ---------------------------------------------------------------------------

// La première ligne qui commence en offset ou après. 0 à la fin du fichier.
static int read_entry(FILE *f, long offset, struct entry *e) {
    fseek(f, offset ? offset - 1 : 0, SEEK_SET);
    if (offset && !fgets(e->line, sizeof e->line, f)) return 0; // la fin de la ligne d'avant
    if (!fgets(e->line, sizeof e->line, f)) return 0;
    char *rest = e->line;
    e->key = strsep(&rest, "\t");
    e->word = strsep(&rest, "\t");
    e->meaning = strsep(&rest, "\n");
    return e->word && e->meaning;
}

// Les lignes de word (en minuscules). Rend leur nombre.
static int find(FILE *f, const char *word, struct entry *found) {
    struct entry e;
    fseek(f, 0, SEEK_END);
    long low = 0, high = ftell(f);
    while (low < high) {
        long middle = (low + high) / 2;
        if (read_entry(f, middle, &e) && strcmp(e.key, word) < 0) low = middle + 1;
        else high = middle;
    }
    int count = 0;
    while (count < MAX_ENTRIES && read_entry(f, low, &found[count]) && !strcmp(found[count].key, word)) {
        low = ftell(f);
        count++;
    }
    return count;
}

// Le mot, ou sans sa fin s'il n'y est pas : Darcy's, blankly, dimness, feelings.
static int look_up(const char *word, struct entry *found) {
    static const char *const endings[] = {"ly", "ness", "s"};
    char path[PATH_MAX], stem[MAX_WORD];
    FILE *f = fopen(path_join(path, sizeof path, "dict", "en-fr.txt"), "r");
    if (!f) {
        perror(path);
        return 0;
    }
    int count = find(f, word, found);
    snprintf(stem, sizeof stem, "%.*s", (int)strcspn(word, "'"), word);
    if (!count && stem[0]) count = find(f, stem, found);
    size_t length = strlen(stem);
    for (size_t k = 0; !count && k < sizeof endings / sizeof endings[0]; k++) {
        size_t end = strlen(endings[k]);
        if (length < end + 3 || strcmp(stem + length - end, endings[k])) continue;
        stem[length - end] = 0;
        count = find(f, stem, found);
        stem[length - end] = endings[k][0];
    }
    fclose(f);
    return count;
}

// ---------------------------------------------------------------------------
// Le mot sous le doigt
// ---------------------------------------------------------------------------

static int is_apostrophe(int c) {
    return c == '\'' || c == 0x2019;
}

static int is_hyphen(int c) {
    return c == '-' || c == 0xAD || c == 0x2010 || c == 0x2011;
}

static int is_letter(int c) {
    return fz_tolower(c) != c || fz_toupper(c) != c;
}

// Le doigt sur la virgule après un mot, ou le guillemet avant : la lettre la plus proche (i s'il n'y en a pas).
static int near_letter(const struct doc_text *t, int i) {
    int k = i;
    while (k > 0 && t->chars[k].offset >= 0 && !is_letter(t->chars[k].c)) k--;
    if (is_letter(t->chars[k].c)) return k;
    return i + 1 < t->count && is_letter(t->chars[i + 1].c) ? i + 1 : i;
}

// Les caractères i et i + 1 sont-ils du même mot ? hyphens 1 : un trait d'union aussi. Un mot coupé en fin de ligne
// (« under- » « stand ») en est un seul.
static int joined(const struct doc_text *t, int i, int hyphens) {
    if (i < 0 || i + 1 >= t->count) return 0;
    int a = t->chars[i].c, b = t->chars[i + 1].c;
    if (t->chars[i].line != t->chars[i + 1].line) return hyphens && is_hyphen(a) && is_letter(b);
    return (is_letter(a) || is_apostrophe(a) || (hyphens && is_hyphen(a))) &&
           (is_letter(b) || is_apostrophe(b) || (hyphens && is_hyphen(b)));
}

// Le mot autour du caractère i, tel quel (sans la coupure de fin de ligne ni les guillemets autour).
static void word_at(const struct doc_text *t, int i, int hyphens, char *out) {
    int from = i, to = i;
    while (joined(t, from - 1, hyphens)) from--;
    while (joined(t, to, hyphens)) to++;
    while (from < to && !is_letter(t->chars[from].c)) from++;
    while (to > from && !is_letter(t->chars[to].c)) to--;
    size_t n = 0;
    for (int k = from; k <= to && n + 5 < MAX_WORD; k++) {
        int c = t->chars[k].c;
        if (is_hyphen(c) && k < to && t->chars[k + 1].line != t->chars[k].line) continue;
        n += fz_runetochar(out + n, is_apostrophe(c) ? '\'' : is_hyphen(c) ? '-' : c);
    }
    out[n] = 0;
}

static void lower(const char *word, char *out) {
    size_t n = 0;
    while (*word && n + 5 < MAX_WORD) {
        int c;
        word += fz_chartorune(&c, word);
        n += fz_runetochar(out + n, fz_tolower(c));
    }
    out[n] = 0;
}

// La page est-elle en anglais ? Ses petits mots le disent : le livre ne le sait pas toujours.
static int is_english(const struct doc_text *t) {
    static const char *const common[] = {"the", "and", "of", "to", "was", "that", "with"};
    int words = 0, english = 0;
    for (int i = 0; i < t->count; i++) {
        if (!is_letter(t->chars[i].c) || joined(t, i - 1, 1)) continue;
        char word[MAX_WORD];
        word_at(t, i, 1, word);
        words++;
        for (size_t k = 0; k < sizeof common / sizeof common[0]; k++) english += !strcmp(word, common[k]);
    }
    return words > 0 && english * 100 >= words * ENGLISH;
}

// ---------------------------------------------------------------------------
// La carte
// ---------------------------------------------------------------------------

#define LINE(size) ((size) + (size) / 3) // la hauteur d'une ligne (ui_text_wrap)
#define CARD_WIDTH (UI_MODAL_WIDTH - 2 * UI_PAD)
#define MENU_WIDTH 200

static struct ui_rect menu_button(struct ui_rect card) {
    return (struct ui_rect){card.x + card.w - UI_PAD - MENU_WIDTH, card.y + UI_PAD, MENU_WIDTH, UI_BUTTON_HEIGHT};
}

// Le mot, « Menu » à droite, puis ses traductions, chacune sous son mot de base (sauf si c'est le mot lui-même, en
// premier). draw 0 : ne dessine rien. Rend la hauteur de la carte.
static int layout_card(struct ui_rect card, const char *word, const struct entry *found, int count, int draw) {
    int x = card.x + UI_PAD, y = card.y + UI_PAD + UI_BUTTON_HEIGHT;
    if (draw) {
        int top = card.y + UI_PAD + (UI_BUTTON_HEIGHT - UI_TEXT_TITLE) / 2;
        ui_text_fit(x, top, CARD_WIDTH - MENU_WIDTH - UI_GAP, word, UI_TEXT_TITLE, 1, BLACK);
        ui_button(menu_button(card), tr("Menu"), UI_PLAIN);
        if (!count) ui_text(x, y + UI_GAP / 2, tr("Not in the dictionary"), UI_TEXT, 0, BLACK);
    }
    if (!count) y += UI_GAP / 2 + LINE(UI_TEXT);
    for (int k = 0; k < count; k++) {
        const struct entry *e = &found[k];
        int lines = ui_text_width(e->meaning, UI_TEXT, 0) > CARD_WIDTH ? 2 : 1;
        y += UI_GAP / 2;
        if (k > 0 || strcmp(e->word, e->key)) {
            if (draw) ui_text(x, y, e->word, UI_TEXT_SMALL, 1, BLACK);
            y += LINE(UI_TEXT_SMALL);
        }
        if (draw) ui_text_wrap((struct ui_rect){x, y, CARD_WIDTH, lines * LINE(UI_TEXT)}, e->meaning, UI_TEXT, 0, lines, BLACK);
        y += lines * LINE(UI_TEXT);
    }
    return y + UI_PAD - card.y;
}

// Montre la carte, loin du mot (touché en y) : en bas, ou en haut. Rend 1 si « Menu » est touché.
static int show_card(int y, const char *word, const struct entry *found, int count) {
    struct ui_rect card = ui_modal_bottom_rect(layout_card((struct ui_rect){0}, word, found, count, 0));
    if (y > screen.height / 2) card.y = UI_MODAL_SIDE;
    struct ui_rect zone = {card.x, card.y - UI_SHADOW, card.w + UI_SHADOW, card.h + UI_SHADOW};
    uint32_t *under = ui_save(zone);
    ui_modal_bottom(card);
    layout_card(card, word, found, count, 1);
    ui_show(zone);
    int menu = 0;
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_BUTTON && e.down) break;
        if (type != UI_TAP) continue;
        menu = ui_inside(menu_button(card), e.x, e.y);
        break;
    }
    ui_restore(zone, under);
    free(under);
    ui_show(zone);
    return menu;
}

// ---------------------------------------------------------------------------
// Le carnet de mots
// ---------------------------------------------------------------------------

#define AROUND 110 // la phrase : au plus tant de caractères avant et après le mot

static int is_sentence_end(int c) {
    return c == '.' || c == '!' || c == '?' || c == 0x2026;
}

// La phrase autour du caractère i, dans la page.
static void sentence_at(const struct doc_text *t, int i, char *out, size_t size) {
    int from = i, to = i;
    while (from > 0 && i - from < AROUND && !is_sentence_end(t->chars[from - 1].c)) from--;
    while (to + 1 < t->count && to - i < AROUND && !is_sentence_end(t->chars[to].c)) to++;
    while (from < i && t->chars[from].c <= ' ') from++;
    size_t n = 0;
    for (int k = from; k <= to && n + 6 < size; k++) {
        int c = t->chars[k].c, ends_line = k < to && t->chars[k + 1].line != t->chars[k].line;
        if (is_hyphen(c) && ends_line) continue; // un mot coupé
        n += fz_runetochar(out + n, c < ' ' ? ' ' : c);
        if (ends_line && c > ' ') out[n++] = ' ';
    }
    out[n] = 0;
}

static void remember(const struct doc_text *t, int i, const char *word, const struct entry *found, int count, const char *book) {
    struct word w = {0};
    snprintf(w.word, sizeof w.word, "%s", count == 1 ? found[0].word : word);
    size_t n = 0;
    for (int k = 0; k < count && n < sizeof w.meaning; k++) { // « left » : leave et left
        if (count > 1) n += snprintf(w.meaning + n, sizeof w.meaning - n, "%s%s: ", k ? " · " : "", found[k].word);
        if (n < sizeof w.meaning) n += snprintf(w.meaning + n, sizeof w.meaning - n, "%s", found[k].meaning);
    }
    sentence_at(t, i, w.sentence, sizeof w.sentence);
    snprintf(w.book, sizeof w.book, "%s", book);
    words_add(&w);
}

int dict_press(const struct annot_view *v, int x, int y, const char *book) {
    int i = annot_char(v, x, y);
    if (i < 0) return 1;
    const struct doc_text *t = doc_text(v->loc);
    i = near_letter(t, i);
    if (!is_letter(t->chars[i].c) || !is_english(t)) return 1;
    long start = now_ms();
    char word[MAX_WORD], key[MAX_WORD];
    struct entry found[MAX_ENTRIES];
    int count = 0;
    for (int hyphens = 1; !count && hyphens >= 0; hyphens--) { // « well-known », sinon « known » seul
        word_at(t, i, hyphens, word);
        lower(word, key);
        count = look_up(key, found);
    }
    printf("dictionnaire : « %s », %d mot(s) en %ld ms\n", word, count, now_ms() - start);
    fflush(stdout);
    int menu = show_card(y, word, found, count);
    if (count && !menu) remember(t, i, key, found, count, book); // « Menu » : on ne cherchait pas ce mot
    return menu;
}
