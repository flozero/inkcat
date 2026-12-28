#include "ui.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "buttons.h"
#include "clock.h"
#include "display.h"
#include "lang.h"
#include "paths.h"
#include "text.h"
#include "timing.h"
#include "touch.h"
#include "ui_press.h"

int ui_inside(struct ui_rect r, int x, int y) {
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

struct ui_rect ui_inset(struct ui_rect r, int d) {
    return (struct ui_rect){r.x + d, r.y + d, r.w - 2 * d, r.h - 2 * d};
}

struct ui_rect ui_union(struct ui_rect a, struct ui_rect b) {
    if (a.w <= 0 || a.h <= 0) return b;
    if (b.w <= 0 || b.h <= 0) return a;
    int x0 = a.x < b.x ? a.x : b.x, y0 = a.y < b.y ? a.y : b.y;
    int x1 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    int y1 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    return (struct ui_rect){x0, y0, x1 - x0, y1 - y0};
}

int ui_overlap(struct ui_rect a, struct ui_rect b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

struct ui_rect ui_clip(struct ui_rect r) {
    if (r.x < 0) r.w += r.x, r.x = 0;
    if (r.y < 0) r.h += r.y, r.y = 0;
    if (r.x + r.w > screen.width) r.w = screen.width - r.x;
    if (r.y + r.h > screen.height) r.h = screen.height - r.y;
    return r;
}

int ui_open(void) {
    clock_zone_apply();
    if (screen_open() < 0 || touch_open() < 0) return -1;
    buttons_open(); // sans les boutons, le tactile suffit
    char path[512];
    if (text_load(TEXT_REGULAR, path_join(path, sizeof path, "fonts", "NotoSans-Regular.ttf")) < 0) return -1;
    text_load(TEXT_BOLD, path_join(path, sizeof path, "fonts", "NotoSans-Bold.ttf")); // sinon : la normale
    text_set_sharp(1); // noir et blanc pur : l'affichage DU ne montre pas les gris
    return 0;
}

// ---------------------------------------------------------------------------
// Affichage
// ---------------------------------------------------------------------------

// Une grande zone (un quart de l'écran ou plus) : un écran qui en remplace un autre, sans trace
// (display_show_screen) ; le reste : display_show.
void ui_show(struct ui_rect r) {
    struct ui_rect c = ui_clip(r);
    ui_press_shown(c);
    if (c.w > 0 && c.h > 0 && 4L * c.w * c.h >= (long)screen.width * screen.height) display_show_screen(c.x, c.y, c.w, c.h);
    else display_show(r.x, r.y, r.w, r.h);
}

void ui_show_fast(struct ui_rect r) {
    r = ui_clip(r);
    ui_press_shown(r);
    if (r.w > 0 && r.h > 0) screen_refresh_with(r.x, r.y, r.w, r.h, WAVEFORM_DU, NO_FLASH, CFA_SKIP, 0);
}

void ui_show_open(void) {
    ui_press_shown((struct ui_rect){0, 0, screen.width, screen.height});
    display_flash();
}

void ui_show_clean(void) {
    ui_press_shown((struct ui_rect){0, 0, screen.width, screen.height});
    display_clean();
}

void ui_show_wait(void) {
    display_wait();
}

static uint32_t *copy_pixels(struct ui_rect r, size_t more) {
    uint32_t *copy = malloc((size_t)r.w * r.h * 4 + more);
    for (int y = 0; copy && y < r.h; y++) {
        memcpy(&copy[(size_t)y * r.w], &screen.pixels[(size_t)(r.y + y) * screen.pixels_per_line + r.x], r.w * 4);
    }
    return copy;
}

static void put_pixels(struct ui_rect r, const uint32_t *copy) {
    for (int y = 0; copy && y < r.h; y++) {
        memcpy(&screen.pixels[(size_t)(r.y + y) * screen.pixels_per_line + r.x], &copy[(size_t)y * r.w], r.w * 4);
    }
}

// Ce qui se touche (ui_press.h) est gardé après les pixels.
uint32_t *ui_save(struct ui_rect r) {
    ui_press_release();
    uint32_t *copy = copy_pixels(r, ui_press_size());
    if (copy) ui_press_save(&copy[(size_t)r.w * r.h]);
    return copy;
}

void ui_restore(struct ui_rect r, const uint32_t *copy) {
    ui_press_release();
    put_pixels(r, copy);
    if (copy) ui_press_restore(&copy[(size_t)r.w * r.h]);
}

// ---------------------------------------------------------------------------
// Dessin
// ---------------------------------------------------------------------------

// Une ligne de pixels, de x0 à x1 compris.
static void span(int y, int x0, int x1, uint32_t color) {
    if (y < 0 || y >= screen.height) return;
    if (x0 < 0) x0 = 0;
    if (x1 >= screen.width) x1 = screen.width - 1;
    uint32_t *row = &screen.pixels[(size_t)y * screen.pixels_per_line];
    for (int x = x0; x <= x1; x++) row[x] = color;
}

static void plot(int x, int y, uint32_t color) {
    if (x >= 0 && y >= 0 && x < screen.width && y < screen.height) screen_set(x, y, color);
}

void ui_clear(void) {
    ui_fill((struct ui_rect){0, 0, screen.width, screen.height}, WHITE);
    ui_status_bar_off();
}

void ui_fill(struct ui_rect r, uint32_t color) {
    ui_press_forget(r);
    for (int y = r.y; y < r.y + r.h; y++) span(y, r.x, r.x + r.w - 1, color);
}

void ui_frame(struct ui_rect r, int t, uint32_t color) {
    ui_fill((struct ui_rect){r.x, r.y, r.w, t}, color);
    ui_fill((struct ui_rect){r.x, r.y + r.h - t, r.w, t}, color);
    ui_fill((struct ui_rect){r.x, r.y, t, r.h}, color);
    ui_fill((struct ui_rect){r.x + r.w - t, r.y, t, r.h}, color);
}

// La ligne y d'un rectangle arrondi : de *x0 à *x1. 0 si y est hors du rectangle.
static int round_span(struct ui_rect r, int radius, int y, int *x0, int *x1) {
    if (y < r.y || y >= r.y + r.h || r.w <= 0) return 0;
    if (radius > r.h / 2) radius = r.h / 2;
    if (radius > r.w / 2) radius = r.w / 2;
    int dy = 0; // la distance au centre de l'arrondi, en lignes
    if (y < r.y + radius) dy = r.y + radius - y;
    else if (y >= r.y + r.h - radius) dy = y - (r.y + r.h - radius - 1);
    int inset = 0;
    if (dy > 0) {
        float d = dy - 0.5f;
        inset = radius - (int)floorf(sqrtf(radius * radius - d * d) + 0.5f);
    }
    *x0 = r.x + inset;
    *x1 = r.x + r.w - 1 - inset;
    return 1;
}

void ui_fill_round(struct ui_rect r, int radius, uint32_t color) {
    int x0, x1;
    for (int y = r.y; y < r.y + r.h; y++) {
        if (round_span(r, radius, y, &x0, &x1)) span(y, x0, x1, color);
    }
}

void ui_invert_round(struct ui_rect r, int radius) {
    int x0, x1;
    for (int y = r.y; y < r.y + r.h; y++) {
        if (!round_span(r, radius, y, &x0, &x1)) continue;
        uint32_t *row = &screen.pixels[(size_t)y * screen.pixels_per_line];
        for (int x = x0; x <= x1; x++) row[x] ^= 0xFFFFFF;
    }
}

void ui_frame_round(struct ui_rect r, int radius, int t, uint32_t color) {
    struct ui_rect inner = ui_inset(r, t);
    int inner_radius = radius > t ? radius - t : 0;
    int x0, x1, i0, i1;
    for (int y = r.y; y < r.y + r.h; y++) {
        if (!round_span(r, radius, y, &x0, &x1)) continue;
        if (round_span(inner, inner_radius, y, &i0, &i1)) {
            span(y, x0, i0 - 1, color);
            span(y, i1 + 1, x1, color);
        } else {
            span(y, x0, x1, color);
        }
    }
}

// Une bordure en pointillés : la bordure, puis des trous blancs sur les côtés droits.
static void frame_dashed(struct ui_rect r, int radius, int t) {
    ui_frame_round(r, radius, t, BLACK);
    for (int x = r.x + radius + 10; x + 12 < r.x + r.w - radius; x += 28) {
        ui_fill((struct ui_rect){x, r.y, 12, t}, WHITE);
        ui_fill((struct ui_rect){x, r.y + r.h - t, 12, t}, WHITE);
    }
    for (int y = r.y + radius + 10; y + 12 < r.y + r.h - radius; y += 28) {
        ui_fill((struct ui_rect){r.x, y, t, 12}, WHITE);
        ui_fill((struct ui_rect){r.x + r.w - t, y, t, 12}, WHITE);
    }
}

void ui_line(int x0, int y0, int x1, int y1, int thickness, uint32_t color) {
    float half = thickness / 2.0f;
    int pad = (int)half + 1;
    int left = (x0 < x1 ? x0 : x1) - pad, right = (x0 > x1 ? x0 : x1) + pad;
    int top = (y0 < y1 ? y0 : y1) - pad, bottom = (y0 > y1 ? y0 : y1) + pad;
    float dx = x1 - x0, dy = y1 - y0, length2 = dx * dx + dy * dy;
    for (int y = top; y <= bottom; y++) {
        for (int x = left; x <= right; x++) {
            // La distance du pixel au segment.
            float t = length2 > 0 ? ((x - x0) * dx + (y - y0) * dy) / length2 : 0;
            if (t < 0) t = 0;
            if (t > 1) t = 1;
            float ex = x0 + t * dx - x, ey = y0 + t * dy - y;
            if (ex * ex + ey * ey <= half * half) plot(x, y, color);
        }
    }
}

void ui_circle(int cx, int cy, int radius, int thickness, uint32_t color) {
    int inner = thickness > 0 ? radius - thickness : -1;
    for (int dy = -radius; dy <= radius; dy++) {
        int outer_half = (int)(sqrtf((float)radius * radius - dy * dy) + 0.5f);
        if (inner < 0 || abs(dy) >= inner) {
            span(cy + dy, cx - outer_half, cx + outer_half, color);
        } else {
            int inner_half = (int)(sqrtf((float)inner * inner - dy * dy) + 0.5f);
            span(cy + dy, cx - outer_half, cx - inner_half, color);
            span(cy + dy, cx + inner_half, cx + outer_half, color);
        }
    }
}

void ui_arc(int cx, int cy, int radius, int thickness, int from, int to, uint32_t color) {
    float outer2 = (radius + 0.5f) * (radius + 0.5f);
    float inner = radius - thickness + 0.5f, inner2 = inner > 0 ? inner * inner : 0;
    for (int y = cy - radius; y <= cy + radius; y++) {
        for (int x = cx - radius; x <= cx + radius; x++) {
            float dx = x - cx, dy = cy - y, d2 = dx * dx + dy * dy; // dy vers le haut
            if (d2 > outer2 || d2 < inner2) continue;
            float angle = atan2f(dy, dx) * 180 / (float)M_PI;
            while (angle < from) angle += 360;
            if (angle <= to) plot(x, y, color);
        }
    }
}

void ui_polygon(const int *points, int count, uint32_t color) {
    int top = points[1], bottom = points[1];
    for (int i = 1; i < count; i++) {
        if (points[2 * i + 1] < top) top = points[2 * i + 1];
        if (points[2 * i + 1] > bottom) bottom = points[2 * i + 1];
    }
    float crossings[64];
    for (int y = top; y <= bottom; y++) {
        // Où la ligne (au milieu des pixels) croise les côtés, puis on remplit entre deux croisements.
        float line = y + 0.5f;
        int n = 0;
        for (int i = 0; i < count && n < 64; i++) {
            float ax = points[2 * i], ay = points[2 * i + 1];
            float bx = points[2 * ((i + 1) % count)], by = points[2 * ((i + 1) % count) + 1];
            if ((ay <= line && by > line) || (by <= line && ay > line)) {
                crossings[n++] = ax + (line - ay) / (by - ay) * (bx - ax);
            }
        }
        for (int i = 1; i < n; i++) { // tri par insertion : il y en a peu
            float c = crossings[i];
            int j = i - 1;
            for (; j >= 0 && crossings[j] > c; j--) crossings[j + 1] = crossings[j];
            crossings[j + 1] = c;
        }
        for (int i = 0; i + 1 < n; i += 2) {
            span(y, (int)ceilf(crossings[i] - 0.5f), (int)floorf(crossings[i + 1] - 0.5f), color);
        }
    }
}

// ---------------------------------------------------------------------------
// Texte
// ---------------------------------------------------------------------------

void ui_text(int x, int y, const char *text, int size, int bold, uint32_t color) {
    text_set_font(bold ? TEXT_BOLD : TEXT_REGULAR);
    text_draw(x, y, text, size, color);
}

int ui_text_width(const char *text, int size, int bold) {
    text_set_font(bold ? TEXT_BOLD : TEXT_REGULAR);
    return text_width(text, size);
}

void ui_text_center(struct ui_rect r, const char *text, int size, int bold, uint32_t color) {
    int width = ui_text_width(text, size, bold);
    ui_text(r.x + (r.w - width) / 2, r.y + (r.h - size) / 2, text, size, bold, color);
}

void ui_text_fit(int x, int y, int width, const char *text, int size, int bold, uint32_t color) {
    if (ui_text_width(text, size, bold) <= width) {
        ui_text(x, y, text, size, bold, color);
        return;
    }
    char cut[512];
    size_t length = strlen(text);
    if (length > sizeof cut - 4) length = sizeof cut - 4;
    memcpy(cut, text, length);
    for (;;) {
        // On retire un caractère (UTF-8 : ses octets de suite aussi), puis on ajoute « … ».
        while (length > 0 && ((unsigned char)cut[--length] & 0xC0) == 0x80) {}
        while (length > 0 && cut[length - 1] == ' ') length--;
        strcpy(cut + length, "…");
        if (length == 0 || ui_text_width(cut, size, bold) <= width) break;
    }
    ui_text(x, y, cut, size, bold, color);
}

int ui_text_wrap(struct ui_rect r, const char *text, int size, int bold, int max_lines, uint32_t color) {
    int line_height = size + size / 3;
    int lines = r.h / line_height;
    if (max_lines > 0 && max_lines < lines) lines = max_lines;
    int y = r.y, drawn = 0;
    const char *p = text;
    while (*p && drawn < lines) {
        while (*p == ' ' || *p == '\n') p++;
        if (!*p) break;
        // Le plus de mots possible sur la ligne (au moins un).
        char line[512];
        size_t best = 0, length = 0;
        for (;;) {
            size_t word = strcspn(p + length, " \n");
            size_t next = length + word;
            if (next >= sizeof line) break;
            memcpy(line, p, next);
            line[next] = 0;
            if (best > 0 && ui_text_width(line, size, bold) > r.w) break;
            best = next;
            if (p[next] != ' ') break; // fin du texte ou retour à la ligne
            length = next + 1;
        }
        memcpy(line, p, best);
        line[best] = 0;
        p += best;
        drawn++;
        int rest = 0; // reste-t-il du texte après cette ligne ?
        for (const char *q = p; *q; q++) rest |= *q != ' ' && *q != '\n';
        if (drawn == lines && rest) {
            // La dernière ligne, avec la suite : ui_text_fit coupe et ajoute « … ».
            char longer[1024];
            snprintf(longer, sizeof longer, "%s %s", line, p);
            for (char *c = longer; *c; c++) *c = *c == '\n' ? ' ' : *c;
            ui_text_fit(r.x, y, r.w, longer, size, bold, color);
        } else {
            ui_text_fit(r.x, y, r.w, line, size, bold, color);
        }
        y += line_height;
    }
    return y - r.y;
}

// ---------------------------------------------------------------------------
// Composants
// ---------------------------------------------------------------------------


// La barre dessinée en dernier : où sont l'action et l'icône filtre (pour ui_title_bar_hit).
static int bar_action_x;      // le bord gauche de l'action (0 : pas d'action)
static struct ui_rect bar_filter; // l'icône filtre (w 0 : pas d'icône)

// Un entonnoir, le symbole des filtres, centré en (cx, cy), dans un carré de UI_ICON.
void ui_filter_icon(int cx, int cy, uint32_t ink) {
    int h = UI_ICON / 2 - 4; // 20 : la moitié de la hauteur
    int p[] = {cx - h, cy - h + 2, cx + h, cy - h + 2, cx + 5, cy + 2, cx + 5, cy + h - 4, cx - 5, cy + h, cx - 5, cy + 2};
    for (int i = 0; i < 6; i++) {
        int j = (i + 1) % 6;
        ui_line(p[2 * i], p[2 * i + 1], p[2 * j], p[2 * j + 1], UI_STROKE, ink);
    }
}

// Un chevron ‹ (dir -1) ou › (dir 1), centré en (cx, cy), de half pixels de demi-hauteur.
static void chevron(int cx, int cy, int half, int dir, uint32_t ink) {
    int tip = cx + dir * half / 2, back = cx - dir * half / 2;
    ui_line(back, cy - half, tip, cy, UI_STROKE, ink);
    ui_line(tip, cy, back, cy + half, UI_STROKE, ink);
}

void ui_check(int cx, int cy, uint32_t ink) {
    ui_line(cx - 20, cy, cx - 6, cy + 14, UI_STROKE, ink);
    ui_line(cx - 6, cy + 14, cx + 20, cy - 14, UI_STROKE, ink);
}

void ui_back_icon(int cx, int cy, uint32_t ink) {
    chevron(cx, cy, UI_ICON / 2 - 4, -1, ink);
}

// Le doigt sur ce qui va de x à x + width dans la barre de titre.
static struct ui_rect bar_look(int x, int width) {
    int height = UI_ICON + UI_GAP;
    return (struct ui_rect){x - 12, UI_STATUS_HEIGHT + (UI_TITLE_HEIGHT - height) / 2, width + 24, height};
}

static void title_bar(const char *title, const char *action, int filter) {
    ui_fill(UI_BAR_RECT, WHITE);
    ui_status_bar(1);
    int top = UI_STATUS_HEIGHT, middle = top + UI_TITLE_HEIGHT / 2;
    ui_back_icon(UI_MARGIN + 10, middle, BLACK); // le bord gauche de la flèche sur la marge
    ui_pressable_as((struct ui_rect){0, top, UI_BACK_WIDTH + UI_GAP / 2, UI_TITLE_HEIGHT}, bar_look(UI_MARGIN + 10 - UI_ICON / 2, UI_ICON), UI_RADIUS);
    int right = screen.width - UI_MARGIN;
    bar_action_x = 0;
    bar_filter = (struct ui_rect){0, 0, 0, 0};
    if (action) {
        int width = ui_text_width(action, UI_TEXT, 1);
        bar_action_x = right - width;
        ui_text(right - width, middle - UI_TEXT / 2, action, UI_TEXT, 1, BLACK);
        int touch = filter ? right - width - UI_GAP / 2 : screen.width * 2 / 3;
        ui_pressable_as((struct ui_rect){touch, top, screen.width - touch, UI_TITLE_HEIGHT}, bar_look(right - width, width), UI_RADIUS);
        right -= width + UI_GAP;
    }
    if (filter) {
        bar_filter = (struct ui_rect){right - UI_ICON, middle - UI_ICON / 2, UI_ICON, UI_ICON};
        ui_filter_icon(right - UI_ICON / 2, middle, BLACK);
        ui_pressable_as((struct ui_rect){right - UI_ICON / 2 - UI_TOUCH / 2, top, UI_TOUCH / 2 + UI_ICON / 2 + UI_GAP / 2, UI_TITLE_HEIGHT},
                        bar_look(right - UI_ICON, UI_ICON), UI_RADIUS);
        right -= UI_ICON + UI_GAP;
    }
    ui_text_fit(UI_BACK_WIDTH, middle - UI_TEXT_TITLE / 2, right - UI_BACK_WIDTH, title, UI_TEXT_TITLE, 1, BLACK);
    ui_fill((struct ui_rect){0, UI_BAR_HEIGHT - UI_HAIRLINE, screen.width, UI_HAIRLINE}, BLACK);
}

void ui_title_bar(const char *title, const char *action) {
    title_bar(title, action, 0);
}

void ui_title_bar_filter(const char *title, const char *action) {
    title_bar(title, action, 1);
}

int ui_title_bar_hit(int x, int y) {
    if (y < UI_STATUS_HEIGHT || y >= UI_BAR_HEIGHT) return 0;
    if (x < UI_BACK_WIDTH + UI_GAP / 2) return UI_BACK;
    if (bar_filter.w) { // une zone de UI_TOUCH autour de l'icône, jusqu'à l'action
        int cx = bar_filter.x + bar_filter.w / 2;
        if (x >= cx - UI_TOUCH / 2 && x < cx + UI_GAP / 2 + UI_ICON / 2) return UI_FILTER;
        if (bar_action_x && x >= bar_action_x - UI_GAP / 2) return UI_ACTION;
        return 0;
    }
    if (x > screen.width * 2 / 3) return UI_ACTION;
    return 0;
}

uint32_t ui_ink(int style) {
    return style == UI_FILLED || style == UI_PRESSED ? WHITE : BLACK;
}

// Le fond et la bordure d'un bouton ou d'une tuile, selon le style.
static void background(struct ui_rect r, int style) {
    if (style == UI_FILLED || style == UI_PRESSED) {
        ui_fill_round(r, UI_RADIUS, BLACK);
    } else {
        ui_fill_round(r, UI_RADIUS, WHITE);
        if (style == UI_DISABLED) frame_dashed(r, UI_RADIUS, UI_STROKE);
        else ui_frame_round(r, UI_RADIUS, UI_STROKE, BLACK);
    }
}

void ui_button(struct ui_rect r, const char *label, int style) {
    ui_press_forget(r);
    background(r, style);
    ui_text_center(r, label, UI_TEXT, style != UI_DISABLED, ui_ink(style));
    if (style == UI_PLAIN || style == UI_FILLED) ui_pressable(r, UI_RADIUS);
}

void ui_play_button(struct ui_rect r, const char *label) {
    ui_button(r, "", UI_FILLED);
    int width = 28 + UI_GAP / 2 + ui_text_width(label, UI_TEXT, 1), x = r.x + (r.w - width) / 2, cy = r.y + r.h / 2;
    int triangle[] = {x, cy - 16, x, cy + 16, x + 28, cy};
    ui_polygon(triangle, 3, WHITE);
    ui_text(x + 28 + UI_GAP / 2, cy - UI_TEXT / 2, label, UI_TEXT, 1, WHITE);
}

void ui_chevron(struct ui_rect r) {
    chevron(r.x + r.w - 8, r.y + r.h / 2, 14, 1, BLACK);
}

void ui_row(struct ui_rect r, const char *title, const char *subtitle) {
    ui_fill(r, WHITE);
    int text_width = r.w - UI_ICON - UI_GAP; // la place à gauche de la flèche
    if (subtitle) {
        int top = r.y + (r.h - UI_TEXT - 8 - UI_TEXT_SMALL) / 2;
        ui_text_fit(r.x, top, text_width, title, UI_TEXT, 1, BLACK);
        ui_text_fit(r.x, top + UI_TEXT + 8, text_width, subtitle, UI_TEXT_SMALL, 0, BLACK);
    } else {
        ui_text_fit(r.x, r.y + (r.h - UI_TEXT) / 2, text_width, title, UI_TEXT, 1, BLACK);
    }
    ui_chevron(r);
    ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
    ui_pressable_row(r);
}

struct ui_rect ui_continue(struct ui_rect r, const char *title, const char *detail) {
    ui_fill(r, WHITE);
    int cover_h = r.h - UI_GAP, cover_w = cover_h * 2 / 3;
    struct ui_rect cover = {r.x, r.y, cover_w, cover_h};
    int x = r.x + cover_w + UI_GAP, width = r.x + r.w - UI_ICON - x;
    int top = r.y + (cover_h - UI_TEXT_SMALL - 8 - UI_TEXT - 8 - UI_TEXT_SMALL) / 2;
    ui_text(x, top, tr("Continue reading"), UI_TEXT_SMALL, 0, BLACK);
    ui_text_fit(x, top + UI_TEXT_SMALL + 8, width, title, UI_TEXT, 1, BLACK);
    ui_text_fit(x, top + UI_TEXT_SMALL + 8 + UI_TEXT + 8, width, detail, UI_TEXT_SMALL, 0, BLACK);
    ui_chevron((struct ui_rect){r.x, r.y, r.w, cover_h});
    ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
    int left = x - UI_GAP / 2; // la couverture reste comme elle est : le texte passe en noir
    ui_pressable_as(r, (struct ui_rect){left, r.y, r.x + r.w + UI_GAP / 2 - left, cover_h}, UI_RADIUS);
    return cover;
}

#define KNOB 24 // le rayon du bouton d'un curseur

void ui_slider(struct ui_rect r, int value, int max) {
    ui_fill(r, WHITE);
    if (value < 0) value = 0;
    if (value > max) value = max;
    int left = r.x + KNOB, right = r.x + r.w - KNOB - 1, middle = r.y + r.h / 2;
    int position = left + (max > 0 ? (right - left) * value / max : 0);
    ui_line(position, middle, right, middle, UI_HAIRLINE, BLACK); // le reste : fin
    ui_line(left, middle, position, middle, 2 * UI_STROKE, BLACK); // la partie choisie : épaisse
    ui_circle(position, middle, KNOB, 0, WHITE);
    ui_circle(position, middle, KNOB, UI_STROKE, BLACK);
}

int ui_slider_value(struct ui_rect r, int max, int x) {
    int left = r.x + KNOB, right = r.x + r.w - KNOB - 1;
    if (x <= left) return 0;
    if (x >= right) return max;
    return ((x - left) * max + (right - left) / 2) / (right - left);
}

void ui_gauge(int x, int y, int w, double part) {
    struct ui_rect bar = {x, y, w, UI_GAUGE_HEIGHT};
    ui_frame_round(bar, bar.h / 2, UI_STROKE / 2, BLACK);
    bar.w = part >= 1 ? w : (int)(w * part);
    if (bar.w < bar.h) bar.w = bar.h; // un bout visible, même presque vide
    ui_fill_round(bar, bar.h / 2, BLACK);
}

void ui_toggle(struct ui_rect r, int on) {
    struct ui_rect pill = {r.x + r.w - 104, r.y + (r.h - 56) / 2, 104, 56};
    ui_fill(pill, WHITE);
    if (on) {
        ui_fill_round(pill, 28, BLACK);
        ui_circle(pill.x + pill.w - 28, pill.y + 28, 20, 0, WHITE);
    } else {
        ui_frame_round(pill, 28, UI_STROKE, BLACK);
        ui_circle(pill.x + 28, pill.y + 28, 16, 0, BLACK);
    }
}

void ui_option(struct ui_rect r, const char *text, int chosen) {
    ui_fill(r, WHITE);
    ui_pressable(r, UI_RADIUS);
    if (chosen) ui_fill_round(r, UI_RADIUS, BLACK);
    if (!text) return;
    int size = ui_text_width(text, UI_TEXT, 1) > r.w - UI_GAP ? UI_TEXT_SMALL : UI_TEXT;
    ui_text_center(r, text, size, 1, chosen ? WHITE : BLACK);
}

// ---------------------------------------------------------------------------
// Les fenêtres
// ---------------------------------------------------------------------------

static void card(struct ui_rect r, int dy) {
    ui_press_modal(r);
    ui_fill_round((struct ui_rect){r.x + UI_SHADOW, r.y + dy, r.w, r.h}, UI_RADIUS, BLACK); // l'ombre
    ui_fill_round(r, UI_RADIUS, WHITE);
    ui_frame_round(r, UI_RADIUS, UI_STROKE, BLACK);
}

struct ui_rect ui_modal(struct ui_rect r) {
    struct ui_rect area = {r.x, r.y, r.w + UI_SHADOW, r.h + UI_SHADOW};
    card(r, UI_SHADOW);
    return area;
}

struct ui_rect ui_modal_bottom(struct ui_rect r) {
    struct ui_rect area = {r.x, r.y - UI_SHADOW, r.w + UI_SHADOW, r.h + UI_SHADOW};
    card(r, -UI_SHADOW);
    return area;
}

struct ui_rect ui_modal_bottom_rect(int height) {
    return (struct ui_rect){UI_MODAL_SIDE, screen.height - UI_MODAL_SIDE - height, UI_MODAL_WIDTH, height};
}

int ui_modal_header(struct ui_rect r, const char *title, const char *subtitle, int right) {
    int x = r.x + UI_PAD, y = r.y + UI_PAD, width = r.w - 2 * UI_PAD - right;
    ui_text_fit(x, y, width, title, UI_TEXT_TITLE, 1, BLACK);
    y += UI_TEXT_TITLE;
    if (subtitle) {
        ui_text_fit(x, y + 8, width, subtitle, UI_TEXT_SMALL, 0, BLACK);
        y += 8 + UI_TEXT_SMALL;
    }
    return y;
}

// ---------------------------------------------------------------------------
// Les pages
// ---------------------------------------------------------------------------

#define PAGER_BUTTON_W 240
#define PAGER_BUTTON_H UI_BUTTON_HEIGHT

static int pager_previous, pager_next; // les boutons affichés par le dernier ui_pager

struct ui_rect ui_pager_rect(void) {
    return (struct ui_rect){0, screen.height - UI_PAGER_HEIGHT, screen.width, UI_PAGER_HEIGHT};
}

static struct ui_rect pager_button(int next) {
    int y = screen.height - UI_GAP - PAGER_BUTTON_H;
    int x = next ? screen.width - UI_MARGIN - PAGER_BUTTON_W : UI_MARGIN;
    return (struct ui_rect){x, y, PAGER_BUTTON_W, PAGER_BUTTON_H};
}

void ui_pager(int page, int pages, int more) {
    ui_fill(ui_pager_rect(), WHITE);
    pager_previous = page > 0;
    pager_next = pages > 0 ? page + 1 < pages : more;
    if (!pager_previous && !pager_next) return; // une seule page
    struct ui_rect previous = pager_button(0), next = pager_button(1);
    if (pager_previous) ui_button(previous, tr("Previous"), UI_PLAIN), ui_pressable_as(ui_inset(previous, -16), previous, UI_RADIUS);
    if (pager_next) ui_button(next, tr("Next"), UI_PLAIN), ui_pressable_as(ui_inset(next, -16), next, UI_RADIUS);
    char text[40];
    if (pages > 0) snprintf(text, sizeof text, "%d / %d", page + 1, pages);
    else snprintf(text, sizeof text, tr("Page %d"), page + 1);
    ui_text_center((struct ui_rect){0, previous.y, screen.width, previous.h}, text, UI_TEXT_SMALL, 1, BLACK);
}

int ui_pager_turn(const struct ui_event *e) {
    if (e->type == UI_BUTTON && e->down) return e->button == BUTTON_FORWARD ? 1 : -1;
    if (e->type == UI_TAP) {
        if (pager_previous && ui_inside(ui_inset(pager_button(0), -16), e->x, e->y)) return -1;
        if (pager_next && ui_inside(ui_inset(pager_button(1), -16), e->x, e->y)) return 1;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Les filtres
// ---------------------------------------------------------------------------

#define FILTER_WIDTH 620
#define FILTER_PAD UI_PAD
#define FILTER_HEADER (UI_PAD + UI_TEXT_TITLE + UI_GAP / 2) // le titre du premier groupe : celui de la fenêtre
#define FILTER_GROUP 72          // le titre d'un autre groupe, sous un trait
#define FILTER_ROW UI_ROW_SMALL  // une option

static int option_count(const struct ui_filter *g) {
    int n = 0;
    while (n < UI_FILTER_OPTIONS && g->options[n]) n++;
    return n;
}

// L'option o du groupe g dans le menu (en haut à gauche : box).
static struct ui_rect option_rect(struct ui_rect box, const struct ui_filter *groups, int g, int o) {
    int y = box.y + FILTER_HEADER - FILTER_GROUP;
    for (int i = 0; i < g; i++) y += FILTER_GROUP + option_count(&groups[i]) * FILTER_ROW;
    y += FILTER_GROUP + o * FILTER_ROW;
    return (struct ui_rect){box.x + UI_STROKE, y, box.w - 2 * UI_STROKE, FILTER_ROW};
}

static void draw_option(struct ui_rect r, const char *label, int chosen) {
    ui_fill(r, WHITE);
    int left = r.x + FILTER_PAD - UI_STROKE, right = r.x + r.w - FILTER_PAD + UI_STROKE, middle = r.y + r.h / 2;
    ui_text_fit(left, middle - UI_TEXT / 2, right - left - 60, label, UI_TEXT, chosen, BLACK);
    if (chosen) ui_check(right - UI_ICON / 2, middle, BLACK);
    ui_pressable(r, 0);
}

int ui_filter_menu(struct ui_filter *groups, int count) {
    // Une fenêtre (ui_modal) en haut à droite, sous la barre de titre : le premier groupe a le titre
    // de la fenêtre, les autres un petit titre sous un trait.
    int height = FILTER_HEADER - FILTER_GROUP + UI_GAP / 2;
    for (int g = 0; g < count; g++) height += FILTER_GROUP + option_count(&groups[g]) * FILTER_ROW;
    struct ui_rect box = {screen.width - UI_MODAL_SIDE - UI_SHADOW - FILTER_WIDTH, UI_BAR_HEIGHT + UI_GAP / 2,
                          FILTER_WIDTH, height};
    struct ui_rect area = {box.x, box.y, box.w + UI_SHADOW, box.h + UI_SHADOW};
    uint32_t *under = ui_save(area);
    ui_modal(box);
    for (int g = 0; g < count; g++) {
        struct ui_rect first = option_rect(box, groups, g, 0);
        int top = first.y - FILTER_GROUP;
        if (g == 0) {
            ui_modal_header(box, groups[g].title, NULL, 0);
        } else {
            ui_fill((struct ui_rect){box.x + FILTER_PAD, top + 8, box.w - 2 * FILTER_PAD, UI_HAIRLINE}, BLACK); // entre deux groupes
            ui_text(box.x + FILTER_PAD, top + FILTER_GROUP - UI_TEXT_SMALL - 8, groups[g].title, UI_TEXT_SMALL, 0, BLACK);
        }
        for (int o = 0; o < option_count(&groups[g]); o++) {
            draw_option(option_rect(box, groups, g, o), groups[g].options[o], o == groups[g].current);
        }
    }
    ui_show(area);

    int result = -1;
    while (result < 0) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_HOME) ui_go_home(), result = 0; // l'écran dessous se ferme aussi
        if (type != UI_TAP) continue;
        if (!ui_inside(box, e.x, e.y)) result = 0; // à côté : fermer
        for (int g = 0; g < count; g++) {
            for (int o = 0; o < option_count(&groups[g]); o++) {
                if (!ui_inside(option_rect(box, groups, g, o), e.x, e.y)) continue;
                result = groups[g].current != o;
                groups[g].current = o;
            }
        }
    }
    ui_restore(area, under);
    free(under);
    ui_show(area);
    return result;
}

// ---------------------------------------------------------------------------
// Message et question
// ---------------------------------------------------------------------------

static struct ui_rect message_area;
static uint32_t *message_under;

void ui_message(const char *text) {
    ui_message_hide();
    int width = ui_text_width(text, UI_TEXT, 1) + 2 * UI_PAD, height = UI_TOUCH;
    if (width > screen.width - 2 * UI_MARGIN) width = screen.width - 2 * UI_MARGIN;
    message_area = (struct ui_rect){(screen.width - width) / 2, screen.height - UI_MARGIN - height, width, height};
    ui_press_release();
    message_under = copy_pixels(message_area, 0);
    ui_fill_round(message_area, height / 2, BLACK);
    ui_text_center(message_area, text, UI_TEXT, 1, WHITE);
    ui_show(message_area);
}

void ui_message_hide(void) {
    if (!message_under) return;
    put_pixels(message_area, message_under);
    free(message_under);
    message_under = NULL;
    ui_show(message_area);
}

void ui_say(const char *text, int ms) {
    ui_message(text);
    sleep_ms(ms);
    ui_message_hide();
}

int ui_confirm(const char *question, const char *yes, const char *no) {
    return ui_confirm_text(question, NULL, yes, no);
}

// La hauteur de text sur la largeur width : écrit, mesuré, puis effacé (rien n'est montré).
static int text_height(const char *text, int width) {
    struct ui_rect r = {0, 0, width, screen.height};
    uint32_t *under = ui_save(r);
    int height = ui_text_wrap(r, text, UI_TEXT, 0, 0, BLACK);
    ui_restore(r, under);
    free(under);
    return height;
}

int ui_confirm_text(const char *question, const char *text, const char *yes, const char *no) {
    // Une fenêtre (ui_modal) de toute la largeur, au milieu de l'écran : la question en titre, les deux boutons.
    int pad = UI_PAD, explained = text ? text_height(text, UI_MODAL_WIDTH - 2 * pad) + UI_PAD : 0;
    int height = pad + UI_TEXT_TITLE + UI_PAD + explained + UI_BUTTON_HEIGHT + pad;
    struct ui_rect box = {UI_MODAL_SIDE, (screen.height - height) / 2, UI_MODAL_WIDTH, height};
    struct ui_rect area = {box.x, box.y, box.w + UI_SHADOW, box.h + UI_SHADOW};
    uint32_t *under = ui_save(area);
    ui_modal(box);
    ui_modal_header(box, question, NULL, 0);
    if (text) {
        struct ui_rect r = {box.x + pad, box.y + pad + UI_TEXT_TITLE + UI_PAD, box.w - 2 * pad, explained};
        ui_text_wrap(r, text, UI_TEXT, 0, 0, BLACK);
    }
    int button_width = (box.w - 2 * pad - UI_GAP) / 2, top = box.y + box.h - pad - UI_BUTTON_HEIGHT;
    struct ui_rect no_button = {box.x + pad, top, button_width, UI_BUTTON_HEIGHT};
    struct ui_rect yes_button = {no_button.x + button_width + UI_GAP, top, button_width, UI_BUTTON_HEIGHT};
    ui_button(no_button, no, UI_PLAIN);
    ui_button(yes_button, yes, UI_FILLED);
    ui_show(area);

    int answer = -1;
    while (answer < 0) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_HOME) ui_go_home(), answer = 0; // l'écran dessous se ferme aussi
        if (type != UI_TAP) continue;
        if (ui_inside(yes_button, e.x, e.y)) answer = 1;
        else if (ui_inside(no_button, e.x, e.y) || !ui_inside(box, e.x, e.y)) answer = 0;
    }
    ui_restore(area, under);
    free(under);
    ui_show(area);
    return answer;
}
