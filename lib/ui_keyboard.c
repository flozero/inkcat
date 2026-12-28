// Le clavier et le pavé numérique (lib/ui.h : ui_keyboard, ui_number_pad).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "screen.h"
#include "lang.h"
#include "ui.h"

// ---------------------------------------------------------------------------
// Clavier QWERTY, ou AZERTY en français (tous les accents sur la page « 123 »)
// ---------------------------------------------------------------------------

enum { KEY_CHAR, KEY_SHIFT, KEY_ERASE, KEY_LAYER, KEY_SPACE, KEY_OK };
struct key {
    const char *label; // le texte ajouté (KEY_CHAR) ou affiché
    int units;         // la largeur, en dixièmes de touche (une rangée = 100)
    int kind;
};
#define C(s) {s, 10, KEY_CHAR}
#define ROWS 4
static const struct key qwerty[ROWS][11] = {
    {C("q"), C("w"), C("e"), C("r"), C("t"), C("y"), C("u"), C("i"), C("o"), C("p")},
    {C("a"), C("s"), C("d"), C("f"), C("g"), C("h"), C("j"), C("k"), C("l"), C("'")},
    {{"", 15, KEY_SHIFT}, C("z"), C("x"), C("c"), C("v"), C("b"), C("n"), C("m"), {"", 15, KEY_ERASE}},
    {{"123", 15, KEY_LAYER}, C(","), {"space", 50, KEY_SPACE}, C("."), {"OK", 15, KEY_OK}},
};
static const struct key azerty[ROWS][11] = {
    {C("a"), C("z"), C("e"), C("r"), C("t"), C("y"), C("u"), C("i"), C("o"), C("p")},
    {C("q"), C("s"), C("d"), C("f"), C("g"), C("h"), C("j"), C("k"), C("l"), C("m")},
    {{"", 15, KEY_SHIFT}, C("w"), C("x"), C("c"), C("v"), C("b"), C("n"), C("'"), {"", 15, KEY_ERASE}},
    {{"123", 15, KEY_LAYER}, C("é"), C("è"), C("à"), {"space", 30, KEY_SPACE}, C("."), {"OK", 15, KEY_OK}},
};
static const struct key symbols[ROWS][11] = {
    {C("1"), C("2"), C("3"), C("4"), C("5"), C("6"), C("7"), C("8"), C("9"), C("0")},
    {C("-"), C("/"), C(":"), C(";"), C("("), C(")"), C("&"), C("@"), C("?"), C("!")},
    {C("à"), C("â"), C("ç"), C("é"), C("è"), C("ê"), C("î"), C("ô"), C("ù"), {"", 10, KEY_ERASE}},
    {{"abc", 15, KEY_LAYER}, C(","), {"space", 50, KEY_SPACE}, C("."), {"OK", 15, KEY_OK}},
};
#undef C

#define KEY_ROW 128      // la hauteur d'une rangée (touche + espace)
#define KEY_INSET 6      // une touche est plus petite que sa place de 2 × 6 pixels (l'écart entre deux touches)
#define FIELD_HEIGHT UI_TOUCH
#define HEADER (UI_PAD + UI_TEXT_TITLE + UI_GAP / 2) // la question et « Cancel », en haut du clavier ou du pavé

// Le clavier et le pavé : des fenêtres posées en bas (ui_modal_bottom), la question en titre,
// « Cancel » à droite, le champ dessous. Rend la zone à garder (avec l'ombre) ; *field et *cancel remplis.
static struct ui_rect entry_panel(struct ui_rect panel, struct ui_rect *field, struct ui_rect *cancel) {
    struct ui_rect area = {panel.x, panel.y - UI_SHADOW, panel.w + UI_SHADOW, panel.h + UI_SHADOW};
    int cancel_width = ui_text_width(tr("Cancel"), UI_TEXT, 1), right = panel.x + panel.w - UI_PAD;
    *cancel = (struct ui_rect){right - cancel_width - UI_GAP, panel.y, cancel_width + UI_GAP + UI_PAD, HEADER};
    *field = (struct ui_rect){panel.x + UI_PAD, panel.y + HEADER, panel.w - 2 * UI_PAD, FIELD_HEIGHT};
    return area;
}

