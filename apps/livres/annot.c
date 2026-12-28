#include "annot.h"

#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "display.h"
#include "lang.h"
#include "pen_ink.h"
#include "sleep.h"
#include "timing.h"

// Les couleurs : claire pour surligner (le texte reste lisible dessous), franche pour l'encre. Assez
// saturées pour se voir sur le Kaleido.
static const struct {
    const char *name;
    uint32_t light, strong;
} colors[ANNOT_COLORS] = {
    {"Yellow", RGB(255, 222, 40), RGB(235, 165, 0)},
    {"Green", RGB(140, 225, 110), RGB(20, 150, 60)},
    {"Blue", RGB(130, 190, 255), RGB(20, 80, 215)},
    {"Red", RGB(255, 140, 150), RGB(215, 25, 35)},
    {"Grey", RGB(180, 180, 180), RGB(0, 0, 0)},
};

// L'épaisseur de l'encre, en hauteurs de caractère ; celle d'un surlignage, en part de la ligne.
static const float pen_widths[ANNOT_THICKNESSES] = {0.07f, 0.12f, 0.2f};
static const float marker_parts[ANNOT_THICKNESSES] = {0.2f, 0.5f, 1.0f};

#define JOIN 1.5f      // deux points d'un dessin restent reliés à moins de 1,5 hauteur de caractère
#define STEP 0.4f      // un dessin garde un point au moins toutes les 0,4 hauteur (pour bien le couper)
#define HIT 36         // la distance pour toucher un trait (pixels)
#define NOTE_SIZE 10   // le carré d'un commentaire, dans la marge (demi-côté, pixels)
#define NOTE_TOUCH 60

static int color_of(int c) {
    return c >= 0 && c < ANNOT_COLORS ? c : 0;
}

static int thickness_of(int t) {
    return t >= 0 && t < ANNOT_THICKNESSES ? t : 1;
}

const char *annot_tool_name(void) {
    static char name[40];
    char color[24];
    snprintf(color, sizeof color, "%s", tr(colors[color_of(settings.color)].name));
    if (lang_french()) color[0] |= 32; // « Stylo bleu »
    snprintf(name, sizeof name, settings.tool == ANNOT_PEN ? tr("%s pen") : tr("%s marker"), color);
    return name;
}

// ---------------------------------------------------------------------------
// Les coordonnées : la page (points) et l'écran (pixels)
// ---------------------------------------------------------------------------

static int to_x(const struct annot_view *v, float x) {
    return (int)lroundf(x * v->scale) - fz_pixmap_x(ctx, v->pix) + v->ox - v->sx + v->area.x;
}

static int to_y(const struct annot_view *v, float y) {
    return (int)lroundf(y * v->scale) - fz_pixmap_y(ctx, v->pix) + v->oy - v->sy + v->area.y;
}

static float from_x(const struct annot_view *v, int x) {
    return (x - v->area.x - v->ox + v->sx + fz_pixmap_x(ctx, v->pix)) / v->scale;
}

static float from_y(const struct annot_view *v, int y) {
    return (y - v->area.y - v->oy + v->sy + fz_pixmap_y(ctx, v->pix)) / v->scale;
}

static struct ui_rect clip(struct ui_rect r, struct ui_rect to) {
    int x0 = r.x > to.x ? r.x : to.x, y0 = r.y > to.y ? r.y : to.y;
    int x1 = r.x + r.w < to.x + to.w ? r.x + r.w : to.x + to.w, y1 = r.y + r.h < to.y + to.h ? r.y + r.h : to.y + to.h;
    if (x1 <= x0 || y1 <= y0) return (struct ui_rect){0, 0, 0, 0};
    return (struct ui_rect){x0, y0, x1 - x0, y1 - y0};
}

// ---------------------------------------------------------------------------
// Le texte de la page
// ---------------------------------------------------------------------------

// Le caractère de chaque ancre de la page (refait quand la page change).
static struct {
    const struct doc_char *chars;
    int count, first, end;
    int *index;
} map;

static const struct doc_char *char_of(const struct doc_text *t, int offset) {
    if (offset < t->first || offset >= t->end) return NULL;
    if (map.chars != t->chars || map.count != t->count || map.first != t->first || map.end != t->end) {
        int *index = realloc(map.index, (t->end - t->first) * sizeof *index);
        if (!index) return NULL;
        map.index = index;
        for (int k = 0; k < t->end - t->first; k++) index[k] = -1;
        for (int i = 0; i < t->count; i++) {
            int o = t->chars[i].offset;
            if (o >= t->first && o < t->end) index[o - t->first] = i;
        }
        map.chars = t->chars, map.count = t->count, map.first = t->first, map.end = t->end;
    }
    int i = map.index[offset - t->first];
    return i >= 0 ? &t->chars[i] : NULL;
}

static int mark_on(const struct mark *m, const struct doc_text *t, fz_location l) {
    return m->unit == doc_unit(l) && m->end > t->first && m->start < t->end;
}

