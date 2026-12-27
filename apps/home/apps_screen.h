// Settings → Apps : chaque app allumée ou éteinte. Éteinte, elle n'est plus sur l'accueil ni dans Reading (et la météo
// plus sur l'écran de veille) ; ses données restent, et l'allumer la remet comme avant.
#pragma once
#include <stddef.h>

// L'écran, jusqu'à la flèche retour (0) ou la maison (1).
int apps_screen(void);

// En un mot, pour la ligne de Settings : « All on », « 2 off ».
void apps_screen_text(char *out, size_t size);