static void draw_entry_panel(struct ui_rect panel, const char *prompt) {
    ui_modal_bottom(panel);
    int cancel_width = ui_text_width(tr("Cancel"), UI_TEXT, 1);
    ui_modal_header(panel, prompt, NULL, cancel_width + UI_GAP);
    ui_text(panel.x + panel.w - UI_PAD - cancel_width, panel.y + UI_PAD + (UI_TEXT_TITLE - UI_TEXT) / 2, tr("Cancel"),
            UI_TEXT, 1, BLACK);
    struct ui_rect field, cancel;
    entry_panel(panel, &field, &cancel);
    ui_pressable_as(cancel, (struct ui_rect){cancel.x + UI_GAP - 12, cancel.y + UI_PAD - 12, cancel_width + 24, UI_TEXT_TITLE + 24}, UI_RADIUS);
}

struct keyboard {
    struct ui_rect panel, field, cancel;
    int symbols, shift;
    char *text;
    size_t size;
};

static const struct key *key_at(const struct keyboard *k, int row, int index) {
    const struct key *keys = k->symbols ? symbols[row] : lang_french() ? azerty[row] : qwerty[row];
    return keys[index].label ? &keys[index] : NULL;
}

static struct ui_rect key_rect(const struct keyboard *k, int row, int index) {
    int units = 0;
    for (int i = 0; i < index; i++) units += key_at(k, row, i)->units;
    // Les touches alignées sur le champ : leur bord à UI_PAD du bord de la fenêtre.
    int side = k->panel.x + UI_PAD - KEY_INSET;
    float unit = (k->panel.w - 2 * UI_PAD + 2 * KEY_INSET) / 100.0f;
    int top = k->field.y + FIELD_HEIGHT + UI_GAP + row * KEY_ROW;
    int left = side + (int)(units * unit);
    int right = side + (int)((units + key_at(k, row, index)->units) * unit);
    return (struct ui_rect){left + KEY_INSET, top, right - left - 2 * KEY_INSET, KEY_ROW - 14};
}

static void draw_key(const struct keyboard *k, int row, int index, int pressed) {
    const struct key *key = key_at(k, row, index);
    struct ui_rect r = key_rect(k, row, index);
    int style = pressed ? UI_PRESSED
              : key->kind == KEY_OK || (key->kind == KEY_SHIFT && k->shift) ? UI_FILLED
              : UI_PLAIN;
    ui_fill(ui_inset(r, -4), WHITE);
    ui_fill_round(r, UI_RADIUS, style == UI_PLAIN ? WHITE : BLACK);
    if (style == UI_PLAIN) ui_frame_round(r, UI_RADIUS, 3, BLACK);
    uint32_t ink = ui_ink(style);
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    if (key->kind == KEY_SHIFT) { // une flèche vers le haut
        int arrow[] = {cx, cy - 30, cx + 30, cy + 2, cx + 13, cy + 2, cx + 13, cy + 28,
                       cx - 13, cy + 28, cx - 13, cy + 2, cx - 30, cy + 2};
        ui_polygon(arrow, 7, ink);
    } else if (key->kind == KEY_ERASE) { // une étiquette avec une croix
        int tag[] = {cx - 40, cy, cx - 16, cy - 26, cx + 38, cy - 26, cx + 38, cy + 26, cx - 16, cy + 26};
        ui_polygon(tag, 5, ink);
        uint32_t cross = ink == BLACK ? WHITE : BLACK;
        ui_line(cx - 2, cy - 11, cx + 20, cy + 11, 6, cross);
        ui_line(cx - 2, cy + 11, cx + 20, cy - 11, 6, cross);
    } else {
        char label[16];
        snprintf(label, sizeof label, "%s", key->kind == KEY_SPACE ? tr(key->label) : key->label);
        if (k->shift && key->kind == KEY_CHAR && label[0] >= 'a' && label[0] <= 'z') label[0] -= 32;
        int size = key->kind == KEY_CHAR ? UI_TEXT + 4 : UI_TEXT_SMALL + 4;
        ui_text_center(r, label, size, 1, ink);
    }
}