static int line_count(const struct doc_text *t) {
    return t->count > 0 ? t->chars[t->count - 1].line + 1 : 0;
}

// Le rectangle (en points) des caractères de la ligne line dont l'ancre est dans [start, end).
static int line_box(const struct doc_text *t, int line, int start, int end, fz_rect *box) {
    int any = 0;
    for (int i = 0; i < t->count; i++) {
        const struct doc_char *c = &t->chars[i];
        if (c->line != line || c->offset < start || c->offset >= end) continue;
        *box = any ? fz_union_rect(*box, c->box) : c->box;
        any = 1;
    }
    return any;
}

// Le caractère compté le plus près du point (x, y) de la page, -1 s'il n'y en a pas. weight : le poids de
// l'écart en hauteur (3 : la bonne ligne d'abord, pour surligner ; 1 : le plus près, pour un dessin).
static int nearest(const struct doc_text *t, float x, float y, float weight) {
    int best = -1;
    float best_distance = 1e9f;
    for (int i = 0; i < t->count; i++) {
        const struct doc_char *c = &t->chars[i];
        if (c->offset < 0) continue;
        float dx = x < c->box.x0 ? c->box.x0 - x : x > c->box.x1 ? x - c->box.x1 : 0;
        float dy = y < c->box.y0 ? c->box.y0 - y : y > c->box.y1 ? y - c->box.y1 : 0;
        float distance = weight == 1 ? dx * dx + dy * dy : dx + weight * dy;
        if (distance < best_distance) best_distance = distance, best = i;
    }
    return best;
}

int annot_char(const struct annot_view *v, int x, int y) {
    if (!v->pix) return -1;
    const struct doc_text *t = doc_text(v->loc);
    float px = from_x(v, x), py = from_y(v, y);
    int i = nearest(t, px, py, 3);
    if (i < 0) return -1;
    fz_rect b = t->chars[i].box;
    float near = (b.y1 - b.y0) / 4; // le doigt est gros : un peu à côté compte aussi
    return px > b.x0 - near && px < b.x1 + near && py > b.y0 - near && py < b.y1 + near ? i : -1;
}

// Étend [*from, *to] aux mots entiers (jusqu'aux espaces, sur la même ligne), dans l'ordre.
static void snap(const struct doc_text *t, int *from, int *to) {
    if (*from > *to) {
        int swap = *from;
        *from = *to, *to = swap;
    }
    while (*from > 0 && t->chars[*from - 1].offset >= 0 && t->chars[*from - 1].line == t->chars[*from].line) (*from)--;
    while (*to + 1 < t->count && t->chars[*to + 1].offset >= 0 && t->chars[*to + 1].line == t->chars[*to].line) (*to)++;
}

// Le texte des caractères [from, to], en UTF-8, une espace entre deux lignes.
static void text_of(const struct doc_text *t, int from, int to, char *out, size_t size) {
    size_t n = 0;
    for (int i = from; i <= to && n + 8 < size; i++) {
        if (i > from && t->chars[i].line != t->chars[i - 1].line && n > 0 && out[n - 1] != ' ') out[n++] = ' ';
        n += fz_runetochar(out + n, t->chars[i].c);
    }
    out[n] = 0;
}

// ---------------------------------------------------------------------------
// Où est une annotation sur l'écran
// ---------------------------------------------------------------------------

#define BANDS 80

// Les bandes d'un surlignage (une par ligne), à l'écran. Rend leur nombre.
static int bands(const struct annot_view *v, const struct doc_text *t, const struct mark *m, struct ui_rect *out) {
    int n = 0;
    float part = marker_parts[thickness_of(m->thickness)];
    for (int line = 0; line < line_count(t) && n < BANDS; line++) {
        fz_rect box;
        if (!line_box(t, line, m->start, m->end, &box)) continue;
        int x0 = to_x(v, box.x0) - 2, x1 = to_x(v, box.x1) + 2;
        int y0 = to_y(v, box.y0), y1 = to_y(v, box.y1);
        int inset = (int)((y1 - y0) * 0.06f); // sans toucher les lignes voisines
        int bottom = y1 - inset, top = bottom - (int)((y1 - y0 - 2 * inset) * part);
        if (bottom - top < 5) top = bottom - 5;
        out[n++] = (struct ui_rect){x0, top, x1 - x0, bottom - top};
    }
    return n;
}

// Un point d'un dessin, placé sur la page (en points) ; 0 si son caractère n'est pas sur cette page.
static int place(const struct doc_text *t, const struct ink_point *p, float *x, float *y, float *h) {
    const struct doc_char *c = char_of(t, p->anchor);
    if (!c) return 0;
    *h = c->box.y1 - c->box.y0;
    if (*h <= 0) *h = 1;
    *x = c->box.x0 + p->x * *h;
    *y = c->box.y0 + p->y * *h;
    return 1;
}

static int pen_pixels(const struct annot_view *v, const struct mark *m, float h) {
    int w = (int)lroundf(m->width * h * v->scale);
    return w < 2 ? 2 : w;
}

