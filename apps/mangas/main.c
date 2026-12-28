// Mangas : une bibliothèque de mangas et de manhwas, comme Tachimanga.
//   Bibliothèque : les séries gardées, en grille de couvertures, et « Continuer » la dernière lue.
//   Parcourir : les sources (sur la liseuse, MangaDex, Suwayomi), leurs listes et la recherche.
//   Série : la description, le sens de lecture, les chapitres.
//   Lecteur : vertical (webtoon) ou horizontal (une page par écran).
//
// Les données : data/mangas/ (library.json ; cache/ : les pages téléchargées ; covers/ ;
// downloads/ : les chapitres gardés, voir downloads.h).
// Les séries sur la liseuse : /mnt/onboard/Mangas (sur le PC : build/Mangas), voir local.c.
//
// Usage : ./run.sh apps/mangas (l'émulateur), ou la tuile « Mangas » de l'accueil.
// Depuis l'app Files :
//   mangas CHEMIN          lit une archive .cbz ou un dossier d'images, puis quitte (retour à Files)
//   mangas --downloads     prend les chapitres demandés, sans écran (downloads.h)
//   mangas --add SÉRIE     met Mangas/SÉRIE dans la bibliothèque, sans rien afficher
// Depuis l'accueil :
//   mangas --continue           reprend la dernière lecture, puis quitte
//   mangas --series SOURCE ID   la page de cette série, puis quitte
//   mangas --check              cherche les nouveaux chapitres, sans écran (news.json), et les télécharge

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "downloads.h"
#include "fetch.h"
#include "json_file.h"
#include "lang.h"
#include "library.h"
#include "paths.h"
#include "reader.h"
#include "screens.h"
#include "settings.h"
#include "timing.h"
#include "ui.h"

#define MOST_NEW 20 // au plus, par série : un site qui en ajoute 200 d'un coup ne remplit pas la liseuse

// mangas --add SÉRIE : la série du dossier Mangas, dans la bibliothèque.
static int add_series(const char *name) {
    library_load();
    struct series s = {.source = "local", .direction = -1};
    snprintf(s.id, sizeof s.id, "%s", name);
    snprintf(s.title, sizeof s.title, "%s", name);
    struct chapters chapters;
    if (source_local.chapters(&s, &chapters) < 0) {
        fprintf(stderr, "%s\n", source_error);
        return 1;
    }
    source_local.details(&s);
    struct entry *e = library_get(&s);
    if (!e) return 1;
    e->in_library = 1;
    e->total = e->seen = chapters.count;
    chapters_free(&chapters);
    library_save();
    return 0;
}

// mangas CHEMIN : lit l'archive ou le dossier, à l'endroit où on s'était arrêté.
static int open_path(const char *arg) {
    char path[PATH_MAX], chapter[256];
    if (!realpath(arg, path)) snprintf(path, sizeof path, "%s", arg);
    struct series s;
    const struct source *src = local_locate(path, &s, chapter, sizeof chapter) ? &source_local : &source_file;
    src->details(&s);
    struct entry *e = library_get(&s);
    struct chapters chapters;
    if (!e || src->chapters(&e->series, &chapters) < 0) {
        ui_clear();
        ui_status_bar(1);
        ui_show_clean();
        ui_message(source_error[0] ? source_error : tr("Can't open this file"));
        sleep_ms(2500);
        return 1;
    }
    int index = 0;
    for (int i = 0; i < chapters.count; i++) {
        if (!strcmp(chapters.items[i].id, chapter)) index = i;
    }
    int page = 0, position = 0;
    if (!strcmp(e->chapter, chapters.items[index].id) && !library_is_read(e, e->chapter)) {
        page = e->page, position = e->position;
    }
    reader_back_label = tr("Files");
    reader_run(src, e, &chapters, index, page, position);
    library_save();
    chapters_free(&chapters);
    return 0;
}

// Télécharge les chapitres de e arrivés après les known premiers. 0 si ok (ou rien à prendre).
static int download_new(const struct entry *e, int known) {
    struct chapters chapters;
    if (source_suwayomi.chapters(&e->series, &chapters) < 0) return -1;
    if (chapters.count - known > MOST_NEW) known = chapters.count - MOST_NEW;
    for (int i = known; i < chapters.count; i++) {
        if (!library_is_read(e, chapters.items[i].id)) downloads_add(&e->series, &chapters.items[i], 1);
    }
    downloads_save_list(&e->series, &chapters); // leurs noms, et la liste sans wifi
    chapters_free(&chapters);
    return 0;
}

// Les nouveaux chapitres des séries de la bibliothèque, sur la liseuse. data/mangas/auto.json : pour chaque série,
// combien de chapitres sont déjà passés ici (un chapitre effacé ne revient pas). La première fois : ceux que
// l'accueil montre comme nouveaux. « auto_download »: false dans data/system/settings.json : rien.
static void download_news(void) {
    cJSON *system = settings_read();
    int off = cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(system, "auto_download"));
    cJSON_Delete(system);
    if (off) return;
    char dir[512], path[600];
    snprintf(path, sizeof path, "%s/auto.json", path_data(dir, sizeof dir, "mangas"));
    cJSON *before = json_read(path), *after = cJSON_CreateObject();
    struct entry *list[500];
    int count = library_list(list, 500);
    for (int i = 0; i < count; i++) {
        const struct entry *e = list[i];
        if (strcmp(e->series.source, "suwayomi")) continue;
        int known = e->seen;
        if (json_number(before, e->series.id) > known) known = (int)json_number(before, e->series.id);
        int failed = e->total > known && download_new(e, known) < 0;
        cJSON_AddNumberToObject(after, e->series.id, failed ? known : e->total); // raté : à la prochaine recherche
    }
    cJSON_Delete(before);
    json_write(path, after);
}

// mangas --check : les nouveaux chapitres, demandés au serveur. N'écrit que news.json et auto.json.
static int check_news(void) {
    library_load();
    if (suwayomi_sync_library() < 0) return 1;
    library_save_news();
    download_news();
    return 0;
}

// mangas --continue
static void continue_reading(void) {
    struct entry *last = library_last();
    const struct source *src = last ? source_find(last->series.source) : NULL;
    if (!src) return;
    reader_back_label = "Home";
    series_screen(src, &last->series, 1);
}

// mangas --series SOURCE ID
static void open_series(const char *source, const char *id) {
    const struct source *src = source_find(source);
    if (!src) return;
    struct series s = {.direction = -1};
    snprintf(s.source, sizeof s.source, "%s", source);
    snprintf(s.id, sizeof s.id, "%s", id);
    struct entry *e = library_get(&s);
    if (!e) return;
    ui_clear();
    ui_status_bar(1);
    ui_show_open(); // l'ouverture de l'app : avec un flash
    series_screen(src, &e->series, 0);
}

int main(int argc, char **argv) {
    if (argc == 3 && !strcmp(argv[1], "--add")) return add_series(argv[2]);
    if (argc == 2 && !strcmp(argv[1], "--downloads")) {
        library_load(); // l'adresse du serveur
        return downloads_work();
    }
    if (argc == 2 && !strcmp(argv[1], "--check")) return check_news();
    if (ui_open() < 0) return 1;
    library_load();
    atexit(library_save); // la maison de la barre d'état quitte par exit : la progression est gardée
    cache_trim();
    int resume = argc == 2 && !strcmp(argv[1], "--continue");
    if (argc == 2 && !resume) return open_path(argv[1]);
    downloads_start();
    if (resume) continue_reading();
    else if (argc == 4 && !strcmp(argv[1], "--series")) open_series(argv[2], argv[3]);
    else library_screen();
    return 0;
}
