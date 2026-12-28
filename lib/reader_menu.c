#include "reader_menu.h"

#include <stdio.h>

#include "lang.h"
#include "screen.h"

#define PADDING UI_PAD
#define ROW (UI_BUTTON_HEIGHT + UI_GAP)
#define LABEL 160  // la colonne des étiquettes (« Zoom »), devant les boutons de chaque réglage
#define HEADER (UI_TEXT_TITLE + 8 + UI_TEXT_SMALL) // le titre et la ligne d'information

const int zoom_steps[ZOOMS] = {25, 50, 100, 150};
const char *const view_names[VIEWS] = {"Fit page", "Fill width"};
const char *const layout_names[LAYOUTS] = {"Original", "Reflow"};

// Les boutons des mangas, par deux.
static const struct reader_menu_item manga_items[] = {
    {"Previous chapter", READER_MENU_PREVIOUS},
    {"Next chapter", READER_MENU_NEXT},
    {"Series", READER_MENU_BACK},
};

// Les lignes de réglages, dans l'ordre ; celles dont le lecteur n'a pas besoin sont sautées.
enum { ROW_SIZE, ROW_SPACING, ROW_ZOOM, ROW_VIEW, ROW_LAYOUT, SETTING_ROWS };

static const struct reader_menu_item *items(const struct reader_menu *m, int *count) {
    int n = 0;
    while (n < READER_MENU_ITEMS && m->items[n].label) n++;
    if (n == 0) {
        *count = sizeof manga_items / sizeof manga_items[0];
        return manga_items;
    }
    *count = n;
    return m->items;
}

static int has_row(const struct reader_menu *m, int kind) {
    switch (kind) {
    case ROW_SIZE: return m->sizes > 0;
    case ROW_SPACING: return m->spacings > 0;
    case ROW_VIEW: return !m->no_view;
    case ROW_LAYOUT: return m->layouts > 0;
    default: return 1;
    }
}

// La ligne (à l'écran, en partant de 0) de ce réglage, -1 s'il n'est pas montré.
static int row_of(const struct reader_menu *m, int kind) {
    if (!has_row(m, kind)) return -1;
    int row = 0;
    for (int k = 0; k < kind; k++) row += has_row(m, k);
    return row;
}

static int setting_rows(const struct reader_menu *m) {
    int n = 0;
    for (int k = 0; k < SETTING_ROWS; k++) n += has_row(m, k);
    return n;
}

static int rows(const struct reader_menu *m) {
    int count;
    items(m, &count);
    return setting_rows(m) + (count + 1) / 2;
}

// Entre les réglages et les boutons du bas : un trait fin, avec UI_GAP de plus.
static int separator(const struct reader_menu *m) {
    return setting_rows(m) > 0 ? UI_GAP : 0;
}

static struct ui_rect panel(const struct reader_menu *m) {
    int height = PADDING + HEADER + UI_GAP + rows(m) * ROW - UI_GAP + separator(m) + PADDING;
    return ui_modal_bottom_rect(height); // une fenêtre posée en bas, comme le clavier
}

// Le haut de la ligne row (les réglages, puis les boutons du bas après le trait).
static int row_top(const struct reader_menu *m, int row) {
    int top = panel(m).y + PADDING + HEADER + UI_GAP + row * ROW;
    return row >= setting_rows(m) ? top + separator(m) : top;
}

// Le bouton index de count, à la ligne row, après une étiquette de label pixels.
static struct ui_rect button(const struct reader_menu *m, int row, int index, int count, int label) {
    struct ui_rect p = panel(m);
    int left = p.x + PADDING + label, top = row_top(m, row);
    int width = (p.x + p.w - PADDING - left - (count - 1) * UI_GAP) / count;
    return (struct ui_rect){left + index * (width + UI_GAP), top, width, UI_BUTTON_HEIGHT};
}

// Le bouton k de la partie basse (deux par ligne).
static struct ui_rect item_button(const struct reader_menu *m, int k) {
    return button(m, setting_rows(m) + k / 2, k % 2, 2, 0);
}

static int enabled(const struct reader_menu *m, int action) {
    if (action == READER_MENU_PREVIOUS) return m->previous;
    if (action == READER_MENU_NEXT) return m->next;
    return 1;
}

// L'étiquette d'une ligne (« Zoom »), à gauche de ses boutons.
static void label(const struct reader_menu *m, int row, const char *text) {
    struct ui_rect first = button(m, row, 0, 1, LABEL);
    ui_text(panel(m).x + PADDING, first.y + (first.h - UI_TEXT) / 2, text, UI_TEXT, 1, BLACK);
}

// Un bouton de taille de texte : un « A », de plus en plus grand.
static void size_button(struct ui_rect r, int k, int count, int chosen) {
    ui_option(r, NULL, chosen);
    int size = 28 + k * (r.h - 28 - 32) / (count > 1 ? count - 1 : 1);
    ui_text_center(r, "A", size, 1, chosen ? WHITE : BLACK);
}

