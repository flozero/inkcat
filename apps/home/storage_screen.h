// Settings → Storage : la mémoire, et ce que prennent les dossiers de lecture.
#pragma once
#include <stddef.h>

// L'écran, jusqu'à la flèche retour (0) ou la maison (1).
int storage_screen(void);
// La valeur de sa ligne dans Settings : « 26.4 GB free ».
void storage_screen_text(char *out, size_t size);
