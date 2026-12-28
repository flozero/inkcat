#include "reflow.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "lang.h"
#include "timing.h"
#include "ui.h"

#define VERSION 2        // à changer quand la conversion change : les anciennes sont refaites
#define CHAPTER_PAGES 20 // les pages du PDF par chapitre (un chapitre commence aussi à chaque partie du sommaire)
#define MARGIN 0.08f     // le haut et le bas de la page où un numéro de page seul est sauté
#define SIZES 200        // les tailles de texte comptées, au demi-point (jusqu'à 100 points)
#define TINY 12          // une image plus petite (en points, dans les deux sens) est sautée

// L'ancre du début de chaque page du PDF dans l'EPUB.
static int *map_chapter, *map_offset, map_pages;

int reflow_possible(const struct book *b) {
    const char *dot = strrchr(b->path, '.');
    return dot && !strcasecmp(dot, ".pdf");
}

// ---------------------------------------------------------------------------
// La table des pages (<id>.map) : « kobo-reflow VERSION taille date pages », puis « chapitre offset »
// par page du PDF.
// ---------------------------------------------------------------------------

static void forget_map(void) {
    free(map_chapter);
    free(map_offset);
    map_chapter = map_offset = NULL;
    map_pages = 0;
}

// 1 si la table est là et faite pour ce PDF (même taille, même date).
static int load_map(const struct book *b, const char *path) {
    forget_map();
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int version = 0, pages = 0;
    long size = 0, mtime = 0;
    int ok = fscanf(f, "kobo-reflow %d %ld %ld %d", &version, &size, &mtime, &pages) == 4 && version == VERSION &&
             size == b->size && mtime == b->mtime && pages > 0;
    if (ok) {
        map_chapter = malloc(pages * sizeof *map_chapter);
        map_offset = malloc(pages * sizeof *map_offset);
        ok = map_chapter && map_offset;
    }
    for (int p = 0; ok && p < pages; p++) ok = fscanf(f, "%d %d", &map_chapter[p], &map_offset[p]) == 2;
    fclose(f);
    if (!ok) {
        forget_map();
        return 0;
    }
    map_pages = pages;
    return 1;
}

struct anchor reflow_anchor(int page) {
    if (map_pages <= 0) return (struct anchor){0, 0};
    if (page < 0) page = 0;
    if (page >= map_pages) page = map_pages - 1;
    return (struct anchor){map_chapter[page], map_offset[page]};
}

static int before(int chapter, int offset, struct anchor a) {
    return chapter < a.unit || (chapter == a.unit && offset < a.offset);
}

int reflow_page(struct anchor from, struct anchor to) {
    int page = 0;
    for (int p = 0; p < map_pages; p++) {
        int empty = p + 1 < map_pages && map_chapter[p + 1] == map_chapter[p] && map_offset[p + 1] == map_offset[p];
        if (empty) continue; // sans texte (blanche, ou une image seule) : la suivante
        if (before(map_chapter[p], map_offset[p], from)) page = p; // commencée avant from
        else return before(map_chapter[p], map_offset[p], to) ? p : page;
    }
    return page;
}

// ---------------------------------------------------------------------------
// La conversion : le texte structuré de chaque page, écrit en XHTML
// ---------------------------------------------------------------------------

enum { BOLD = 1, ITALIC = 2, MONO = 4 };

struct writer {
    fz_context *ctx;
    fz_zip_writer *zip;
    fz_buffer *out;     // le chapitre en cours
    int chapter;        // son numéro
    int offset;         // les caractères comptés avant, dans le chapitre (doc_counted)
    const char *open;   // la balise ouverte (« p », « h2 »…), NULL : aucune
    int style;          // BOLD, ITALIC, MONO en cours dans la balise ouverte
    int last;           // le dernier caractère écrit dans la balise ouverte
    int anchor;         // la page dont l'ancre (id="p12") reste à poser, -1 : posée
    int images;         // les images écrites (pour leur nom)
    float body;         // la taille du texte courant (points)
    int sizes[SIZES];   // les caractères comptés par taille (au demi-point), pour body
    float width, height; // la page en cours
};

