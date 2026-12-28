// Sous les icônes de l'accueil : le prochain événement du calendrier (lib/events.h), « Continue reading », la dernière lecture (manga ou livre : lib/recent.h),
// puis les séries qui ont de nouveaux chapitres, arrivés depuis qu'on a ouvert leur page (« 2 new chapters »).
// Rien de prévu, rien de lu, rien de nouveau : rien à l'écran.
#pragma once
#include "ui.h"

// Relit les données (une app a pu les changer).
void resume_load(void);
// Dessine (en mémoire), du haut top à la ligne des mises à jour (update_row.h), tout en bas.
void resume_draw(int top);
struct ui_rect resume_rect(void); // la zone dessinée

// À chaque tour de l'accueil : cherche une fois par jour les nouveaux chapitres (mangas --check, en fond, quand
// le wifi est là). Rend 1 s'il y en a d'autres à montrer : dessinés, à afficher.
int resume_tick(void);

// Un toucher : la commande à lancer (le programme de bin/ et ses arguments, NULL à la fin), ou NULL.
char *const *resume_tap(int x, int y);
