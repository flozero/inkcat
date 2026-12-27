// Les livres et les livres audio d'Internet (Project Gutenberg, LibriVox) et du cloud, par le serveur de kobo-os
// (server/src/media.js) : chercher, garder dans le cloud, télécharger sur la liseuse, envoyer dans le cloud.
// L'écran, commun à Books et Audiobooks : lib/media_screen.h.
//
// Télécharger et envoyer se font en fond, l'app fermée aussi : media_download et media_upload ajoutent à
// data/media/queue.json et lancent un programme à part (l'app en cours, avec --downloads), qui les prend un par un.
// data/media/device.json : d'où vient chaque livre téléchargé, pour le reconnaître dans les listes.
#pragma once

#include "place_icon.h"

enum { MEDIA_BOOK, MEDIA_AUDIO };

struct media {
    char source[16], key[300]; // la source (gutenberg, librivox ; upload : envoyé par une liseuse) et son identifiant
    char title[256], author[128];
    char detail[32];           // la durée d'un livre audio
    int cloud;                 // CLOUD_NO, CLOUD_WAITING, CLOUD_SAVED
};

struct media_list {
    struct media *items;
    int count, more;            // more : il y a une page après
    long long bytes, max_bytes; // la place du cloud (media_cloud)
};

// Ce qui a raté, à montrer.
extern char media_error[200];

// Les fonctions qui parlent au serveur rendent 0 si ok, -1 sinon.
// Cherche query (vide : les plus demandés) en lang (« en », « fr ») ; page à partir de 1. list : à vider avec media_clear.
int media_search(int kind, const char *query, const char *lang, int page, struct media_list *list);
int media_cloud(int kind, struct media_list *list);
void media_clear(struct media_list *list);
// Demande au serveur de le garder ; m->cloud est mis à jour.
int media_save(int kind, struct media *m);
int media_remove(int kind, struct media *m);

// Le téléchargement de m sur la liseuse.
enum { MEDIA_NONE, MEDIA_QUEUED, MEDIA_RUNNING, MEDIA_READY, MEDIA_FAILED };
void media_download(int kind, const struct media *m);
// Le retire de la liste (ce qui était déjà arrivé est effacé).
void media_cancel(int kind, const struct media *m);
int media_state(int kind, const struct media *m, int *percent);
// Relit la liste et ce qui est sur la liseuse (avant media_state). 1 s'il reste quelque chose à faire.
int media_refresh(void);

// Un livre de la liseuse (path : un fichier, ou un dossier de MP3) dans le cloud : le serveur le prend dans sa source
// s'il en vient, sinon il est envoyé en fond. Dit ce qui se passe à l'écran.
void media_save_file(int kind, const char *path, const char *title, const char *author);

// Efface un livre de la liseuse : le fichier, ou les fichiers du dossier puis le dossier (gardé s'il a des sous-dossiers).
void media_erase(const char *path);

// Le dossier des livres (« /mnt/onboard/Books »), des livres audio (« /mnt/onboard/Audiobooks »).
char *media_folder(int kind, char *out, int size);

// Dans main, avant l'écran : si l'app est lancée avec --downloads, fait le travail et rend 1.
int media_worker(int argc, char **argv);
// Reprend ce qui restait (liseuse éteinte pendant un téléchargement).
void media_start(void);
