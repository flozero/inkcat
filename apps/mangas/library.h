// Ce qu'on garde : les réglages, la bibliothèque, la progression de chaque série.
// Dans data/mangas/library.json (lib/paths.h), écrit à chaque changement.
#pragma once
#include "source.h"

struct settings {
    char language[8];          // "fr" ou "en" : la langue des chapitres (MangaDex), l'autre en secours
    int zoom;                  // le zoom du double toucher, en % de plus (lib/reader_menu.h : 25, 50, 100, 150)
    char suwayomi_url[300];    // le serveur Suwayomi : http://192.168.1.20:4567
};
extern struct settings settings;

// Une série connue : dans la bibliothèque, ou juste lue (sa progression et son sens sont gardés).
struct entry {
    struct series series;
    int in_library;
    int direction_chosen;      // 1 : le sens a été choisi à la main
    int view;                  // l'ajustement des pages (lib/reader_menu.h) + 1 ; 0 : pas choisi (celui du sens)
    int newest_first;          // 1 : la liste des chapitres commence par le dernier
    long last_read;            // quand (secondes), 0 : jamais lue
    char chapter[256];         // le chapitre en cours (son identifiant), vide si aucun
    char chapter_name[200];
    int page, position;        // dans ce chapitre : la page, et pour le vertical la ligne dans la page
    int total;                 // le nombre de chapitres, la dernière fois qu'on les a vus
    int seen;                  // ce nombre quand on a ouvert la série : ceux d'après sont nouveaux (l'accueil)
    char **read;               // les chapitres lus (identifiants)
    int read_count;
};

void library_load(void);
void library_save(void); // et la dernière lecture, pour l'accueil (lib/recent.h)
// Les séries qui ont des chapitres nouveaux, dans data/mangas/news.json : l'accueil les montre. library.json
// n'est pas touché : l'app peut être ouverte à côté.
void library_save_news(void);

// La série, trouvée ou ajoutée (hors bibliothèque : elle n'est enregistrée que si on la lit,
// la met dans la bibliothèque ou choisit son sens). Le sens par défaut : celui de la source.
struct entry *library_get(const struct series *s);
// Les séries de la bibliothèque, la plus récemment lue d'abord. Rend leur nombre.
int library_list(struct entry **out, int max);
// La série connue numéro i (dans la bibliothèque ou non), NULL après la dernière.
struct entry *library_at(int i);
// La dernière série lue (dans la bibliothèque ou non), NULL si aucune.
struct entry *library_last(void);

int library_is_read(const struct entry *e, const char *chapter);
void library_set_read(struct entry *e, const char *chapter, int read);
// Le nombre de chapitres pas encore lus (d'après total).
int library_unread(const struct entry *e);
