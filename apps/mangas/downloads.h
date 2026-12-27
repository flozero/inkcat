// Les chapitres gardés sur la liseuse, pour lire sans wifi.
//
// Dans data/mangas/downloads/ : un dossier par chapitre (0000.img, 0001.img… et « pages », leur nombre, écrit
// à la fin : sans lui, le chapitre n'est pas complet), un .json par série (ses chapitres, pour la liste sans
// wifi). data/mangas/downloads.json : ce qui reste à prendre. Un programme à part (mangas --downloads) les prend un
// par un : il continue quand on quitte l'app, attend si le wifi manque, et l'app le relance s'il le faut (après un
// redémarrage). Le cache (500 Mo) n'y touche pas.
#pragma once
#include "source.h"

enum { DOWNLOAD_NONE, DOWNLOAD_WAITING, DOWNLOAD_RUNNING, DOWNLOAD_READY, DOWNLOAD_FAILED };

// Le programme qui télécharge : rend quand il n'y a plus rien à prendre.
int downloads_work(void);
// Reprend ce qui restait à prendre.
void downloads_start(void);
// Relit où en sont les téléchargements (pour downloads_state) ; 1 s'il reste des chapitres à prendre (ceux qui ont raté ne comptent pas).
int downloads_busy(void);
// Où en est ce chapitre (DOWNLOAD_...) ; *percent : pour DOWNLOAD_RUNNING.
int downloads_state(const struct series *s, const char *chapter, int *percent);
// Demande count chapitres (ceux déjà là ou déjà demandés sont sautés, un raté est réessayé).
void downloads_add(const struct series *s, const struct chapter *chapters, int count);
// Les séries qui ont des chapitres sur la liseuse (complets), par titre. Rend leur nombre.
int downloads_series(struct shelved *out, int max);
// Efface ces chapitres, ou annule leur téléchargement.
void downloads_remove(const struct series *s, const struct chapter *chapters, int count);

// Les pages d'un chapitre : celles de la liseuse s'il y est, sinon celles de la source. 0 si ok.
int downloads_pages(const struct source *src, const struct series *s, const struct chapter *c, struct pages *out);
// Le chapitre qu'on lit se télécharge aussi : ses pages déjà arrivées servent tout de suite.
void downloads_adopt(const struct series *s, const struct chapter *c, struct pages *pages);
// La liste des chapitres d'une série : la garder (et la relire sans wifi, avec la description). 0 si ok.
void downloads_save_list(const struct series *s, const struct chapters *c);
int downloads_load_list(struct series *s, struct chapters *out);
// 1 si la liste de cette série est gardée.
int downloads_has_list(const struct series *s);