static void put(struct writer *w, const char *s) {
    fz_append_string(w->ctx, w->out, s);
}

static void set_style(struct writer *w, int style) {
    if (style == w->style) return;
    if (w->style & ITALIC) put(w, "</i>");
    if (w->style & BOLD) put(w, "</b>");
    if (w->style & MONO) put(w, "</code>");
    if (style & MONO) put(w, "<code>");
    if (style & BOLD) put(w, "<b>");
    if (style & ITALIC) put(w, "<i>");
    w->style = style;
}

static void close_tag(struct writer *w) {
    if (!w->open) return;
    set_style(w, 0);
    fz_append_printf(w->ctx, w->out, "</%s>\n", w->open);
    w->open = NULL;
}

// Ouvre une balise (avec l'ancre de la page si elle n'est pas encore posée).
static void open_tag(struct writer *w, const char *tag, const char *attributes) {
    close_tag(w);
    fz_append_printf(w->ctx, w->out, "<%s", tag);
    if (w->anchor >= 0) fz_append_printf(w->ctx, w->out, " id=\"p%d\"", w->anchor);
    if (attributes) fz_append_printf(w->ctx, w->out, " %s", attributes);
    put(w, ">");
    w->anchor = -1;
    w->open = tag;
    w->last = 0;
}

static void put_char(struct writer *w, int c) {
    if (c < 32 && c != '\n') return;
    if (c == '<') put(w, "&lt;");
    else if (c == '>') put(w, "&gt;");
    else if (c == '&') put(w, "&amp;");
    else fz_append_rune(w->ctx, w->out, c);
    if (doc_counted(c)) w->offset++;
    w->last = c;
}

static int lower(int c) {
    return fz_toupper(c) != c;
}

static int style_of(fz_context *ctx, fz_stext_char *ch) {
    int style = 0;
    if ((ch->flags & FZ_STEXT_BOLD) || fz_font_is_bold(ctx, ch->font)) style |= BOLD;
    if (fz_font_is_italic(ctx, ch->font)) style |= ITALIC;
    if (fz_font_is_monospaced(ctx, ch->font)) style |= MONO;
    return style;
}

// Un numéro de page seul en haut ou en bas de la page (« 12 », « xiv ») : sauté.
static int page_number(struct writer *w, fz_stext_block *block) {
    fz_stext_line *line = block->u.t.first_line;
    if (!line || line->next) return 0;
    if (block->bbox.y0 > w->height * MARGIN && block->bbox.y1 < w->height * (1 - MARGIN)) return 0;
    int n = 0;
    for (fz_stext_char *ch = line->first_char; ch; ch = ch->next) {
        if (ch->c == ' ') continue;
        if (!strchr("0123456789ivxlcdmIVXLCDM", ch->c) || ++n > 6) return 0;
    }
    return n > 0;
}

// Une ligne qui se lit : ni penchée ou en arc (une lettre par ligne, comme le texte d'un sceau), ni
// minuscule, ni faite seulement d'un ou deux signes (une accolade dessinée par une police de symboles,
// qui sort en « " » ou « ! »). code : un bloc de code, où « } » seul sur sa ligne est normal.
static int readable(fz_context *ctx, fz_stext_line *line, int code) {
    float slant = fabsf(line->dir.y);
    int count = 0, signs = 0, small = 0;
    for (fz_stext_char *ch = line->first_char; ch; ch = ch->next) {
        if (ch->c == ' ' || ch->c == 0xFFFD) continue;
        count++;
        if (ch->c < 128 && !isalnum(ch->c) && !fz_font_is_monospaced(ctx, ch->font)) signs++;
        if (ch->size < 3) small++;
    }
    if (count == 0 || slant > 0.26f || (slant > 0.02f && count <= 3)) return 0;
    if (small == count) return 0;
    return code || count > 2 || signs < count;
}

