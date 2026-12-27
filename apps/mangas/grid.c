#include "grid.h"

#include <stdio.h>

#include "draw.h"
#include "timing.h"

#define TITLE_GAP 12  // entre la couverture et le titre
#define ROW_GAP UI_GAP  // entre deux rangées
#define BADGE 30      // le rayon de la pastille

static int bottom(const struct grid *g) {
    return g->bottom ? g->bottom : screen.height - UI_PAGER_HEIGHT;
}

// Une tuile : la couverture et le titre.
static struct ui_rect grid_tile(const struct grid *g, int i) {
    int width = (screen.width - 2 * UI_MARGIN - (GRID_COLUMNS - 1) * UI_GAP) / GRID_COLUMNS;
    int height = (bottom(g) - g->top) / (g->rows ? g->rows : GRID_ROWS);
    return (struct ui_rect){UI_MARGIN + (i % GRID_COLUMNS) * (width + UI_GAP), g->top + (i / GRID_COLUMNS) * height,
                            width, height - ROW_GAP};
}

// La couverture : en hauteur comme un livre (2:3), la plus grande possible dans la tuile.
// Les colonnes sont réparties sur la largeur : la première au bord gauche, la dernière au bord droit.
static struct ui_rect cover_rect(const struct grid *g, int i) {
    struct ui_rect t = grid_tile(g, i);
    int height = t.h - TITLE_GAP - UI_TEXT_SMALL, width = height * 2 / 3;
    if (width > t.w) {
        width = t.w;
        height = width * 3 / 2;
    }
    int x = UI_MARGIN + (i % GRID_COLUMNS) * (screen.width - 2 * UI_MARGIN - width) / (GRID_COLUMNS - 1);
    return (struct ui_rect){x, t.y, width, height};
}

static void draw_badge(const struct grid *g, int i) {
    if (g->badges[i] <= 0) return;
    struct ui_rect c = cover_rect(g, i);
    char text[8];
    snprintf(text, sizeof text, g->badges[i] > 99 ? "99+" : "%d", g->badges[i]);
    int width = ui_text_width(text, UI_TEXT_SMALL - 6, 1) + 28;
    if (width < 2 * BADGE) width = 2 * BADGE;
    struct ui_rect b = {c.x + c.w - width - 10, c.y + 10, width, 2 * BADGE};
    ui_fill_round(ui_inset(b, -3), BADGE + 3, WHITE);
    ui_fill_round(b, BADGE, BLACK);
    ui_text_center(b, text, UI_TEXT_SMALL - 6, 1, WHITE);
}

// La tuile i : la couverture (si path) ou un cadre avec le titre, et le titre dessous.
static void draw_tile(struct grid *g, int i, const char *path) {
    struct ui_rect t = grid_tile(g, i), c = cover_rect(g, i);
    ui_fill(ui_inset(t, -8), WHITE);
    draw_cover(c, path, path ? NULL : g->series[i]->title);
    g->covered[i] = path != NULL;
    draw_badge(g, i);
    ui_text_fit(c.x, c.y + c.h + TITLE_GAP, c.w, g->series[i]->title, UI_TEXT_SMALL, 0, BLACK);
    ui_pressable_cover(t, c);
}

void grid_draw(struct grid *g, int budget_ms) {
    long start = now_ms();
    ui_fill((struct ui_rect){0, g->top, screen.width, bottom(g) - g->top}, WHITE);
    for (int i = 0; i < g->count; i++) {
        char path[700];
        int found = now_ms() - start < budget_ms && g->sources[i] &&
                    g->sources[i]->cover(g->series[i], path, sizeof path) == 0;
        draw_tile(g, i, found ? path : NULL);
    }
}

int grid_load_covers(struct grid *g) {
    for (int i = 0; i < g->count; i++) {
        if (g->covered[i] || !g->sources[i]) continue;
        if (ui_pending()) return 1;
        char path[700];
        if (g->sources[i]->cover(g->series[i], path, sizeof path) == 0) {
            draw_tile(g, i, path);
            ui_show(ui_inset(grid_tile(g, i), -8));
        } else {
            g->covered[i] = 1; // pas de couverture : le cadre avec le titre reste
        }
    }
    return 0;
}

int grid_hit(const struct grid *g, int x, int y) {
    for (int i = 0; i < g->count; i++) {
        if (ui_inside(grid_tile(g, i), x, y)) return i;
    }
    return -1;
}
