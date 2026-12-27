// Du texte, avec une police TrueType (lue par stb_truetype). Accents compris (UTF-8).
#pragma once
#include <stdint.h>

// Deux polices : normale et grasse. text_load charge l'une ou l'autre (0 si ok, -1 si erreur, message affiché),
// text_set_font choisit celle des prochains text_width et text_draw (la normale si l'autre manque).
enum { TEXT_REGULAR, TEXT_BOLD };
int text_load(int which, const char *font_path);
void text_set_font(int which);

// La largeur du texte, en pixels, pour une police de size pixels de haut.
int text_width(const char *text, int size);

// 1 : le texte est tracé net, chaque point dans sa couleur ou pas du tout, un peu plus épais
// (pour un affichage en noir et blanc, DU ou A2, qui ne montre pas les gris des bords lissés).
// 0 (au départ) : bords lissés.
void text_set_sharp(int sharp);

// Dessine le texte en mémoire (rien ne bouge encore à l'écran). (x, y) : le coin haut gauche de la ligne.
void text_draw(int x, int y, const char *text, int size, uint32_t color);