// Le carré d'un commentaire, dans la marge de droite : son centre à l'écran. 0 si pas de commentaire ici.
static int note_spot(const struct annot_view *v, const struct doc_text *t, const struct mark *m, int *x, int *y) {
    if (!m->note[0]) return 0;
    *x = v->ox - v->sx + fz_pixmap_width(ctx, v->pix) - (int)(9 * v->scale) + v->area.x;
    if (m->kind == MARK_HIGHLIGHT) {
        struct ui_rect b[BANDS];
        int n = bands(v, t, m, b);
        if (n == 0) return 0;
        *y = b[n - 1].y + b[n - 1].h / 2;
        return 1;
    }
    for (int k = 0; k < m->point_count; k++) {
        float px, py, h;
        if (!place(t, &m->points[k], &px, &py, &h)) continue;
        *y = to_y(v, py);
        return 1;
    }
    return 0;
}

// La zone de l'écran d'une annotation (vide si elle n'est pas sur la page).
static struct ui_rect mark_rect(const struct annot_view *v, const struct mark *m) {
    struct ui_rect zone = {0, 0, 0, 0};
    if (!v->pix) return zone;
    const struct doc_text *t = doc_text(v->loc);
    if (!mark_on(m, t, v->loc)) return zone;
    if (m->kind == MARK_HIGHLIGHT) {
        struct ui_rect b[BANDS];
        int n = bands(v, t, m, b);
        for (int k = 0; k < n; k++) zone = ui_union(zone, b[k]);
    } else {
        for (int k = 0; k < m->point_count; k++) {
            float px, py, h;
            if (!place(t, &m->points[k], &px, &py, &h)) continue;
            int w = pen_pixels(v, m, h);
            zone = ui_union(zone, (struct ui_rect){to_x(v, px) - w, to_y(v, py) - w, 2 * w + 1, 2 * w + 1});
        }
    }
    int nx, ny;
    if (note_spot(v, t, m, &nx, &ny)) zone = ui_union(zone, (struct ui_rect){nx - NOTE_SIZE, ny - NOTE_SIZE, 2 * NOTE_SIZE + 1, 2 * NOTE_SIZE + 1});
    if (zone.w > 0) zone = (struct ui_rect){zone.x - 8, zone.y - 8, zone.w + 16, zone.h + 16};
    return clip(zone, v->area);
}

// ---------------------------------------------------------------------------
// Dessiner
// ---------------------------------------------------------------------------

static void plot(int x, int y, uint32_t color, struct ui_rect within) {
    if (x < within.x || y < within.y || x >= within.x + within.w || y >= within.y + within.h) return;
    screen.pixels[(size_t)y * screen.pixels_per_line + x] = color;
}

// Un trait aux bouts ronds, coupé à within.
static void line(int x0, int y0, int x1, int y1, int width, uint32_t color, struct ui_rect within) {
    float half = width / 2.0f;
    int pad = (int)half + 1;
    int left = (x0 < x1 ? x0 : x1) - pad, right = (x0 > x1 ? x0 : x1) + pad;
    int top = (y0 < y1 ? y0 : y1) - pad, bottom = (y0 > y1 ? y0 : y1) + pad;
    float dx = x1 - x0, dy = y1 - y0, length2 = dx * dx + dy * dy;
    for (int y = top; y <= bottom; y++) {
        for (int x = left; x <= right; x++) {
            float s = length2 > 0 ? ((x - x0) * dx + (y - y0) * dy) / length2 : 0;
            if (s < 0) s = 0;
            if (s > 1) s = 1;
            float ex = x0 + s * dx - x, ey = y0 + s * dy - y;
            if (ex * ex + ey * ey <= half * half) plot(x, y, color, within);
        }
    }
}

// Multiplie les pixels de r par la couleur (un surligneur : le texte noir reste noir).
static void tint(struct ui_rect r, uint32_t color) {
    unsigned cr = color & 0xFF, cg = color >> 8 & 0xFF, cb = color >> 16 & 0xFF;
    for (int y = r.y; y < r.y + r.h; y++) {
        uint32_t *row = &screen.pixels[(size_t)y * screen.pixels_per_line];
        for (int x = r.x; x < r.x + r.w; x++) {
            uint32_t p = row[x];
            row[x] = 0xFF000000 | ((p >> 16 & 0xFF) * cb / 255) << 16 | ((p >> 8 & 0xFF) * cg / 255) << 8 |
                     (p & 0xFF) * cr / 255;
        }
    }
}

