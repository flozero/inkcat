#include "place_icon.h"

#include "ui.h"

void download_icon(int cx, int cy, uint32_t ink) {
    ui_line(cx, cy - 20, cx, cy + 2, UI_STROKE, ink);
    int head[] = {cx - 11, cy, cx + 11, cy, cx, cy + 12};
    ui_polygon(head, 3, ink);
    ui_line(cx - 20, cy + 10, cx - 20, cy + 20, UI_STROKE, ink);
    ui_line(cx - 20, cy + 20, cx + 20, cy + 20, UI_STROKE, ink);
    ui_line(cx + 20, cy + 20, cx + 20, cy + 10, UI_STROKE, ink);
}

void delete_icon(int cx, int cy, uint32_t ink) {
    ui_line(cx - 20, cy - 14, cx + 20, cy - 14, UI_STROKE, ink);
    ui_line(cx - 7, cy - 21, cx + 7, cy - 21, UI_STROKE, ink);
    ui_line(cx - 15, cy - 14, cx - 12, cy + 22, UI_STROKE, ink);
    ui_line(cx - 12, cy + 22, cx + 12, cy + 22, UI_STROKE, ink);
    ui_line(cx + 12, cy + 22, cx + 15, cy - 14, UI_STROKE, ink);
    ui_line(cx - 4, cy - 5, cx - 4, cy + 13, UI_STROKE, ink);
    ui_line(cx + 4, cy - 5, cx + 4, cy + 13, UI_STROKE, ink);
}

// Dans le cloud : un nuage d'où descend une flèche ; waiting : trois points, le serveur ne l'a pas encore.
static void cloud_icon(int cx, int cy, int waiting, uint32_t ink) {
    ui_arc(cx - 15, cy - 2, 10, UI_STROKE, 90, 270, ink);
    ui_arc(cx - 2, cy - 8, 14, UI_STROKE, 20, 170, ink);
    ui_arc(cx + 16, cy - 1, 9, UI_STROKE, -90, 100, ink);
    ui_line(cx - 15, cy + 8, cx - 9, cy + 8, UI_STROKE, ink);
    ui_line(cx + 9, cy + 8, cx + 16, cy + 8, UI_STROKE, ink);
    if (waiting) {
        for (int k = -1; k <= 1; k++) ui_fill_round((struct ui_rect){cx + 12 * k - 4, cy + 16, 8, 8}, 4, ink);
        return;
    }
    ui_line(cx, cy - 4, cx, cy + 14, UI_STROKE, ink);
    int head[] = {cx - 10, cy + 13, cx + 10, cy + 13, cx, cy + 24};
    ui_polygon(head, 3, ink);
}

void place_icon(int cx, int cy, int on_device, int cloud, uint32_t ink, uint32_t paper) {
    if (on_device) ui_fill_round((struct ui_rect){cx - 36, cy - 36, 72, 72}, UI_RADIUS, ink);
    uint32_t icon = on_device ? paper : ink;
    if (cloud >= CLOUD_WAITING) cloud_icon(cx, cy, cloud == CLOUD_WAITING, icon);
    else download_icon(cx, cy, icon);
}