static void draw_keys(const struct keyboard *k) {
    for (int row = 0; row < ROWS; row++) {
        for (int i = 0; key_at(k, row, i); i++) draw_key(k, row, i, 0);
    }
}

static void draw_field(const struct keyboard *k) {
    ui_fill(ui_inset(k->field, -2), WHITE);
    ui_frame_round(k->field, UI_RADIUS, UI_STROKE, BLACK);
    // Un texte trop long : on montre la fin.
    int room = k->field.w - 2 * 28 - 12;
    const char *shown = k->text;
    while (*shown && ui_text_width(shown, UI_TEXT + 4, 0) > room) {
        shown++;
        while ((*shown & 0xC0) == 0x80) shown++;
    }
    int x = k->field.x + 28, y = k->field.y + (FIELD_HEIGHT - UI_TEXT - 4) / 2;
    ui_text(x, y, shown, UI_TEXT + 4, 0, BLACK);
    int cursor = x + ui_text_width(shown, UI_TEXT + 4, 0) + 4;
    ui_fill((struct ui_rect){cursor, k->field.y + 24, 4, FIELD_HEIGHT - 48}, BLACK);
}

// La touche sous (x, y) : 1 et *row, *index remplis, 0 sinon.
static int find_key(const struct keyboard *k, int x, int y, int *row, int *index) {
    for (int r = 0; r < ROWS; r++) {
        for (int i = 0; key_at(k, r, i); i++) {
            if (ui_inside(ui_inset(key_rect(k, r, i), -6), x, y)) {
                *row = r;
                *index = i;
                return 1;
            }
        }
    }
    return 0;
}

static void erase_last(char *text) {
    size_t length = strlen(text);
    while (length > 0 && ((unsigned char)text[--length] & 0xC0) == 0x80) {}
    text[length] = 0;
}

