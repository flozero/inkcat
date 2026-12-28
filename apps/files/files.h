// Files : ce qui sert à tous les écrans de l'app (les dossiers, les éléments d'une liste, les drives).
#pragma once
#include <stddef.h>

#include "ui.h"

// ---------------------------------------------------------------------------
// Les dossiers
// ---------------------------------------------------------------------------

// La mémoire de la liseuse : /mnt/onboard. Sur le PC : build/onboard, avec deux liens
// Books → ../Books et Mangas → ../Mangas (les dossiers des apps livres et mangas sur le PC).
const char *ereader_root(void);
// Où « Add to library » et « Download » rangent : /mnt/onboard/Books, /mnt/onboard/Mangas,
// /mnt/onboard/Downloads (sur le PC : build/Books, build/Mangas, build/onboard/Downloads).
const char *books_dir(void);
const char *mangas_dir(void);
const char *downloads_dir(void);
// Le cache des fichiers ouverts depuis un drive : data/files/cache.
const char *cache_dir(void);

// ---------------------------------------------------------------------------
// Les éléments d'un dossier
// ---------------------------------------------------------------------------

enum {
    KIND_OTHER,   // rien pour l'ouvrir
    KIND_FOLDER,  // un dossier
    KIND_BOOK,    // EPUB, PDF, FB2, MOBI, TXT, XPS : l'app livres
    KIND_MANGA,   // CBZ, ou un dossier d'images : l'app mangas
    KIND_CHOOSE,  // « Choose files » : la première ligne de Google Drive
};

struct item {
    char name[256];
    char url[1024];   // sur un drive : l'adresse complète (encodée) ; vide sur la liseuse
    int folder;       // 1 : un dossier (un dossier d'images aussi, mais il s'ouvre dans mangas)
    int kind;         // KIND_...
    long long size;   // en octets (0 pour un dossier)
    long mtime;       // la date de modification (secondes)
};

struct items {
    struct item *list; // malloc
    int count, capacity;
};
struct item *items_add(struct items *all);
void items_free(struct items *all);

enum { SORT_NAME, SORT_DATE, SORT_SIZE };
// Les dossiers d'abord, puis les fichiers, dans l'ordre sort (la date et la taille : du plus récent, du plus gros).
void items_sort(struct items *all, int sort);

// Le genre d'un fichier, d'après son extension.
int kind_of(const char *name);
// Le texte sous le nom : « Folder », « EPUB · 7.0 MB »…
void item_subtitle(const struct item *it, char *out, size_t size);

// Le contenu d'un dossier de la liseuse (sans les fichiers cachés). 0 si ok.
int list_local(const char *dir, struct items *out);

// ---------------------------------------------------------------------------
// Les drives (WebDAV et Google Drive), gardés dans data/files/drives.json
// ---------------------------------------------------------------------------

#define GOOGLE_TOKEN 600
struct drive {
    char name[64];
    char url[512];      // http://… ou https://…, la racine du partage
    char user[128];
    char password[128];
    char token[GOOGLE_TOKEN]; // Google Drive : l'accès donné par Google (url, user et password sont vides)
};
#define DRIVES_MAX 20
extern struct drive drives[DRIVES_MAX];
extern int drive_count;
void drives_load(void);
void drives_save(void);

// Le formulaire d'un drive (nom, adresse, utilisateur, mot de passe, Test, Save). d : le drive à
// changer, ou NULL pour en ajouter un. 1 si enregistré.
int drive_form(struct drive *d);

// Google Drive (google.c).
int google_available(void);         // cette version a son identifiant Google
struct drive *google_drive(void);   // celui des drives, NULL s'il n'y en a pas
// L'écran pour se connecter et choisir des fichiers (la première fois, ou d'autres). 1 si c'est fait.
int google_screen(void);
int google_list(const struct drive *d, struct items *out); // les fichiers choisis. 0 si ok (sinon dav_error)
int google_auth(const struct drive *d); // l'en-tête Authorization des requêtes suivantes. 0 si ok (sinon dav_error)
extern int google_lost;             // l'erreur est que l'accès n'est plus valable : se reconnecter

// WebDAV (webdav.c) ; dav_list et dav_download servent aussi à Google Drive. La dernière erreur, en anglais pour l'utilisateur : dav_error.
extern char dav_error[300];
// Le contenu du dossier url (PROPFIND, Depth 1), sans le dossier lui-même ni les fichiers cachés. 0 si ok.
int dav_list(const struct drive *d, const char *url, struct items *out);
// Télécharge url dans path (écrit à côté, puis renommé), avec la progression (voir lib/net.h). 0 si ok.
int dav_download(const struct drive *d, const char *url, const char *path,
                 void (*progress)(long long done, long long total, void *arg), void *arg);
// Encode une valeur pour une adresse (tout sauf les lettres, les chiffres et - . _ ~).
void url_encode(const char *in, char *out, size_t size);
// L'adresse de la racine d'un drive, avec un / à la fin.
void dav_root(const struct drive *d, char *out, size_t size);

// ---------------------------------------------------------------------------
// Les écrans et les actions
// ---------------------------------------------------------------------------

// « From phone » (receive.c) : la page d'envoi servie par la liseuse, tant que l'écran est ouvert.
void receive_screen(void);
// Un QR code, dans r (106 octets de texte au plus).
void draw_qr(const char *text, struct ui_rect r);

// Un dossier : de la liseuse (d NULL, where : son chemin) ou d'un drive (where : son adresse).
// Revient au dossier d'avant (la flèche retour).
void folder_screen(const struct drive *d, const char *where, const char *title);

// Ouvre un fichier (ou un dossier d'images) de la liseuse dans son app, et attend qu'elle se termine.
// 1 si une app l'a ouvert (l'écran est à redessiner, avec un flash), 0 sinon (un message l'a dit).
int open_local(const struct item *it, const char *path);
// Le menu d'un appui long. Rend ce que l'écran du dossier doit faire ensuite.
enum {
    ACTION_NONE,   // rien
    ACTION_RELOAD, // le dossier a changé : le relire
    ACTION_ENTER,  // « Open » sur un dossier : y entrer
    ACTION_CLEAN,  // une app a pris l'écran : tout redessiner, avec un flash
};
int local_actions(const struct item *it, const char *path);
int remote_actions(const struct drive *d, const struct item *it, const char *folder_name);
// Ouvre un fichier d'un drive : le télécharge dans le cache, puis open_local.
int open_remote(const struct drive *d, const struct item *it);
