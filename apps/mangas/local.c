// « eReader » : les séries rangées dans le dossier Mangas.
//   Mangas/<Série>/<Chapitre>/  des images (JPG, PNG ou WebP, triées par nom : 2 avant 10)
//   Mangas/<Série>/<Chapitre>.cbz  une archive (zip) d'images
//   Mangas/<Série>/ avec les images directement : un seul chapitre.
// La couverture : Mangas/<Série>/cover.jpg s'il y en a une, sinon la première image.
// Sur la liseuse, le dossier est /mnt/onboard/Mangas ; sur le PC, build/Mangas.
//
// « file » (source_file) : une archive .cbz ou un dossier d'images ouvert depuis l'app Files, hors
// de Mangas : une série d'un seul chapitre, dont l'identifiant est le chemin complet.

#define _GNU_SOURCE // strverscmp
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "fetch.h"
#include "image.h"
#include "lang.h"
#include "miniz.h"
#include "paths.h"
#include "source.h"

static const char *root(void) {
    static char path[600];
    if (!path[0]) {
        const char *r = path_root();
        if (!strncmp(r, "/mnt/onboard/", 13)) snprintf(path, sizeof path, "/mnt/onboard/Mangas");
        else snprintf(path, sizeof path, "%s/Mangas", r);
        mkdir(path, 0755);
    }
    return path;
}

static int has_extension(const char *name, const char *const *list) {
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    for (; *list; list++) {
        if (!strcasecmp(dot, *list)) return 1;
    }
    return 0;
}

static const char *const image_types[] = {".jpg", ".jpeg", ".png", ".webp", NULL};
static const char *const archive_types[] = {".cbz", ".zip", NULL};

