// Settings → Date and time : le fuseau, le format de l'heure, et la remise à l'heure par Internet.
#pragma once
#include <stddef.h>

// L'écran, jusqu'à la flèche retour (0) ou la maison (1).
int date_screen(void);
// La valeur de sa ligne dans Settings : la ville du fuseau, « Toronto ».
void date_screen_text(char *out, size_t size);
