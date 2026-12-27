#include "icons.h"

#include <math.h>
#include <stdio.h>

#define FULL 224 // les icônes sont dessinées pour une zone de cette taille, puis mises à l'échelle de la leur
#define STROKE 5 // l'épaisseur des traits dans cette zone (~16 mm)

static struct ui_rect area; // la zone de l'icône en cours : 0, 0 est son centre

static void place(struct ui_rect r) {
    area = r;
}

static int size(int v) {
    return (int)lroundf((float)v * area.w / FULL);
}

static int px(int x) {
    return area.x + area.w / 2 + size(x);
}

static int py(int y) {
    return area.y + area.h / 2 + size(y);
}

static struct ui_rect rect(struct ui_rect r) {
    return (struct ui_rect){px(r.x), py(r.y), size(r.x + r.w) - size(r.x), size(r.y + r.h) - size(r.y)};
}

static void line(int x0, int y0, int x1, int y1, int width, uint32_t color) {
    ui_line(px(x0), py(y0), px(x1), py(y1), size(width), color);
}

static void circle(int x, int y, int radius, int width, uint32_t color) {
    ui_circle(px(x), py(y), size(radius), size(width), color);
}

static void arc(int x, int y, int radius, int width, int from, int to, uint32_t color) {
    ui_arc(px(x), py(y), size(radius), size(width), from, to, color);
}

static void fill(struct ui_rect r, uint32_t color) {
    ui_fill(rect(r), color);
}

static void fill_round(struct ui_rect r, int radius, uint32_t color) {
    ui_fill_round(rect(r), size(radius), color);
}

static void frame_round(struct ui_rect r, int radius, int width, uint32_t color) {
    ui_frame_round(rect(r), size(radius), size(width), color);
}

static void polygon(const int *p, int count, uint32_t color) {
    int scaled[16];
    for (int i = 0; i < count; i++) scaled[2 * i] = px(p[2 * i]), scaled[2 * i + 1] = py(p[2 * i + 1]);
    ui_polygon(scaled, count, color);
}

static void text_center(struct ui_rect r, const char *text, int height, int bold, uint32_t color) {
    ui_text_center(rect(r), text, size(height), bold, color);
}

// Un cadre de traits : le tour d'un polygone (points x0, y0, x1, y1…).
static void outline(const int *p, int count, uint32_t ink) {
    for (int i = 0; i < count; i++) {
        int j = (i + 1) % count;
        line(p[2 * i], p[2 * i + 1], p[2 * j], p[2 * j + 1], STROKE, ink);
    }
}

// Une page de BD découpée en cases, avec une bulle.
void icon_mangas(struct ui_rect r, uint32_t ink, uint32_t paper) {
    place(r);
    int cx = 0, cy = 0, w = 116, h = 148;
    int left = cx - w / 2, top = cy - h / 2;
    frame_round((struct ui_rect){left, top, w, h}, 10, STROKE, ink);
    int gutter = top + 64;
    fill((struct ui_rect){left, gutter - 3, w, STROKE}, ink);   // entre les cases du haut et du bas
    line(cx + 12, gutter, cx - 4, top + h - 3, STROKE, ink);    // la case du bas, coupée en biais
    // La bulle : un rond et sa pointe.
    int bx = cx, by = top + 30;
    int tail[] = {bx - 14, by + 8, bx - 26, by + 26, bx - 2, by + 14};
    polygon(tail, 3, ink);
    circle(bx, by, 20, 0, ink);
    circle(bx, by, 14, 0, paper);
    fill((struct ui_rect){bx - 15, by + 6, 10, 6}, paper);
}

// Un livre ouvert, avec des lignes de texte.
void icon_reading(struct ui_rect r, uint32_t ink, uint32_t paper) {
    place(r);
    (void)paper;
    int cx = 0, cy = 0;
    int left[] = {cx, cy - 52, cx - 88, cy - 66, cx - 88, cy + 52, cx, cy + 66};
    int right[] = {cx, cy - 52, cx + 88, cy - 66, cx + 88, cy + 52, cx, cy + 66};
    outline(left, 4, ink);
    outline(right, 4, ink);
    for (int i = 0; i < 3; i++) {
        int y = cy - 26 + i * 26;
        line(cx - 66, y - 8, cx - 22, y - 2, 4, ink);
        line(cx + 22, y - 2, cx + 66, y - 8, 4, ink);
    }
}

