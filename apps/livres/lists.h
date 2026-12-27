// Les écrans du lecteur en liste (avec les pages communes, ui_pager) : la table des matières, les
// annotations (annot.h).
#pragma once
#include "doc.h"
#include "store.h"

// La table des matières : 1 et *chosen si une entrée est touchée, 0 au retour.
int contents_screen(fz_location current, fz_location *chosen);

// Un passage trouvé : son chapitre et ses ancres [from, to) (doc.h), la page où il est.
struct found {
    int unit, from, to;
    fz_location loc;
};
// La recherche d'un mot ou d'un bout de phrase dans le livre (sans regarder les majuscules ni les accents) : le
// clavier, puis la liste. 1 et *chosen si un passage est touché, 0 au retour.
int search_screen(struct found *chosen);

// Les notes et passages surlignés du livre : l'indice (dans marks) de celui touché, -1 au retour.
// Delete en supprime un (enregistré tout de suite).
int notes_screen(const struct book *b);
