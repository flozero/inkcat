// « Update available » : une ligne tout en bas de l'accueil, seulement quand une nouvelle version est téléchargée et
// prête (bin/update, lancé en fond par version.h). La toucher : ce qui change, Install ou Later.
#pragma once
#include "ui.h"

// Sa place (vide ou pas) : tout en bas de l'écran.
struct ui_rect update_row_rect(void);
// Dessine la ligne (en mémoire), s'il y a une version à installer.
void update_row_draw(void);
// À chaque tour de l'accueil : lance la recherche du jour (version_tick), et affiche la ligne dès qu'elle a trouvé.
void update_row_tick(void);
// Un toucher en (x, y) : 1 s'il était pour la ligne (sa fenêtre s'est ouverte, puis refermée).
int update_row_tap(int x, int y);
