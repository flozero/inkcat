// Les carnets, sur le disque : data/notes/<id>/, un dossier par carnet (id : l'heure de création,
// « 20261219-143012 »), avec :
//   notebook.txt   le nom et l'heure de la dernière modification
//   page-001.txt   les traits de chaque page (page.h), dans l'ordre
//   thumb.pgm      la vignette de la première page, pour la grille (PGM : des octets gris)
// L'export d'une page en PNG va dans /mnt/onboard/Notes/<nom>/ (sur le PC : build/Notes/),
// visible par USB.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "page.h"

#define THUMB_WIDTH 240
#define THUMB_HEIGHT (THUMB_WIDTH * PAGE_HEIGHT / PAGE_WIDTH)

struct notebook {
    char id[32];
    char name[128];
    time_t modified;
    int pages; // au moins 1
};

// Tous les carnets, le dernier modifié d'abord. Rend le nombre (*list à libérer avec free).
int notebook_list(struct notebook **list);
// Un nouveau carnet, d'une page vide. 0 si ok.
int notebook_create(struct notebook *n, const char *name);
// Écrit le nom et l'heure (maintenant) : après un changement.
void notebook_touch(struct notebook *n);
int notebook_delete(const struct notebook *n);

// Le fichier de la page (à partir de 0).
char *notebook_page_path(const struct notebook *n, int page, char *out, size_t size);
// Une page vide insérée après la page `after` (les suivantes reculent d'un numéro).
void notebook_insert_page(struct notebook *n, int after);
// Retire la page (les suivantes avancent). La dernière page restante est vidée, pas retirée.
void notebook_delete_page(struct notebook *n, int page);

// La vignette de la première page : l'écrire à partir de la page, la lire (NULL s'il n'y en a pas ;
// THUMB_WIDTH x THUMB_HEIGHT octets, 0 noir, 255 blanc, à libérer avec free).
void notebook_save_thumb(const struct notebook *n, const struct page *first);
uint8_t *notebook_load_thumb(const struct notebook *n);

// La page en PNG dans le dossier d'export. 0 si ok ; out : le chemin écrit.
int notebook_export(const struct notebook *n, int index, const struct page *p, char *out, size_t size);
