// Settings → Sleep : après combien de temps la liseuse dort, et l'image de l'écran de veille (lib/sleep_image.h).
#pragma once
#include <stddef.h>

// L'écran, jusqu'à la flèche retour (0) ou la maison (1).
int sleep_screen(void);
// La valeur de sa ligne dans Settings : « 5 min », « Never ».
void sleep_screen_text(char *out, size_t size);
