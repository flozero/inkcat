#include "shelf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "display.h"
#include "doc.h"
#include "lang.h"
#include "media.h"
#include "media_bar.h"
#include "media_screen.h"
#include "reader.h"
#include "store.h"
#include "timing.h"
#include "ui.h"

#define COLUMNS 4
#define ROWS 3
#define PER_PAGE (COLUMNS * ROWS)
#define TITLE_GAP 12
#define ROW_GAP UI_GAP
#define CONTINUE_TOP (UI_BAR_HEIGHT + UI_GAP)
#define CONTINUE_H UI_CONTINUE_HEIGHT
#define COVER_W 540 // la taille des couvertures en cache (2:3), celle de la page d'un livre ; la changer : COVERS (store.c)
#define COVER_H 810

enum { SORT_RECENT, SORT_TITLE, SORT_AUTHOR };

static int *order; // les livres dans l'ordre choisi (indices de books)
static int page, grid_top, shown;
static struct book *last;

static struct ui_rect full(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

static int pages(void) {
    return book_count > 0 ? (book_count + PER_PAGE - 1) / PER_PAGE : 1;
}

static struct ui_rect continue_rect(void) {
    return (struct ui_rect){UI_MARGIN, CONTINUE_TOP, screen.width - 2 * UI_MARGIN, CONTINUE_H};
}

static struct ui_rect tile_rect(int i) {
    int width = (screen.width - 2 * UI_MARGIN - (COLUMNS - 1) * UI_GAP) / COLUMNS;
    int height = (screen.height - UI_PAGER_HEIGHT - grid_top) / ROWS;
    return (struct ui_rect){UI_MARGIN + (i % COLUMNS) * (width + UI_GAP), grid_top + (i / COLUMNS) * height, width,
                            height - ROW_GAP};
}

// La couverture : en hauteur (2:3), la plus grande possible dans la tuile ; les colonnes
// réparties sur la largeur, la première au bord gauche, la dernière au bord droit.
static struct ui_rect cover_rect(int i) {
    struct ui_rect t = tile_rect(i);
    int height = t.h - TITLE_GAP - UI_TEXT_SMALL, width = height * 2 / 3;
    if (width > t.w) width = t.w, height = width * 3 / 2;
    int x = UI_MARGIN + (i % COLUMNS) * (screen.width - 2 * UI_MARGIN - width) / (COLUMNS - 1);
    return (struct ui_rect){x, t.y, width, height};
}

// ---------------------------------------------------------------------------
// Les couvertures : la première page rendue en petit, gardée en gris (.pgm)
// ---------------------------------------------------------------------------

static uint8_t *load_pgm(const char *path, int *w, int *h) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *gray = NULL;
    if (fscanf(f, "P5 %d %d 255", w, h) == 2 && fgetc(f) != EOF && *w > 0 && *h > 0 && *w < 4000 && *h < 4000) {
        gray = malloc((size_t)*w * *h);
        if (gray && fread(gray, 1, (size_t)*w * *h, f) != (size_t)*w * *h) {
            free(gray);
            gray = NULL;
        }
    }
    fclose(f);
    return gray;
}

