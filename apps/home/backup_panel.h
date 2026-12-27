// La sauvegarde, dans Settings (lib/backup.h) : la date de la dernière, et une petite fenêtre : le nom de la
// liseuse, « Back up now », « Restore… » (la liste des sauvegardes de toutes les liseuses, puis une question).
#pragma once
#include <stddef.h>

// « Today 22:10 », « Yesterday 22:10 », « Dec 24, 22:10 » ou « Never ».
char *backup_panel_last(char *out, size_t size);

// La fenêtre. redraw : redessine l'écran dessous (en mémoire). Après une remise en place, l'accueil se relance.
void backup_panel(void (*redraw)(void));
