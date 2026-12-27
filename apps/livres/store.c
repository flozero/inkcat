#include "store.h"

#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>

#include "cJSON.h"
#include "paths.h"
#include "reader.h"
#include "reader_menu.h"
#include "json_file.h"
#include "media.h"
#include "recent.h"

struct settings settings = {.size = SIZE_DEFAULT, .spacing = SPACING_DEFAULT, .zoom = ZOOM_DEFAULT, .thickness = 1};
struct book *books;
int book_count;
static int book_capacity;

struct mark *marks;
int mark_count;

#define COVERS 2 // change quand la taille des couvertures en cache change (shelf.c)
#define COPY(field, value) snprintf(field, sizeof field, "%s", value)

static char *data_file(char *out, size_t size, const char *folder, const char *name) {
    char dir[200];
    path_data(dir, sizeof dir, "livres");
    if (folder) {
        snprintf(out, size, "%s/%s", dir, folder);
        mkdir(out, 0755);
        snprintf(out, size, "%s/%s/%s", dir, folder, name);
    } else {
        snprintf(out, size, "%s/%s", dir, name);
    }
    return out;
}

static long number(const cJSON *object, const char *name) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    return cJSON_IsNumber(item) ? (long)item->valuedouble : 0;
}

static double decimal(const cJSON *object, const char *name, double otherwise) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    return cJSON_IsNumber(item) ? item->valuedouble : otherwise;
}

// Écrit d'abord à côté, puis remplace : un arrêt au milieu ne perd rien.
static void write_json(const char *path, cJSON *root) {
    char *data = cJSON_Print(root);
    if (!data) return;
    char temporary[700];
    snprintf(temporary, sizeof temporary, "%s.new", path);
    FILE *f = fopen(temporary, "wb");
    if (f) {
        fputs(data, f);
        fclose(f);
        rename(temporary, path);
    }
    free(data);
}

static struct book *add(void) {
    if (book_count == book_capacity) {
        int capacity = book_capacity ? 2 * book_capacity : 64;
        struct book *grown = realloc(books, capacity * sizeof *grown);
        if (!grown) return NULL;
        books = grown, book_capacity = capacity;
    }
    struct book *b = &books[book_count++];
    memset(b, 0, sizeof *b);
    return b;
}

// L'identifiant d'un livre : le hachage (FNV-1a) de son chemin, en hexadécimal.
static void make_id(struct book *b) {
    uint64_t h = 1469598103934665603ULL;
    for (const char *p = b->path; *p; p++) h = (h ^ (unsigned char)*p) * 1099511628211ULL;
    snprintf(b->id, sizeof b->id, "%016llx", (unsigned long long)h);
}

void store_load(void) {
    char path[600];
    cJSON *root = json_read(data_file(path, sizeof path, NULL, "library.json"));
    if (!root) return;
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(root, "settings");
    if (cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(s, "size"))) {
        settings.size = number(s, "size");
        settings.spacing = number(s, "spacing");
        settings.zoom = number(s, "zoom");
        settings.sort = number(s, "sort");
        settings.tool = number(s, "tool");
        settings.color = number(s, "color");
        settings.thickness = (int)decimal(s, "thickness", 1);
    }
    int covers = number(root, "covers") == COVERS; // sinon trop petites : à relire
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, "books")) {
        struct book *b = add();
        if (!b) break;
        COPY(b->path, json_text(item, "path"));
        COPY(b->title, json_text(item, "title"));
        COPY(b->author, json_text(item, "author"));
        b->size = number(item, "size");
        b->mtime = number(item, "mtime");
        b->known = covers && number(item, "known");
        b->failed = number(item, "failed");
        b->last_read = number(item, "last_read");
        b->unit = number(item, "unit");
        b->offset = number(item, "offset");
        b->percent = number(item, "percent");
        b->view = number(item, "view");
        b->reflow = number(item, "reflow");
        make_id(b);
    }
    cJSON_Delete(root);
}