// Lit le titre, l'auteur et la couverture dans le fichier. 0 si ok.
static int prepare(struct book *b) {
    if (doc_open(b->path) < 0) {
        b->known = b->failed = 1;
        return -1;
    }
    char title[256], author[256];
    doc_meta(title, sizeof title, author, sizeof author);
    if (title[0]) snprintf(b->title, sizeof b->title, "%s", title);
    if (author[0]) snprintf(b->author, sizeof b->author, "%s", author);
    // La première page, mise en page à la taille d'une couverture.
    if (doc_reflowable()) doc_layout(COVER_W / 2.0f, COVER_H / 2.0f, 9, "@page { margin: 0 !important } body { margin: 0 !important }");
    fz_location first = fz_make_location(0, 0);
    fz_rect bounds = doc_bounds(first);
    float w = bounds.x1 - bounds.x0, h = bounds.y1 - bounds.y0;
    fz_pixmap *pix = w > 0 && h > 0 ? doc_render(first, COVER_W / w > COVER_H / h ? COVER_W / w : COVER_H / h) : NULL;
    if (pix) {
        char path[600];
        FILE *f = fopen(store_cover_path(b, path, sizeof path), "wb");
        // Sans les bords blancs autour de l'image de couverture.
        int pw = fz_pixmap_width(ctx, pix), ph = fz_pixmap_height(ctx, pix), stride = fz_pixmap_stride(ctx, pix);
        const unsigned char *samples = fz_pixmap_samples(ctx, pix);
        int x0 = pw, y0 = ph, x1 = -1, y1 = -1;
        for (int y = 0; y < ph; y++) {
            for (int x = 0; x < pw; x++) {
                if (samples[(size_t)y * stride + x] > 245) continue;
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
        }
        // Presque toute la page blanche (une page de texte) : gardée entière.
        if (x1 - x0 < pw / 3 || y1 - y0 < ph / 3) x0 = 0, y0 = 0, x1 = pw - 1, y1 = ph - 1;
        if (f) {
            fprintf(f, "P5 %d %d 255\n", x1 - x0 + 1, y1 - y0 + 1);
            for (int y = y0; y <= y1; y++) fwrite(samples + (size_t)y * stride + x0, 1, x1 - x0 + 1, f);
            fclose(f);
        }
        fz_drop_pixmap(ctx, pix);
    }
    doc_close();
    b->known = 1;
    return 0;
}

// Le gris moyen du rectangle de gray (large de w) qui tombe sur un pixel de l'écran.
static uint32_t average(const uint8_t *gray, int w, int x0, int y0, int x1, int y1) {
    uint32_t sum = 0;
    for (int y = y0; y < y1; y++) {
        for (int x = x0; x < x1; x++) sum += gray[(size_t)y * w + x];
    }
    return sum / ((x1 - x0) * (y1 - y0));
}

// Le point de l'image (de 0 à max) sous le pixel at de l'écran, le décalage shift compris.
static int source_point(int at, int shift, float scale, int max) {
    int point = (int)((at + shift) / scale);
    return point < max ? point : max;
}

// La couverture en cache dans r (coupée au milieu pour remplir r), ou un cadre avec le titre.
static void draw_cover(struct ui_rect r, const struct book *b) {
    char path[600];
    int w, h;
    uint8_t *gray = b->known && !b->failed ? load_pgm(store_cover_path(b, path, sizeof path), &w, &h) : NULL;
    ui_fill(r, WHITE);
    if (gray) {
        // Remplir r : la même échelle sur les deux axes, la plus grande des deux.
        float scale = (float)r.w / w > (float)r.h / h ? (float)r.w / w : (float)r.h / h;
        int cx = (int)(w * scale - r.w) / 2, cy = (int)(h * scale - r.h) / 2;
        for (int y = 0; y < r.h; y++) {
            int y0 = source_point(y, cy, scale, h - 1), y1 = source_point(y + 1, cy, scale, h);
            for (int x = 0; x < r.w; x++) {
                int x0 = source_point(x, cx, scale, w - 1), x1 = source_point(x + 1, cx, scale, w);
                uint32_t v = average(gray, w, x0, y0, x1 > x0 ? x1 : x0 + 1, y1 > y0 ? y1 : y0 + 1);
                screen_set(r.x + x, r.y + y, 0xFF000000 | v << 16 | v << 8 | v);
            }
        }
        free(gray);
        display_prepare(r.x, r.y, r.w, r.h);
        ui_frame(r, 2, BLACK);
        return;
    }
    ui_frame(r, 2, BLACK);
    ui_text_wrap(ui_inset(r, 24), b->title, UI_TEXT_SMALL, 1, 0, BLACK);
    if (b->failed) ui_text(r.x + 24, r.y + r.h - 24 - UI_TEXT_SMALL, tr("Can't open"), UI_TEXT_SMALL, 0, BLACK);
}

static void draw_tile(int i) {
    struct book *b = &books[order[page * PER_PAGE + i]];
    struct ui_rect t = tile_rect(i), c = cover_rect(i);
    ui_fill(ui_inset(t, -8), WHITE);
    draw_cover(c, b);
    ui_text_fit(c.x, c.y + c.h + TITLE_GAP, c.w, b->title, UI_TEXT_SMALL, 0, BLACK);
    ui_pressable_cover(t, c);
}

// ---------------------------------------------------------------------------
// L'écran
// ---------------------------------------------------------------------------

static int compare(const void *a, const void *b) {
    const struct book *x = &books[*(const int *)a], *y = &books[*(const int *)b];
    if (settings.sort == SORT_RECENT && x->last_read != y->last_read) return x->last_read < y->last_read ? 1 : -1;
    if (settings.sort == SORT_AUTHOR) {
        int c = strcasecmp(x->author, y->author);
        if (c) return c;
    }
    return strcasecmp(x->title, y->title);
}

static void sort_books(void) {
    free(order);
    order = malloc((book_count + 1) * sizeof *order);
    for (int i = 0; order && i < book_count; i++) order[i] = i;
    if (order) qsort(order, book_count, sizeof *order, compare);
}

// « Continue reading » : la couverture, le titre, l'auteur et la progression (lib/ui.h).
static void draw_continue(void) {
    char detail[300];
    store_detail(last, detail, sizeof detail);
    draw_cover(ui_continue(continue_rect(), last->title, detail), last);
}

static int tiles(void) {
    int n = book_count - page * PER_PAGE;
    return n < PER_PAGE ? n : PER_PAGE;
}

static void draw_shelf(void) {
    ui_clear();
    ui_title_bar_filter(tr("Books"), tr("Discover"));
    last = store_last();
    if (last) draw_continue();
    grid_top = last ? CONTINUE_TOP + CONTINUE_H + UI_GAP : UI_BAR_HEIGHT + UI_GAP;
    if (page >= pages()) page = pages() - 1;
    if (book_count == 0) {
        struct ui_rect r = {UI_MARGIN, grid_top + 200, screen.width - 2 * UI_MARGIN, UI_TEXT_TITLE};
        ui_text_center(r, tr("No books yet"), UI_TEXT_TITLE, 1, BLACK);
        r.y += 100, r.h = UI_TEXT;
        ui_text_center(r, tr("Tap « Discover », or copy EPUB or PDF files here"), UI_TEXT, 0, BLACK);
        return;
    }
    for (int i = 0; i < tiles(); i++) draw_tile(i);
    ui_pager(page, pages(), 0);
    shown = 1;
}

// Lit les couvertures qui manquent sur la page, une par une, et affiche chacune. S'arrête dès
// qu'un geste attend. 1 s'il en manque encore.
static int load_covers(void) {
    for (int i = 0; i < tiles(); i++) {
        struct book *b = &books[order[page * PER_PAGE + i]];
        if (b->known) continue;
        if (ui_pending()) return 1;
        long start = now_ms();
        prepare(b);
        printf("couverture de %s : %ld ms\n", b->title, now_ms() - start);
        fflush(stdout);
        store_save();
        draw_tile(i);
        ui_show(ui_inset(tile_rect(i), -8));
    }
    return 0;
}

// 0 si le livre a été lu, -1 s'il ne s'ouvre pas.
static int open_book(struct book *b) {
    ui_message(tr("Opening…"));
    int opened = doc_open(b->path) == 0;
    ui_message_hide();
    if (!opened) {
        b->failed = 1;
        store_save();
        ui_message(tr("This book can't be opened (protected or damaged)"));
        sleep_ms(2500);
        ui_message_hide();
        return -1;
    }
    if (!b->known) { // le titre du fichier
        char title[256], author[256];
        doc_meta(title, sizeof title, author, sizeof author);
        if (title[0]) snprintf(b->title, sizeof b->title, "%s", title);
        if (author[0]) snprintf(b->author, sizeof b->author, "%s", author);
    }
    b->failed = 0;
    reader_run(b);
    doc_close();
    return 0;
}

int shelf_open(const char *path) {
    struct book *b = store_find(path);
    if (!b) return -1;
    ui_clear();
    ui_status_bar(1);
    ui_show_open(); // l'ouverture de l'app (depuis Files) : avec un flash
    return open_book(b);
}

// ---------------------------------------------------------------------------
// La page d'un livre
// ---------------------------------------------------------------------------

#define PAGE_TOP (UI_BAR_HEIGHT + UI_GAP)
#define PAGE_BAR (PAGE_TOP + COVER_H + UI_GAP) // les boutons, sous la couverture

static void draw_page(const struct book *b) {
    ui_clear();
    ui_title_bar(tr("Books"), NULL);
    draw_cover((struct ui_rect){UI_MARGIN, PAGE_TOP, COVER_W, COVER_H}, b);
    int x = UI_MARGIN + COVER_W + UI_GAP, width = screen.width - UI_MARGIN - x, y = PAGE_TOP;
    y += ui_text_wrap((struct ui_rect){x, y, width, 6 * UI_TEXT_TITLE * 4 / 3}, b->title, UI_TEXT_TITLE, 1, 6, BLACK) + UI_GAP / 2;
    y += ui_text_wrap((struct ui_rect){x, y, width, 2 * UI_TEXT * 4 / 3}, b->author, UI_TEXT, 0, 2, BLACK) + UI_GAP;
    if (b->last_read) { // où on en est
        char text[16];
        snprintf(text, sizeof text, "%d%%", b->percent);
        ui_gauge(x, y, width, b->percent / 100.0);
        ui_text(x, y + UI_GAUGE_HEIGHT + 20, text, UI_TEXT_SMALL, 0, BLACK);
    }
    media_bar(PAGE_BAR, b->last_read ? tr("Continue") : tr("Read"));
}

// read : lire tout de suite (« Continue reading »), puis montrer la page.
static void book_screen(struct book *b, int read) {
    if (read) {
        open_book(b);
    } else if (!b->known) {
        ui_message(tr("Opening…"));
        prepare(b);
        store_save();
        ui_message_hide();
    }
    draw_page(b);
    if (read) ui_show_open(); // le lecteur laisse des traces : un flash
    else ui_show(full());
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return;
        int button = media_bar_hit(PAGE_BAR, e.x, e.y);
        if (button == MEDIA_BAR_PLAY) {
            open_book(b);
            draw_page(b);
            ui_show_open();
        } else if (button == MEDIA_BAR_CLOUD) {
            media_save_file(MEDIA_BOOK, b->path, b->title, b->author);
        } else if (button == MEDIA_BAR_DELETE && ui_confirm(tr("Delete this book, its highlights and its notes?"), tr("Delete"), tr("Keep"))) {
            store_delete(b);
            return;
        }
    }
}