int ui_keyboard(const char *prompt, char *text, size_t size) {
    struct keyboard k = {.text = text, .size = size};
    int height = HEADER + FIELD_HEIGHT + UI_GAP + ROWS * KEY_ROW - 14 + UI_PAD;
    k.panel = ui_modal_bottom_rect(height);
    struct ui_rect area = entry_panel(k.panel, &k.field, &k.cancel);
    uint32_t *under = ui_save(area);
    draw_entry_panel(k.panel, prompt);
    draw_field(&k);
    draw_keys(&k);
    ui_show(area);

    int result = -1, pressed = 0, pressed_row = 0, pressed_index = 0;
    while (result < 0) {
        struct ui_event e;
        if (ui_wait(&e, -1) == UI_HOME) { // fermé, et l'écran dessous aussi
            ui_go_home();
            result = 0;
            continue;
        }
        if (e.type == UI_DOWN) {
            if (find_key(&k, e.x, e.y, &pressed_row, &pressed_index)) {
                pressed = 1;
                draw_key(&k, pressed_row, pressed_index, 1);
                ui_show_fast(ui_inset(key_rect(&k, pressed_row, pressed_index), -4));
            }
            continue;
        }
        if (e.type == UI_LONG_PRESS) { // tenir ⌫ : tout effacer
            if (pressed && key_at(&k, pressed_row, pressed_index)->kind == KEY_ERASE) {
                text[0] = 0;
                draw_field(&k);
                ui_show_fast(k.field);
            }
            continue;
        }
        if (e.type == UI_MOVE || e.type == UI_BUTTON || e.type == UI_TIMEOUT) continue;
        // Le doigt se lève : la touche reprend son air normal, et agit si c'était un toucher.
        if (pressed) {
            pressed = 0;
            draw_key(&k, pressed_row, pressed_index, 0);
            ui_show_fast(ui_inset(key_rect(&k, pressed_row, pressed_index), -4));
        }
        if (e.type != UI_TAP) continue;
        if (ui_inside(k.cancel, e.x, e.y)) {
            result = 0;
            continue;
        }
        int row, index;
        if (!find_key(&k, e.start_x, e.start_y, &row, &index)) continue;
        const struct key *key = key_at(&k, row, index);
        size_t length = strlen(text);
        switch (key->kind) {
        case KEY_CHAR:
        case KEY_SPACE: {
            const char *add = key->kind == KEY_SPACE ? " " : key->label;
            if (length + strlen(add) < size) {
                strcat(text, add);
                if (k.shift && text[length] >= 'a' && text[length] <= 'z') text[length] -= 32;
            }
            if (k.shift) { // la majuscule ne vaut que pour une lettre
                k.shift = 0;
                draw_keys(&k);
                ui_show_fast((struct ui_rect){0, k.field.y + FIELD_HEIGHT + 20, screen.width, ROWS * KEY_ROW + 20});
            }
            break;
        }
        case KEY_ERASE:
            erase_last(text);
            break;
        case KEY_SHIFT:
        case KEY_LAYER:
            if (key->kind == KEY_SHIFT) k.shift = !k.shift;
            else k.symbols = !k.symbols, k.shift = 0;
            draw_keys(&k);
            ui_show_fast((struct ui_rect){0, k.field.y + FIELD_HEIGHT + 20, screen.width, ROWS * KEY_ROW + 20});
            continue;
        case KEY_OK:
            result = 1;
            continue;
        }
        draw_field(&k);
        ui_show_fast(ui_inset(k.field, -2));
    }
    ui_restore(area, under);
    free(under);
    ui_show(area);
    return result;
}

// ---------------------------------------------------------------------------
// Pavé numérique
// ---------------------------------------------------------------------------

#define PAD_ROW (UI_BUTTON_HEIGHT + UI_GAP) // la hauteur d'une rangée de touches (touche + espace)
#define PAD_ERASE 10
#define PAD_GO 11
// Les touches, rangée par rangée : 1 2 3 / 4 5 6 / 7 8 9 / ⌫ 0 Go.
static const int pad_keys[4][3] = {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}, {PAD_ERASE, 0, PAD_GO}};

struct pad {
    struct ui_rect panel, field, cancel;
};

static struct ui_rect pad_key_rect(const struct pad *p, int row, int col) {
    int width = (p->panel.w - 2 * UI_PAD - 2 * UI_GAP) / 3;
    return (struct ui_rect){p->panel.x + UI_PAD + col * (width + UI_GAP), p->field.y + FIELD_HEIGHT + UI_GAP + row * PAD_ROW, width,
                            UI_BUTTON_HEIGHT};
}

static void draw_pad_key(const struct pad *p, int row, int col, int pressed) {
    struct ui_rect r = pad_key_rect(p, row, col);
    int key = pad_keys[row][col];
    int style = pressed ? UI_PRESSED : key == PAD_GO ? UI_FILLED : UI_PLAIN;
    ui_fill(ui_inset(r, -4), WHITE);
    if (key == PAD_ERASE) { // une étiquette avec une croix, comme au clavier
        ui_button(r, "", style);
        uint32_t ink = ui_ink(style), cross = ink == BLACK ? WHITE : BLACK;
        int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
        int tag[] = {cx - 40, cy, cx - 16, cy - 26, cx + 38, cy - 26, cx + 38, cy + 26, cx - 16, cy + 26};
        ui_polygon(tag, 5, ink);
        ui_line(cx - 2, cy - 11, cx + 20, cy + 11, 6, cross);
        ui_line(cx - 2, cy + 11, cx + 20, cy - 11, 6, cross);
        return;
    }
    char label[4];
    snprintf(label, sizeof label, "%d", key);
    ui_fill_round(r, UI_RADIUS, style == UI_PLAIN ? WHITE : BLACK);
    if (style == UI_PLAIN) ui_frame_round(r, UI_RADIUS, UI_STROKE, BLACK);
    ui_text_center(r, key == PAD_GO ? tr("Go") : label, UI_TEXT_TITLE, 1, ui_ink(style));
}

