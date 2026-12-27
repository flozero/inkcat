// Une page de notes : des traits, chacun une suite de points (des vecteurs, pas des pixels),
// pour pouvoir annuler, gommer et redessiner à n'importe quelle taille.
//
// Les coordonnées sont celles de la page (0, 0 : son coin haut gauche), en pixels de l'écran.
// Un trait gommé ou annulé reste dans la liste (erased) : annuler et refaire le font revenir.
#pragma once
#include <stdint.h>

#include "ui.h"

#define PAGE_WIDTH 1264  // la largeur de l'écran
#define PAGE_HEIGHT 1560 // l'écran sous la barre d'outils

enum { TEMPLATE_BLANK, TEMPLATE_LINED, TEMPLATE_GRID };

struct point {
    int16_t x, y;
    int16_t size; // l'épaisseur à ce point, en % de celle du trait : 100 au doigt, selon la pression au stylet
};

struct stroke {
    int width;              // l'épaisseur, en pixels
    int count, capacity;
    struct point *points;
    struct ui_rect box;     // le rectangle qui contient tout le trait (épaisseur comprise)
    int erased;             // 1 : gommé ou annulé
    int highlight;          // 1 : un trait de surligneur (jaune clair, sous l'encre)
};

struct page {
    int template; // TEMPLATE_...
    struct stroke *strokes;
    int count, capacity;
};

// Un nouveau trait (vide) à la fin de la page : rend son numéro.
int page_add_stroke(struct page *p, int width);
// Ajoute un point au trait, d'épaisseur size (en % de celle du trait). 0 si le point est trop près
// du précédent (ignoré), 1 sinon.
int stroke_add_point(struct stroke *s, int x, int y, int size);
// Vide la page (libère les traits).
void page_free(struct page *p);

// Le fichier d'une page, en texte : « template 1 », puis une ligne par trait visible :
// « s <épaisseur> <nombre de points> x y x y … » ; un trait d'épaisseur variable (le stylet) :
// « v <épaisseur> <nombre de points> x y size x y size … » ; le surligneur : « h », comme « s ». Écrit dans un fichier à côté, puis renommé :
// une coupure pendant l'écriture ne perd jamais l'ancienne version. 0 si ok, -1 sinon.
int page_save(const struct page *p, const char *path);
// Lit une page (une page vide si le fichier manque). 0 si ok, -1 sinon.
int page_load(struct page *p, const char *path);