static void paint_mark(const struct annot_view *v, const struct doc_text *t, const struct mark *m) {
    if (m->kind == MARK_HIGHLIGHT) {
        struct ui_rect b[BANDS];
        int n = bands(v, t, m, b);
        for (int k = 0; k < n; k++) tint(clip(b[k], v->area), colors[color_of(m->color)].light);
    } else {
        // Les morceaux entre deux points proches ; un point seul entre deux coupures n'est pas dessiné (un
        // dessin d'un seul point : un point).
        uint32_t color = colors[color_of(m->color)].strong;
        float lx = 0, ly = 0;
        int last = 0; // le point d'avant est placé
        for (int k = 0; k < m->point_count; k++) {
            float px, py, h;
            int here = place(t, &m->points[k], &px, &py, &h);
            if (here && m->point_count == 1) line(to_x(v, px), to_y(v, py), to_x(v, px), to_y(v, py), pen_pixels(v, m, h), color, v->area);
            if (here && last && hypotf(px - lx, py - ly) <= JOIN * h) {
                line(to_x(v, lx), to_y(v, ly), to_x(v, px), to_y(v, py), pen_pixels(v, m, h), color, v->area);
            }
            if (here) lx = px, ly = py;
            last = here;
        }
    }
    int nx, ny;
    if (note_spot(v, t, m, &nx, &ny)) {
        struct ui_rect square = {nx - NOTE_SIZE, ny - NOTE_SIZE, 2 * NOTE_SIZE + 1, 2 * NOTE_SIZE + 1};
        ui_fill(clip(square, v->area), BLACK);
    }
}

void annot_paint(const struct annot_view *v) {
    if (!v->pix || mark_count == 0) return;
    const struct doc_text *t = doc_text(v->loc);
    for (int k = 0; k < mark_count; k++) {
        if (mark_on(&marks[k], t, v->loc)) paint_mark(v, t, &marks[k]);
    }
}

int annot_hit(const struct annot_view *v, int x, int y) {
    if (!v->pix) return -1;
    const struct doc_text *t = doc_text(v->loc);
    for (int k = mark_count - 1; k >= 0; k--) {
        const struct mark *m = &marks[k];
        if (!mark_on(m, t, v->loc)) continue;
        int nx, ny;
        if (note_spot(v, t, m, &nx, &ny) && abs(nx - x) <= NOTE_TOUCH && abs(ny - y) <= NOTE_TOUCH) return k;
        if (m->kind == MARK_HIGHLIGHT) {
            // Toute la hauteur de la ligne compte, même pour un souligné.
            struct mark whole = *m;
            whole.thickness = ANNOT_THICKNESSES - 1;
            struct ui_rect b[BANDS];
            int n = bands(v, t, &whole, b);
            for (int i = 0; i < n; i++) {
                if (ui_inside((struct ui_rect){b[i].x - 8, b[i].y - 8, b[i].w + 16, b[i].h + 16}, x, y)) return k;
            }
        } else {
            for (int i = 0; i < m->point_count; i++) {
                float px, py, h;
                if (!place(t, &m->points[i], &px, &py, &h)) continue;
                int dx = to_x(v, px) - x, dy = to_y(v, py) - y;
                if (dx * dx + dy * dy <= HIT * HIT) return k;
            }
        }
    }
    return -1;
}

// ---------------------------------------------------------------------------
// Un trait
// ---------------------------------------------------------------------------

// Le surligneur pendant qu'on l'écrit (l'encre rapide ne fait que du noir et blanc) : une trame d'un point
// noir sur quatre, sur le papier seulement, haute de height autour du trait. La couleur vient ensuite.
static struct ui_rect marker_piece(int x0, int y0, int x1, int y1, int height, struct ui_rect within) {
    int steps = abs(x1 - x0) > abs(y1 - y0) ? abs(x1 - x0) : abs(y1 - y0);
    struct ui_rect zone = {0, 0, 0, 0};
    for (int s = 0; s <= steps; s += 2) {
        int cx = steps ? x0 + (x1 - x0) * s / steps : x0, cy = steps ? y0 + (y1 - y0) * s / steps : y0;
        struct ui_rect r = clip((struct ui_rect){cx - 3, cy - height / 2, 7, height}, within);
        for (int y = r.y; y < r.y + r.h; y++) {
            for (int x = r.x; x < r.x + r.w; x++) {
                uint32_t *p = &screen.pixels[(size_t)y * screen.pixels_per_line + x];
                if ((x & 1) == 0 && (y & 1) == 0 && (*p >> 8 & 0xFF) > 0x80) *p = BLACK;
            }
        }
        zone = ui_union(zone, r);
    }
    return zone;
}

struct trace {
    int *x, *y;
    int count, capacity;
};

static void trace_add(struct trace *t, int x, int y) {
    if (t->count == t->capacity) {
        int capacity = t->capacity ? 2 * t->capacity : 256;
        int *nx = realloc(t->x, capacity * sizeof *nx);
        if (!nx) return;
        t->x = nx;
        int *ny = realloc(t->y, capacity * sizeof *ny);
        if (!ny) return;
        t->y = ny;
        t->capacity = capacity;
    }
    t->x[t->count] = x, t->y[t->count] = y;
    t->count++;
}