static int is_dir(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

// Les noms d'un dossier, triés (2 avant 10), choisis par keep. À libérer avec names_free.
struct names {
    char **items;
    int count;
};

static int by_version(const void *a, const void *b) {
    return strverscmp(*(char *const *)a, *(char *const *)b);
}

static struct names list_dir(const char *dir, int (*keep)(const char *dir, const char *name)) {
    struct names n = {0};
    DIR *d = opendir(dir);
    if (!d) return n;
    int capacity = 0;
    struct dirent *entry;
    while ((entry = readdir(d))) {
        if (entry->d_name[0] == '.' || !keep(dir, entry->d_name)) continue;
        if (n.count == capacity) {
            capacity = capacity ? capacity * 2 : 32;
            char **grown = realloc(n.items, capacity * sizeof *grown);
            if (!grown) break;
            n.items = grown;
        }
        n.items[n.count++] = strdup(entry->d_name);
    }
    closedir(d);
    qsort(n.items, n.count, sizeof *n.items, by_version);
    return n;
}

static void names_free(struct names *n) {
    for (int i = 0; i < n->count; i++) free(n->items[i]);
    free(n->items);
    n->items = NULL;
    n->count = 0;
}

static int keep_series(const char *dir, const char *name) {
    char path[1200];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    return is_dir(path);
}

static int keep_image(const char *dir, const char *name) {
    (void)dir;
    return has_extension(name, image_types);
}

static int keep_chapter(const char *dir, const char *name) {
    char path[1200];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    return is_dir(path) || has_extension(name, archive_types);
}

// ---------------------------------------------------------------------------
// Les archives .cbz
// ---------------------------------------------------------------------------

// Les images de l'archive, dans l'ordre de leur nom : leurs numéros dans le zip. Rend leur nombre.
static int zip_images(const char *path, int **entries) {
    *entries = NULL;
    mz_zip_archive zip;
    memset(&zip, 0, sizeof zip);
    if (!mz_zip_reader_init_file(&zip, path, 0)) return -1;
    int files = (int)mz_zip_reader_get_num_files(&zip), count = 0;
    char **names = malloc((files ? files : 1) * sizeof *names);
    int *found = malloc((files ? files : 1) * sizeof *found);
    for (int i = 0; names && found && i < files; i++) {
        char name[512];
        mz_zip_reader_get_filename(&zip, i, name, sizeof name);
        if (mz_zip_reader_is_file_a_directory(&zip, i) || !has_extension(name, image_types)) continue;
        const char *base = strrchr(name, '/');
        if (base && base[1] == '.') continue; // __MACOSX/._page.jpg et compagnie
        names[count] = strdup(name);
        found[count++] = i;
    }
    mz_zip_reader_end(&zip);
    // Trie les numéros comme les noms (un tri par insertion : quelques centaines d'images au plus).
    for (int i = 1; i < count; i++) {
        for (int j = i; j > 0 && strverscmp(names[j - 1], names[j]) > 0; j--) {
            char *n = names[j];
            names[j] = names[j - 1], names[j - 1] = n;
            int f = found[j];
            found[j] = found[j - 1], found[j - 1] = f;
        }
    }
    for (int i = 0; i < count; i++) free(names[i]);
    free(names);
    *entries = found;
    return count;
}

// Extrait le fichier index de l'archive zip_path vers path (écrit à côté, puis renommé). 0 si ok.
static int zip_extract(const char *zip_path, int index, const char *path) {
    mz_zip_archive zip;
    memset(&zip, 0, sizeof zip);
    if (!mz_zip_reader_init_file(&zip, zip_path, 0)) {
        source_fail(tr("unreadable archive"));
        return -1;
    }
    char partial[700];
    snprintf(partial, sizeof partial, "%s.partiel", path);
    int ok = mz_zip_reader_extract_to_file(&zip, index, partial, 0) && rename(partial, path) == 0;
    mz_zip_reader_end(&zip);
    if (!ok) {
        unlink(partial);
        source_fail(tr("damaged archive"));
        return -1;
    }
    return 0;
}

static int fetch_zip_page(struct page *p) {
    return zip_extract(p->url, p->zip_entry, p->path);
}

// La clé de cache d'un fichier de l'archive : son chemin, sa date et le numéro du fichier.
static void zip_cache_path(char *out, size_t size, const char *folder, const char *zip_path, int index) {
    struct stat st;
    long mtime = stat(zip_path, &st) == 0 ? (long)st.st_mtime : 0;
    char key[800];
    if (snprintf(key, sizeof key, "zip:%s:%ld:%d", zip_path, mtime, index) >= (int)sizeof key) key[0] = 0;
    cache_path(out, size, folder, key, ".img");
}

// ---------------------------------------------------------------------------
// La source
// ---------------------------------------------------------------------------

static int contains(const char *text, const char *query) {
    size_t n = strlen(query);
    for (; *text; text++) {
        if (!strncasecmp(text, query, n)) return 1;
    }
    return n == 0;
}

static int local_search(int list, const char *query, int page, struct series *out, int max, int *more) {
    (void)list;
    struct names all = list_dir(root(), keep_series);
    int skip = page * max, count = 0, matched = 0;
    *more = 0;
    for (int i = 0; i < all.count; i++) {
        if (query && !contains(all.items[i], query)) continue;
        if (matched++ < skip) continue;
        if (count == max) {
            *more = 1;
            break;
        }
        struct series *s = &out[count++];
        memset(s, 0, sizeof *s);
        snprintf(s->source, sizeof s->source, "local");
        snprintf(s->id, sizeof s->id, "%s", all.items[i]);
        snprintf(s->title, sizeof s->title, "%s", all.items[i]);
        s->direction = -1;
    }
    names_free(&all);
    return count;
}

// La première image d'un chapitre (dossier ou archive) : dans path. 0 si ok.
static int first_image(const char *chapter, char *path, size_t size) {
    if (is_dir(chapter)) {
        struct names images = list_dir(chapter, keep_image);
        int ok = images.count > 0;
        if (ok) snprintf(path, size, "%s/%s", chapter, images.items[0]);
        names_free(&images);
        return ok ? 0 : -1;
    }
    int *entries;
    int count = zip_images(chapter, &entries);
    int result = -1;
    if (count > 0) {
        zip_cache_path(path, size, "covers", chapter, entries[0]);
        result = access(path, R_OK) == 0 ? 0 : zip_extract(chapter, entries[0], path);
    }
    free(entries);
    return result;
}

static int local_pages(const struct series *s, const struct chapter *c, struct pages *out);

static int local_details(struct series *s) {
    char dir[900], path[1200];
    snprintf(dir, sizeof dir, "%s/%s", root(), s->id);
    // Une description : description.txt dans le dossier de la série, s'il y en a une.
    snprintf(path, sizeof path, "%s/description.txt", dir);
    FILE *f = fopen(path, "r");
    if (f) {
        size_t n = fread(s->description, 1, sizeof s->description - 1, f);
        s->description[n] = 0;
        fclose(f);
    } else {
        snprintf(s->description, sizeof s->description, tr("On device, in Mangas/%s"), s->id);
    }
    // Le sens : des images bien plus hautes que larges, c'est un webtoon (vertical).
    s->direction = DIRECTION_HORIZONTAL;
    struct chapters chapters;
    if (source_local.chapters(s, &chapters) == 0 && chapters.count > 0) {
        snprintf(path, sizeof path, "%s/%s", dir, chapters.items[0].id);
        char image[1200];
        int w, h;
        if (strcmp(chapters.items[0].id, ".") == 0) snprintf(path, sizeof path, "%s", dir);
        // Ou un webtoon déjà coupé en morceaux d'un écran : beaucoup
        // d'images, moins hautes qu'une page de manga (1,4 fois la largeur).
        struct pages pages;
        int many = local_pages(s, &chapters.items[0], &pages) == 0 && pages.count >= 60;
        pages_free(&pages);
        if (first_image(path, image, sizeof image) == 0 && image_size(image, &w, &h) &&
            (h > 2 * w || (many && h * 10 < w * 14))) {
            s->direction = DIRECTION_VERTICAL;
        }
    }
    chapters_free(&chapters);
    return 0;
}

static int local_chapters(const struct series *s, struct chapters *out) {
    char dir[900];
    snprintf(dir, sizeof dir, "%s/%s", root(), s->id);
    out->items = NULL;
    out->count = 0;
    struct names list = list_dir(dir, keep_chapter);
    struct names images = {0};
    if (list.count == 0) images = list_dir(dir, keep_image);
    int count = list.count ? list.count : images.count ? 1 : 0;
    names_free(&images);
    if (count == 0) {
        names_free(&list);
        source_fail(tr("no chapter in Mangas/%s"), s->id);
        return -1;
    }
    out->items = calloc(count, sizeof *out->items);
    if (!out->items) {
        names_free(&list);
        source_fail(tr("out of memory"));
        return -1;
    }
    out->count = count;
    for (int i = 0; i < count; i++) out->items[i].number = -1; // le numéro : dans le nom
    if (list.count == 0) { // les images sont directement dans le dossier de la série
        snprintf(out->items[0].id, sizeof out->items[0].id, ".");
        snprintf(out->items[0].name, sizeof out->items[0].name, tr("Single chapter"));
    }
    for (int i = 0; i < list.count; i++) {
        snprintf(out->items[i].id, sizeof out->items[i].id, "%s", list.items[i]);
        snprintf(out->items[i].name, sizeof out->items[i].name, "%s", list.items[i]);
        if (has_extension(list.items[i], archive_types)) *strrchr(out->items[i].name, '.') = 0;
    }
    names_free(&list);
    return 0;
}

// Les pages du chapitre path (un dossier d'images ou une archive) ; name : pour les erreurs.
static int pages_at(const char *path, const char *name, struct pages *out) {
    memset(out, 0, sizeof *out);
    if (is_dir(path)) {
        struct names images = list_dir(path, keep_image);
        out->items = calloc(images.count ? images.count : 1, sizeof *out->items);
        for (int i = 0; out->items && i < images.count; i++) {
            struct page *p = &out->items[out->count];
            if (snprintf(p->path, sizeof p->path, "%s/%s", path, images.items[i]) >= (int)sizeof p->path) continue;
            out->count++;
            p->zip_entry = -1;
            p->state = PAGE_READY;
        }
        names_free(&images);
    } else {
        int *entries;
        int count = zip_images(path, &entries);
        if (count < 0) {
            source_fail(tr("unreadable archive: %s"), name);
            return -1;
        }
        out->items = calloc(count ? count : 1, sizeof *out->items);
        if (snprintf(out->zip, sizeof out->zip, "%s", path) >= (int)sizeof out->zip) count = 0; // trop long
        for (int i = 0; out->items && i < count; i++) {
            struct page *p = &out->items[i];
            zip_cache_path(p->path, sizeof p->path, "cache", path, entries[i]);
            snprintf(p->url, sizeof p->url, "%s", out->zip);
            p->zip_entry = entries[i];
            p->fetch = fetch_zip_page;
            p->state = access(p->path, R_OK) == 0 ? PAGE_READY : PAGE_MISSING;
        }
        out->count = out->items ? count : 0;
        free(entries);
    }
    if (out->count == 0) {
        source_fail(tr("no image in %s"), name);
        return -1;
    }
    return 0;
}

static int local_pages(const struct series *s, const struct chapter *c, struct pages *out) {
    char path[1200];
    if (!strcmp(c->id, ".")) snprintf(path, sizeof path, "%s/%s", root(), s->id);
    else snprintf(path, sizeof path, "%s/%s/%s", root(), s->id, c->id);
    return pages_at(path, c->name, out);
}

static int local_cover(const struct series *s, char *path, size_t size) {
    char dir[900];
    snprintf(dir, sizeof dir, "%s/%s", root(), s->id);
    const char *names[] = {"cover.jpg", "cover.png", "cover.webp", "couverture.jpg", "couverture.png", "couverture.webp"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        snprintf(path, size, "%s/%s", dir, names[i]);
        if (access(path, R_OK) == 0) return 0;
    }
    struct chapters chapters;
    if (local_chapters(s, &chapters) < 0) return -1;
    char chapter[1200];
    if (!strcmp(chapters.items[0].id, ".")) snprintf(chapter, sizeof chapter, "%s", dir);
    else snprintf(chapter, sizeof chapter, "%s/%s", dir, chapters.items[0].id);
    chapters_free(&chapters);
    return first_image(chapter, path, size);
}

const struct source source_local = {
    .id = "local",
    .name = "On device",
    .lists = {NULL, NULL},
    .search = local_search,
    .details = local_details,
    .chapters = local_chapters,
    .pages = local_pages,
    .cover = local_cover,
};

// ---------------------------------------------------------------------------
// « file » : une archive ou un dossier d'images, ouvert depuis Files
// ---------------------------------------------------------------------------

static int file_search(int list, const char *query, int page, struct series *out, int max, int *more) {
    (void)list, (void)query, (void)page, (void)out, (void)max;
    *more = 0;
    return 0; // rien à chercher : on y arrive seulement par un chemin
}

static int file_details(struct series *s) {
    snprintf(s->description, sizeof s->description, "%s", s->id);
    s->direction = DIRECTION_HORIZONTAL;
    char image[1200];
    int w, h;
    if (first_image(s->id, image, sizeof image) == 0 && image_size(image, &w, &h) && h > 2 * w) {
        s->direction = DIRECTION_VERTICAL;
    }
    return 0;
}

static int file_chapters(const struct series *s, struct chapters *out) {
    out->items = calloc(1, sizeof *out->items);
    out->count = out->items ? 1 : 0;
    if (!out->items) {
        source_fail(tr("out of memory"));
        return -1;
    }
    snprintf(out->items[0].id, sizeof out->items[0].id, ".");
    snprintf(out->items[0].name, sizeof out->items[0].name, "%.199s", s->title);
    out->items[0].number = -1;
    return 0;
}

static int file_pages(const struct series *s, const struct chapter *c, struct pages *out) {
    (void)c;
    return pages_at(s->id, s->title, out);
}

static int file_cover(const struct series *s, char *path, size_t size) {
    return first_image(s->id, path, size);
}

const struct source source_file = {
    .id = "file",
    .name = "Files",
    .lists = {NULL, NULL},
    .search = file_search,
    .details = file_details,
    .chapters = file_chapters,
    .pages = file_pages,
    .cover = file_cover,
};

int local_locate(const char *path, struct series *s, char *chapter, size_t size) {
    memset(s, 0, sizeof *s);
    s->direction = -1;
    char base[PATH_MAX];
    size_t n = realpath(root(), base) ? strlen(base) : 0;
    // Dans Mangas : Mangas/<Série>/<Chapitre>, ou Mangas/<Série> (les images directement dedans).
    if (n && !strncmp(path, base, n) && path[n] == '/' && path[n + 1]) {
        const char *rest = path + n + 1, *slash = strchr(rest, '/');
        if (!slash || !strchr(slash + 1, '/')) {
            snprintf(s->source, sizeof s->source, "local");
            snprintf(s->id, sizeof s->id, "%.*s", slash ? (int)(slash - rest) : (int)strlen(rest), rest);
            snprintf(s->title, sizeof s->title, "%s", s->id);
            snprintf(chapter, size, "%s", slash && slash[1] ? slash + 1 : ".");
            return 1;
        }
    }
    snprintf(s->source, sizeof s->source, "file");
    snprintf(s->id, sizeof s->id, "%s", path);
    const char *name = strrchr(path, '/');
    snprintf(s->title, sizeof s->title, "%s", name ? name + 1 : path);
    char *dot = strrchr(s->title, '.');
    if (dot && has_extension(s->title, archive_types)) *dot = 0;
    snprintf(chapter, size, ".");
    return 0;
}
