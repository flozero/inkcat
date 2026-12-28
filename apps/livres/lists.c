#include "lists.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu.h"
#include "lang.h"
#include "timing.h"
#include "ui.h"

#define TOP (UI_BAR_HEIGHT + UI_GAP)

static struct ui_rect full(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

// Les lignes d'une page de liste, de hauteur height, entre la barre de titre et le pager.
static int per_page(int height) {
    return (screen.height - UI_PAGER_HEIGHT - TOP) / height;
}

static struct ui_rect row_rect(int k, int height) {
    return (struct ui_rect){0, TOP + k * height, screen.width, height};
}

// ---------------------------------------------------------------------------
// La table des matières
// ---------------------------------------------------------------------------

#define CONTENTS_ROW UI_ROW_SMALL
#define INDENT UI_PAD

struct entry {
    char title[200];
    int depth;
    fz_location loc;
};

static struct entry *entries;
static int entry_count, entry_capacity;

static void flatten(fz_outline *o, int depth) {
    fz_var(o);
    for (; o; o = o->next) {
        if (entry_count == entry_capacity) {
            int capacity = entry_capacity ? 2 * entry_capacity : 64;
            struct entry *grown = realloc(entries, capacity * sizeof *grown);
            if (!grown) return;
            entries = grown, entry_capacity = capacity;
        }
        struct entry *e = &entries[entry_count++];
        snprintf(e->title, sizeof e->title, "%s", o->title ? o->title : "");
        e->depth = depth;
        e->loc = o->page;
        if (e->loc.chapter < 0 && o->uri) {
            fz_try(ctx) e->loc = fz_resolve_link(ctx, doc_get(), o->uri, NULL, NULL);
            fz_catch(ctx) e->loc = fz_make_location(-1, -1);
        }
        if (o->down && depth < 3) flatten(o->down, depth + 1);
    }
}

static int before_or_at(fz_location a, fz_location b) {
    return a.chapter < b.chapter || (a.chapter == b.chapter && a.page <= b.page);
}

static void draw_contents(int page, int here) {
    int rows = per_page(CONTENTS_ROW), pages = (entry_count + rows - 1) / rows;
    ui_clear();
    ui_title_bar(tr("Contents"), NULL);
    for (int k = 0; k < rows && page * rows + k < entry_count; k++) {
        int i = page * rows + k;
        struct ui_rect r = row_rect(k, CONTENTS_ROW);
        int x = UI_MARGIN + entries[i].depth * INDENT;
        if (i == here) ui_fill((struct ui_rect){UI_MARGIN - 32, r.y + 28, 10, r.h - 56}, BLACK); // ici
        ui_text_fit(x, r.y + (r.h - UI_TEXT) / 2, screen.width - UI_MARGIN - x, entries[i].title, UI_TEXT, i == here,
                    BLACK);
        ui_fill((struct ui_rect){UI_MARGIN, r.y + r.h - UI_HAIRLINE, screen.width - 2 * UI_MARGIN, UI_HAIRLINE}, BLACK);
        ui_pressable_row((struct ui_rect){UI_MARGIN, r.y, screen.width - 2 * UI_MARGIN, r.h});
    }
    ui_pager(page, pages, 0);
}

int contents_screen(fz_location current, fz_location *chosen) {
    entry_count = 0;
    fz_outline *outline = NULL;
    fz_var(outline);
    fz_try(ctx) {
        outline = fz_load_outline(ctx, doc_get());
        flatten(outline, 0);
    }
    fz_always(ctx) fz_drop_outline(ctx, outline);
    fz_catch(ctx) entry_count = 0;
    if (entry_count == 0) {
        ui_say(tr("This book has no table of contents"), 1600);
        return 0;
    }
    int here = 0; // la dernière entrée avant la page lue
    for (int i = 0; i < entry_count; i++) {
        if (entries[i].loc.chapter >= 0 && before_or_at(entries[i].loc, current)) here = i;
    }
    int rows = per_page(CONTENTS_ROW), pages = (entry_count + rows - 1) / rows, page = here / rows;
    draw_contents(page, here);
    ui_show(full());
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        int turn = ui_pager_turn(&e);
        if (turn && page + turn >= 0 && page + turn < pages) {
            page += turn;
            draw_contents(page, here);
            ui_show(full());
            continue;
        }
        if (type != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0;
        for (int k = 0; k < rows && page * rows + k < entry_count; k++) {
            struct entry *entry = &entries[page * rows + k];
            if (!ui_inside(row_rect(k, CONTENTS_ROW), e.x, e.y)) continue;
            if (entry->loc.chapter < 0) {
                ui_say(tr("This entry has no page"), 1600);
                break;
            }
            *chosen = entry->loc;
            return 1;
        }
    }
}

// ---------------------------------------------------------------------------
// La recherche
// ---------------------------------------------------------------------------

#define RESULTS 200
#define RESULT_ROW 150
#define BEFORE 40 // l'extrait : les caractères avant et après le passage
#define AFTER 160 // (coupé à deux lignes à l'écran)

struct result {
    struct found found;
    char text[400]; // l'extrait
};
static struct result *results;
static int result_count;
static char query[100];

// La lettre sans majuscule ni accent (le français et ses voisins : é, ç, ñ, ü).
static int plain(int c) {
    static const char base[] = "aaaaaaaceeeeiiiidnooooo/ouuuuypy"; // de à (0xE0) à ÿ (0xFF)
    c = fz_tolower(c);
    if (c == 0x2019) return '\'';
    return c >= 0xE0 && c <= 0xFF ? base[c - 0xE0] : c;
}

static int is_space(int c) {
    return c <= ' ' || c == 0xA0;
}

// Le texte de la page, d'un trait : sans majuscules ni accents, une seule espace entre deux mots, les mots coupés en
// fin de ligne recollés. where[k] : le caractère de t d'où vient text[k]. Rend sa longueur.
static int flatten_text(const struct doc_text *t, int *text, int *where) {
    int n = 0;
    for (int i = 0; i < t->count; i++) {
        int c = t->chars[i].c, ends_line = i + 1 < t->count && t->chars[i + 1].line != t->chars[i].line;
        if (c == 0xAD || ((c == '-' || c == 0x2010) && ends_line)) continue;
        if (!is_space(c)) text[n] = plain(c), where[n++] = i;
        if ((is_space(c) || ends_line) && n > 0 && text[n - 1] != ' ') text[n] = ' ', where[n++] = i;
    }
    return n;
}

// L'extrait de la page autour de [from, to], des mots entiers.
static void excerpt(const struct doc_text *t, int from, int to, char *out, size_t size) {
    int start = from - BEFORE > 0 ? from - BEFORE : 0, end = to + AFTER < t->count ? to + AFTER : t->count - 1;
    while (start > 0 && start < from && !is_space(t->chars[start - 1].c)) start++;
    while (end + 1 < t->count && end > to && !is_space(t->chars[end + 1].c)) end--;
    size_t n = start > 0 ? snprintf(out, size, "… ") : 0;
    for (int i = start; i <= end && n + 6 < size; i++) {
        int c = t->chars[i].c, ends_line = i < end && t->chars[i + 1].line != t->chars[i].line;
        if (ends_line && (c == '-' || c == 0xAD || c == 0x2010)) continue;
        n += fz_runetochar(out + n, is_space(c) ? ' ' : c);
        if (ends_line && !is_space(c)) out[n++] = ' ';
    }
    out[n] = 0;
}

static void add_result(const struct doc_text *t, int from, int to) {
    struct result *r = &results[result_count];
    int a = from, b = to;
    while (a < to && t->chars[a].offset < 0) a++; // une espace n'a pas d'ancre
    while (b > a && t->chars[b].offset < 0) b--;
    if (t->chars[a].offset < 0) return;
    r->found = (struct found){doc_unit(t->loc), t->chars[a].offset, t->chars[b].offset + 1, t->loc};
    excerpt(t, from, to, r->text, sizeof r->text);
    result_count++;
}

static void search_page(fz_location l, const int *needle, int length) {
    const struct doc_text *t = doc_text(l);
    int *text = malloc((2 * t->count + 1) * sizeof *text), *where = malloc((2 * t->count + 1) * sizeof *where);
    int n = text && where ? flatten_text(t, text, where) : 0;
    for (int i = 0; i + length <= n && result_count < RESULTS; i++) {
        int k = 0;
        while (k < length && text[i + k] == needle[k]) k++;
        if (k < length) continue;
        add_result(t, where[i], where[i + length - 1]);
        i += length - 1;
    }
    free(text);
    free(where);
}

// Cherche query dans tout le livre. Un toucher ou un bouton l'arrête : on garde ce qui est trouvé.
static void search_book(void) {
    int needle[sizeof query], length = 0;
    for (const char *p = query; *p;) {
        int c;
        p += fz_chartorune(&c, p);
        needle[length++] = plain(c);
    }
    while (length > 0 && needle[length - 1] == ' ') length--;
    result_count = 0;
    if (length == 0) return;
    ui_message(tr("Searching…"));
    cpu_boost(1);
    long start = now_ms();
    fz_location l = fz_make_location(0, 0);
    do search_page(l, needle, length);
    while (result_count < RESULTS && !ui_pressed() && doc_next(&l));
    printf("recherche : %d passage(s), %ld ms\n", result_count, now_ms() - start);
    fflush(stdout);
    cpu_boost(0);
    ui_message_hide();
}

static int result_pages(void) {
    int rows = per_page(RESULT_ROW);
    return result_count ? (result_count + rows - 1) / rows : 1;
}

static void draw_results(int page) {
    int rows = per_page(RESULT_ROW);
    char title[160];
    snprintf(title, sizeof title, "« %s » · %d%s", query, result_count, result_count == RESULTS ? "+" : "");
    ui_clear();
    ui_title_bar(title, tr("Search"));
    if (!result_count) {
        ui_text_center((struct ui_rect){UI_MARGIN, TOP + 200, screen.width - 2 * UI_MARGIN, UI_TEXT_TITLE}, tr("Nothing found"), UI_TEXT_TITLE, 1, BLACK);
        return;
    }
    for (int k = 0; k < rows && page * rows + k < result_count; k++) {
        const struct result *found = &results[page * rows + k];
        struct ui_rect r = row_rect(k, RESULT_ROW);
        char number[16];
        snprintf(number, sizeof number, "%d", doc_number(found->found.loc) + 1);
        int width = ui_text_width(number, UI_TEXT_SMALL, 1);
        ui_text_wrap((struct ui_rect){UI_MARGIN, r.y + 26, screen.width - 2 * UI_MARGIN - 100 - UI_GAP, 2 * (UI_TEXT_SMALL + UI_TEXT_SMALL / 3)},
                     found->text, UI_TEXT_SMALL, 0, 2, BLACK);
        ui_text(screen.width - UI_MARGIN - width, r.y + 26, number, UI_TEXT_SMALL, 1, BLACK); // la page
        ui_fill((struct ui_rect){UI_MARGIN, r.y + r.h - UI_HAIRLINE, screen.width - 2 * UI_MARGIN, UI_HAIRLINE}, BLACK);
        ui_pressable_row((struct ui_rect){UI_MARGIN, r.y, screen.width - 2 * UI_MARGIN, r.h});
    }
    ui_pager(page, result_pages(), 0);
}

int search_screen(struct found *chosen) {
    if (!results) results = malloc(RESULTS * sizeof *results);
    if (!results || !ui_keyboard(tr("Search in this book"), query, sizeof query) || !query[0]) return 0;
    int page = 0, rows = per_page(RESULT_ROW);
    search_book();
    draw_results(page);
    ui_show(full());
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1), turn = ui_pager_turn(&e);
        if (turn && page + turn >= 0 && page + turn < result_pages()) {
            page += turn;
            draw_results(page);
            ui_show(full());
        }
        if (turn || type != UI_TAP) continue;
        int hit = ui_title_bar_hit(e.x, e.y);
        if (hit == UI_BACK) return 0;
        if (hit == UI_ACTION && ui_keyboard(tr("Search in this book"), query, sizeof query)) {
            page = 0;
            search_book();
            draw_results(page);
            ui_show(full());
        }
        for (int k = 0; !hit && k < rows && page * rows + k < result_count; k++) {
            if (!ui_inside(row_rect(k, RESULT_ROW), e.x, e.y)) continue;
            *chosen = results[page * rows + k].found;
            return 1;
        }
    }
}