// La dernière lecture, pour l'accueil.
static void save_recent(void) {
    const struct book *last = store_last();
    if (!last) {
        recent_forget("livres");
        return;
    }
    struct recent r = {.when = last->last_read};
    COPY(r.title, last->title);
    store_detail(last, r.detail, sizeof r.detail);
    if (last->known && !last->failed) store_cover_path(last, r.cover, sizeof r.cover);
    recent_save("livres", &r);
}

void store_save(void) {
    cJSON *root = cJSON_CreateObject();
    cJSON *s = cJSON_AddObjectToObject(root, "settings");
    cJSON_AddNumberToObject(s, "size", settings.size);
    cJSON_AddNumberToObject(s, "spacing", settings.spacing);
    cJSON_AddNumberToObject(s, "zoom", settings.zoom);
    cJSON_AddNumberToObject(s, "sort", settings.sort);
    cJSON_AddNumberToObject(s, "tool", settings.tool);
    cJSON_AddNumberToObject(s, "color", settings.color);
    cJSON_AddNumberToObject(s, "thickness", settings.thickness);
    cJSON_AddNumberToObject(root, "covers", COVERS);
    cJSON *list = cJSON_AddArrayToObject(root, "books");
    for (int i = 0; i < book_count; i++) {
        struct book *b = &books[i];
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "path", b->path);
        cJSON_AddStringToObject(item, "title", b->title);
        cJSON_AddStringToObject(item, "author", b->author);
        cJSON_AddNumberToObject(item, "size", (double)b->size);
        cJSON_AddNumberToObject(item, "mtime", (double)b->mtime);
        cJSON_AddNumberToObject(item, "known", b->known);
        cJSON_AddNumberToObject(item, "failed", b->failed);
        cJSON_AddNumberToObject(item, "last_read", (double)b->last_read);
        cJSON_AddNumberToObject(item, "unit", b->unit);
        cJSON_AddNumberToObject(item, "offset", b->offset);
        cJSON_AddNumberToObject(item, "percent", b->percent);
        cJSON_AddNumberToObject(item, "view", b->view);
        cJSON_AddNumberToObject(item, "reflow", b->reflow);
        cJSON_AddItemToArray(list, item);
    }
    char path[600];
    write_json(data_file(path, sizeof path, NULL, "library.json"), root);
    cJSON_Delete(root);
    save_recent();
}

// ---------------------------------------------------------------------------
// Chercher les livres
// ---------------------------------------------------------------------------

static const char *const extensions[] = {".epub", ".pdf", ".fb2", ".mobi", ".cbz", ".xps", ".oxps", NULL};

// txt : 1 pour compter aussi les .txt (seulement dans le dossier Books : ailleurs, ce sont
// rarement des livres).
static int is_book(const char *name, int txt) {
    const char *dot = strrchr(name, '.');
    if (txt && dot && !strcasecmp(dot, ".txt")) return 1;
    for (int k = 0; dot && extensions[k]; k++) {
        if (!strcasecmp(dot, extensions[k])) return 1;
    }
    return 0;
}

static struct book *find(const char *path) {
    for (int i = 0; i < book_count; i++) {
        if (!strcmp(books[i].path, path)) return &books[i];
    }
    return NULL;
}

// Le titre en attendant de lire le fichier : son nom, sans l'extension.
static void title_from_name(struct book *b) {
    const char *slash = strrchr(b->path, '/');
    snprintf(b->title, sizeof b->title, "%.255s", slash ? slash + 1 : b->path);
    char *dot = strrchr(b->title, '.');
    if (dot) *dot = 0;
}

