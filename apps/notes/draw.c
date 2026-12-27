#include "draw.h"

#include <math.h>

#include "screen.h"

#define LINE_GAP 80 // les lignes du modèle « Lined »
#define GRID_GAP 64 // les carreaux du modèle « Grid »

struct target target_screen(int top) {
    return (struct target){screen.pixels + (size_t)top * screen.pixels_per_line, screen.pixels_per_line,
                           screen.width, screen.height - top, 1};
}

// La zone clip (page) en pixels de la cible, coupée aux bords : *x0..*x1, *y0..*y1 exclus.
static void clip_pixels(const struct target *t, struct ui_rect clip, int *x0, int *y0, int *x1, int *y1) {
    *x0 = (int)floorf(clip.x * t->scale), *y0 = (int)floorf(clip.y * t->scale);
    *x1 = (int)ceilf((clip.x + clip.w) * t->scale), *y1 = (int)ceilf((clip.y + clip.h) * t->scale);
    if (*x0 < 0) *x0 = 0;
    if (*y0 < 0) *y0 = 0;
    if (*x1 > t->width) *x1 = t->width;
    if (*y1 > t->height) *y1 = t->height;
}

static void fill(const struct target *t, int x0, int y0, int x1, int y1, uint32_t color) {
    for (int y = y0; y < y1; y++) {
        uint32_t *row = t->pixels + (size_t)y * t->stride;
        for (int x = x0; x < x1; x++) row[x] = color;
    }
}

// Comment peindre un trait : l'encre, le surligneur, ou le surligneur en train de s'écrire (une trame).
enum { PAINT_INK, PAINT_HIGHLIGHT, PAINT_PREVIEW };
static int paint = PAINT_INK;

static inline void plot(uint32_t *pixel, int x, int y) {
    if (paint == PAINT_INK) *pixel = BLACK;
    else if (paint == PAINT_HIGHLIGHT) *pixel = HIGHLIGHT_COLOR;
    else if (*pixel == WHITE && ((x + 2 * y) & 3) == 0) *pixel = BLACK; // la trame, pas sur l'encre
}

// Un segment épais aux bouts ronds (de a à b, en pixels de la cible), coupé à la zone x0..x1, y0..y1.
static void capsule(const struct target *t, float ax, float ay, float bx, float by, float half, int x0, int y0,
                    int x1, int y1) {
    int left = (int)floorf(fminf(ax, bx) - half), right = (int)ceilf(fmaxf(ax, bx) + half);
    int top = (int)floorf(fminf(ay, by) - half), bottom = (int)ceilf(fmaxf(ay, by) + half);
    if (left < x0) left = x0;
    if (top < y0) top = y0;
    if (right >= x1) right = x1 - 1;
    if (bottom >= y1) bottom = y1 - 1;
    float dx = bx - ax, dy = by - ay, length2 = dx * dx + dy * dy, half2 = half * half;
    for (int y = top; y <= bottom; y++) {
        uint32_t *row = t->pixels + (size_t)y * t->stride;
        float py = y + 0.5f;
        for (int x = left; x <= right; x++) {
            // La distance du centre du pixel au segment.
            float px = x + 0.5f;
            float k = length2 > 0 ? ((px - ax) * dx + (py - ay) * dy) / length2 : 0;
            if (k < 0) k = 0;
            if (k > 1) k = 1;
            float ex = ax + k * dx - px, ey = ay + k * dy - py;
            if (ex * ex + ey * ey <= half2) plot(&row[x], x, y);
        }
    }
}

// La moitié de l'épaisseur du trait à son point i, dans la cible (au moins un demi-pixel : toujours
// visible). Au stylet, elle suit la pression de chaque point.
static float half_at(const struct target *t, const struct stroke *s, int i) {
    float half = s->width * s->points[i].size / 100.0f * t->scale / 2;
    return half < 0.6f ? 0.6f : half;
}

// La moitié de l'épaisseur au milieu des points i - 1 et i (au point 0 pour i = 0).
static float half_middle(const struct target *t, const struct stroke *s, int i) {
    return i == 0 ? half_at(t, s, 0) : (half_at(t, s, i - 1) + half_at(t, s, i)) / 2;
}

// Le milieu des points i - 1 et i (le point 0 lui-même pour i = 0).
static void middle(const struct stroke *s, int i, float *x, float *y) {
    if (i == 0) {
        *x = s->points[0].x, *y = s->points[0].y;
        return;
    }
    *x = (s->points[i - 1].x + s->points[i].x) / 2.0f;
    *y = (s->points[i - 1].y + s->points[i].y) / 2.0f;
}

// Une courbe de (ax, ay) à (bx, by) guidée par (cx, cy), en petits segments (coordonnées de la page),
// l'épaisseur passant de half_a à half_b.
static void curve(const struct target *t, float ax, float ay, float cx, float cy, float bx, float by, float half_a,
                  float half_b, int x0, int y0, int x1, int y1) {
    float s = t->scale;
    float length = hypotf(cx - ax, cy - ay) + hypotf(bx - cx, by - cy);
    int steps = (int)(length * s / 3) + 1; // un segment tous les 3 pixels
    float px = ax, py = ay;
    for (int i = 1; i <= steps; i++) {
        float k = (float)i / steps, u = 1 - k;
        float qx = u * u * ax + 2 * u * k * cx + k * k * bx, qy = u * u * ay + 2 * u * k * cy + k * k * by;
        float half = half_a + (half_b - half_a) * (k - 0.5f / steps); // au milieu du segment
        capsule(t, px * s, py * s, qx * s, qy * s, half, x0, y0, x1, y1);
        px = qx, py = qy;
    }
}

