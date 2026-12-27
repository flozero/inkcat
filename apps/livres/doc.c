#include "doc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

fz_context *ctx;

static fz_document *doc;
static int reflowable;

// Les débuts de page de chaque chapitre (livres qui coulent) : starts[c][p], l'ancre du début de
// la page p ; known[c] : combien sont déjà connus (au moins starts[c][0] = 0). Calculés au fur et
// à mesure (il faut le texte de chaque page d'avant), oubliés à chaque mise en page.
static int **starts, *known, chapter_count;

// Les derniers textes de page lus.
#define TEXTS 8
static struct cached {
    struct doc_text text;
    int based; // 1 : les ancres sont complètes (le début de la page ajouté)
    long used;
} texts[TEXTS];
static long clock_tick;

static void quiet(void *user, const char *message) {
    (void)user, (void)message; // les avertissements de MuPDF (« unknown epub version ») : rien
}

int doc_init(void) {
    ctx = fz_new_context(NULL, NULL, 128 << 20);
    if (!ctx) return -1;
    fz_set_warning_callback(ctx, quiet, NULL);
    fz_register_document_handlers(ctx);
    return 0;
}

static void forget(void) {
    for (int k = 0; k < TEXTS; k++) {
        free(texts[k].text.chars);
        memset(&texts[k], 0, sizeof texts[k]);
        texts[k].text.loc = fz_make_location(-1, -1);
    }
    for (int c = 0; c < chapter_count; c++) free(starts[c]);
    free(starts);
    free(known);
    starts = NULL, known = NULL, chapter_count = 0;
}

static void prepare_tables(void) {
    forget();
    if (!reflowable) return;
    chapter_count = doc_chapters();
    starts = calloc(chapter_count, sizeof *starts);
    known = calloc(chapter_count, sizeof *known);
    if (!starts || !known) chapter_count = 0;
}

int doc_open(const char *path) {
    doc_close();
    fz_try(ctx) {
        doc = fz_open_document(ctx, path);
        if (fz_needs_password(ctx, doc)) fz_throw(ctx, FZ_ERROR_GENERIC, "password");
        reflowable = fz_is_document_reflowable(ctx, doc);
        if (fz_count_pages(ctx, doc) <= 0) fz_throw(ctx, FZ_ERROR_GENERIC, "no page");
    }
    fz_catch(ctx) {
        fprintf(stderr, "livres : %s ne s'ouvre pas : %s\n", path, fz_caught_message(ctx));
        fz_drop_document(ctx, doc);
        doc = NULL;
        return -1;
    }
    prepare_tables();
    return 0;
}

void doc_close(void) {
    forget();
    if (doc) fz_drop_document(ctx, doc);
    doc = NULL;
}

fz_document *doc_get(void) {
    return doc;
}

int doc_reflowable(void) {
    return reflowable;
}

void doc_layout(float w, float h, float em, const char *css) {
    if (!reflowable) return;
    fz_try(ctx) {
        fz_style_document(ctx, doc, 1, css);
        fz_layout_document(ctx, doc, w, h, em);
    }
    fz_catch(ctx) {
        fprintf(stderr, "livres : mise en page : %s\n", fz_caught_message(ctx));
    }
    prepare_tables();
}

int doc_chapters(void) {
    int n = 1;
    fz_var(n);
    fz_try(ctx) n = reflowable ? fz_count_chapters(ctx, doc) : 1;
    fz_catch(ctx) n = 1;
    return n > 0 ? n : 1;
}

int doc_pages(int chapter) {
    int n = 0;
    fz_var(n);
    fz_try(ctx) n = reflowable ? fz_count_chapter_pages(ctx, doc, chapter) : fz_count_pages(ctx, doc);
    fz_catch(ctx) n = 0;
    return n;
}

int doc_number(fz_location l) {
    int n = 0;
    fz_var(n);
    fz_try(ctx) n = fz_page_number_from_location(ctx, doc, l);
    fz_catch(ctx) n = 0;
    return n;
}

int doc_next(fz_location *l) {
    if (l->page + 1 < doc_pages(l->chapter)) {
        l->page++;
        return 1;
    }
    for (int c = l->chapter + 1; c < doc_chapters(); c++) { // un chapitre vide est sauté
        if (doc_pages(c) > 0) {
            *l = fz_make_location(c, 0);
            return 1;
        }
    }
    return 0;
}

int doc_previous(fz_location *l) {
    if (l->page > 0) {
        l->page--;
        return 1;
    }
    for (int c = l->chapter - 1; c >= 0; c--) {
        if (doc_pages(c) > 0) {
            *l = fz_make_location(c, doc_pages(c) - 1);
            return 1;
        }
    }
    return 0;
}

static fz_page *load(fz_location l) {
    return reflowable ? fz_load_chapter_page(ctx, doc, l.chapter, l.page) : fz_load_page(ctx, doc, l.page);
}

fz_rect doc_bounds(fz_location l) {
    fz_rect r = fz_empty_rect;
    fz_page *page = NULL;
    fz_var(page);
    fz_var(r);
    fz_try(ctx) {
        page = load(l);
        r = fz_bound_page(ctx, page);
    }
    fz_always(ctx) fz_drop_page(ctx, page);
    fz_catch(ctx) r = fz_empty_rect;
    return r;
}

fz_pixmap *doc_render(fz_location l, float scale) {
    fz_pixmap *pix = NULL;
    fz_page *page = NULL;
    fz_var(page);
    fz_var(pix);
    fz_try(ctx) {
        page = load(l);
        pix = fz_new_pixmap_from_page(ctx, page, fz_scale(scale, scale), fz_device_gray(ctx), 0);
    }
    fz_always(ctx) fz_drop_page(ctx, page);
    fz_catch(ctx) {
        fprintf(stderr, "livres : rendu : %s\n", fz_caught_message(ctx));
        pix = NULL;
    }
    return pix;
}

