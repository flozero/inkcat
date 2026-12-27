#include "library.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "paths.h"
#include "display.h"
#include "settings.h"
#include "json_file.h"
#include "recent.h"

struct settings settings = {.language = "fr"};

static struct entry **entries;
static int count, capacity;

static char *data_path(char *out, size_t size, const char *name) {
    char dir[512];
    snprintf(out, size, "%s/%s", path_data(dir, sizeof dir, "mangas"), name);
    return out;
}

static int number(const cJSON *object, const char *name) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    return cJSON_IsNumber(item) ? (int)item->valuedouble : 0;
}

#define COPY(field, value) snprintf(field, sizeof field, "%s", value)

static struct entry *add(void) {
    if (count == capacity) {
        int grown_capacity = capacity ? capacity * 2 : 32;
        struct entry **grown = realloc(entries, grown_capacity * sizeof *grown);
        if (!grown) return NULL;
        entries = grown;
        capacity = grown_capacity;
    }
    struct entry *e = calloc(1, sizeof *e);
    if (e) entries[count++] = e;
    return e;
}

void library_load(void) {
    char path[600];
    cJSON *root = json_read(data_path(path, sizeof path, "library.json"));
    if (!root) return;

    const cJSON *s = cJSON_GetObjectItemCaseSensitive(root, "settings");
    if (strlen(json_text(s, "language")) == 2) COPY(settings.language, json_text(s, "language"));
    // L'ancien rendu du lecteur (« quality » : Fast, Sharp, Best, Best A, Best B) devient l'affichage de tous
    // les écrans (lib/display.h), s'il n'est pas déjà choisi : Sharp devient Fast, les Best deviennent Best.
    if (cJSON_GetObjectItemCaseSensitive(s, "quality")) {
        cJSON *system = settings_read();
        if (!cJSON_GetObjectItem(system, "display")) display_set_mode(number(s, "quality") <= 1 ? DISPLAY_FAST : DISPLAY_BEST);
        cJSON_Delete(system);
    }
    settings.zoom = number(s, "zoom");
    if (json_text(s, "suwayomi_url")[0]) COPY(settings.suwayomi_url, json_text(s, "suwayomi_url"));

    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, "series")) {
        struct entry *e = add();
        if (!e) break;
        COPY(e->series.source, json_text(item, "source"));
        COPY(e->series.id, json_text(item, "id"));
        COPY(e->series.title, json_text(item, "title"));
        COPY(e->series.cover, json_text(item, "cover"));
        e->series.direction = number(item, "direction") == DIRECTION_VERTICAL ? DIRECTION_VERTICAL : DIRECTION_HORIZONTAL;
        e->in_library = number(item, "in_library");
        e->direction_chosen = number(item, "direction_chosen");
        e->view = number(item, "view");
        e->newest_first = number(item, "newest_first");
        e->last_read = (long)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(item, "last_read"));
        if (e->last_read < 0) e->last_read = 0;
        COPY(e->chapter, json_text(item, "chapter"));
        COPY(e->chapter_name, json_text(item, "chapter_name"));
        e->page = number(item, "page");
        e->position = number(item, "position");
        e->total = number(item, "total");
        e->seen = cJSON_HasObjectItem(item, "seen") ? number(item, "seen") : e->total; // avant ce champ : rien de nouveau
        const cJSON *read;
        cJSON_ArrayForEach(read, cJSON_GetObjectItemCaseSensitive(item, "read")) {
            if (cJSON_IsString(read)) library_set_read(e, read->valuestring, 1);
        }
    }
    cJSON_Delete(root);
}

// La dernière lecture, pour l'accueil. La couverture (à télécharger, peut-être) n'est cherchée que quand la série
// change : à l'ouverture d'un chapitre, jamais en tournant les pages.
static void save_recent(void) {
    static const struct entry *known;
    static char cover[700];
    struct entry *e = library_last();
    if (!e) return;
    if (e != known) {
        const struct source *src = source_find(e->series.source);
        if (!src || src->cover(&e->series, cover, sizeof cover) < 0) cover[0] = 0;
        known = e;
    }
    struct recent r = {.when = e->last_read};
    COPY(r.title, e->series.title);
    COPY(r.detail, e->chapter_name);
    COPY(r.cover, cover);
    recent_save("mangas", &r);
}

