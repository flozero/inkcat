// Dessiner une page (le modèle, les traits) dans des pixels : l'écran, une vignette ou un export.
//
// Les traits sont lissés : une courbe passe par le milieu de chaque paire de points, guidée par
// les points eux-mêmes (des courbes de Bézier quadratiques), avec des bouts et des jointures
// ronds et une épaisseur constante. Noir et blanc pur : rien de gris (les modes rapides de
// l'écran, A2 et DU, ne savent faire que du noir et du blanc).
#pragma once
#include <stdint.h>

#include "page.h"
#include "screen.h"
#include "ui.h"

// Où dessiner : des pixels (0xAABBGGRR, comme l'écran) et l'échelle de la page dedans.
struct target {
    uint32_t *pixels;
    int stride;        // les pixels d'une ligne
    int width, height; // la taille, en pixels de la cible
    float scale;       // 1 : l'écran ; moins pour une vignette
};

// La page sur l'écran, sous la barre d'outils (top : son haut).
struct target target_screen(int top);

// Toute la page dans la zone clip (en coordonnées de la page) : le blanc, le modèle, les traits.
void draw_page(const struct target *t, const struct page *p, struct ui_rect clip);
// Le jaune du surligneur, clair : l'encre reste lisible dessous.
#define HIGHLIGHT_COLOR RGB(255, 232, 90)

// Le morceau de trait apporté par son point i (le dernier ajouté), et le bout jusqu'au point i
// (redessiné proprement par le morceau suivant). Rend la zone touchée (coordonnées de la page).
// Le surligneur, pendant qu'on l'écrit (l'encre rapide ne fait que du noir et blanc) : une trame
// d'un point noir sur quatre, sur le papier seulement ; le jaune vient avec l'affichage propre.
struct ui_rect draw_stroke_piece(const struct target *t, const struct stroke *s, int i);

// Les rectangles.