static void walk(const char *dir, int depth, int txt) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue; // .kobo, .adds… et . et ..
        if (depth == 0 && !strcmp(e->d_name, "Mangas")) continue; // l'app mangas
        char path[512];
        if (snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path) continue;
        struct stat st;
        if (stat(path, &st) < 0) continue;
        if (S_ISDIR(st.st_mode)) {
            if (depth < 8) walk(path, depth + 1, txt || (depth == 0 && !strcmp(e->d_name, "Books")));
            continue;
        }
        if (!S_ISREG(st.st_mode) || !is_book(e->d_name, txt)) continue;
        struct book *b = find(path);
        if (!b) {
            b = add();
            if (!b) continue;
            COPY(b->path, path);
            make_id(b);
            title_from_name(b);
        }
        b->found = 1;
        if (b->size != (long)st.st_size || b->mtime != (long)st.st_mtime) {
            b->size = st.st_size, b->mtime = st.st_mtime;
            b->known = 0, b->failed = 0; // changé : relire le titre et la couverture
        }
    }
    closedir(d);
}

// Le dossier des livres : /mnt/onboard sur la liseuse, build/Books sur le PC.
static void books_folder(char *out, size_t size) {
    const char *root = path_root();
    if (!strncmp(root, "/mnt/onboard/", 13)) snprintf(out, size, "/mnt/onboard");
    else snprintf(out, size, "%s/Books", root);
}

void store_scan(void) {
    char folder[512];
    books_folder(folder, sizeof folder);
    for (int i = 0; i < book_count; i++) books[i].found = 0;
    const char *name = strrchr(folder, '/');
    walk(folder, 0, name && !strcmp(name, "/Books")); // sur le PC, tout build/Books
    int kept = 0;
    for (int i = 0; i < book_count; i++) {
        if (books[i].found) books[kept++] = books[i];
    }
    book_count = kept;
}

struct book *store_find(const char *path) {
    struct stat st;
    if (stat(path, &st) < 0 || !S_ISREG(st.st_mode)) return NULL;
    struct book *b = find(path);
    if (b) return b;
    b = add();
    if (!b) return NULL;
    COPY(b->path, path);
    make_id(b);
    title_from_name(b);
    b->found = 1;
    b->size = st.st_size, b->mtime = st.st_mtime;
    return b;
}

struct book *store_last(void) {
    struct book *last = NULL;
    for (int i = 0; i < book_count; i++) {
        if (books[i].last_read && (!last || books[i].last_read > last->last_read)) last = &books[i];
    }
    return last;
}

void store_detail(const struct book *b, char *out, int size) {
    if (b->author[0]) snprintf(out, size, "%s · %d%%", b->author, b->percent);
    else snprintf(out, size, "%d%%", b->percent);
}

char *store_cover_path(const struct book *b, char *out, int size) {
    char name[40];
    snprintf(name, sizeof name, "%s.pgm", b->id);
    return data_file(out, size, "covers", name);
}

char *store_reflow_path(const struct book *b, const char *extension, char *out, int size) {
    char name[40];
    snprintf(name, sizeof name, "%s.%s", b->id, extension);
    return data_file(out, size, "reflow", name);
}

// ---------------------------------------------------------------------------
// Les passages surlignés et les notes
// ---------------------------------------------------------------------------

static int mark_capacity;

static char *marks_path(const struct book *b, char *out, size_t size) {
    char name[40];
    snprintf(name, sizeof name, b->reflow ? "%s-reflow.json" : "%s.json", b->id);
    return data_file(out, size, "marks", name);
}

// Les marques d'avant les dessins (un passage, une note) se lisent comme des surlignages : jaunes, toute la ligne.
void store_delete(struct book *b) {
    static const char *const reflow[] = {"epub", "map"};
    char path[600];
    media_erase(b->path);
    unlink(store_cover_path(b, path, sizeof path));
    unlink(marks_path(b, path, sizeof path));
    for (int i = 0; i < 2; i++) unlink(store_reflow_path(b, reflow[i], path, sizeof path));
    *b = books[--book_count];
    store_save();
}

