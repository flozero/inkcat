// Les écrans de l'app. Chacun revient à celui d'avant quand on touche la flèche retour.
#pragma once
#include "source.h"

void library_screen(void);                                        // la bibliothèque (le départ)
void browse_screen(void);                                         // la liste des sources
void source_screen(const struct source *src);                     // une source : listes, recherche
void suwayomi_screen(void);                                       // les sources du serveur Suwayomi
// La recherche de query dans toutes ces sources du serveur (global.c).
void global_search_screen(const struct remote_source *sources, int count, const char *query);
// Une série (series.c). start : 1 pour reprendre la lecture tout de suite (« Continuer ») ; le bouton « Series »
// du lecteur revient ici, sauf ouverte depuis l'accueil (reader_back_label) : on quitte la série avec le lecteur.
// Rend 1 si ce que le cloud garde a changé.
int series_screen(const struct source *src, struct series *s, int start);
