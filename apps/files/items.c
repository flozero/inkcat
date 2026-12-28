// Les dossiers de la liseuse et les éléments d'une liste : le genre, le tri, le texte sous le nom.

#define _GNU_SOURCE // strverscmp
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "files.h"
#include "lang.h"
#include "storage.h"
#include "paths.h"

// ---------------------------------------------------------------------------
// Les dossiers
// ---------------------------------------------------------------------------

static int on_device(void) {
    return !strncmp(path_root(), "/mnt/onboard/", 13);
}

const char *ereader_root(void) {
    static char path[512];
    if (path[0]) return path;
    if (on_device()) {
        snprintf(path, sizeof path, "/mnt/onboard");
        return path;
    }
    // Sur le PC : build/onboard, qui montre build/Books et build/Mangas comme sur la liseuse.
    snprintf(path, sizeof path, "%s/onboard", path_root());
    mkdir(path, 0755);
    const char *names[] = {"Books", "Mangas"};
    for (int i = 0; i < 2; i++) {
        char target[600], link[600];
        snprintf(target, sizeof target, "%s/%s", path_root(), names[i]);
        mkdir(target, 0755);
        snprintf(target, sizeof target, "../%s", names[i]);
        snprintf(link, sizeof link, "%s/%s", path, names[i]);
        if (access(link, F_OK) != 0) symlink(target, link);
    }
    return path;
}

static const char *folder(char *path, size_t size, const char *name) {
    if (!path[0]) {
        if (on_device()) snprintf(path, size, "/mnt/onboard/%s", name);
        else if (strcmp(name, "Downloads")) snprintf(path, size, "%s/%s", path_root(), name);
        else snprintf(path, size, "%s/%s", ereader_root(), name);
    }
    return path;
}

const char *books_dir(void) {
    static char path[512];
    return folder(path, sizeof path, "Books");
}

const char *mangas_dir(void) {
    static char path[512];
    return folder(path, sizeof path, "Mangas");
}

const char *downloads_dir(void) {
    static char path[512];
    return folder(path, sizeof path, "Downloads");
}

const char *cache_dir(void) {
    static char path[512];
    if (!path[0]) {
        char dir[400];
        snprintf(path, sizeof path, "%s/cache", path_data(dir, sizeof dir, "files"));
        mkdir(path, 0755);
    }
    return path;
}

// ---------------------------------------------------------------------------
// Les éléments
// ---------------------------------------------------------------------------

struct item *items_add(struct items *all) {
    if (all->count == all->capacity) {
        int capacity = all->capacity ? 2 * all->capacity : 64;
        struct item *grown = realloc(all->list, capacity * sizeof *grown);
        if (!grown) return NULL;
        all->list = grown;
        all->capacity = capacity;
    }
    struct item *it = &all->list[all->count++];
    memset(it, 0, sizeof *it);
    return it;
}

void items_free(struct items *all) {
    free(all->list);
    memset(all, 0, sizeof *all);
}

static int sort_order;

static int compare(const void *a, const void *b) {
    const struct item *x = a, *y = b;
    if ((x->kind == KIND_CHOOSE) != (y->kind == KIND_CHOOSE)) return x->kind == KIND_CHOOSE ? -1 : 1;
    if (x->folder != y->folder) return x->folder ? -1 : 1;
    if (sort_order == SORT_DATE && x->mtime != y->mtime) return x->mtime > y->mtime ? -1 : 1;
    if (sort_order == SORT_SIZE && x->size != y->size) return x->size > y->size ? -1 : 1;
    int c = strcasecmp(x->name, y->name);
    return c ? c : strverscmp(x->name, y->name);
}

void items_sort(struct items *all, int sort) {
    sort_order = sort;
    if (all->count > 1) qsort(all->list, all->count, sizeof *all->list, compare);
}

static const char *const book_types[] = {".epub", ".pdf", ".fb2", ".mobi", ".txt", ".xps", ".oxps", NULL};
static const char *const manga_types[] = {".cbz", NULL};
static const char *const image_types[] = {".jpg", ".jpeg", ".png", ".webp", NULL};

static int has_type(const char *name, const char *const *types) {
    const char *dot = strrchr(name, '.');
    for (int i = 0; dot && types[i]; i++) {
        if (!strcasecmp(dot, types[i])) return 1;
    }
    return 0;
}

int kind_of(const char *name) {
    if (has_type(name, book_types)) return KIND_BOOK;
    if (has_type(name, manga_types)) return KIND_MANGA;
    return KIND_OTHER;
}

void item_subtitle(const struct item *it, char *out, size_t size) {
    char type[16], bytes[32];
    if (it->kind == KIND_CHOOSE) {
        snprintf(out, size, "%s", tr("On your phone"));
        return;
    }
    snprintf(type, sizeof type, "%s", tr("File"));
    if (it->folder) { // sa taille : sur la liseuse seulement (un drive ne la donne pas)
        const char *what = it->kind == KIND_MANGA ? tr("Image folder · Manga") : tr("Folder");
        if (it->size <= 0) {
            snprintf(out, size, "%s", what);
            return;
        }
        storage_text(it->size, bytes, sizeof bytes);
        snprintf(out, size, "%s · %s", what, bytes);
        return;
    }
    const char *dot = strrchr(it->name, '.');
    if (dot && dot[1] && strlen(dot + 1) < sizeof type) {
        for (int i = 0; dot[i + 1]; i++) type[i] = dot[i + 1] >= 'a' && dot[i + 1] <= 'z' ? dot[i + 1] - 32 : dot[i + 1];
        type[strlen(dot + 1)] = 0;
    }
    storage_text(it->size, bytes, sizeof bytes);
    snprintf(out, size, "%s · %s", type, bytes);
}

// Un dossier d'images : des images, et pas de sous-dossier (sinon c'est un dossier ordinaire).
static int image_folder(const char *path) {
    DIR *d = opendir(path);
    if (!d) return 0;
    int images = 0, folders = 0;
    struct dirent *e;
    while ((e = readdir(d)) && !folders) {
        if (e->d_name[0] == '.') continue;
        if (has_type(e->d_name, image_types)) {
            images++;
            continue;
        }
        char full[1200];
        struct stat st;
        if (snprintf(full, sizeof full, "%s/%s", path, e->d_name) >= (int)sizeof full) continue;
        if (stat(full, &st) == 0 && S_ISDIR(st.st_mode)) folders++;
    }
    closedir(d);
    return images > 0 && !folders;
}

int list_local(const char *dir, struct items *out) {
    DIR *d = opendir(dir);
    if (!d) return -1;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue; // cachés (.kobo, .adds…), et . et ..
        char path[1200];
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (stat(path, &st) < 0 || (!S_ISDIR(st.st_mode) && !S_ISREG(st.st_mode))) continue;
        struct item *it = items_add(out);
        if (!it) break;
        snprintf(it->name, sizeof it->name, "%s", e->d_name);
        it->folder = S_ISDIR(st.st_mode);
        it->size = it->folder ? storage_folder_size(path) : st.st_size; // un dossier : tout ce qu'il contient
        it->mtime = st.st_mtime;
        it->kind = it->folder ? (image_folder(path) ? KIND_MANGA : KIND_FOLDER) : kind_of(e->d_name);
    }
    closedir(d);
    return 0;
}
