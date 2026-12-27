// Les jeux à deux : la liseuse tenue en paysage (les boutons de page en bas), un joueur à gauche, un à droite,
// chacun avec un des deux boutons de page. Le toucher sert aux menus et à la croix (revenir au menu).
//
// Tout se dessine sur une toile en paysage (LAND_W × LAND_H) avec les fonctions de lib/ui : land_begin fait
// pointer `screen` sur la toile, land_end le remet. land_push recopie une zone de la toile dans l'écran,
// tournée d'un quart de tour, et l'affiche (A2 pour ce qui bouge, DU entre deux tours, un flash entre deux manches).
#pragma once
#include <stdint.h>

#include "screen.h"
#include "ui.h"

#define LAND_W 1680
#define LAND_H 1264

enum { LEFT, RIGHT };

// La toile : à ouvrir une fois (après ui_open).
int land_open(void);
// Dessiner sur la toile (ui_fill, ui_text… en coordonnées paysage), puis revenir à l'écran.
// Ne pas appeler ui_wait entre les deux : la veille dessinerait sur la toile.
void land_begin(void);
void land_end(void);

// L'effacement : une zone qu'un objet vient de quitter (déjà blanche sur la toile), affichée en GL16 partiel,
// sans flash. A2 laisse une trace quand un point passe du noir au blanc ; GL16 le ramène à un vrai blanc.
// ~400 ms : on ne l'attend pas (l'ancienne place s'efface pendant que l'objet continue).
#define LAND_CLEAN 100
// Au propre, avec un flash (entre deux manches).
#define LAND_FLASH 101

// Recopie la zone r de la toile dans l'écran (tournée) et demande son affichage : waveform WAVEFORM_A2,
// WAVEFORM_DU ou LAND_CLEAN.
void land_push(struct ui_rect r, int waveform);
// Toute la toile : WAVEFORM_DU, LAND_CLEAN ou LAND_FLASH ; attend la fin.
void land_show_all(int waveform);
// Attend la fin de tous les affichages demandés.
void land_wait(void);

// La croix, en haut à droite : revenir au menu.
#define LAND_CLOSE ((struct ui_rect){LAND_W - UI_TOUCH, 0, UI_TOUCH, UI_TOUCH})
// La croix dans la zone r (LAND_CLOSE, PORT_CLOSE).
void close_icon(struct ui_rect r);

// Les deux boutons, un par joueur. pads_pump lit les gestes jusqu'à l'heure until (now_ms) : appuis,
// relâchés, boutons tenus ; rend plus tôt après un bouton ou un toucher. 1 si la croix a été touchée (quitter), 0 sinon.
struct pads {
    int held[2];        // le bouton est tenu
    int presses[2];     // appuis depuis le dernier pads_clear
    int releases[2];    // relâchés depuis le dernier pads_clear
    long down_ms[2];    // l'heure du dernier appui
    long held_for[2];   // au dernier relâché : combien de temps il a été tenu
    int tapped;         // un toucher ailleurs que sur la croix (les menus) : tap_x, tap_y en paysage
    int tap_x, tap_y;
};
void pads_reset(struct pads *p);
void pads_clear(struct pads *p); // remet à zéro les compteurs (pas les boutons tenus)
int pads_pump(struct pads *p, long until);

// Un texte centré horizontalement en cx, en haut à y.
void text_mid(int cx, int y, const char *text, int size, int bold, uint32_t color);

// L'écran « Prêts ? » : le titre, deux lignes, une case par joueur qui se noircit quand il appuie, et « Swap sides »
// (gardé dans data/games/sides) si le bouton de gauche noircit la case de droite.
// Rend 0 quand les deux ont appuyé, 1 si la croix a été touchée.
int ready_screen(const char *title, const char *line1, const char *line2);

// Les jeux : 0 à la fin (la croix).
int snake2_play(void);
int crosswind_play(void);
// Hidden Word : en portrait, au toucher (sans la toile).
int words_play(void);
// Last Leaf : de même (apps/games/leaf.c).
int leaf_play(void);

// ---------------------------------------------------------------------------
// Les jeux en portrait (au toucher ou au stylet), sans la toile : directement sur l'écran (portrait.c).
// ---------------------------------------------------------------------------

// La croix, en haut à droite : revenir au menu.
#define PORT_CLOSE ((struct ui_rect){screen.width - UI_TOUCH, 0, UI_TOUCH, UI_TOUCH})
#define PORT_SCREEN ((struct ui_rect){0, 0, screen.width, screen.height})
// Tout l'écran avec un flash, plus aucune trace (la couleur préparée) : l'ouverture d'un jeu, « Pass the
// reader », la fin.
void port_show_flash(void);
// Une zone redessinée en entier : préparée (la couleur) et affichée au propre, sans flash.
void port_show(struct ui_rect r);
// Un bouton enfoncé sous le doigt (DU), avant son action.
void port_press(struct ui_rect r, const char *label);

// « Pass the reader to … » : un titre, une ligne, Start. Avec un flash, qui efface les secrets de l'écran
// d'avant ; l'écran d'après vient au propre (port_show), sans flash. 0 : Start, 1 : la croix.
int pass_screen(const char *title, const char *line);

// La fin d'une partie : un titre, deux lignes (ou NULL), extra (ou NULL) dessine dans la zone libre du milieu.
// Avec un flash. Rend 0 pour « Play again », 1 pour « Menu » (ou la croix).
int end_screen(const char *title, const char *line1, const char *line2, void (*extra)(struct ui_rect area));

// Les jeux en portrait, et leur petit dessin pour le menu (centré en (cx, cy), dans 360 × 150).
int doodle_play(void);
void doodle_picture(int cx, int cy);
int seaduel_play(void);
void seaduel_picture(int cx, int cy);
int colourcode_play(void);
void colourcode_picture(int cx, int cy);