static void write_text(struct writer *w, fz_stext_block *block) {
    fz_context *ctx = w->ctx;
    if (page_number(w, block)) return;
    // La part de chasse fixe : un bloc de code ?
    int all = 0, mono = 0;
    for (fz_stext_line *line = block->u.t.first_line; line; line = line->next) {
        for (fz_stext_char *ch = line->first_char; ch; ch = ch->next) {
            if (ch->c == ' ') continue;
            all++;
            mono += fz_font_is_monospaced(ctx, ch->font);
        }
    }
    int code = all > 0 && mono * 5 >= all * 4;
    // La taille moyenne des lignes lisibles : un titre ou un paragraphe.
    float size = 0;
    int count = 0, lines = 0, first = 0;
    for (fz_stext_line *line = block->u.t.first_line; line; line = line->next) {
        if (!readable(ctx, line, code)) continue;
        lines++;
        for (fz_stext_char *ch = line->first_char; ch; ch = ch->next) {
            if (ch->c == ' ' || ch->c == 0xFFFD) continue;
            if (!first) first = ch->c;
            size += ch->size, count++;
        }
    }
    if (count == 0) return;
    size /= count;
    float ratio = w->body > 0 && lines <= 3 ? size / w->body : 1; // un titre : trois lignes au plus
    const char *tag = code ? "pre" : ratio >= 1.7f ? "h1" : ratio >= 1.35f ? "h2" : ratio >= 1.15f ? "h3" : "p";
    // La suite d'un paragraphe coupé (par la page ou par un bloc) : il continue, sans nouveau paragraphe.
    int last = w->last;
    if (w->open && !strcmp(w->open, "p") && !strcmp(tag, "p") && lower(first) &&
        (lower(last) || last == ',' || last == ';' || last == '-')) {
        if (last == '-' && w->out->len > 0 && w->out->data[w->out->len - 1] == '-') w->out->len--; // coupé en fin de bloc
        else put_char(w, ' ');
        if (w->anchor >= 0) fz_append_printf(ctx, w->out, "<span id=\"p%d\"></span>", w->anchor);
        w->anchor = -1;
    } else {
        open_tag(w, tag, NULL);
    }
    int started = 0, glue = 0; // glue : le mot coupé en fin de ligne continue sur la suivante
    for (fz_stext_line *line = block->u.t.first_line; line; line = line->next) {
        if (!readable(ctx, line, code)) continue;
        if (started) {
            if (code) put_char(w, '\n');
            else if (!glue && w->last != ' ' && w->last != 0) put_char(w, ' ');
        }
        started = 1, glue = 0;
        for (fz_stext_char *ch = line->first_char; ch; ch = ch->next) {
            // Le trait d'union d'un mot coupé en fin de ligne : le mot est recollé.
            if (!ch->next && (line->flags & FZ_STEXT_LINE_FLAGS_JOINED) && fz_is_unicode_hyphen(ch->c)) {
                glue = 1;
                break;
            }
            if (ch->c == 0xFFFD) continue; // un glyphe sans caractère connu
            if (ch->c == ' ' && (w->last == ' ' || w->last == 0) && !code) continue;
            set_style(w, code ? 0 : style_of(ctx, ch));
            put_char(w, ch->c);
        }
    }
}

