// La préparation des images (display_prepare, lib/display.h) : les
// 16 gris, la couleur écrite pour le filtre de chaque point.
#include "display.h"
#include "display_prepare.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "screen.h"

// ---------------------------------------------------------------------------
// Les niveaux, et la trame : la même place garde le même seuil d'une image à l'autre
// ---------------------------------------------------------------------------

#define BLACK_POINT 16  // en dessous : noir franc
#define WHITE_POINT 235 // au-dessus : blanc franc (le fond, les marges)

static const uint8_t bayer8[8][8] = {
    {0, 32, 8, 40, 2, 34, 10, 42},  {48, 16, 56, 24, 50, 18, 58, 26},
    {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
    {3, 35, 11, 43, 1, 33, 9, 41},  {51, 19, 59, 27, 49, 17, 57, 25},
    {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21},
};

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

// ---------------------------------------------------------------------------
// Les vrais niveaux de l'écran, sans trame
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

static int prepared_colour;

int display_prepared_colour(void) {
    return prepared_colour;
}

int display_prepare_until(int x, int y, int w, int h, int (*stop)(void)) {
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > screen.width) w = screen.width - x;
    if (y + h > screen.height) h = screen.height - y;
    if (w <= 0 || h <= 0) return 0;
    int colour = prepared_colour = in_colour(x, y, w, h);
    return prepare_best(x, y, w, h, colour, stop);
}

void display_prepare(int x, int y, int w, int h) {
    display_prepare_until(x, y, w, h, NULL);
}