// Relit les livres de la liseuse (un livre téléchargé, effacé) et montre l'écran.
static void rescan(void) {
    store_scan();
    store_save();
    sort_books();
    draw_shelf();
    ui_show(full());
}

void shelf_screen(void) {
    int downloading = media_refresh();
    sort_books();
    draw_shelf();
    ui_show_open(); // le premier écran de l'app : avec un flash
    struct ui_filter sort = {tr("Sort"), {tr("Recent"), tr("Title"), tr("Author"), NULL}, settings.sort};
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, load_covers() ? 0 : downloading ? 3000 : -1);
        if (type == UI_TIMEOUT) {
            int before = downloading;
            downloading = media_refresh();
            if (before && !downloading) rescan(); // les livres demandés sont là
            continue;
        }
        int turn = ui_pager_turn(&e);
        if (turn && page + turn >= 0 && page + turn < pages()) {
            page += turn;
            draw_shelf();
            ui_show(full());
            continue;
        }
        if (type != UI_TAP) continue;
        int hit = ui_title_bar_hit(e.x, e.y);
        if (hit == UI_BACK) return; // vers l'accueil
        struct book *chosen = NULL;
        if (hit == UI_ACTION) {
            media_screen(MEDIA_BOOK);
            downloading = media_refresh();
            rescan();
            continue;
        }
        if (hit == UI_FILTER) {
            sort.current = settings.sort;
            if (ui_filter_menu(&sort, 1)) {
                settings.sort = sort.current;
                store_save();
                sort_books();
                page = 0;
                draw_shelf();
                ui_show(full());
            }
            continue;
        }
        if (last && ui_inside(continue_rect(), e.x, e.y)) chosen = last;
        for (int i = 0; !chosen && i < tiles(); i++) {
            if (ui_inside(tile_rect(i), e.x, e.y)) chosen = &books[order[page * PER_PAGE + i]];
        }
        if (!chosen) continue;
        book_screen(chosen, ui_inside(continue_rect(), e.x, e.y) && last);
        downloading = media_refresh();
        sort_books(); // Recent : le livre lu passe devant
        if (settings.sort == SORT_RECENT) page = 0;
        draw_shelf();
        ui_show(full());
    }
}
