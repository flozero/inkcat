// La sauvegarde du jour, en fond (lib/backup.h) : lancée par l'accueil, sans écran. Elle envoie les données au
// serveur si elles ont changé, puis se termine. Journal : /tmp/kobo-os-backup.log.
#include <stdio.h>
#include <unistd.h>

#include "backup.h"

int main(void) {
    if (nice(19) < 0) perror("nice"); // la lecture passe avant
    if (!backup_due()) return 0;
    int result = backup_now();
    printf("backup: %s\n", result < 0 ? backup_error() : result ? "sent" : "nothing changed");
    return result < 0;
}
