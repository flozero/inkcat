// Un carnet ouvert : écrire, gommer, changer de page (voir canvas.c).
#pragma once
#include "notebook.h"

// Ouvre le carnet (sa première page) et rend la main quand on revient à la liste.
void canvas_open(struct notebook *book);