// ---------------------------------------------------------------------------
// Le texte des pages
// ---------------------------------------------------------------------------

// Ce caractère compte-t-il dans les ancres ? Pas les espaces ni les traits d'union.
int doc_counted(int c) {
    return c > 32 && c != '-' && c != 0xA0 && c != 0xAD && c != 0x2010 && c != 0x2011;
}

struct builder {
    struct doc_char *chars;
    int count, capacity, line, offset;
};

static void add_char(struct builder *b, fz_stext_char *ch) {
    if (b->count == b->capacity) {
        int capacity = b->capacity ? 2 * b->capacity : 1024;
        struct doc_char *grown = realloc(b->chars, capacity * sizeof *grown);
        if (!grown) return;
        b->chars = grown, b->capacity = capacity;
    }
    struct doc_char *d = &b->chars[b->count++];
    d->c = ch->c;
    d->box = fz_rect_from_quad(ch->quad);
    d->line = b->line;
    d->offset = doc_counted(ch->c) ? b->offset++ : -1;
    d->mono = ch->font && fz_font_is_monospaced(ctx, ch->font);
}

static void add_blocks(struct builder *b, fz_stext_block *block) {
    for (; block; block = block->next) {
        if (block->type == FZ_STEXT_BLOCK_STRUCT && block->u.s.down) {
            add_blocks(b, block->u.s.down->first_block);
        } else if (block->type == FZ_STEXT_BLOCK_TEXT) {
            for (fz_stext_line *line = block->u.t.first_line; line; line = line->next) {
                for (fz_stext_char *ch = line->first_char; ch; ch = ch->next) add_char(b, ch);
                b->line++;
            }
        }
    }
}

// Le texte de la page, les ancres comptées depuis le début de la page (based 0).
static struct cached *load_text(fz_location l) {
    struct cached *slot = &texts[0];
    for (int k = 0; k < TEXTS; k++) {
        if (texts[k].text.loc.chapter == l.chapter && texts[k].text.loc.page == l.page) {
            texts[k].used = ++clock_tick;
            return &texts[k];
        }
        if (texts[k].used < slot->used) slot = &texts[k];
    }
    free(slot->text.chars);
    memset(slot, 0, sizeof *slot);
    struct builder b = {0};
    fz_page *page = NULL;
    fz_stext_page *text = NULL;
    fz_var(page);
    fz_var(text);
    fz_var(slot);
    fz_try(ctx) {
        page = load(l);
        text = fz_new_stext_page_from_page(ctx, page, NULL);
        add_blocks(&b, text->first_block);
    }
    fz_always(ctx) {
        fz_drop_stext_page(ctx, text);
        fz_drop_page(ctx, page);
    }
    fz_catch(ctx) b.count = 0;
    slot->text = (struct doc_text){l, b.chars, b.count, 0, b.offset};
    slot->used = ++clock_tick;
    return slot;
}

// L'ancre du début de la page p du chapitre c (livres qui coulent) : les pages d'avant comptées.
static int start_of(int c, int p) {
    if (c < 0 || c >= chapter_count) return 0;
    if (!starts[c]) {
        int pages = doc_pages(c);
        starts[c] = calloc(pages + 1, sizeof **starts);
        if (!starts[c]) return 0;
        known[c] = 1;
    }
    while (known[c] <= p) {
        int q = known[c] - 1;
        struct cached *t = load_text(fz_make_location(c, q));
        starts[c][q + 1] = starts[c][q] + (t->text.end - t->text.first);
        known[c]++;
    }
    return starts[c][p];
}

const struct doc_text *doc_text(fz_location l) {
    struct cached *t = load_text(l);
    if (!t->based) {
        int base = reflowable ? start_of(l.chapter, l.page) : 0;
        for (int i = 0; i < t->text.count; i++) {
            if (t->text.chars[i].offset >= 0) t->text.chars[i].offset += base;
        }
        t->text.first += base, t->text.end += base;
        t->based = 1;
    }
    return &t->text;
}

int doc_unit(fz_location l) {
    return reflowable ? l.chapter : l.page;
}

struct anchor doc_anchor(fz_location l) {
    if (!reflowable) return (struct anchor){l.page, 0};
    return (struct anchor){l.chapter, start_of(l.chapter, l.page)};
}

fz_location doc_locate(struct anchor a) {
    if (!reflowable) {
        int pages = doc_pages(0);
        int p = a.unit < 0 ? 0 : a.unit >= pages ? pages - 1 : a.unit;
        return fz_make_location(0, p);
    }
    int c = a.unit < 0 ? 0 : a.unit >= doc_chapters() ? doc_chapters() - 1 : a.unit;
    int pages = doc_pages(c), p = 0;
    if (a.offset <= 0 || pages <= 0) return fz_make_location(c, 0);
    while (p + 1 < pages && start_of(c, p + 1) <= a.offset) p++;
    return fz_make_location(c, p);
}

void doc_meta(char *title, size_t title_size, char *author, size_t author_size) {
    title[0] = author[0] = 0;
    fz_try(ctx) {
        if (fz_lookup_metadata(ctx, doc, FZ_META_INFO_TITLE, title, title_size) < 0) title[0] = 0;
        if (fz_lookup_metadata(ctx, doc, FZ_META_INFO_AUTHOR, author, author_size) < 0) author[0] = 0;
    }
    fz_catch(ctx) title[0] = author[0] = 0;
}