// Un surlignage : les mots du premier au dernier point du trait.
static int make_highlight(const struct annot_view *v, const struct doc_text *t, const struct trace *tr, struct mark *m) {
    int from = nearest(t, from_x(v, tr->x[0]), from_y(v, tr->y[0]), 3);
    int to = nearest(t, from_x(v, tr->x[tr->count - 1]), from_y(v, tr->y[tr->count - 1]), 3);
    if (from < 0 || to < 0) return 0;
    snap(t, &from, &to);
    m->kind = MARK_HIGHLIGHT;
    m->start = t->chars[from].offset;
    m->end = t->chars[to].offset + 1;
    text_of(t, from, to, m->text, sizeof m->text);
    return 1;
}

// Un dessin : chaque point (au moins tous les STEP de hauteur de caractère) accroché au caractère le plus près.
static int make_drawing(const struct annot_view *v, const struct doc_text *t, const struct trace *tr, struct mark *m) {
    int capacity = 0, low = -1, high = -1;
    struct ink_point *points = NULL;
    int n = 0;
    for (int k = 0; k < tr->count; k++) {
        float x1 = from_x(v, tr->x[k]), y1 = from_y(v, tr->y[k]);
        float x0 = k ? from_x(v, tr->x[k - 1]) : x1, y0 = k ? from_y(v, tr->y[k - 1]) : y1;
        int first = nearest(t, x1, y1, 1);
        if (first < 0) break;
        float h = t->chars[first].box.y1 - t->chars[first].box.y0;
        int pieces = k ? (int)(hypotf(x1 - x0, y1 - y0) / (STEP * (h > 0 ? h : 1))) + 1 : 1;
        for (int s = 1; s <= pieces; s++) {
            float x = x0 + (x1 - x0) * s / pieces, y = y0 + (y1 - y0) * s / pieces;
            int i = s == pieces ? first : nearest(t, x, y, 1);
            const struct doc_char *c = &t->chars[i];
            float ch = c->box.y1 - c->box.y0 > 0 ? c->box.y1 - c->box.y0 : 1;
            if (n == capacity) {
                capacity = capacity ? 2 * capacity : 256;
                struct ink_point *grown = realloc(points, capacity * sizeof *grown);
                if (!grown) break;
                points = grown;
            }
            points[n++] = (struct ink_point){c->offset, (x - c->box.x0) / ch, (y - c->box.y0) / ch};
            if (low < 0 || i < low) low = i;
            if (high < 0 || i > high) high = i;
        }
    }
    if (n == 0) {
        free(points);
        return 0;
    }
    m->kind = MARK_DRAWING;
    m->points = points, m->point_count = n;
    m->width = pen_widths[thickness_of(settings.thickness)];
    m->start = t->chars[low].offset;
    m->end = t->chars[high].offset + 1;
    snap(t, &low, &high); // le texte couvert, en mots entiers
    text_of(t, low, high, m->text, sizeof m->text);
    return 1;
}

struct ui_rect annot_stroke(const struct annot_view *v, const struct finger *first, const struct book *b) {
    struct ui_rect dirty = {0, 0, 0, 0};
    if (!v->pix) return dirty;
    pen_ink_open();
    long start = now_ms();
    const struct doc_text *t = doc_text(v->loc);
    int tool = settings.tool == ANNOT_PEN ? ANNOT_PEN : ANNOT_MARKER;
    int thickness = thickness_of(settings.thickness);
    // L'épaisseur à l'écran, d'après le caractère le plus près du début.
    int c = nearest(t, from_x(v, first->x), from_y(v, first->y), 1);
    float h = c >= 0 ? (t->chars[c].box.y1 - t->chars[c].box.y0) * v->scale : 40;
    int width = (int)lroundf(pen_widths[thickness] * h), band = (int)lroundf(marker_parts[thickness] * h * 0.88f);
    if (width < 2) width = 2;
    if (band < 5) band = 5;

    struct trace tr = {0};
    trace_add(&tr, first->x, first->y);
    struct ui_rect piece = tool == ANNOT_PEN ? (line(first->x, first->y, first->x, first->y, width, BLACK, v->area),
                                                clip((struct ui_rect){first->x - width, first->y - width, 2 * width + 1, 2 * width + 1}, v->area))
                                             : marker_piece(first->x, first->y, first->x, first->y, band, v->area);
    pen_ink_add(piece);
    pen_ink_flush();
    dirty = ui_union(dirty, piece);

    int pen = first->pen, down = 1;
    while (down) {
        struct pollfd fds[2] = {{touch_fd(), POLLIN, 0}, {pen_ink_fd(), POLLIN, 0}};
        if (poll(fds, 2, 2000) == 0 && now_ms() - start > 60000) break; // jamais bloqué
        if (fds[1].revents & POLLIN) pen_ink_done();
        struct finger f;
        while (down && touch_read(&f)) {
            sleep_activity();
            if (!f.down) {
                down = 0;
                break;
            }
            if (f.pen != pen) continue; // la paume pendant le stylet
            int lx = tr.x[tr.count - 1], ly = tr.y[tr.count - 1];
            if (abs(f.x - lx) + abs(f.y - ly) < 3) continue;
            trace_add(&tr, f.x, f.y);
            piece = tool == ANNOT_PEN
                        ? (line(lx, ly, f.x, f.y, width, BLACK, v->area),
                           clip(ui_union((struct ui_rect){lx - width, ly - width, 2 * width + 1, 2 * width + 1},
                                     (struct ui_rect){f.x - width, f.y - width, 2 * width + 1, 2 * width + 1}),
                                v->area))
                        : marker_piece(lx, ly, f.x, f.y, band, v->area);
            pen_ink_add(piece);
            dirty = ui_union(dirty, piece);
        }
        pen_ink_flush();
    }
    // L'encre finie à l'écran avant l'affichage propre.
    while (pen_ink_busy()) {
        struct pollfd fd = {pen_ink_fd(), POLLIN, 0};
        poll(&fd, 1, 100);
        pen_ink_done();
        pen_ink_flush();
    }