// Le morceau i du trait : du milieu (i - 1, i - 2) au milieu (i, i - 1), guidé par le point i - 1.
// Le morceau 0 : un point rond.
static void piece(const struct target *t, const struct stroke *s, int i, int x0, int y0, int x1, int y1) {
    float ax, ay, bx, by;
    if (i == 0) {
        float x = s->points[0].x * t->scale, y = s->points[0].y * t->scale;
        capsule(t, x, y, x, y, half_at(t, s, 0), x0, y0, x1, y1);
        return;
    }
    middle(s, i - 1, &ax, &ay);
    middle(s, i, &bx, &by);
    curve(t, ax, ay, s->points[i - 1].x, s->points[i - 1].y, bx, by, half_middle(t, s, i - 1), half_middle(t, s, i),
          x0, y0, x1, y1);
}

// Le bout : du dernier milieu au dernier point, tout droit.
static void tip(const struct target *t, const struct stroke *s, int x0, int y0, int x1, int y1) {
    int n = s->count;
    if (n < 2) return;
    float ax, ay;
    middle(s, n - 1, &ax, &ay);
    float half = (half_middle(t, s, n - 1) + half_at(t, s, n - 1)) / 2;
    capsule(t, ax * t->scale, ay * t->scale, s->points[n - 1].x * t->scale, s->points[n - 1].y * t->scale, half, x0,
            y0, x1, y1);
}

// Le trait en entier, coupé à clip.
static void draw_stroke(const struct target *t, const struct stroke *s, struct ui_rect clip) {
    if (s->count == 0 || !ui_overlap(s->box, clip)) return;
    int x0, y0, x1, y1;
    clip_pixels(t, clip, &x0, &y0, &x1, &y1);
    paint = s->highlight ? PAINT_HIGHLIGHT : PAINT_INK;
    for (int i = 0; i < s->count; i++) piece(t, s, i, x0, y0, x1, y1);
    tip(t, s, x0, y0, x1, y1);
    paint = PAINT_INK;
}

struct ui_rect draw_stroke_piece(const struct target *t, const struct stroke *s, int i) {
    struct ui_rect all = {0, 0, PAGE_WIDTH, PAGE_HEIGHT};
    int x0, y0, x1, y1;
    clip_pixels(t, all, &x0, &y0, &x1, &y1);
    paint = s->highlight ? PAINT_PREVIEW : PAINT_INK;
    piece(t, s, i, x0, y0, x1, y1);
    tip(t, s, x0, y0, x1, y1);
    paint = PAINT_INK;
    // La zone : les points i - 2 à i, avec l'épaisseur.
    struct ui_rect r = {0, 0, 0, 0};
    for (int j = i - 2; j <= i; j++) {
        if (j < 0) continue;
        int pad = s->width * s->points[j].size / 200 + 3;
        r = ui_union(r, (struct ui_rect){s->points[j].x - pad, s->points[j].y - pad, 2 * pad + 1, 2 * pad + 1});
    }
    return r;
}

// Une ligne horizontale du modèle, d'épaisseur h, coupée à la zone.
static void rule(const struct target *t, int y, int h, int x0, int y0, int x1, int y1) {
    int a = y > y0 ? y : y0, b = y + h < y1 ? y + h : y1;
    if (a < b) fill(t, x0, a, x1, b, BLACK);
}

// Le modèle : des lignes, ou des carreaux, en traits fins.
static void draw_template(const struct target *t, int template, int x0, int y0, int x1, int y1) {
    float s = t->scale;
    if (template == TEMPLATE_LINED) {
        for (int line = 2 * LINE_GAP; line < PAGE_HEIGHT; line += LINE_GAP) {
            rule(t, (int)(line * s), s < 0.5f ? 1 : 2, x0, y0, x1, y1);
        }
    } else if (template == TEMPLATE_GRID) {
        for (int line = GRID_GAP; line < PAGE_HEIGHT; line += GRID_GAP) rule(t, (int)(line * s), 1, x0, y0, x1, y1);
        for (int line = (PAGE_WIDTH % GRID_GAP) / 2; line < PAGE_WIDTH; line += GRID_GAP) {
            int x = (int)(line * s);
            if (x >= x0 && x < x1) fill(t, x, y0, x + 1, y1, BLACK);
        }
    }
}

void draw_page(const struct target *t, const struct page *p, struct ui_rect clip) {
    int x0, y0, x1, y1;
    clip_pixels(t, clip, &x0, &y0, &x1, &y1);
    if (x0 >= x1 || y0 >= y1) return;
    fill(t, x0, y0, x1, y1, WHITE);
    draw_template(t, p->template, x0, y0, x1, y1);
    // Le surligneur d'abord : l'encre passe par-dessus.
    for (int pass = 1; pass >= 0; pass--) {
        for (int i = 0; i < p->count; i++) {
            const struct stroke *s = &p->strokes[i];
            if (!s->erased && s->highlight == pass) draw_stroke(t, s, clip);
        }
    }
}
