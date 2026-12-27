// La barre d'état, en haut de chaque écran (au-dessus de la barre de titre) : l'heure à gauche,
// puis à droite un terminal (quelqu'un est connecté par ssh), un nuage (des chapitres se téléchargent en fond), la maison (l'accueil), le centre de contrôle, le wifi, rafraîchir et la batterie.
// Ses touchers sont pris par ui_wait (l'app ne les voit pas) : l'heure, le centre de contrôle et le wifi
// s'ouvrent dessous (lib/panels.h), rafraîchir réaffiche tout l'écran avec un flash. « Calendar » et « Timer »,
// dans la fenêtre de l'heure, lancent leur app et attendent qu'elle se termine : on revient dans l'app d'où l'on vient.
// À droite de l'heure, les minutes qui restent d'une minuterie en marche (lib/countdown.h).
// Les fonctions pour les apps sont dans ui.h (ui_status_bar…) ; ici, ce que lib/ui et les fenêtres utilisent.
#pragma once
#include <stdint.h>

#include "ui.h"

// Les icônes, dessinées en traits. ink : la couleur du trait, paper : celle du fond.
// Toutes tiennent dans un carré de UI_ICON centré en (cx, cy) ; la batterie : 80 de large depuis x.
void icon_wifi(int cx, int cy, int bars, uint32_t ink);         // bars 0 : coupé
void icon_bluetooth(int cx, int cy, int state, uint32_t ink);   // state 0 : éteint (trait fin), 1 : allumé, 2 : connecté
void icon_battery(int x, int cy, int level, int charging, uint32_t ink); // le pourcentage dedans (et un éclair en charge) ; level -1 : inconnu
void icon_refresh(int cx, int cy, uint32_t ink);                // rafraîchir
void icon_sun(int cx, int cy, uint32_t ink);                    // la luminosité
void icon_thermometer(int cx, int cy, uint32_t ink, uint32_t paper); // la chaleur

// Pour ui_wait : 1 si la maison a été touchée dans l'accueil (une fois), 0 sinon.
int status_bar_home(void);
// Pour ui_wait : 1 si l'événement était pour la barre (elle s'en est occupée), 0 sinon.
int status_bar_take(const struct ui_event *e);
// Les millisecondes avant de mettre l'heure à jour (-1 : rien à faire), et la mise à jour.
long status_bar_wait_ms(void);
void status_bar_tick(void);
// Redessine la barre (l'heure, les icônes) en mémoire, si elle est à l'écran : après la veille.
void status_bar_redraw(void);

// La barre ne dessine plus rien et laisse passer les touchers (1), puis reprend (0) : la veille éveillée
// (lib/sleep.h) et la fenêtre de la minuterie (lib/countdown.h) sont devant. Rend l'état d'avant, à remettre ensuite.
int status_bar_hold(int on);