    struct mark m = {0};
    m.unit = doc_unit(v->loc);
    m.created = (long)time(NULL);
    m.color = color_of(settings.color);
    m.thickness = thickness;
    int made = tool == ANNOT_PEN ? make_drawing(v, t, &tr, &m) : make_highlight(v, t, &tr, &m);
    printf("annotation : %s, %d points, %s, en %ld ms\n", tool == ANNOT_PEN ? "dessin" : "surlignage", tr.count,
           made ? "gardée" : "rien sous le trait", now_ms() - start);
    fflush(stdout);
    free(tr.x);
    free(tr.y);
    if (!made) return dirty;
    dirty = ui_union(dirty, mark_rect(v, &m));
    marks_add(&m);
    marks_save(b);
    return dirty;
}

// ---------------------------------------------------------------------------
// Les menus
// ---------------------------------------------------------------------------

#define ROW (UI_BUTTON_HEIGHT + UI_GAP)
#define LABEL 220 // la place des étiquettes (« Colour »)

// Le bouton k de count d'une ligne qui commence en top, après l'étiquette.
static struct ui_rect cell(struct ui_rect p, int top, int k, int count, int label) {
    int left = p.x + UI_PAD + label;
    int width = (p.x + p.w - UI_PAD - left - (count - 1) * UI_GAP) / count;
    return (struct ui_rect){left + k * (width + UI_GAP), top, width, UI_BUTTON_HEIGHT};
}

static void row_label(struct ui_rect p, int top, const char *text) {
    ui_text(p.x + UI_PAD, top + (UI_BUTTON_HEIGHT - UI_TEXT) / 2, text, UI_TEXT, 1, BLACK);
}

// Une pastille de couleur : un rond plein, cerclé de noir s'il est choisi.
static void swatch(struct ui_rect r, int c, int chosen, int strong) {
    ui_fill(r, WHITE);
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2, radius = r.h / 2 - 14;
    if (chosen) ui_circle(cx, cy, radius + 12, 5, BLACK);
    ui_circle(cx, cy, radius, 0, strong ? colors[c].strong : colors[c].light);
    ui_circle(cx, cy, radius, 2, BLACK);
    ui_pressable(r, UI_RADIUS);
    display_prepare(r.x, r.y, r.w, r.h); // la couleur (l'écran la montre préparée : lib/display.h)
}

// Une épaisseur : un trait (Pen) ou une bande (Marker), de plus en plus épais.
static void thickness_button(struct ui_rect r, int k, int tool, int chosen) {
    ui_option(r, NULL, chosen);
    uint32_t ink = chosen ? WHITE : BLACK;
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2, half = UI_ICON;
    if (tool == ANNOT_PEN) {
        ui_line(cx - half, cy, cx + half, cy, 4 + 5 * k, ink);
    } else {
        int height = 8 + 14 * k;
        ui_fill((struct ui_rect){cx - half, cy + 18 - height, 2 * half, height}, ink);
    }
}

// Le menu des annotations : ses lignes.
struct annot_menu_layout {
    struct ui_rect panel, zone;
    int tool_top, color_top, thickness_top;
    struct ui_rect finger, done;
};

static struct annot_menu_layout menu_layout(void) {
    struct annot_menu_layout l;
    int height = UI_PAD + UI_TEXT_TITLE + UI_GAP + 4 * ROW - UI_GAP + UI_PAD;
    l.panel = ui_modal_bottom_rect(height);
    l.tool_top = l.panel.y + UI_PAD + UI_TEXT_TITLE + UI_GAP;
    l.color_top = l.tool_top + ROW;
    l.thickness_top = l.color_top + ROW;
    int bottom = l.thickness_top + ROW;
    l.finger = cell(l.panel, bottom, 0, 2, 0);
    l.done = cell(l.panel, bottom, 1, 2, 0);
    return l;
}

