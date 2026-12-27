// Les sources : où trouver des séries, leurs chapitres et leurs pages.
//   « eReader » (local.c) : des dossiers d'images ou des .cbz dans Mangas/ ;
//   MangaDex (mangadex.c) : son API publique ;
//   Suwayomi (suwayomi.c) : un serveur sur le PC, avec ses extensions.
// Chaque source remplit les mêmes structures ; en cas d'erreur, source_error dit pourquoi, en français.
#pragma once

#include "place_icon.h" // CLOUD_NO…
#include <stddef.h>

// Le mode de lecture : vertical (la bande d'un webtoon) ou horizontal (une page par écran).
enum { DIRECTION_VERTICAL, DIRECTION_HORIZONTAL, DIRECTIONS };
extern const char *direction_names[DIRECTIONS]; // « Vertical », « Horizontal »

struct series {
    char source[16];       // l'identifiant de la source : "local", "mangadex", "suwayomi"
    char id[256];          // dans la source
    char title[256];
    char cover[600];       // l'adresse de la couverture (ou son chemin sur la liseuse)
    char description[1200];
    int direction;         // DIRECTION_..., celui que la source conseille
};

struct chapter {
    char id[256];
    char name[200]; // « Chapitre 12 : le titre »
    double number;  // le numéro que la source donne (12, 12.5), -1 si elle n'en donne pas
    int cloud;      // CLOUD_... ; CLOUD_SAVED : il se lit même si le site ne l'a plus
};

struct chapters {
    struct chapter *items; // malloc
    int count;
};
void chapters_free(struct chapters *c);

// Une série et combien de ses chapitres sont là (sur la liseuse, ou dans le cloud).
struct shelved {
    struct series series;
    int chapters;
};

// Une page : un fichier image, déjà là ou à aller chercher (fetch, par le téléchargeur).
enum { PAGE_MISSING, PAGE_LOADING, PAGE_READY, PAGE_FAILED };
struct page {
    char path[512]; // où est l'image, ou bien où elle sera
    char url[600];  // d'où la télécharger (vide : rien à télécharger)
    int zip_entry;  // dans une archive .cbz : le numéro du fichier, sinon -1
    int state;      // PAGE_... (voir fetch.h : à lire avec fetch_state)
    int (*fetch)(struct page *page); // la va chercher : 0 si ok
};

struct pages {
    struct page *items; // malloc
    int count;
    char zip[512];      // l'archive .cbz du chapitre, ou vide
};
void pages_free(struct pages *p);

struct source {
    const char *id, *name;
    // Les listes proposées (« Populaires », « Nouveautés »…), NULL si moins de deux.
    const char *lists[2];
    // Une page de résultats : la liste list (0 ou 1), ou la recherche query si elle n'est pas vide.
    // Remplit au plus max séries ; *more : 1 s'il y a une page après. Rend le nombre, -1 si erreur.
    int (*search)(int list, const char *query, int page, struct series *out, int max, int *more);
    // Complète la série (description, sens conseillé). 0 si ok.
    int (*details)(struct series *s);
    // Les chapitres, du premier au dernier. 0 si ok.
    int (*chapters)(const struct series *s, struct chapters *out);
    // Les pages d'un chapitre (rien n'est encore téléchargé). 0 si ok.
    int (*pages)(const struct series *s, const struct chapter *c, struct pages *out);
    // L'image de la couverture, dans un fichier (téléchargée ou extraite au besoin). 0 si ok.
    int (*cover)(const struct series *s, char *path, size_t size);
};