// Un livre fermé, vu de face : la couverture, la tranche à gauche, le titre.
void icon_books(struct ui_rect r, uint32_t ink, uint32_t paper) {
    place(r);
    (void)paper;
    int cx = 0, cy = 0, w = 112, h = 148;
    int left = cx - w / 2, top = cy - h / 2;
    frame_round((struct ui_rect){left, top, w, h}, 10, STROKE, ink);
    fill((struct ui_rect){left + 22, top, STROKE, h}, ink); // la reliure
    line(left + 46, top + 40, left + w - 22, top + 40, 6, ink);
    line(left + 46, top + 62, left + w - 34, top + 62, 4, ink);
}

// Un crayon en biais, qui vient d'écrire une ligne.
void icon_notes(struct ui_rect r, uint32_t ink, uint32_t paper) {
    place(r);
    int cx = 0, cy = -10;
    // Le crayon à plat, pointe à gauche, puis tourné de 45°.
    int flat[] = {-56, -20, 64, -20, 64, 20, -56, 20, -96, 0};
    int turned[10];
    float c = cosf((float)M_PI / 4), s = sinf((float)M_PI / 4);
    for (int i = 0; i < 5; i++) {
        float x = flat[2 * i], y = flat[2 * i + 1];
        turned[2 * i] = cx + (int)(x * c + y * s);
        turned[2 * i + 1] = cy + (int)(-x * s + y * c);
    }
    // turned : la pointe est en bas à gauche.
    polygon(turned, 5, ink);
    int inner[10];
    float shrink[] = {-50, -13, 57, -13, 57, 13, -50, 13, -82, 0};
    for (int i = 0; i < 5; i++) {
        float x = shrink[2 * i], y = shrink[2 * i + 1];
        inner[2 * i] = cx + (int)(x * c + y * s);
        inner[2 * i + 1] = cy + (int)(-x * s + y * c);
    }
    polygon(inner, 5, paper);
    // La mine, et la bague près de la gomme.
    circle(turned[8], turned[9], 9, 0, ink);
    int band_x = cx + (int)(40 * c), band_y = cy - (int)(40 * s);
    line(band_x - (int)(18 * s), band_y - (int)(18 * c), band_x + (int)(18 * s), band_y + (int)(18 * c), 6, ink);
    int tip_x = cx + (int)(-56 * c), tip_y = cy + (int)(56 * s);
    line(tip_x - (int)(18 * s), tip_y - (int)(18 * c), tip_x + (int)(18 * s), tip_y + (int)(18 * c), 6, ink);
    // La ligne écrite, sous la pointe.
    line(turned[8] + 24, turned[9] + 20, 90, turned[9] + 20, 5, ink);
}

// Un soleil derrière un nuage.
void icon_weather(struct ui_rect r, uint32_t ink, uint32_t paper) {
    place(r);
    int cx = 10, cy = 22;
    int sx = cx - 40, sy = cy - 42;
    circle(sx, sy, 34, STROKE, ink);
    for (int i = 0; i < 8; i++) {
        float a = i * (float)M_PI / 4;
        line(sx + (int)(44 * cosf(a)), sy + (int)(44 * sinf(a)), sx + (int)(54 * cosf(a)),
                sy + (int)(54 * sinf(a)), 6, ink);
    }
    // Le nuage : des ronds et une base, d'abord pleins (le trait), puis le fond un peu plus petit.
    for (int pass = 0; pass < 2; pass++) {
        uint32_t color = pass ? paper : ink;
        int d = pass ? STROKE : 0;
        circle(cx - 34, cy + 16, 36 - d, 0, color);
        circle(cx + 14, cy - 6, 48 - d, 0, color);
        circle(cx + 62, cy + 20, 32 - d, 0, color);
        fill_round((struct ui_rect){cx - 70 + d, cy + 16, 164 - 2 * d, 36 - d}, 18 - d, color);
    }
}