static void write_image(struct writer *w, fz_stext_block *block) {
    fz_context *ctx = w->ctx;
    float width = block->bbox.x1 - block->bbox.x0, height = block->bbox.y1 - block->bbox.y0;
    if (width < TINY && height < TINY) return;
    fz_image *image = block->u.i.image;
    fz_compressed_buffer *compressed = fz_compressed_image_buffer(ctx, image);
    int type = fz_colorspace_type(ctx, image->colorspace);
    const char *extension = "png";
    fz_buffer *data = NULL;
    fz_var(data);
    fz_try(ctx) {
        if (compressed && compressed->params.type == FZ_IMAGE_JPEG && (type == FZ_COLORSPACE_GRAY || type == FZ_COLORSPACE_RGB)) {
            data = fz_keep_buffer(ctx, compressed->buffer); // tel quel
            extension = "jpg";
        } else if (compressed && compressed->params.type == FZ_IMAGE_PNG) {
            data = fz_keep_buffer(ctx, compressed->buffer);
        } else {
            data = fz_new_buffer_from_image_as_png(ctx, image, fz_default_color_params);
        }
        char name[40];
        snprintf(name, sizeof name, "i%d.%s", w->images++, extension);
        fz_write_zip_entry(ctx, w->zip, name, data, 0);
        open_tag(w, "p", "class=\"image\"");
        fz_append_printf(ctx, w->out, "<img src=\"%s\" style=\"width:%dpt\"/>", name, (int)width);
        close_tag(w);
    }
    fz_always(ctx) fz_drop_buffer(ctx, data);
    fz_catch(ctx) fprintf(stderr, "livres : reflow : une image sautée : %s\n", fz_caught_message(ctx));
}

static void write_blocks(struct writer *w, fz_stext_block *block) {
    for (; block; block = block->next) {
        if (block->type == FZ_STEXT_BLOCK_STRUCT && block->u.s.down) write_blocks(w, block->u.s.down->first_block);
        else if (block->type == FZ_STEXT_BLOCK_TEXT) write_text(w, block);
        else if (block->type == FZ_STEXT_BLOCK_IMAGE) write_image(w, block);
    }
}

// La taille du texte courant : la plus fréquente (par caractère, au demi-point, sans la chasse fixe
// du code), comptée sur toutes les pages lues jusque-là.
static void count_sizes(struct writer *w, fz_stext_block *block) {
    for (; block; block = block->next) {
        if (block->type == FZ_STEXT_BLOCK_STRUCT && block->u.s.down) count_sizes(w, block->u.s.down->first_block);
        if (block->type != FZ_STEXT_BLOCK_TEXT) continue;
        for (fz_stext_line *line = block->u.t.first_line; line; line = line->next) {
            for (fz_stext_char *ch = line->first_char; ch; ch = ch->next) {
                int k = (int)(ch->size * 2 + 0.5f);
                if (ch->c != ' ' && k > 0 && k < SIZES && !fz_font_is_monospaced(w->ctx, ch->font)) w->sizes[k]++;
            }
        }
    }
}

static void body_size(struct writer *w, fz_stext_page *page) {
    count_sizes(w, page->first_block);
    int best = 0;
    for (int k = 1; k < SIZES; k++) {
        if (w->sizes[k] > w->sizes[best]) best = k;
    }
    if (best > 0) w->body = best / 2.0f;
}

static const char mimetype[] = "application/epub+zip";
static const char container[] =
    "<?xml version=\"1.0\"?>\n"
    "<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\"><rootfiles>"
    "<rootfile full-path=\"content.opf\" media-type=\"application/oebps-package+xml\"/></rootfiles></container>\n";

