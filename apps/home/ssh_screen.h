// Settings → SSH : l'ouvrir ou le fermer, choisir son mot de passe, et la commande à taper sur l'ordinateur.
// Tout se fait dans tools/boot/ssh.sh, à côté de start.sh. Jamais ouvert d'ici sans mot de passe.
#pragma once
#include <stddef.h>

// L'écran, jusqu'à la flèche retour (0) ou la maison (1).
int ssh_screen(void);
// La valeur de sa ligne dans Settings : « On », « Off », « No password ».
void ssh_screen_text(char *out, size_t size);
