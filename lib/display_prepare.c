// La préparation des images pour l'affichage choisi (display_prepare, lib/display.h) : la trame de Fast, les
// gris de Best, la couleur écrite pour le filtre de chaque point.
#include "display.h"
#include "display_prepare.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "screen.h"

// ---------------------------------------------------------------------------
// Les seuils de la trame : un octet devient blanc s'il dépasse le seuil de sa place à l'écran.
// La même place garde le même seuil d'une image à l'autre : un aplat ne change pas de points.
// ---------------------------------------------------------------------------

#define BLACK_POINT 16  // en dessous : noir franc
#define WHITE_POINT 235 // au-dessus : blanc franc (le fond, les marges, sans points de trame)

// Les seuils sont comparés à l'image avant les niveaux : un seuil t (de 0 à 255) y devient
#define BEFORE_LEVELS(t) (BLACK_POINT + (t) * (WHITE_POINT - BLACK_POINT) / 255)

static const uint8_t bayer8[8][8] = {
    {0, 32, 8, 40, 2, 34, 10, 42},  {48, 16, 56, 24, 50, 18, 58, 26},
    {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
    {3, 35, 11, 43, 1, 33, 9, 41},  {51, 19, 59, 27, 49, 17, 57, 25},
    {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21},
};

// Les seuils de chaque ligne de l'écran (y modulo 8), octet par octet, avant les niveaux.
// La transparence a un seuil de 0 : elle reste blanche (255).
static uint8_t *bayer_rows[8];

static int make_rows(void) {
    int bytes = screen.width * 4;
    for (int r = 0; r < 8; r++) {
        bayer_rows[r] = malloc(bytes);
        if (!bayer_rows[r]) return -1;
        for (int i = 0; i < bytes; i++) {
            bayer_rows[r][i] = i % 4 == 3 ? 0 : BEFORE_LEVELS(bayer8[r][(i / 4) & 7] * 4 + 2);
        }
    }
    return 0;
}

// ---------------------------------------------------------------------------
// La couleur. Devant chaque point de l'écran (Kaleido 3), un filtre rouge, vert ou bleu, en diagonales :
// le point (x, y) ne montre que la composante (x + y + 1) % 3 d'un pixel 0xAABBGGRR (0 rouge, 1 vert,
// 2 bleu ; mesuré dans l'état du driver après une page en couleur). On écrit donc nous-mêmes dans chaque
// point la valeur de sa composante (un gris, R = G = B), que le driver affiche telle quelle (CFA_SKIP).
// Son traitement couleur (CFA_G2) multiplie par 3 l'écart de chaque composante à la moyenne (mesuré) : les
// couleurs sortent de ce que l'écran peut montrer, et changent de teinte.
// ---------------------------------------------------------------------------

#define COLOUR_CHROMA 48 // un pixel est coloré si ses composantes s'écartent d'autant…
#define COLOUR_SHARE 200 // … et l'image est en couleur au-delà d'un pixel coloré sur 200

// La couleur poussée : l'écart de chaque composante à la luminosité, multiplié par 1,5 (/256), sans sortir de
// ce que l'écran peut montrer (colour_value). Mesuré à la caméra sur une page en couleur, contre l'image
// d'origine : la teinte reste juste (comme sans rien pousser), un peu plus de couleur ; à 2, elle se perd.
#define COLOUR_GAIN 384

static inline int filter_of(int x, int y) {
    return (x + y + 1) % 3;
}

// La valeur d'un point de filtre k pour la couleur c (ses trois composantes) : l'écart de la composante à
// la luminosité, multiplié par gain (/256), mais jamais au point d'en faire sortir une de 0..255 : la teinte
// reste.
static int colour_value(const int c[3], int k, int gain) {
    int lum = (77 * c[0] + 150 * c[1] + 29 * c[2]) >> 8;
    int high = c[0] > c[1] ? c[0] : c[1], low = c[0] < c[1] ? c[0] : c[1];
    high = c[2] > high ? c[2] : high, low = c[2] < low ? c[2] : low;
    if (high > lum && gain * (high - lum) > (255 - lum) * 256) gain = (255 - lum) * 256 / (high - lum);
    if (low < lum && gain * (lum - low) > lum * 256) gain = lum * 256 / (lum - low);
    return lum + (c[k] - lum) * gain / 256;
}

// Cette zone : en couleur (1) ou en gris (0). En gris, R = G = B partout (une image déjà préparée l'est
// toujours).
static int is_colour(int x0, int y0, int w, int h) {
    long coloured = 0, seen = 0;
    for (int y = y0; y < y0 + h; y += 4) {
        const uint8_t *row = (const uint8_t *)&screen.pixels[(size_t)y * screen.pixels_per_line];
        for (int x = x0; x < x0 + w; x += 4, seen++) {
            const uint8_t *p = &row[x * 4];
            int high = p[0] > p[1] ? p[0] : p[1], low = p[0] < p[1] ? p[0] : p[1];
            high = p[2] > high ? p[2] : high, low = p[2] < low ? p[2] : low;
            coloured += high - low >= COLOUR_CHROMA && high > 30 && low < 230;
        }
    }
    return coloured * COLOUR_SHARE > seen;
}

// La couleur pour cette zone, selon le réglage : Auto, l'image elle-même.
static int in_colour(int x, int y, int w, int h) {
    int c = display_colour();
    return c == DISPLAY_COLOUR || (c == DISPLAY_AUTO && is_colour(x, y, w, h));
}

// ---------------------------------------------------------------------------
// Fast : la netteté (l'écart d'un point à ses 4 voisins, divisé par 2, s'ajoute), les niveaux et la trame,
// d'un coup. Les calculs se font octet par octet (les 4 d'un pixel, transparence comprise, qui reste à 255),
// sans branche ni table : le compilateur les fait 8 ou 16 à la fois (NEON).
// ---------------------------------------------------------------------------

// En gris : current, la ligne ; up et down, ses voisines.
static void fast_row(const uint8_t *up, const uint8_t *current, const uint8_t *down, uint8_t *out,
                     const uint8_t *threshold, int bytes) {
    for (int i = 0; i < bytes; i++) { // les bords gauche et droit (un pixel) : sans netteté
        if (i == 4) i = bytes - 4;
        out[i] = current[i] > threshold[i] ? 255 : 0;
    }
    for (int i = 4; i < bytes - 4; i++) {
        int v = 3 * current[i] - ((current[i - 4] + current[i + 4] + up[i] + down[i]) >> 1);
        out[i] = v > threshold[i] ? 255 : 0;
    }
}

// En couleur : la netteté de chaque composante, puis la valeur du point pour son filtre (colour_value),
// tramée. (x0, y) : le premier point de la ligne, à l'écran.
static void fast_colour_row(const uint8_t *up, const uint8_t *current, const uint8_t *down, uint8_t *out,
                            const uint8_t *threshold, int bytes, int x0, int y) {
    for (int i = 0; i < bytes; i += 4) {
        int c[3];
        for (int k = 0; k < 3; k++) {
            int v = current[i + k];
            if (i > 0 && i < bytes - 4) v = 3 * v - ((current[i + k - 4] + current[i + k + 4] + up[i + k] + down[i + k]) >> 1);
            c[k] = v < 0 ? 0 : v > 255 ? 255 : v;
        }
        uint8_t bit = colour_value(c, filter_of(x0 + i / 4, y), COLOUR_GAIN) > threshold[i] ? 255 : 0;
        out[i] = out[i + 1] = out[i + 2] = bit;
        out[i + 3] = 255;
    }
}

// Une ligne de l'image dans out : telle quelle (en couleur), ou sa luminosité (en gris).
static void load_row(uint8_t *out, const uint8_t *row, int bytes, int colour) {
    if (colour) {
        memcpy(out, row, bytes);
        return;
    }
    for (int i = 0; i < bytes; i += 4) {
        out[i] = out[i + 1] = out[i + 2] = (77 * row[i] + 150 * row[i + 1] + 29 * row[i + 2]) >> 8;
        out[i + 3] = 255;
    }
}

// Toutes les 64 lignes, un préparatif fait d'avance s'arrête si stop() rend 1 (un geste attend).
#define STOP_ROWS 64
int display_stopped(int (*stop)(void), int row) {
    return stop && row % STOP_ROWS == STOP_ROWS - 1 && stop();
}

static int phase; // display_set_phase

void display_set_phase(int rows) {
    phase = rows & 7;
}

const uint8_t *display_dither_row(int y) {
    return bayer8[(y + phase) & 7];
}

// Fast sur une zone (ses voisins hors de la zone : le point lui-même). -1 si arrêtée (stop).
static int prepare_fast(int x0, int top, int w, int height, int colour, int (*stop)(void)) {
    int bytes = w * 4, stride = screen.pixels_per_line * 4;
    uint8_t *pixels = (uint8_t *)screen.pixels + (size_t)x0 * 4;
    static uint8_t *rows[3];
    static int room;
    if (room < bytes) {
        for (int k = 0; k < 3; k++) free(rows[k]), rows[k] = malloc(bytes);
        room = rows[0] && rows[1] && rows[2] ? bytes : 0;
        if (!room) return 0;
    }
    uint8_t *previous = rows[0], *current = rows[1], *next = rows[2];
    load_row(current, &pixels[(size_t)top * stride], bytes, colour);
    memcpy(previous, current, bytes);
    for (int y = top; y < top + height; y++) {
        uint8_t *row = &pixels[(size_t)y * stride];
        if (y + 1 < top + height) load_row(next, row + stride, bytes, colour);
        else memcpy(next, current, bytes);
        const uint8_t *threshold = bayer_rows[(y + phase) & 7] + (size_t)x0 * 4;
        if (colour) fast_colour_row(previous, current, next, row, threshold, bytes, x0, y);
        else fast_row(previous, current, next, row, threshold, bytes);
        uint8_t *swap = previous;
        previous = current, current = next, next = swap;
        if (display_stopped(stop, y - top)) return -1;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Best : les vrais niveaux de l'écran, sans trame
// ---------------------------------------------------------------------------

#define BEST_GAMMA 1.15  // les gris moyens un peu plus sombres : l'encre les rend pâles
#define BEST_SHARPEN 100 // la netteté : l'écart du point à ses 4 voisins, ajouté (en %)

// Les niveaux (noir et blanc francs aux extrémités) et la courbe des gris, en une table.
static uint8_t best_curve[256];

static void make_curve(void) {
    for (int v = 0; v < 256; v++) {
        double x = (v - BLACK_POINT) / (double)(WHITE_POINT - BLACK_POINT);
        x = x < 0 ? 0 : x > 1 ? 1 : x;
        best_curve[v] = (uint8_t)(pow(x, BEST_GAMMA) * 255 + 0.5);
    }
}

static uint8_t clamp8(int v) {
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

// En gris : la luminosité, nette, sur la courbe, arrondie au plus proche des 16 gris (le driver tronquerait).
// Les gris 14 et 2 deviennent blanc et noir : leurs états servent aux bords « plus » (lib/waveform.h).
// En couleur : dans chaque point, sa composante (colour_value), nette, sur la courbe, arrondie de même.
static int prepare_best(int x0, int y0, int w, int h, int colour, int (*stop)(void)) {
    if (!best_curve[255]) make_curve();
    static uint8_t *luma;
    static size_t room;
    size_t n = (size_t)w * h;
    if (room < n) {
        free(luma);
        luma = malloc(n);
        room = luma ? n : 0;
        if (!luma) return 0;
    }
    for (int y = 0; y < h; y++) {
        const uint8_t *row = (const uint8_t *)&screen.pixels[(size_t)(y0 + y) * screen.pixels_per_line + x0];
        for (int x = 0; x < w; x++) {
            const uint8_t *p = &row[x * 4];
            luma[(size_t)y * w + x] = (77 * p[0] + 150 * p[1] + 29 * p[2]) >> 8;
        }
        if (display_stopped(stop, y)) return -1;
    }
    for (int y = 0; y < h; y++) {
        uint8_t *row = (uint8_t *)&screen.pixels[(size_t)(y0 + y) * screen.pixels_per_line + x0];
        for (int x = 0; x < w; x++) {
            size_t i = (size_t)y * w + x;
            int c = luma[i], around = c;
            if (x > 0 && x < w - 1 && y > 0 && y < h - 1) around = (luma[i - 1] + luma[i + 1] + luma[i - w] + luma[i + w]) >> 2;
            int detail = (c - around) * BEST_SHARPEN / 100; // ajouté à la valeur du point
            uint8_t *p = &row[x * 4];
            int v = c + detail;
            if (colour) {
                int rgb[3] = {p[0], p[1], p[2]};
                v = colour_value(rgb, filter_of(x0 + x, y0 + y), COLOUR_GAIN) + detail;
            }
            v = best_curve[clamp8(v)];
            v = (v * 15 + 127) / 255 * 17;              // un des 16 gris
            v = v == 14 * 17 ? 255 : v == 2 * 17 ? 0 : v; // 14 et 2 : blanc et noir (voir state_of)
            p[0] = p[1] = p[2] = (uint8_t)v;
            p[3] = 255;
        }
        if (display_stopped(stop, y)) return -1;
    }
    return 0;
}

int display_prepare_until(int x, int y, int w, int h, int (*stop)(void)) {
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > screen.width) w = screen.width - x;
    if (y + h > screen.height) h = screen.height - y;
    if (w <= 0 || h <= 0) return 0;
    int colour = in_colour(x, y, w, h);
    if (display_mode() != DISPLAY_FAST) return prepare_best(x, y, w, h, colour, stop);
    if (!bayer_rows[0] && make_rows() < 0) return 0;
    return prepare_fast(x, y, w, h, colour, stop);
}

void display_prepare(int x, int y, int w, int h) {
    display_prepare_until(x, y, w, h, NULL);
}