static void draw_pad_field(const struct pad *p, const char *text) {
    ui_fill(ui_inset(p->field, -2), WHITE);
    ui_frame_round(p->field, UI_RADIUS, UI_STROKE, BLACK);
    ui_text_center(p->field, text, UI_TEXT_TITLE, 1, BLACK);
}

// La touche sous (x, y) : 1 et *row, *col remplis, 0 sinon.
static int find_pad_key(const struct pad *p, int x, int y, int *row, int *col) {
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 3; c++) {
            if (ui_inside(ui_inset(pad_key_rect(p, r, c), -8), x, y)) {
                *row = r, *col = c;
                return 1;
            }
        }
    }
    return 0;
}

int ui_number_pad(const char *prompt, char *text, size_t size) {
    struct pad p;
    int height = HEADER + FIELD_HEIGHT + UI_GAP + 4 * PAD_ROW - UI_GAP + UI_PAD;
    p.panel = ui_modal_bottom_rect(height);
    struct ui_rect area = entry_panel(p.panel, &p.field, &p.cancel);
    uint32_t *under = ui_save(area);
    draw_entry_panel(p.panel, prompt);
    draw_pad_field(&p, text);
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 3; c++) draw_pad_key(&p, r, c, 0);
    }
    ui_show(area);

    int result = -1, pressed = 0, pressed_row = 0, pressed_col = 0;
    while (result < 0) {
        struct ui_event e;
        if (ui_wait(&e, -1) == UI_HOME) { // fermé, et l'écran dessous aussi
            ui_go_home();
            result = 0;
            continue;
        }
        if (e.type == UI_DOWN) {
            if (find_pad_key(&p, e.x, e.y, &pressed_row, &pressed_col)) {
                pressed = 1;
                draw_pad_key(&p, pressed_row, pressed_col, 1);
                ui_show_fast(ui_inset(pad_key_rect(&p, pressed_row, pressed_col), -4));
            }
            continue;
        }
        if (e.type == UI_MOVE || e.type == UI_BUTTON || e.type == UI_TIMEOUT || e.type == UI_LONG_PRESS) continue;
        // Le doigt se lève : la touche reprend son air normal, et agit si c'était un toucher.
        if (pressed) {
            pressed = 0;
            draw_pad_key(&p, pressed_row, pressed_col, 0);
            ui_show_fast(ui_inset(pad_key_rect(&p, pressed_row, pressed_col), -4));
        }
        if (e.type != UI_TAP) continue;
        if (ui_inside(p.cancel, e.x, e.y)) {
            result = 0;
            continue;
        }
        int row, col;
        if (!find_pad_key(&p, e.start_x, e.start_y, &row, &col)) continue;
        int key = pad_keys[row][col];
        size_t length = strlen(text);
        if (key == PAD_GO) {
            result = 1;
            continue;
        }
        if (key == PAD_ERASE) {
            if (length > 0) text[length - 1] = 0;
        } else if (length + 1 < size) {
            text[length] = (char)('0' + key);
            text[length + 1] = 0;
        }
        draw_pad_field(&p, text);
        ui_show_fast(ui_inset(p.field, -2));
    }
    ui_restore(area, under);
    free(under);
    ui_show(area);
    return result;
}