static const char chapter_head[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<html xmlns=\"http://www.w3.org/1999/xhtml\"><head><style>\n"
    "p { margin: 0.5em 0 }\n"
    "pre { white-space: pre-wrap; font-size: 0.85em; margin: 0.5em 0 }\n"
    "p.image { text-align: center }\n"
    "</style></head><body>\n";

static void start_chapter(struct writer *w) {
    w->out = fz_new_buffer(w->ctx, 64 << 10);
    put(w, chapter_head);
    w->offset = 0;
    w->open = NULL, w->style = 0, w->last = 0;
}

static void end_chapter(struct writer *w) {
    if (!w->out) return;
    close_tag(w);
    put(w, "</body></html>\n");
    char name[32];
    snprintf(name, sizeof name, "c%d.xhtml", w->chapter);
    fz_write_zip_entry(w->ctx, w->zip, name, w->out, 1);
    fz_drop_buffer(w->ctx, w->out);
    w->out = NULL;
    w->chapter++;
}

static void put_escaped(fz_context *ctx, fz_buffer *out, const char *s) {
    for (; s && *s; s++) {
        if (*s == '<') fz_append_string(ctx, out, "&lt;");
        else if (*s == '>') fz_append_string(ctx, out, "&gt;");
        else if (*s == '&') fz_append_string(ctx, out, "&amp;");
        else if (*s == '"') fz_append_string(ctx, out, "&quot;");
        else fz_append_byte(ctx, out, *s);
    }
}

// La page du PDF d'une entrée du sommaire, -1 si elle n'en a pas.
static int outline_page(fz_document *pdf, fz_outline *o) {
    int page = -1;
    fz_var(page);
    fz_try(ctx) page = o->page.page >= 0 ? fz_page_number_from_location(ctx, pdf, o->page) : -1;
    fz_catch(ctx) page = -1;
    return page >= 0 && page < map_pages ? page : -1;
}

// Le sommaire du PDF, en toc.ncx : chaque entrée vers l'ancre de sa page.
static void write_ncx_points(fz_document *pdf, fz_buffer *out, fz_outline *o, int *order, int depth) {
    for (; o && depth < 16; o = o->next) {
        int page = outline_page(pdf, o);
        if (page >= 0) {
            fz_append_printf(ctx, out, "<navPoint id=\"n%d\" playOrder=\"%d\"><navLabel><text>", *order, *order);
            (*order)++;
            put_escaped(ctx, out, o->title);
            fz_append_printf(ctx, out, "</text></navLabel><content src=\"c%d.xhtml#p%d\"/>", map_chapter[page], page);
        }
        write_ncx_points(pdf, out, o->down, order, depth + 1);
        if (page >= 0) fz_append_string(ctx, out, "</navPoint>\n");
    }
}

// Écrit le fichier name de l'EPUB, et libère buffer.
static void put_entry(struct writer *w, const char *name, fz_buffer *buffer, int compress) {
    fz_try(ctx) fz_write_zip_entry(ctx, w->zip, name, buffer, compress);
    fz_always(ctx) fz_drop_buffer(ctx, buffer);
    fz_catch(ctx) fz_rethrow(ctx);
}

// Des lignes de texte côte à côte dans un même bloc (sans recouvrement en largeur) : des colonnes
// mêlées, quand le PDF écrit ligne par ligne d'une colonne à l'autre. Seulement de vraies lignes (plus
// d'un cinquième de la page) : un en-tête avec un titre à gauche et un numéro à droite n'en est pas.
static int mixed_columns(fz_stext_page *page) {
    float wide = (page->mediabox.x1 - page->mediabox.x0) / 5;
    int jumps = 0;
    for (fz_stext_block *block = page->first_block; block; block = block->next) {
        if (block->type != FZ_STEXT_BLOCK_TEXT) continue;
        for (fz_stext_line *line = block->u.t.first_line; line && line->next; line = line->next) {
            fz_rect a = line->bbox, b = line->next->bbox;
            if (a.x1 - a.x0 < wide || b.x1 - b.x0 < wide) continue;
            if (b.x0 > a.x1 || b.x1 < a.x0) jumps++;
        }
    }
    return jumps >= 3;
}

// Les caractères (sans les espaces) des blocs.
static int chars(fz_stext_block *block) {
    int n = 0;
    for (; block; block = block->next) {
        if (block->type == FZ_STEXT_BLOCK_STRUCT && block->u.s.down) n += chars(block->u.s.down->first_block);
        if (block->type != FZ_STEXT_BLOCK_TEXT) continue;
        for (fz_stext_line *line = block->u.t.first_line; line; line = line->next) {
            for (fz_stext_char *ch = line->first_char; ch; ch = ch->next) n += ch->c != ' ';
        }
    }
    return n;
}

// Une page du PDF, dans le chapitre en cours. Une page illisible est sautée.
static void write_page(struct writer *w, fz_document *pdf, int p) {
    fz_stext_options options = {.flags = FZ_STEXT_PRESERVE_IMAGES | FZ_STEXT_DEHYPHENATE};
    fz_stext_page *text = NULL;
    fz_var(text);
    fz_try(ctx) {
        text = fz_new_stext_page_from_page_number(ctx, pdf, p, &options);
        // Les colonnes mêlées : la page découpée en régions (SEGMENT), chacune dans l'ordre. Pas
        // pour toutes les pages : trois fois plus lent. Gardé seulement s'il ne perd pas de texte (il
        // laisse parfois tomber un bloc entier).
        if (mixed_columns(text)) {
            options.flags |= FZ_STEXT_SEGMENT;
            fz_stext_page *segmented = fz_new_stext_page_from_page_number(ctx, pdf, p, &options);
            if (chars(segmented->first_block) >= chars(text->first_block)) {
                fz_drop_stext_page(ctx, text);
                text = segmented;
            } else {
                fz_drop_stext_page(ctx, segmented);
            }
        }
    }
    fz_catch(ctx) {
        fz_drop_stext_page(ctx, text);
        fprintf(stderr, "livres : reflow : page %d sautée : %s\n", p + 1, fz_caught_message(ctx));
        return;
    }
    fz_try(ctx) {
        w->width = text->mediabox.x1 - text->mediabox.x0, w->height = text->mediabox.y1 - text->mediabox.y0;
        body_size(w, text);
        write_blocks(w, text->first_block);
    }
    fz_always(ctx) fz_drop_stext_page(ctx, text);
    fz_catch(ctx) fz_rethrow(ctx);
}

// Tout l'EPUB : les chapitres (et la table des pages, en mémoire), content.opf, toc.ncx.
static void write_epub(struct writer *w, fz_document *pdf, fz_outline *outline) {
    char *starts = calloc(map_pages > 0 ? map_pages : 1, 1); // 1 : une partie du sommaire commence à cette page
    if (!starts) fz_throw(ctx, FZ_ERROR_SYSTEM, "mémoire");
    for (fz_outline *o = outline; o; o = o->next) {
        int page = outline_page(pdf, o);
        if (page >= 0) starts[page] = 1;
    }
    put_entry(w, "mimetype", fz_new_buffer_from_copied_data(ctx, (const unsigned char *)mimetype, strlen(mimetype)), 0);
    put_entry(w, "META-INF/container.xml", fz_new_buffer_from_copied_data(ctx, (const unsigned char *)container, strlen(container)), 1);
    int in_chapter = 0;
    fz_try(ctx) {
        for (int p = 0; p < map_pages; p++) {
            if (w->out && (in_chapter >= CHAPTER_PAGES || starts[p])) {
                end_chapter(w), in_chapter = 0;
                fz_empty_store(ctx); // ce que MuPDF garde des pages lues (polices, images) : la mémoire reste basse
            }
            if (!w->out) start_chapter(w);
            map_chapter[p] = w->chapter, map_offset[p] = w->offset;
            w->anchor = p;
            in_chapter++;
            write_page(w, pdf, p);
        }
        end_chapter(w);
    }
    fz_always(ctx) free(starts);
    fz_catch(ctx) fz_rethrow(ctx);

    fz_buffer *opf = fz_new_buffer(ctx, 4096);
    fz_append_string(ctx, opf, "<?xml version=\"1.0\"?>\n<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\">\n"
                               "<metadata/>\n<manifest>\n<item id=\"ncx\" href=\"toc.ncx\" media-type=\"application/x-dtbncx+xml\"/>\n");
    for (int c = 0; c < w->chapter; c++) {
        fz_append_printf(ctx, opf, "<item id=\"c%d\" href=\"c%d.xhtml\" media-type=\"application/xhtml+xml\"/>\n", c, c);
    }
    fz_append_string(ctx, opf, "</manifest>\n<spine toc=\"ncx\">\n");
    for (int c = 0; c < w->chapter; c++) fz_append_printf(ctx, opf, "<itemref idref=\"c%d\"/>\n", c);
    fz_append_string(ctx, opf, "</spine>\n</package>\n");
    put_entry(w, "content.opf", opf, 1);

    fz_buffer *ncx = fz_new_buffer(ctx, 4096);
    fz_append_string(ctx, ncx, "<?xml version=\"1.0\"?>\n<ncx xmlns=\"http://www.daisy.org/z3986/2005/ncx/\" version=\"2005-1\">\n<navMap>\n");
    int order = 1;
    write_ncx_points(pdf, ncx, outline, &order, 0);
    fz_append_string(ctx, ncx, "</navMap>\n</ncx>\n");
    put_entry(w, "toc.ncx", ncx, 1);
    fz_close_zip_writer(ctx, w->zip);
}

// Convertit le PDF ouvert en EPUB (epub) et écrit la table des pages (map). 0 si ok.
static int convert(const struct book *b, const char *epub, const char *map) {
    fz_document *pdf = doc_get();
    struct writer w = {.ctx = ctx, .anchor = -1};
    fz_outline *outline = NULL;
    char temporary[700];
    snprintf(temporary, sizeof temporary, "%s.new", epub);
    int pages = fz_count_pages(ctx, pdf), ok = 0;
    long start = now_ms();
    forget_map();
    map_chapter = calloc(pages > 0 ? pages : 1, sizeof *map_chapter);
    map_offset = calloc(pages > 0 ? pages : 1, sizeof *map_offset);
    if (!map_chapter || !map_offset) {
        forget_map();
        return -1;
    }
    map_pages = pages;
    fz_var(outline);
    fz_var(ok);
    fz_try(ctx) {
        fz_try(ctx) outline = fz_load_outline(ctx, pdf);
        fz_catch(ctx) outline = NULL;
        w.zip = fz_new_zip_writer(ctx, temporary);
        write_epub(&w, pdf, outline);
        ok = 1;
    }
    fz_always(ctx) {
        fz_drop_buffer(ctx, w.out);
        fz_drop_zip_writer(ctx, w.zip);
        fz_drop_outline(ctx, outline);
    }
    fz_catch(ctx) {
        fprintf(stderr, "livres : reflow : %s\n", fz_caught_message(ctx));
        ok = 0;
    }
    if (!ok) {
        unlink(temporary);
        forget_map();
        return -1;
    }
    rename(temporary, epub);
    // La table en dernier : présente, elle dit que l'EPUB est complet.
    snprintf(temporary, sizeof temporary, "%s.new", map);
    FILE *f = fopen(temporary, "w");
    if (!f) return -1;
    fprintf(f, "kobo-reflow %d %ld %ld %d\n", VERSION, b->size, b->mtime, pages);
    for (int p = 0; p < pages; p++) fprintf(f, "%d %d\n", map_chapter[p], map_offset[p]);
    fclose(f);
    rename(temporary, map);
    printf("reflow : %d pages en %d chapitres, %d images, %ld ms\n", pages, w.chapter, w.images, now_ms() - start);
    fflush(stdout);
    return 0;
}

int reflow_open(const struct book *b) {
    char epub[600], map[600];
    store_reflow_path(b, "epub", epub, sizeof epub);
    store_reflow_path(b, "map", map, sizeof map);
    if (!load_map(b, map) || access(epub, R_OK) != 0) {
        if ((!doc_get() || doc_reflowable()) && doc_open(b->path) < 0) return -1;
        ui_message(tr("Loading…"));
        int result = convert(b, epub, map);
        ui_message_hide();
        if (result < 0) return -1;
    }
    if (doc_open(epub) < 0) {
        forget_map();
        doc_open(b->path);
        return -1;
    }
    return 0;
}
