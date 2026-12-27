// Dessiner une image (RGB, lib/image.h) dans un rectangle de l'écran, en mémoire.
#pragma once
#include <stdint.h>

#include "ui.h"

enum { DRAW_FIT, DRAW_FILL };
// DRAW_FIT : toute l'image, la plus grande possible, centrée (le reste de r ne change pas).
// DRAW_FILL : r tout entier, l'image coupée au besoin (au milieu).
// Agrandie ou réduite en douceur (bilinéaire ; une moyenne au-delà de deux fois plus petite).
// Rend la partie de r couverte.
struct ui_rect draw_image(struct ui_rect r, const uint8_t *rgb, int width, int height, int mode);
// Pareil, dans une autre image de la taille de l'écran (stride pixels par ligne).
struct ui_rect draw_image_into(uint32_t *pixels, int stride, struct ui_rect r, const uint8_t *rgb, int width,
                               int height, int mode);

// Une couverture : l'image du fichier path dans r (DRAW_FILL), avec un cadre fin.
// Sans image lisible : un cadre et le titre. L'image est préparée pour l'affichage choisi (display_prepare).
void draw_cover(struct ui_rect r, const char *path, const char *title);
