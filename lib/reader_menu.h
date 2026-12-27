// Le menu des lecteurs (mangas, livres), ouvert par un appui long, une fenêtre en bas de l'écran
// (ui_modal_bottom) : en titre, où on en
// est, puis des lignes de réglages (chacune seulement si le lecteur en a besoin) : la
// taille du texte, l'interligne, la force du zoom (double toucher), l'ajustement de la page
// (Fit page, Fill width), la mise en page d'un PDF (Original, Reflow) ; puis des boutons par deux : par défaut ceux des mangas (chapitre d'avant
// ou d'après, « Series » : la page de la série), ou ceux que le lecteur donne (items). Pas de
// « Refresh » : la barre d'état, montrée avec le menu, a le sien. Les réglages communs des
// lecteurs sont ici aussi. L'affichage (Fast, Best) se choisit pour tous les écrans dans le centre de
// contrôle (lib/display.h).
#pragma once

#include "ui.h"

// Les forces du zoom, en % de plus (50 : une fois et demie) ; 50 par défaut.
#define ZOOMS 4
extern const int zoom_steps[ZOOMS];
#define ZOOM_DEFAULT 50

// L'ajustement des pages, gardé par série (ou par livre) :
//   VIEW_FIT_PAGE   la page entière, à sa proportion (en vertical : une image plus étroite que
//                   l'écran garde sa taille, centrée ; plus large, elle est réduite) ;
//   VIEW_FILL_WIDTH toute la largeur de l'écran (une page plus haute que l'écran se lit en
//                   plusieurs fois, aux boutons).
enum { VIEW_FIT_PAGE, VIEW_FILL_WIDTH, VIEWS };
extern const char *const view_names[VIEWS];

// La mise en page d'un PDF (les livres) : LAYOUT_ORIGINAL ses pages telles quelles, LAYOUT_REFLOW son
// texte remis en page comme un EPUB.
enum { LAYOUT_ORIGINAL, LAYOUT_REFLOW, LAYOUTS };
extern const char *const layout_names[LAYOUTS];

enum {
    READER_MENU_NOTHING,
    READER_MENU_CLOSE,
    READER_MENU_ZOOM,     // une autre force de zoom (zoom)
    READER_MENU_VIEW,     // un autre ajustement (view)
    READER_MENU_PREVIOUS, // le chapitre d'avant
    READER_MENU_NEXT,     // le chapitre d'après
    READER_MENU_CHAPTERS, // la table des matières (les livres)
    READER_MENU_BACK,     // retour à la série
    READER_MENU_LIBRARY,  // retour à la bibliothèque
    READER_MENU_SIZE,     // une autre taille de texte (size)
    READER_MENU_SPACING,  // un autre interligne (spacing)
    READER_MENU_HIGHLIGHT, // surligner (les livres)
    READER_MENU_NOTES,    // les notes et les passages surlignés
    READER_MENU_LAYOUT,   // une autre mise en page (layout)
    READER_MENU_LISTEN,   // lire à voix haute (les livres)
    READER_MENU_SEARCH,   // chercher un mot (les livres)
};

// Un bouton de la partie basse : son texte et son action (un READER_MENU_...).
struct reader_menu_item {
    const char *label;
    int action;
};

#define READER_MENU_ITEMS 8
struct reader_menu {
    const char *title, *info;                       // le chapitre ; la page ou la position
    int zoom, view;                                 // les choix actuels (zoom : un de zoom_steps)
    int previous, next;                             // 1 s'il y a un chapitre avant, après
    int sizes, size;         // le nombre de tailles de texte (0 : pas de ligne « Text »), et le choix
    int spacings, spacing;   // le nombre d'interlignes (0 : pas de ligne « Lines »), et le choix
    int no_view;             // 1 : pas de ligne Fit page / Fill width (un livre qui se met en page)
    int layouts, layout;     // LAYOUTS : la ligne Original / Reflow (un PDF), 0 : pas de ligne ; le choix
    struct reader_menu_item items[READER_MENU_ITEMS]; // les boutons par deux (aucun : ceux des mangas)
};

// Dessine le menu (en mémoire seulement). Rend la zone qu'il couvre, à afficher.
struct ui_rect reader_menu_draw(const struct reader_menu *m);

// Un toucher pendant que le menu est ouvert : rend ce qu'il faut faire (un READER_MENU_...).
// Pour ZOOM, VIEW, SIZE, SPACING et LAYOUT, le choix touché est mis dans m.
int reader_menu_tap(struct reader_menu *m, int x, int y);