// Un dossier : l'onglet en haut à gauche, une feuille qui dépasse.
void icon_files(struct ui_rect r, uint32_t ink, uint32_t paper) {
    place(r);
    int cx = 0, cy = 0, w = 168, h = 124;
    int left = cx - w / 2, top = cy - h / 2 + 14;
    int tab[] = {left + 4, top + 12, left + 4, top - 18, left + 58, top - 18, left + 74, top};
    for (int i = 0; i < 3; i++) line(tab[2 * i], tab[2 * i + 1], tab[2 * i + 2], tab[2 * i + 3], STROKE, ink);
    frame_round((struct ui_rect){left + 24, top - 6, w - 48, 40}, 6, STROKE - 2, ink); // la feuille
    fill((struct ui_rect){left, top + 14, w, h - 14}, paper);
    frame_round((struct ui_rect){left, top + 14, w, h - 14}, 10, STROKE, ink);
}

// Les jeux à deux : une manette (deux poignées, une croix, deux boutons).
void icon_games(struct ui_rect r, uint32_t ink, uint32_t paper) {
    place(r);
    int cx = 0, cy = 0, w = 176, h = 104;
    struct ui_rect body = {cx - w / 2, cy - h / 2, w, h};
    fill_round(body, h / 2, ink);
    fill_round(ui_inset(body, STROKE), h / 2 - STROKE, paper);
    int cross = cx - 44, bx = cx + 44;
    fill((struct ui_rect){cross - 20, cy - 6, 40, 12}, ink); // la croix
    fill((struct ui_rect){cross - 6, cy - 20, 12, 40}, ink);
    circle(bx - 14, cy + 8, 9, 0, ink); // les deux boutons
    circle(bx + 14, cy - 8, 9, 0, ink);
}

// Un engrenage : huit dents pleines autour d'une roue creuse, le moyeu au milieu.
void icon_settings(struct ui_rect r, uint32_t ink, uint32_t paper) {
    place(r);
    int cx = 0, cy = 0;
    for (int i = 0; i < 8; i++) {
        float a = i * (float)M_PI / 4;
        line(cx + (int)(56 * cosf(a)), cy + (int)(56 * sinf(a)), cx + (int)(74 * cosf(a)), cy + (int)(74 * sinf(a)),
                24, ink);
    }
    circle(cx, cy, 60, 0, ink);
    circle(cx, cy, 60 - STROKE, 0, paper);
    circle(cx, cy, 22, STROKE, ink);
}

// Un casque : l'arceau en arc, deux écouteurs pleins.
void icon_audiobooks(struct ui_rect r, uint32_t ink, uint32_t paper) {
    place(r);
    (void)paper;
    int cx = 0, cy = 8;
    arc(cx, cy, 64, STROKE + 2, 0, 180, ink);
    line(cx - 64, cy, cx - 64, cy + 24, STROKE + 2, ink);
    line(cx + 64, cy, cx + 64, cy + 24, STROKE + 2, ink);
    fill_round((struct ui_rect){cx - 82, cy - 4, 34, 64}, 12, ink);
    fill_round((struct ui_rect){cx + 48, cy - 4, 34, 64}, 12, ink);
}

// Deux cartes, « Aa » sur celle de devant.
void icon_words(struct ui_rect r, uint32_t ink, uint32_t paper) {
    place(r);
    int cx = 0, cy = 0;
    struct ui_rect back = {cx - 44, cy - 72, 120, 120}, front = {cx - 76, cy - 44, 120, 120};
    frame_round(back, 16, STROKE, ink);
    fill_round(front, 16, paper);
    frame_round(front, 16, STROKE, ink);
    text_center(front, "Aa", 64, 1, ink);
}

// Une minuterie : un cadran, son bouton en haut, une aiguille.
void icon_timer(struct ui_rect r, uint32_t ink, uint32_t paper) {
    place(r);
    int cy = 10;
    line(0, cy - 66, 0, cy - 82, 12, ink);
    line(-18, cy - 84, 18, cy - 84, 10, ink);
    line(48, cy - 50, 58, cy - 60, 10, ink);
    circle(0, cy, 68, 0, ink);
    circle(0, cy, 66 - STROKE, 0, paper);
    line(0, cy, 26, cy - 30, 6, ink);
    circle(0, cy, 8, 0, ink);
}