static void draw_menu(const struct annot_menu_layout *l) {
    struct ui_rect p = l->panel;
    ui_modal_bottom(p);
    ui_modal_header(p, tr("Annotate"), NULL, 0);
    int tool = settings.tool == ANNOT_PEN, color = color_of(settings.color), thickness = thickness_of(settings.thickness);
    row_label(p, l->tool_top, tr("Tool"));
    ui_option(cell(p, l->tool_top, 0, 2, LABEL), tr("Marker"), tool == ANNOT_MARKER);
    ui_option(cell(p, l->tool_top, 1, 2, LABEL), tr("Pen"), tool == ANNOT_PEN);
    row_label(p, l->color_top, tr("Colour"));
    for (int k = 0; k < ANNOT_COLORS; k++) swatch(cell(p, l->color_top, k, ANNOT_COLORS, LABEL), k, k == color, tool == ANNOT_PEN);
    row_label(p, l->thickness_top, tr("Size"));
    for (int k = 0; k < ANNOT_THICKNESSES; k++) {
        thickness_button(cell(p, l->thickness_top, k, ANNOT_THICKNESSES, LABEL), k, tool, k == thickness);
    }
    ui_button(l->finger, tr("Use finger"), UI_PLAIN);
    ui_button(l->done, tr("Done"), UI_FILLED);
}

int annot_menu(void) {
    struct annot_menu_layout l = menu_layout();
    l.zone = (struct ui_rect){l.panel.x, l.panel.y - UI_SHADOW, l.panel.w + UI_SHADOW, l.panel.h + UI_SHADOW};
    uint32_t *under = ui_save(l.zone);
    draw_menu(&l);
    ui_show(l.zone);
    printf("menu des annotations : %s, épaisseur %d\n", annot_tool_name(), settings.thickness);
    fflush(stdout);
    int answer = -1, changed = 0;
    while (answer < 0) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_BUTTON && e.down) answer = 0;
        if (type == UI_PEN && e.button == 2) answer = 0; // un autre clic en haut : fermer
        if (type != UI_TAP) continue;
        struct ui_rect p = l.panel;
        if (!ui_inside(p, e.x, e.y) || ui_inside(l.done, e.x, e.y)) {
            answer = 0;
            break;
        }
        if (ui_inside(l.finger, e.x, e.y)) {
            answer = 1;
            break;
        }
        int before[3] = {settings.tool, settings.color, settings.thickness};
        for (int k = 0; k < 2; k++) {
            if (ui_inside(cell(p, l.tool_top, k, 2, LABEL), e.x, e.y)) settings.tool = k;
        }
        for (int k = 0; k < ANNOT_COLORS; k++) {
            if (ui_inside(cell(p, l.color_top, k, ANNOT_COLORS, LABEL), e.x, e.y)) settings.color = k;
        }
        for (int k = 0; k < ANNOT_THICKNESSES; k++) {
            if (ui_inside(cell(p, l.thickness_top, k, ANNOT_THICKNESSES, LABEL), e.x, e.y)) settings.thickness = k;
        }
        if (before[0] == settings.tool && before[1] == settings.color && before[2] == settings.thickness) continue;
        changed = 1;
        draw_menu(&l);
        ui_show((struct ui_rect){p.x, l.tool_top, p.w, 3 * ROW});
    }
    if (changed) store_save();
    printf("menu des annotations fermé : %s, épaisseur %d%s\n", annot_tool_name(), settings.thickness,
           answer ? ", au doigt" : "");
    fflush(stdout);
    ui_restore(l.zone, under);
    free(under);
    ui_show(l.zone);
    return answer;
}

// Le menu d'une annotation.
struct edit_layout {
    struct ui_rect panel, zone;
    int quote_top, quote_h, note_top, note_h, color_top;
    struct ui_rect remove, comment, done;
};

static struct edit_layout edit_layout(const struct mark *m) {
    struct edit_layout l;
    int width = UI_MODAL_WIDTH - 2 * UI_PAD;
    l.quote_h = m->kind == MARK_HIGHLIGHT ? 3 * (UI_TEXT_SMALL + UI_TEXT_SMALL / 3) : 0;
    int lines = 0;
    if (m->note[0]) {
        lines = ui_text_width(m->note, UI_TEXT, 1) / (width - 40) + 1;
        for (const char *c = m->note; *c; c++) lines += *c == '\n';
        if (lines > 5) lines = 5;
    }
    l.note_h = lines * (UI_TEXT + UI_TEXT / 3);
    int height = UI_PAD + UI_TEXT_TITLE + UI_GAP + (l.quote_h ? l.quote_h + UI_GAP : 0) + (l.note_h ? l.note_h + UI_GAP : 0) +
                 2 * ROW - UI_GAP + UI_PAD;
    l.panel = ui_modal_bottom_rect(height);
    l.zone = (struct ui_rect){l.panel.x, l.panel.y - UI_SHADOW, l.panel.w + UI_SHADOW, l.panel.h + UI_SHADOW};
    l.quote_top = l.panel.y + UI_PAD + UI_TEXT_TITLE + UI_GAP;
    l.note_top = l.quote_top + (l.quote_h ? l.quote_h + UI_GAP : 0);
    l.color_top = l.note_top + (l.note_h ? l.note_h + UI_GAP : 0);
    int bottom = l.color_top + ROW;
    l.remove = cell(l.panel, bottom, 0, 3, 0);
    l.comment = cell(l.panel, bottom, 1, 3, 0);
    l.done = cell(l.panel, bottom, 2, 3, 0);
    return l;
}

