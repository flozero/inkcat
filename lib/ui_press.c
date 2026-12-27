#include "ui_press.h"

#include <stdlib.h>
#include <string.h>

#define ZONES 128
#define FRAME 6 // l'épaisseur du cadre d'une couverture
#define COVER -1 // zone.radius : un cadre au lieu du noir

struct zone {
    struct ui_rect touch, look; // où se pose le doigt, ce qui change
    int radius;
};
static struct zones {
    int count, first; // first : la première de la fenêtre ouverte (0 : pas de fenêtre)
    struct zone list[ZONES];
} zones;

static int held;               // un élément est enfoncé
static struct ui_rect look;    // lequel
static uint32_t *under;        // ses pixels d'avant
static struct ui_rect to_show; // relâché en mémoire, pas encore à l'écran (w 0 : rien)

static int contains(struct ui_rect r, struct ui_rect inner) {
    return inner.x >= r.x && inner.y >= r.y && inner.x + inner.w <= r.x + r.w && inner.y + inner.h <= r.y + r.h;
}

// ---------------------------------------------------------------------------
// Les zones
// ---------------------------------------------------------------------------

static void add(struct ui_rect touch, struct ui_rect shown, int radius) {
    int i = zones.first;
    while (i < zones.count && memcmp(&zones.list[i].touch, &touch, sizeof touch)) i++;
    if (i == ZONES) return;
    if (i == zones.count) zones.count++;
    zones.list[i] = (struct zone){touch, ui_clip(shown), radius};
}

void ui_pressable(struct ui_rect r, int radius) {
    add(r, r, radius);
}

void ui_pressable_as(struct ui_rect touch, struct ui_rect shown, int radius) {
    add(touch, shown, radius);
}

void ui_pressable_row(struct ui_rect r) {
    add(r, (struct ui_rect){r.x - UI_GAP / 2, r.y, r.w + UI_GAP, r.h - UI_HAIRLINE}, UI_RADIUS);
}

void ui_pressable_cover(struct ui_rect touch, struct ui_rect cover) {
    add(touch, ui_inset(cover, -FRAME - 2), COVER);
}

void ui_pressable_none(void) {
    zones.count = zones.first = 0;
    held = 0;
    to_show.w = 0;
    free(under);
    under = NULL;
}

void ui_press_forget(struct ui_rect r) {
    if (held && ui_overlap(r, look)) ui_press_release();
    int kept = zones.first;
    for (int i = zones.first; i < zones.count; i++) {
        if (!contains(r, zones.list[i].touch)) zones.list[kept++] = zones.list[i];
    }
    zones.count = kept;
}

void ui_press_modal(struct ui_rect area) {
    ui_press_forget(area); // la même fenêtre, redessinée
    zones.first = zones.count;
}

size_t ui_press_size(void) {
    return sizeof zones;
}

void ui_press_save(void *copy) {
    memcpy(copy, &zones, sizeof zones);
}

void ui_press_restore(const void *copy) {
    memcpy(&zones, copy, sizeof zones);
}

// ---------------------------------------------------------------------------
// Le doigt
// ---------------------------------------------------------------------------

// La plus petite zone sous le doigt : l'icône d'une ligne avant la ligne.
static const struct zone *find(int x, int y) {
    const struct zone *found = NULL;
    for (int i = zones.first; i < zones.count; i++) {
        const struct zone *z = &zones.list[i];
        if (!ui_inside(z->touch, x, y)) continue;
        if (!found || (long)z->touch.w * z->touch.h < (long)found->touch.w * found->touch.h) found = z;
    }
    return found;
}

static void press(int x, int y) {
    const struct zone *z = find(x, y);
    if (!z || z->look.w <= 0 || z->look.h <= 0) return;
    ui_press_flush();
    look = z->look;
    under = ui_save(look);
    if (!under) return;
    if (z->radius == COVER) ui_frame(look, FRAME, BLACK);
    else ui_invert_round(look, z->radius);
    held = 1;
    ui_show_fast(look);
}

void ui_press_release(void) {
    if (!held) return;
    held = 0;
    for (int y = 0; y < look.h; y++) {
        memcpy(&screen.pixels[(size_t)(look.y + y) * screen.pixels_per_line + look.x], &under[(size_t)y * look.w], look.w * 4);
    }
    free(under);
    under = NULL;
    to_show = look;
}

void ui_press_event(const struct ui_event *e) {
    int dx = e->x - e->start_x, dy = e->y - e->start_y;
    if (e->type == UI_DOWN) press(e->x, e->y);
    else if (e->type != UI_MOVE || dx * dx + dy * dy > UI_TAP_SLOP * UI_TAP_SLOP) ui_press_release();
}

int ui_press_held(void) {
    return held;
}

void ui_press_flush(void) {
    if (!held && to_show.w > 0) ui_show(to_show); // ui_press_shown l'oublie
}

void ui_press_shown(struct ui_rect r) {
    if (contains(r, to_show)) to_show.w = 0;
}