// ---------------------------------------------------------------------------
// Les notes et les passages surlignés
// ---------------------------------------------------------------------------

#define NOTES_ROW 210
#define DELETE_WIDTH 200

static struct ui_rect delete_rect(int k) {
    struct ui_rect r = row_rect(k, NOTES_ROW);
    return (struct ui_rect){screen.width - UI_MARGIN - DELETE_WIDTH, r.y + (r.h - UI_BUTTON_HEIGHT) / 2, DELETE_WIDTH, UI_BUTTON_HEIGHT};
}

static void draw_notes(int page) {
    int rows = per_page(NOTES_ROW), pages = (mark_count + rows - 1) / rows;
    ui_clear();
    ui_title_bar(tr("Annotations"), NULL);
    if (mark_count == 0) {
        struct ui_rect r = {UI_MARGIN, TOP + 200, screen.width - 2 * UI_MARGIN, UI_TEXT_TITLE};
        ui_text_center(r, tr("No annotations yet"), UI_TEXT_TITLE, 1, BLACK);
        r.y += 100, r.h = UI_TEXT;
        ui_text_center(r, tr("Hold the lower pen button and write"), UI_TEXT, 0, BLACK);
        return;
    }
    for (int k = 0; k < rows && page * rows + k < mark_count; k++) {
        const struct mark *m = &marks[page * rows + k];
        struct ui_rect r = row_rect(k, NOTES_ROW);
        int width = delete_rect(k).x - UI_GAP - UI_MARGIN;
        char quoted[420];
        snprintf(quoted, sizeof quoted, "« %s »", m->text);
        ui_text_wrap((struct ui_rect){UI_MARGIN, r.y + 24, width, 2 * (UI_TEXT_SMALL + UI_TEXT_SMALL / 3)}, quoted,
                     UI_TEXT_SMALL, 1, 2, BLACK);
        ui_text_fit(UI_MARGIN, r.y + 24 + 2 * (UI_TEXT_SMALL + UI_TEXT_SMALL / 3) + 12, width,
                    m->note[0] ? m->note : m->kind == MARK_DRAWING ? tr("Drawing") : tr("Highlight"), UI_TEXT_SMALL, 0, BLACK);
        ui_button(delete_rect(k), tr("Delete"), UI_PLAIN);
        ui_fill((struct ui_rect){UI_MARGIN, r.y + r.h - UI_HAIRLINE, screen.width - 2 * UI_MARGIN, UI_HAIRLINE}, BLACK);
        ui_pressable_row((struct ui_rect){UI_MARGIN, r.y, screen.width - 2 * UI_MARGIN, r.h});
    }
    ui_pager(page, pages, 0);
}

int notes_screen(const struct book *b) {
    int page = 0;
    draw_notes(page);
    ui_show(full());
    for (;;) {
        int rows = per_page(NOTES_ROW), pages = (mark_count + rows - 1) / rows;
        struct ui_event e;
        int type = ui_wait(&e, -1);
        int turn = ui_pager_turn(&e);
        if (turn && page + turn >= 0 && page + turn < pages) {
            page += turn;
            draw_notes(page);
            ui_show(full());
            continue;
        }
        if (type != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return -1;
        for (int k = 0; k < rows && page * rows + k < mark_count; k++) {
            int i = page * rows + k;
            if (ui_inside(delete_rect(k), e.x, e.y)) {
                if (ui_confirm(tr("Delete this annotation?"), tr("Delete"), tr("Keep"))) {
                    marks_delete(i);
                    marks_save(b);
                    pages = (mark_count + rows - 1) / rows;
                    if (page >= pages && page > 0) page--;
                    draw_notes(page);
                    ui_show(full());
                }
                break;
            }
            if (ui_inside(row_rect(k, NOTES_ROW), e.x, e.y)) return i;
        }
    }
}