void library_save(void) {
    cJSON *root = cJSON_CreateObject();
    cJSON *s = cJSON_AddObjectToObject(root, "settings");
    cJSON_AddStringToObject(s, "language", settings.language);
    cJSON_AddNumberToObject(s, "zoom", settings.zoom);
    cJSON_AddStringToObject(s, "suwayomi_url", settings.suwayomi_url);
    cJSON *list = cJSON_AddArrayToObject(root, "series");
    for (int i = 0; i < count; i++) {
        struct entry *e = entries[i];
        if (!e->in_library && !e->last_read && !e->direction_chosen && !e->view && !e->newest_first) continue; // juste vue
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "source", e->series.source);
        cJSON_AddStringToObject(item, "id", e->series.id);
        cJSON_AddStringToObject(item, "title", e->series.title);
        cJSON_AddStringToObject(item, "cover", e->series.cover);
        cJSON_AddNumberToObject(item, "direction", e->series.direction);
        cJSON_AddNumberToObject(item, "in_library", e->in_library);
        cJSON_AddNumberToObject(item, "direction_chosen", e->direction_chosen);
        cJSON_AddNumberToObject(item, "view", e->view);
        cJSON_AddNumberToObject(item, "newest_first", e->newest_first);
        cJSON_AddNumberToObject(item, "last_read", (double)e->last_read);
        cJSON_AddStringToObject(item, "chapter", e->chapter);
        cJSON_AddStringToObject(item, "chapter_name", e->chapter_name);
        cJSON_AddNumberToObject(item, "page", e->page);
        cJSON_AddNumberToObject(item, "position", e->position);
        cJSON_AddNumberToObject(item, "total", e->total);
        cJSON_AddNumberToObject(item, "seen", e->seen);
        cJSON *read = cJSON_AddArrayToObject(item, "read");
        for (int k = 0; k < e->read_count; k++) cJSON_AddItemToArray(read, cJSON_CreateString(e->read[k]));
        cJSON_AddItemToArray(list, item);
    }
    char *json = cJSON_Print(root);
    cJSON_Delete(root);
    if (!json) return;
    // Écrit à côté, puis renommé : le fichier n'est jamais à moitié écrit.
    char path[600], partial[620];
    data_path(path, sizeof path, "library.json");
    snprintf(partial, sizeof partial, "%s.partiel", path);
    FILE *f = fopen(partial, "wb");
    if (f) {
        int ok = fputs(json, f) >= 0;
        ok &= fclose(f) == 0;
        if (ok) rename(partial, path);
    }
    free(json);
    save_recent();
}

void library_save_news(void) {
    cJSON *root = cJSON_CreateArray();
    for (int i = 0; i < count; i++) {
        struct entry *e = entries[i];
        if (!e->in_library || e->total <= e->seen) continue;
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "source", e->series.source);
        cJSON_AddStringToObject(item, "id", e->series.id);
        cJSON_AddNumberToObject(item, "total", e->total);
        cJSON_AddItemToArray(root, item);
    }
    char path[600];
    json_write(data_path(path, sizeof path, "news.json"), root);
    struct recent r;
    if (!recent_load("mangas", &r)) save_recent(); // la première fois après une mise à jour : l'accueil l'attend
}

struct entry *library_get(const struct series *s) {
    for (int i = 0; i < count; i++) {
        struct entry *e = entries[i];
        if (strcmp(e->series.source, s->source) || strcmp(e->series.id, s->id)) continue;
        if (s == &e->series) return e; // elle-même (« Continue ») : la recopier sur elle-même viderait ses textes
        // Ce que la source sait de plus récent, sauf le sens s'il a été choisi.
        int direction = e->series.direction;
        if (s->title[0]) COPY(e->series.title, s->title);
        if (s->cover[0]) COPY(e->series.cover, s->cover);
        if (s->description[0]) COPY(e->series.description, s->description);
        if (!e->direction_chosen && s->direction >= 0) e->series.direction = s->direction;
        else e->series.direction = direction;
        return e;
    }
    struct entry *e = add();
    if (!e) return NULL;
    e->series = *s;
    if (e->series.direction < 0) e->series.direction = DIRECTION_HORIZONTAL;
    return e;
}

static int recent_first(const void *a, const void *b) {
    long ta = (*(struct entry *const *)a)->last_read, tb = (*(struct entry *const *)b)->last_read;
    return ta > tb ? -1 : ta < tb;
}

int library_list(struct entry **out, int max) {
    int n = 0;
    for (int i = 0; i < count && n < max; i++) {
        if (entries[i]->in_library) out[n++] = entries[i];
    }
    qsort(out, n, sizeof *out, recent_first);
    return n;
}

struct entry *library_at(int i) {
    return i < count ? entries[i] : NULL;
}

struct entry *library_last(void) {
    struct entry *last = NULL;
    for (int i = 0; i < count; i++) {
        if (entries[i]->last_read && entries[i]->chapter[0] && (!last || entries[i]->last_read > last->last_read)) {
            last = entries[i];
        }
    }
    return last;
}

int library_is_read(const struct entry *e, const char *chapter) {
    for (int i = 0; i < e->read_count; i++) {
        if (!strcmp(e->read[i], chapter)) return 1;
    }
    return 0;
}

void library_set_read(struct entry *e, const char *chapter, int read) {
    if (library_is_read(e, chapter) == read) return;
    if (read) {
        char **grown = realloc(e->read, (e->read_count + 1) * sizeof *grown);
        if (!grown) return;
        e->read = grown;
        e->read[e->read_count++] = strdup(chapter);
        return;
    }
    for (int i = 0; i < e->read_count; i++) {
        if (strcmp(e->read[i], chapter)) continue;
        free(e->read[i]);
        e->read[i] = e->read[--e->read_count];
        return;
    }
}

int library_unread(const struct entry *e) {
    int unread = e->total - e->read_count;
    return unread > 0 ? unread : 0;
}