static void draw_edit(const struct edit_layout *l, const struct mark *m) {
    struct ui_rect p = l->panel;
    ui_modal_bottom(p);
    ui_modal_header(p, m->kind == MARK_HIGHLIGHT ? tr("Highlight") : tr("Drawing"), NULL, 0);
    int x = p.x + UI_PAD, w = p.w - 2 * UI_PAD;
    if (l->quote_h) {
        char quoted[420];
        snprintf(quoted, sizeof quoted, "« %s »", m->text);
        ui_text_wrap((struct ui_rect){x, l->quote_top, w, l->quote_h}, quoted, UI_TEXT_SMALL, 0, 3, BLACK);
    }
    if (l->note_h) ui_text_wrap((struct ui_rect){x, l->note_top, w, l->note_h}, m->note, UI_TEXT, 1, 5, BLACK);
    row_label(p, l->color_top, tr("Colour"));
    for (int k = 0; k < ANNOT_COLORS; k++) {
        swatch(cell(p, l->color_top, k, ANNOT_COLORS, LABEL), k, k == color_of(m->color), m->kind == MARK_DRAWING);
    }
    ui_button(l->remove, tr("Delete"), UI_PLAIN);
    ui_button(l->comment, m->note[0] ? tr("Edit comment") : tr("Comment"), UI_PLAIN);
    ui_button(l->done, tr("Done"), UI_FILLED);
}

int annot_edit(const struct annot_view *v, int i, const struct book *b, struct ui_rect *redraw) {
    struct mark *m = &marks[i];
    struct ui_rect before = mark_rect(v, m);
    struct edit_layout l = edit_layout(m);
    draw_edit(&l, m);
    ui_show(l.zone);
    printf("annotation touchée : %s « %.40s »\n", m->kind == MARK_HIGHLIGHT ? "surlignage" : "dessin", m->text);
    fflush(stdout);
    int changed = 0, deleted = 0, again = 0;
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_BUTTON && e.down) break;
        if (type != UI_TAP) continue;
        if (!ui_inside(l.panel, e.x, e.y) || ui_inside(l.done, e.x, e.y)) break;
        if (ui_inside(l.remove, e.x, e.y)) {
            deleted = 1;
            break;
        }
        if (ui_inside(l.comment, e.x, e.y)) {
            char note[sizeof m->note];
            snprintf(note, sizeof note, "%s", m->note);
            if (ui_keyboard("Comment", note, sizeof note) && strcmp(note, m->note)) {
                snprintf(m->note, sizeof m->note, "%s", note);
                changed = 1;
                printf("commentaire : « %.60s »\n", m->note);
            }
            again = 1; // le menu revient, à la hauteur du nouveau commentaire
            break;
        }
        for (int k = 0; k < ANNOT_COLORS; k++) {
            if (!ui_inside(cell(l.panel, l.color_top, k, ANNOT_COLORS, LABEL), e.x, e.y) || k == m->color) continue;
            m->color = k;
            changed = 1;
            printf("annotation en %s\n", colors[k].name);
            draw_edit(&l, m);
            ui_show((struct ui_rect){l.panel.x, l.color_top, l.panel.w, UI_BUTTON_HEIGHT});
        }
    }
    if (deleted) {
        printf("annotation supprimée\n");
        marks_delete(i);
        changed = 1;
    }
    if (changed) marks_save(b);
    fflush(stdout);
    *redraw = ui_union(l.zone, deleted ? before : ui_union(before, mark_rect(v, m)));
    return again;
}

struct ui_rect annot_spoken(const struct annot_view *v, int unit, int from, int to, int paint) {
    struct ui_rect all = {0, 0, 0, 0};
    if (!v->pix || unit != doc_unit(v->loc)) return all;
    const struct doc_text *t = doc_text(v->loc);
    if (to <= t->first || from >= t->end) return all;
    for (int line = 0; line < line_count(t); line++) {
        fz_rect box;
        if (!line_box(t, line, from, to, &box)) continue;
        struct ui_rect band = {to_x(v, box.x0) - 4, to_y(v, box.y0) - 2, 0, 0};
        band.w = to_x(v, box.x1) + 4 - band.x, band.h = to_y(v, box.y1) + 2 - band.y;
        band = clip(band, v->area);
        if (paint) tint(band, RGB(205, 205, 205)); // un gris clair : le texte reste net, en couleur comme en gris
        if (!all.w) all = band;
        else {
            int x1 = all.x + all.w > band.x + band.w ? all.x + all.w : band.x + band.w;
            int y1 = all.y + all.h > band.y + band.h ? all.y + all.h : band.y + band.h;
            all.x = all.x < band.x ? all.x : band.x, all.y = all.y < band.y ? all.y : band.y;
            all.w = x1 - all.x, all.h = y1 - all.y;
        }
    }
    return all;
}