void marks_load(const struct book *b) {
    while (mark_count > 0) marks_delete(mark_count - 1);
    char path[600];
    cJSON *root = json_read(marks_path(b, path, sizeof path));
    if (!root) return;
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, "marks")) {
        struct mark m = {0};
        m.kind = !strcmp(json_text(item, "kind"), "drawing") ? MARK_DRAWING : MARK_HIGHLIGHT;
        m.unit = number(item, "unit");
        m.start = number(item, "start");
        m.end = number(item, "end");
        m.created = number(item, "created");
        m.color = number(item, "color");
        m.thickness = (int)decimal(item, "thickness", 2);
        m.width = (float)decimal(item, "width", 0.1);
        COPY(m.text, json_text(item, "text"));
        COPY(m.note, json_text(item, "note"));
        // Les points : anchor, x, y à la suite.
        const cJSON *points = cJSON_GetObjectItemCaseSensitive(item, "points");
        int n = cJSON_IsArray(points) ? cJSON_GetArraySize(points) / 3 : 0;
        if (n > 0) m.points = malloc(n * sizeof *m.points);
        const cJSON *v = cJSON_IsArray(points) ? points->child : NULL;
        for (int k = 0; m.points && k < n && v && v->next && v->next->next; k++, v = v->next->next->next) {
            m.points[k] = (struct ink_point){(int)v->valuedouble, (float)v->next->valuedouble,
                                             (float)v->next->next->valuedouble};
            m.point_count = k + 1;
        }
        if (m.kind == MARK_DRAWING && m.point_count == 0) {
            free(m.points);
            continue;
        }
        marks_add(&m);
    }
    cJSON_Delete(root);
}

// Arrondi au millième : le fichier reste lisible.
static cJSON *rounded(double v) {
    return cJSON_CreateNumber((double)(long)(v * 1000 + (v < 0 ? -0.5 : 0.5)) / 1000);
}

void marks_save(const struct book *b) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "book", b->path);
    cJSON *list = cJSON_AddArrayToObject(root, "marks");
    for (int i = 0; i < mark_count; i++) {
        struct mark *m = &marks[i];
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "kind", m->kind == MARK_DRAWING ? "drawing" : "highlight");
        cJSON_AddNumberToObject(item, "unit", m->unit);
        cJSON_AddNumberToObject(item, "start", m->start);
        cJSON_AddNumberToObject(item, "end", m->end);
        cJSON_AddNumberToObject(item, "created", (double)m->created);
        cJSON_AddStringToObject(item, "text", m->text);
        cJSON_AddStringToObject(item, "note", m->note);
        cJSON_AddNumberToObject(item, "color", m->color);
        cJSON_AddNumberToObject(item, "thickness", m->thickness);
        if (m->kind == MARK_DRAWING) {
            cJSON_AddItemToObject(item, "width", rounded(m->width));
            cJSON *points = cJSON_AddArrayToObject(item, "points");
            for (int k = 0; k < m->point_count; k++) {
                cJSON_AddItemToArray(points, cJSON_CreateNumber(m->points[k].anchor));
                cJSON_AddItemToArray(points, rounded(m->points[k].x));
                cJSON_AddItemToArray(points, rounded(m->points[k].y));
            }
        }
        cJSON_AddItemToArray(list, item);
    }
    char path[600];
    write_json(marks_path(b, path, sizeof path), root);
    cJSON_Delete(root);
}

// Gardés dans l'ordre du livre (la liste se lit du début à la fin).
void marks_add(const struct mark *m) {
    if (mark_count == mark_capacity) {
        int capacity = mark_capacity ? 2 * mark_capacity : 32;
        struct mark *grown = realloc(marks, capacity * sizeof *grown);
        if (!grown) return;
        marks = grown, mark_capacity = capacity;
    }
    int i = mark_count;
    while (i > 0 && (marks[i - 1].unit > m->unit || (marks[i - 1].unit == m->unit && marks[i - 1].start > m->start))) {
        marks[i] = marks[i - 1];
        i--;
    }
    marks[i] = *m;
    mark_count++;
}

void marks_delete(int i) {
    if (i < 0 || i >= mark_count) return;
    free(marks[i].points);
    memmove(&marks[i], &marks[i + 1], (mark_count - i - 1) * sizeof *marks);
    mark_count--;
}
