// Le dictionnaire anglais-français, sans wifi : un appui long sur un mot montre sa carte (le mot, sa forme de base,
// ses traductions). Le fichier : dict/en-fr.txt, fabriqué par tools/dictionary.py (une ligne par mot et par forme,
// triées), cherché par dichotomie sur le disque.
#pragma once
#include "annot.h"

// Un appui long en (x, y) de l'écran. Sur un mot d'une page en anglais : sa carte, jusqu'au toucher ou au bouton
// qui la ferme (l'écran dessous est remis comme avant). Rend 1 s'il faut ouvrir le menu : pas de mot là, une page
// dans une autre langue, ou « Menu » touché sur la carte.
// Un mot trouvé entre dans le carnet de mots (lib/words.h), avec sa phrase ; book : le titre du livre.
int dict_press(const struct annot_view *v, int x, int y, const char *book);