extern const struct source source_local, source_mangadex, source_suwayomi;
// « file » : une archive ou un dossier d'images ouvert depuis l'app Files (local.c), hors de la liste des sources.
extern const struct source source_file;
// MangaDex, limité aux manhwas d'un genre (la page Discover), ses listes comme sa recherche.
// NULL : tout MangaDex.
struct genre {
    const char *name;
    const char *tag; // l'identifiant du tag chez MangaDex, NULL : tous les genres
};
#define GENRES 20
extern const struct genre genres[GENRES];
void mangadex_use(const struct genre *g);
const struct genre *mangadex_using(void);
// La série et le chapitre d'un chemin complet (realpath) : dans Mangas (rend 1 : source_local,
// la série et son chapitre), sinon une série « file » d'un seul chapitre « . » (rend 0).
int local_locate(const char *path, struct series *s, char *chapter, size_t size);
#define SOURCES 3
extern const struct source *sources[SOURCES];
const struct source *source_find(const char *id);

// La dernière erreur, en français, pour l'utilisateur.
extern _Thread_local char source_error[256]; // un par fil : le téléchargeur de pages a le sien
void source_fail(const char *format, ...);

// Suwayomi : le serveur a ses propres sources (une par extension, et « Local source ») ;
// on en choisit une avant de chercher (suwayomi_use). Son adresse : settings.suwayomi_url.
struct remote_source {
    char id[32];
    char name[128];
    char language[64]; // en clair : « English », « Files on the server »…
    int nsfw;          // 1 : pour adultes
    int latest;        // 1 : elle a une liste « Latest »
    char broken[128];  // le test de santé du serveur a raté : l'étape et l'erreur ; vide si elle marche
};
// Les nouveaux chapitres : envoie au serveur les séries MesMangas de la bibliothèque (son cron les revoit)
// et reprend leur nombre de chapitres (les badges), en mémoire : à l'appelant de l'enregistrer.
// Rend le nombre de séries qui ont changé, -1 si erreur.
int suwayomi_sync_library(void);
// Le cloud : les chapitres que le serveur garde, pour tous les Kobo qui s'en servent.
struct cloud {
    struct shelved *items; // malloc : la dernière série gardée d'abord
    int count;
    long long bytes, max_bytes; // la place prise ; à max_bytes, le serveur ne garde plus rien de nouveau
    int waiting;                // les chapitres que le serveur doit encore prendre
    int old;                    // 1 : la dernière liste connue, le serveur ne répond pas (source_error)
};
// Ce que le serveur a. Sans réponse : la dernière liste connue. -1 s'il n'y en a pas. out est rempli à neuf (ce qu'il avait est libéré).
int suwayomi_cloud(struct cloud *out);
// Parmi ces count chapitres, ceux qui sont dans l'état from (CLOUD_...) passent à to : CLOUD_WAITING (le serveur va
// les prendre) ou CLOUD_NO (retirés, pour tous). 0 si ok (leur cloud est à jour), 1 si ok mais le cloud est plein, -1 sinon.
int suwayomi_cloud_change(const struct series *s, struct chapter *chapters, int count, int from, int to);
// Les sources du serveur, dans son ordre : rend leur nombre (au plus max), -1 si erreur.
int suwayomi_sources(struct remote_source *out, int max);
void suwayomi_use(const struct remote_source *s);
const char *suwayomi_using(void); // le nom de la source choisie
// Limite la source choisie à un genre (« Action »), NULL : toutes ses séries.
void suwayomi_genre(const char *name);
// Les sources du serveur qui savent chercher par genre : leur nombre, -1 si erreur.
int suwayomi_genre_sources(struct remote_source *out, int max);
// L'adresse du serveur à afficher : sans user:motdepasse@.
void suwayomi_shown(char *out, size_t size);
// La première page de la recherche query dans la source source_id (pour la recherche partout) :
// au plus max séries, rend leur nombre, -1 si erreur.
int suwayomi_search_source(const char *source_id, const char *query, struct series *out, int max);
// 1 si la recherche partout peut aller dans cette source. Pour les tests seulement :
// SUWAYOMI_ONLY_SOURCES=0,123 la limite à ces sources ; sans la variable, toutes.
int suwayomi_searchable(const char *source_id);