// Un bouton d'interligne : trois traits, plus ou moins écartés.
static void spacing_button(struct ui_rect r, int k, int chosen) {
    ui_option(r, NULL, chosen);
    uint32_t ink = chosen ? WHITE : BLACK;
    int gap = 10 + k * 6, width = UI_ICON, cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    for (int line = -1; line <= 1; line++) {
        ui_line(cx - width / 2, cy + line * gap, cx + width / 2, cy + line * gap, UI_STROKE, ink);
    }
}

struct ui_rect reader_menu_draw(const struct reader_menu *m) {
    struct ui_rect p = panel(m);
    struct ui_rect area = ui_modal_bottom(p);
    ui_modal_header(p, m->title, m->info, 0);
    int row;
    if ((row = row_of(m, ROW_SIZE)) >= 0) {
        label(m, row, tr("Text"));
        for (int k = 0; k < m->sizes; k++) size_button(button(m, row, k, m->sizes, LABEL), k, m->sizes, k == m->size);
    }
    if ((row = row_of(m, ROW_SPACING)) >= 0) {
        label(m, row, tr("Lines"));
        for (int k = 0; k < m->spacings; k++) spacing_button(button(m, row, k, m->spacings, LABEL), k, k == m->spacing);
    }
    row = row_of(m, ROW_ZOOM);
    label(m, row, tr("Zoom"));
    for (int z = 0; z < ZOOMS; z++) {
        char text[16];
        snprintf(text, sizeof text, "%d%%", zoom_steps[z]);
        ui_option(button(m, row, z, ZOOMS, LABEL), text, zoom_steps[z] == m->zoom);
    }
    if ((row = row_of(m, ROW_VIEW)) >= 0) {
        label(m, row, tr("Page"));
        for (int v = 0; v < VIEWS; v++) ui_option(button(m, row, v, VIEWS, LABEL), tr(view_names[v]), v == m->view);
    }
    if ((row = row_of(m, ROW_LAYOUT)) >= 0) {
        label(m, row, tr("Layout"));
        for (int k = 0; k < LAYOUTS; k++) ui_option(button(m, row, k, LAYOUTS, LABEL), tr(layout_names[k]), k == m->layout);
    }
    if (separator(m)) {
        int y = row_top(m, setting_rows(m)) - UI_GAP - UI_HAIRLINE / 2;
        ui_fill((struct ui_rect){p.x + PADDING, y, p.w - 2 * PADDING, UI_HAIRLINE}, BLACK);
    }
    int count;
    const struct reader_menu_item *list = items(m, &count);
    for (int k = 0; k < count; k++) {
        ui_button(item_button(m, k), tr(list[k].label), enabled(m, list[k].action) ? UI_PLAIN : UI_DISABLED);
    }
    return area;
}

int reader_menu_tap(struct reader_menu *m, int x, int y) {
    if (!ui_inside(panel(m), x, y)) return READER_MENU_CLOSE;
    int row = row_of(m, ROW_SIZE);
    for (int k = 0; row >= 0 && k < m->sizes; k++) {
        if (ui_inside(button(m, row, k, m->sizes, LABEL), x, y)) {
            m->size = k;
            return READER_MENU_SIZE;
        }
    }
    row = row_of(m, ROW_SPACING);
    for (int k = 0; row >= 0 && k < m->spacings; k++) {
        if (ui_inside(button(m, row, k, m->spacings, LABEL), x, y)) {
            m->spacing = k;
            return READER_MENU_SPACING;
        }
    }
    row = row_of(m, ROW_ZOOM);
    for (int z = 0; z < ZOOMS; z++) {
        if (ui_inside(button(m, row, z, ZOOMS, LABEL), x, y)) {
            m->zoom = zoom_steps[z];
            return READER_MENU_ZOOM;
        }
    }
    row = row_of(m, ROW_VIEW);
    for (int v = 0; row >= 0 && v < VIEWS; v++) {
        if (ui_inside(button(m, row, v, VIEWS, LABEL), x, y)) {
            m->view = v;
            return READER_MENU_VIEW;
        }
    }
    row = row_of(m, ROW_LAYOUT);
    for (int k = 0; row >= 0 && k < m->layouts; k++) {
        if (ui_inside(button(m, row, k, LAYOUTS, LABEL), x, y)) {
            m->layout = k;
            return READER_MENU_LAYOUT;
        }
    }
    int count;
    const struct reader_menu_item *list = items(m, &count);
    for (int k = 0; k < count; k++) {
        if (ui_inside(item_button(m, k), x, y)) return enabled(m, list[k].action) ? list[k].action : READER_MENU_NOTHING;
    }
    return READER_MENU_NOTHING;
}
