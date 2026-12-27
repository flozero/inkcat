// La grille de couvertures (bibliothèque, résultats d'une source) : 4 x 3 par page, les couvertures
// en hauteur comme des livres (2:3), le titre sous chacune, une pastille noire avec le nombre de
// chapitres pas encore lus.
// Les pages : ui_pager, en bas (la grille s'arrête au-dessus).
#pragma once
#include "source.h"
#include "ui.h"

#define GRID_COLUMNS 4
#define GRID_ROWS 3
#define GRID_PAGE (GRID_COLUMNS * GRID_ROWS)

struct grid {
    int top;          // le haut de la grille ; elle descend jusqu'au-dessus du pager
    int bottom;       // ou jusque-là (0 : au-dessus du pager)
    int rows;         // le nombre de rangées (0 : GRID_ROWS)
    const struct source *sources[GRID_PAGE];
    struct series *series[GRID_PAGE];
    int badges[GRID_PAGE]; // chapitres pas lus (0 : pas de pastille)
    int count;
    int covered[GRID_PAGE]; // 1 : la couverture est dessinée
};

// Dessine les tuiles (en mémoire). Les couvertures déjà sur le disque sont dessinées si cela
// prend moins de budget_ms en tout ; les autres attendent grid_load_covers.
void grid_draw(struct grid *g, int budget_ms);
// Va chercher les couvertures qui manquent, une par une, et affiche chacune. S'arrête dès
// qu'un geste attend (à reprendre plus tard). Rend 1 s'il en manque encore.
int grid_load_covers(struct grid *g);
// La tuile sous le doigt, -1 si aucune.
int grid_hit(const struct grid *g, int x, int y);
