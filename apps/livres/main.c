// Livres : une bibliothèque et un lecteur de livres (EPUB, PDF, FB2, MOBI, CBZ, XPS), par MuPDF.
//   Bibliothèque : les livres trouvés sur la liseuse, en grille de couvertures, « Continue ».
//   Lecteur : une page par écran ; les boutons de page tournent, un appui long ouvre le menu
//   (taille du texte, interligne, table des matières, surligner, notes, zoom, rafraîchir).
//
// Les livres : sous /mnt/onboard (sur le PC : build/Books), voir store.h.
// Les données : data/livres/ (library.json ; covers/ ; marks/ : passages surlignés et notes).
//
// Usage : ./run.sh apps/livres (l'émulateur), ou Reading → Books dans l'accueil.
// Depuis l'app Files : livres CHEMIN lit ce livre, puis quitte (retour à Files).
// livres --downloads : prend les livres demandés dans Discover, sans écran (lib/media.h).
// Depuis l'accueil : livres --continue reprend le dernier livre, puis quitte.

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "doc.h"
#include "lang.h"
#include "media.h"
#include "reader.h"
#include "shelf.h"
#include "store.h"
#include "ui.h"

int main(int argc, char **argv) {
    if (media_worker(argc, argv)) return 0;
    if (ui_open() < 0) return 1;
    if (doc_init() < 0) return 1;
    store_load();
    atexit(store_save); // la maison de la barre d'état quitte par exit : la progression est gardée
    struct book *last = store_last();
    if (argc == 2 && !strcmp(argv[1], "--continue")) {
        argc = 1; // effacé ou illisible : la bibliothèque
        reader_back_label = "Home";
        // Sans chercher les livres : il s'ouvre tout de suite.
        if (last && shelf_open(last->path) == 0) {
            store_save();
            return 0;
        }
        reader_back_label = NULL;
    }
    store_scan();
    store_save();
    if (argc == 2) { // un livre ouvert depuis Files
        char path[PATH_MAX];
        if (!realpath(argv[1], path)) snprintf(path, sizeof path, "%s", argv[1]);
        reader_back_label = tr("Files");
        int result = shelf_open(path);
        store_save();
        return result < 0;
    }
    media_start();
    shelf_screen();
    store_save();
    return 0;
}
