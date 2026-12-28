// Deux écrans d'interrupteurs, dans Settings :
//   Apps       chaque app allumée ou éteinte (lib/settings.h : app_hidden). Éteinte, elle n'est plus sur l'accueil ni dans
//              Reading ; ses données restent, et l'allumer la remet comme avant ;
//   Automatic  ce que la liseuse fait seule : télécharger les nouveaux chapitres, chercher les mises à jour.
#pragma once
#include <stddef.h>

enum { SWITCHES_APPS, SWITCHES_AUTOMATIC };

// L'écran, jusqu'à la flèche retour (0) ou la maison (1).
int switches_screen(int which);
// La valeur de sa ligne dans Settings : « All on », « 2 off ».
void switches_text(int which, char *out, size_t size);
