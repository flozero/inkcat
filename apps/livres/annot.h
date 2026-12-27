// Les annotations d'un livre : des passages surlignés et des dessins à l'encre, chacun avec un commentaire ou
// non (struct mark, store.h ; gardés dans data/livres/marks/<id>.json).
//
// Un surlignage s'accroche aux ancres du texte (doc.h) : il reste sur les mêmes mots quand la taille du texte
// change. Un dessin aussi : chaque point s'accroche au caractère le plus près, à une place comptée en hauteurs
// de ce caractère ; à une autre taille, chaque morceau du trait suit son mot, à la nouvelle échelle. Deux points
// qui se suivent restent reliés tant qu'ils sont proches (moins d'une ligne et demie) : un trait sur des mots
// qu'une autre mise en page envoie sur deux lignes est coupé en morceaux, chacun avec son mot.
//
// Le stylet : tenir la moitié basse du bouton en écrivant annote avec l'outil choisi (Marker : le trait
// surligne les mots qu'il couvre ; Pen : l'encre telle quelle) ; un clic de la moitié haute ouvre le menu des
// annotations (l'outil, la couleur, l'épaisseur). L'encre s'affiche tout de suite (ink.h), puis sa zone est
// réaffichée proprement, sans flash.
#pragma once
#include "doc.h"
#include "store.h"
#include "touch.h"
#include "ui.h"

enum { ANNOT_MARKER, ANNOT_PEN, ANNOT_TOOLS };
#define ANNOT_COLORS 5
#define ANNOT_THICKNESSES 3

// La page à l'écran (reader.c) : la page rendue (son coin en (ox, oy) de l'écran, sa partie (sx, sy) en haut à
// gauche de la zone), à l'échelle scale (pixels par point).
struct annot_view {
    fz_location loc;
    fz_pixmap *pix; // NULL : pas de page
    float scale;
    int ox, oy, sx, sy;
    struct ui_rect area;
};

// Dessine les annotations de la page par-dessus la page déjà recopiée dans l'écran (en mémoire).
void annot_paint(const struct annot_view *v);

// L'annotation sous (x, y) de l'écran (le dernier dessiné d'abord), -1 s'il n'y en a pas.
int annot_hit(const struct annot_view *v, int x, int y);

// Le caractère sous (x, y) de l'écran (son rang dans doc_text), -1 s'il n'y a pas de texte là (une marge…).
int annot_char(const struct annot_view *v, int x, int y);

// Un trait qui annote, du premier état posé (first, stylet ou doigt) jusqu'au lever : l'encre tout de suite,
// puis l'annotation est ajoutée et enregistrée. Rend la zone de l'écran à réafficher proprement (vide : rien).
struct ui_rect annot_stroke(const struct annot_view *v, const struct finger *first, const struct book *b);

// Le menu des annotations, en bas de l'écran : l'outil, la couleur, l'épaisseur (settings, enregistrés).
// Rend 1 si « Use finger » est touché (annoter au doigt), 0 sinon. L'écran dessous est remis comme avant.
int annot_menu(void);

// Le menu d'une annotation touchée : la couleur, le commentaire (lire, ajouter, changer ; vide : supprimé), le
// passage d'un surlignage, supprimer. *redraw : la zone de l'écran à redessiner (le menu, l'annotation).
// Rend 1 s'il faut le rouvrir (le commentaire a été tapé : la page d'abord redessinée).
int annot_edit(const struct annot_view *v, int i, const struct book *b, struct ui_rect *redraw);

// Le nom de l'outil et de la couleur choisis (« Yellow marker »), pour un message.
const char *annot_tool_name(void);

// La phrase lue à voix haute (speech.h) : un fond sous ses lignes (paint 1), si elle est sur la page. Rend la
// zone de l'écran couverte (vide : rien).
struct ui_rect annot_spoken(const struct annot_view *v, int unit, int from, int to, int paint);
