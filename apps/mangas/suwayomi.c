// Suwayomi : un serveur sur le PC (https://github.com/Suwayomi/Suwayomi-Server) qui fait tourner
// les extensions Tachiyomi. Il va chercher sur les sites ; nous, on ne parle qu'à lui, par son
// API GraphQL (POST /api/graphql). Les images (couvertures, pages) restent de simples GET :
// /api/v1/manga/…/thumbnail, …/page/n. Sur le réseau local, en HTTP sans identifiant ; de l'extérieur,
// par un tunnel en HTTPS avec un mot de passe : https://user:motdepasse@serveur, envoyé en Basic.
//
// Le serveur a ses propres sources (une par extension, plus « Local source ») : on en choisit une
// (suwayomi_use), puis elle marche comme MangaDex. Une série = un « manga » du serveur, son
// identifiant est un nombre ; un chapitre aussi, et le serveur donne l'adresse de chaque page.
// On ne demande que les champs dont on se sert : la liseuse a peu de mémoire.

#define _GNU_SOURCE // strcasestr
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "cJSON.h"
#include "downloads.h"
#include "fetch.h"
#include "json_file.h"
#include "lang.h"
#include "mbedtls/base64.h"
#include "image.h"
#include "library.h"
#include "paths.h"
#include "source.h"
#include "timing.h"

#define AUTH_SIZE 460

// L'adresse du serveur, sans / à la fin, avec http:// si rien n'est dit, sans user:motdepasse@.
// Ceux-ci vont dans auth (si non NULL) : « Authorization: Basic … », vide s'il n'y en a pas.
static void server(char *out, size_t size, char *auth) {
    const char *url = settings.suwayomi_url;
    const char *scheme_end = strstr(url, "://");
    const char *host = scheme_end ? scheme_end + 3 : url;
    const char *at = strchr(host, '@');
    const char *slash = strchr(host, '/');
    if (at && slash && slash < at) at = NULL; // un @ dans le chemin n'est pas un identifiant
    if (auth) auth[0] = 0;
    if (at && auth) {
        char plain[300], encoded[420];
        snprintf(plain, sizeof plain, "%.*s", (int)(at - host), host);
        size_t length = 0;
        if (mbedtls_base64_encode((unsigned char *)encoded, sizeof encoded, &length, (const unsigned char *)plain,
                                  strlen(plain)) == 0) {
            encoded[length] = 0;
            snprintf(auth, AUTH_SIZE, "Authorization: Basic %s", encoded);
        }
    }
    snprintf(out, size, "%s%.*s%s", scheme_end ? "" : "http://", (int)(host - url), url, at ? at + 1 : host);
    size_t n = strlen(out);
    while (n > 0 && out[n - 1] == '/') out[--n] = 0;
}

void suwayomi_shown(char *out, size_t size) {
    if (settings.suwayomi_url[0]) server(out, size, NULL);
    else snprintf(out, size, tr("not set"));
}

static const char *string(const cJSON *object, const char *name) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    return cJSON_IsString(item) ? item->valuestring : NULL;
}

static double number(const cJSON *object, const char *name) {
    return cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(object, name));
}

// Une requête GraphQL : query, avec ses variables (prises : libérées ici, NULL pour aucune).
// Dans *out, le champ field de la réponse (« data », à libérer avec cJSON_Delete). 0 si ok.
// Le serveur répond 200 même en cas d'erreur : elle est dans « errors » ; une réponse peut avoir
// les deux (des chapitres et « No chapters found ») : ce qui est dans « data » compte.
static int graphql(const char *query, cJSON *variables, const char *field, cJSON **out) {
    *out = NULL;
    if (!settings.suwayomi_url[0]) {
        cJSON_Delete(variables);
        source_fail(tr("No server: set its address in Settings"));
        return -1;
    }
    char base[400], url[500], auth[AUTH_SIZE];
    server(base, sizeof base, auth);
    snprintf(url, sizeof url, "%s/api/graphql", base);
    cJSON *request = cJSON_CreateObject();
    cJSON_AddStringToObject(request, "query", query);
    if (variables) cJSON_AddItemToObject(request, "variables", variables);
    char *body = cJSON_PrintUnformatted(request);
    cJSON_Delete(request);
    if (!body) {
        source_fail(tr("out of memory"));
        return -1;
    }
    cJSON *root;
    int result = web_post_json(url, auth[0] ? auth : NULL, body, &root);
    free(body);
    if (result < 0) {
        char why[256];
        snprintf(why, sizeof why, "%s", source_error);
        if (!strncmp(why, "no connection", 13)) source_fail("Server not reachable: check its address in Settings");
        else if (!strcmp(why, "not found on the server")) source_fail("MesMangas: no GraphQL API (update the server)");
        else source_fail(tr("MesMangas: %s"), why);
        return -1;
    }
    cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data");
    *out = cJSON_DetachItemFromObjectCaseSensitive(data, field);
    if (*out && !cJSON_IsNull(*out)) {
        cJSON_Delete(root);
        return 0;
    }
    cJSON_Delete(*out);
    *out = NULL;
    if (!settings.suwayomi_url[0]) {
        cJSON_Delete(variables);
        source_fail(tr("No server: set its address in Settings"));
        return -1;
    }
    // Le message de la première erreur, sans la pile Java qui suit (après le premier retour à la ligne).
    const char *message = string(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(root, "errors"), 0), "message");
    char why[200];
    snprintf(why, sizeof why, "%s", message ? message : tr("unexpected response"));
    why[strcspn(why, "\r\n")] = 0;
    source_fail(tr("MesMangas: %s"), why);
    cJSON_Delete(root);
    return -1;
}

// ---------------------------------------------------------------------------
// Les sources du serveur
// ---------------------------------------------------------------------------

// La langue d'une source, en clair.
static const char *language_name(const char *code) {
    static const char *names[][2] = {
        {"localsourcelang", "Files on the server"}, {"all", "All languages"}, {"en", "English"},
        {"fr", "French"}, {"es", "Spanish"}, {"es-419", "Spanish (Latin America)"}, {"pt", "Portuguese"},
        {"pt-BR", "Portuguese (Brazil)"}, {"it", "Italian"}, {"de", "German"}, {"ru", "Russian"},
        {"id", "Indonesian"}, {"vi", "Vietnamese"}, {"th", "Thai"}, {"tr", "Turkish"}, {"ar", "Arabic"},
        {"ja", "Japanese"}, {"ko", "Korean"}, {"zh", "Chinese"}, {"zh-Hans", "Chinese"}, {"zh-Hant", "Chinese"},
        {"pl", "Polish"}, {"uk", "Ukrainian"},
    };
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        if (!strcmp(names[i][0], code)) return tr(names[i][1]);
    }
    return code;
}

int suwayomi_sources(struct remote_source *out, int max) {
    cJSON *sources;
    if (graphql("{ sources { nodes { id name lang contentWarning supportsLatest health { ok error } } } }", NULL, "sources", &sources) < 0)
        return -1;
    int count = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(sources, "nodes")) {
        if (count == max) break;
        struct remote_source *s = &out[count++];
        snprintf(s->id, sizeof s->id, "%s", string(item, "id") ? string(item, "id") : "");
        snprintf(s->name, sizeof s->name, "%s", string(item, "name") ? string(item, "name") : "?");
        const char *lang = string(item, "lang");
        snprintf(s->language, sizeof s->language, "%s", language_name(lang ? lang : ""));
        // contentWarning : SAFE, MIXED (des séries pour adultes parmi les autres) ou NSFW.
        const char *warning = string(item, "contentWarning");
        s->nsfw = warning && strcmp(warning, "SAFE");
        s->latest = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(item, "supportsLatest"));
        const cJSON *health = cJSON_GetObjectItemCaseSensitive(item, "health");
        const char *error = string(health, "error");
        s->broken[0] = 0;
        if (cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(health, "ok")))
            snprintf(s->broken, sizeof s->broken, "%s", error ? error : "?");
    }
    cJSON_Delete(sources);
    return count;
}

int suwayomi_sync_library(void) {
    struct entry *list[500];
    int count = library_list(list, 500);
    cJSON *ids = cJSON_CreateArray();
    for (int i = 0; i < count; i++) {
        if (!strcmp(list[i]->series.source, "suwayomi")) cJSON_AddItemToArray(ids, cJSON_CreateNumber(atoi(list[i]->series.id)));
    }
    if (cJSON_GetArraySize(ids) == 0) {
        cJSON_Delete(ids);
        return 0;
    }
    cJSON *variables = cJSON_CreateObject();
    cJSON_AddItemToObject(variables, "ids", ids);
    cJSON *mangas;
    if (graphql("mutation($ids: [Int!]!) { syncLibrary(ids: $ids) { id chapterCount } }", variables, "syncLibrary",
                &mangas) < 0)
        return -1;
    int changed = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, mangas) {
        int total = (int)number(item, "chapterCount");
        char id[32];
        snprintf(id, sizeof id, "%d", (int)number(item, "id"));
        for (int i = 0; i < count; i++) {
            struct entry *e = list[i];
            // Pas de chapitre encore vu par le serveur : on garde ce qu'on sait.
            if (strcmp(e->series.source, "suwayomi") || strcmp(e->series.id, id) || total <= 0 || e->total == total) continue;
            e->total = total;
            changed++;
        }
    }
    cJSON_Delete(mangas);
    return changed;
}

int suwayomi_genre_sources(struct remote_source *out, int max) {
    cJSON *sources;
    if (graphql("{ sources { nodes { id name supportsLatest supportsGenre } } }", NULL, "sources", &sources) < 0) return -1;
    int count = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(sources, "nodes")) {
        if (count == max) break;
        if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "supportsGenre"))) continue;
        struct remote_source *s = &out[count++];
        memset(s, 0, sizeof *s);
        snprintf(s->id, sizeof s->id, "%s", string(item, "id") ? string(item, "id") : "");
        snprintf(s->name, sizeof s->name, "%s", string(item, "name") ? string(item, "name") : "?");
        s->latest = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(item, "supportsLatest"));
    }
    cJSON_Delete(sources);
    return count;
}

static struct remote_source using; // la source du serveur choisie
static const char *using_genre;    // le genre choisi, NULL : tous

void suwayomi_use(const struct remote_source *s) {
    using = *s;
}

void suwayomi_genre(const char *name) {
    using_genre = name;
}

const char *suwayomi_using(void) {
    return using.name;
}

int suwayomi_searchable(const char *id) {
    const char *only = getenv("SUWAYOMI_ONLY_SOURCES");
    if (!only) return 1;
    size_t n = strlen(id);
    for (const char *c = only; *c;) {
        size_t len = strcspn(c, ",");
        if (len == n && !strncmp(c, id, n)) return 1;
        c += len + (c[len] == ',');
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Les séries
// ---------------------------------------------------------------------------

// Un webtoon se lit en vertical : d'après les genres (Manhwa, Manhua, Webtoon, Long Strip,
// Full Color) ou l'origine coréenne ou chinoise ; le reste en horizontal.
static int direction_of(const cJSON *genres) {
    static const char *vertical[] = {"manhwa", "manhua", "webtoon", "long strip", "full color", "korea", "china", "chinese"};
    const cJSON *genre;
    cJSON_ArrayForEach(genre, genres) {
        if (!cJSON_IsString(genre)) continue;
        for (size_t i = 0; i < sizeof vertical / sizeof vertical[0]; i++) {
            if (strcasestr(genre->valuestring, vertical[i])) return DIRECTION_VERTICAL;
        }
    }
    return DIRECTION_HORIZONTAL;
}

static void parse_series(const cJSON *manga, struct series *s) {
    memset(s, 0, sizeof *s);
    snprintf(s->source, sizeof s->source, "suwayomi");
    snprintf(s->id, sizeof s->id, "%d", (int)number(manga, "id"));
    snprintf(s->title, sizeof s->title, "%s", string(manga, "title") ? string(manga, "title") : "");
    snprintf(s->description, sizeof s->description, "%s",
             string(manga, "description") ? string(manga, "description") : "");
    snprintf(s->cover, sizeof s->cover, "%s", string(manga, "thumbnailUrl") ? string(manga, "thumbnailUrl") : "");
    s->direction = direction_of(cJSON_GetObjectItemCaseSensitive(manga, "genre"));
}

// ---------------------------------------------------------------------------
// Le cloud : sa liste est aussi gardée dans data/mangas/cloud.json, pour la montrer sans wifi
// ---------------------------------------------------------------------------

#define CLOUD_FIELDS "{ bytes maxBytes waiting series { chapters manga { id title thumbnailUrl genre } } }"

static char *cloud_path(char *out, size_t size) {
    char data[512];
    snprintf(out, size, "%s/cloud.json", path_data(data, sizeof data, "mangas"));
    return out;
}

// root (pris) devient out ; fresh : il vient du serveur, à garder.
static void parse_cloud(cJSON *root, struct cloud *out, int fresh) {
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(root, "series"), *item;
    free(out->items);
    memset(out, 0, sizeof *out);
    out->items = calloc(cJSON_GetArraySize(list) + 1, sizeof *out->items);
    if (!out->items) list = NULL;
    out->bytes = (long long)number(root, "bytes");
    out->max_bytes = (long long)number(root, "maxBytes");
    out->waiting = (int)number(root, "waiting");
    out->old = !fresh;
    cJSON_ArrayForEach(item, list) {
        struct shelved *s = &out->items[out->count++];
        parse_series(cJSON_GetObjectItemCaseSensitive(item, "manga"), &s->series);
        s->chapters = (int)number(item, "chapters");
    }
    char path[600];
    if (fresh) json_write(cloud_path(path, sizeof path), root);
    else cJSON_Delete(root);
}

int suwayomi_cloud(struct cloud *out) {
    cJSON *root;
    if (graphql("{ cloud " CLOUD_FIELDS " }", NULL, "cloud", &root) == 0) {
        parse_cloud(root, out, 1);
        return 0;
    }
    char path[600];
    root = json_read(cloud_path(path, sizeof path));
    if (!root) return -1;
    parse_cloud(root, out, 0);
    return 0;
}

int suwayomi_cloud_change(const struct series *s, struct chapter *chapters, int count, int from, int to) {
    cJSON *variables = cJSON_CreateObject(), *ids = cJSON_AddArrayToObject(variables, "chapters"), *root;
    for (int i = 0; i < count; i++) {
        if (chapters[i].cloud == from) cJSON_AddItemToArray(ids, cJSON_CreateNumber(atoi(chapters[i].id)));
    }
    int result;
    if (to == CLOUD_WAITING) {
        result = graphql("mutation($chapters: [Int!]!) { saveToCloud(chapters: $chapters) { bytes maxBytes } }", variables,
                         "saveToCloud", &root);
    } else {
        cJSON_AddNumberToObject(variables, "id", atoi(s->id));
        result = graphql("mutation($id: Int!, $chapters: [Int!]!) { removeFromCloud(id: $id, chapters: $chapters)"
                         " { bytes maxBytes } }", variables, "removeFromCloud", &root);
    }
    if (result < 0) return -1;
    for (int i = 0; i < count; i++) {
        if (chapters[i].cloud == from) chapters[i].cloud = to;
    }
    int full = number(root, "bytes") >= number(root, "maxBytes");
    cJSON_Delete(root);
    return full;
}

// Une page de séries d'une source (le serveur compte à partir de 1) : list 0 Popular, 1 Latest,
// ou la recherche query si elle n'est pas vide. Le serveur la demande au site.
// genre : seulement les séries de ce genre, ou NULL.
// La description viendra avec la série (sw_details) : pas besoin dans une liste.
static cJSON *source_page(const char *source, int list, const char *query, const char *genre, int page) {
    cJSON *variables = cJSON_CreateObject();
    cJSON_AddStringToObject(variables, "source", source);
    cJSON_AddStringToObject(variables, "type", query && *query ? "SEARCH" : list == 1 ? "LATEST" : "POPULAR");
    if (query && *query) cJSON_AddStringToObject(variables, "query", query);
    cJSON_AddNumberToObject(variables, "page", page);
    if (genre) cJSON_AddStringToObject(variables, "genre", genre);
    cJSON *found;
    // Un serveur sans les genres refuse ce champ : il n'est demandé que s'il sert.
    if (graphql(genre ? "mutation($source: LongString!, $type: FetchSourceMangaType!, $query: String, $genre: String, $page: Int!) {"
                        " fetchSourceManga(input: {source: $source, type: $type, query: $query, genre: $genre, page: $page}) {"
                        " hasNextPage mangas { id title thumbnailUrl genre } } }"
                      : "mutation($source: LongString!, $type: FetchSourceMangaType!, $query: String, $page: Int!) {"
                " fetchSourceManga(input: {source: $source, type: $type, query: $query, page: $page}) {"
                " hasNextPage mangas { id title thumbnailUrl genre } } }",
                variables, "fetchSourceManga", &found) < 0)
        return NULL;
    return found;
}

int suwayomi_search_source(const char *source, const char *query, struct series *out, int max) {
    cJSON *found = source_page(source, 0, query, NULL, 1);
    if (!found) return -1;
    int n = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(found, "mangas")) {
        if (n == max) break;
        parse_series(item, &out[n++]);
    }
    cJSON_Delete(found);
    return n;
}

// Les pages du serveur n'ont pas la taille des nôtres (une grille de 12) : on garde les séries
// déjà reçues pour la recherche en cours, et on demande la page suivante du serveur au besoin.
static struct {
    char key[400];          // la source, la liste, le genre et la recherche
    struct series *items;   // malloc
    int count, capacity;
    int pages;              // les pages du serveur déjà lues
    int more;               // le serveur en a encore
} found;

static int load_more(const char *query, int list) {
    if (!(query && *query) && list == 1 && !using.latest) {
        source_fail(tr("%s has no Latest list"), using.name);
        return -1;
    }
    int page = found.pages + 1;
    cJSON *root = source_page(using.id, list, query, using_genre, page);
    if (!root) return -1;
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, "mangas")) {
        if (found.count == found.capacity) {
            int capacity = found.capacity ? found.capacity * 2 : 64;
            struct series *grown = realloc(found.items, capacity * sizeof *grown);
            if (!grown) break;
            found.items = grown, found.capacity = capacity;
        }
        parse_series(item, &found.items[found.count++]);
    }
    found.pages = page;
    found.more = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "hasNextPage"));
    cJSON_Delete(root);
    return 0;
}

static int sw_search(int list, const char *query, int page, struct series *out, int max, int *more) {
    if (!using.id[0]) {
        source_fail(tr("choose a source of the server first"));
        return -1;
    }
    char key[400];
    snprintf(key, sizeof key, "%s|%d|%s|%s", using.id, list, using_genre ? using_genre : "", query ? query : "");
    if (strcmp(key, found.key) || page == 0) { // une autre recherche, ou la première page : à neuf
        snprintf(found.key, sizeof found.key, "%s", key);
        found.count = found.pages = 0;
        found.more = 1;
    }
    while (found.count < (page + 1) * max && found.more) {
        int before = found.count;
        if (load_more(query, list) < 0) {
            found.key[0] = 0; // à recommencer (Retry)
            return -1;
        }
        if (found.count == before) break; // une page vide : on s'arrête là
    }
    int n = 0;
    for (int i = page * max; i < found.count && n < max; i++) out[n++] = found.items[i];
    *more = found.count > (page + 1) * max || found.more;
    return n;
}

#define MANGA_FIELDS "id title description thumbnailUrl genre"

// La série telle que le serveur la connaît ; s'il ne l'a jamais complétée (initialized : faux),
// il la demande au site (comme le faisait l'ancienne API).
static int sw_details(struct series *s) {
    cJSON *variables = cJSON_CreateObject();
    cJSON_AddNumberToObject(variables, "id", atoi(s->id));
    cJSON *manga;
    if (graphql("query($id: Int!) { manga(id: $id) { initialized " MANGA_FIELDS " } }", variables, "manga",
                &manga) < 0)
        return -1;
    if (cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(manga, "initialized"))) {
        variables = cJSON_CreateObject();
        cJSON_AddNumberToObject(variables, "id", atoi(s->id));
        cJSON *fetched;
        if (graphql("mutation($id: Int!) { fetchMangaAndChapters(input: {id: $id, fetchManga: true,"
                    " fetchChapters: false}) { manga { " MANGA_FIELDS " } } }",
                    variables, "fetchMangaAndChapters", &fetched) == 0) {
            cJSON *fresh = cJSON_DetachItemFromObjectCaseSensitive(fetched, "manga");
            if (fresh) cJSON_Delete(manga), manga = fresh;
            cJSON_Delete(fetched);
        }
    }
    parse_series(manga, s);
    cJSON_Delete(manga);
    return 0;
}

// ---------------------------------------------------------------------------
// Les chapitres et les pages
// ---------------------------------------------------------------------------

#define CHAPTER_FIELDS "id name chapterNumber sourceOrder"

// sourceOrder : le rang du chapitre dans la série (1 : le premier).
static int by_order(const void *a, const void *b) {
    int x = (int)number(*(const cJSON *const *)a, "sourceOrder"), y = (int)number(*(const cJSON *const *)b, "sourceOrder");
    return (x > y) - (x < y);
}

// Demande au serveur la liste à jour ; il demande au site les nouveaux chapitres. fields : ceux de chaque chapitre.
static int fetch_chapters(const struct series *s, const char *fields, cJSON **out) {
    char query[300];
    snprintf(query, sizeof query, "mutation($id: Int!) { fetchMangaAndChapters(input: {id: $id, fetchManga: false,"
                                  " fetchChapters: true}) { chapters { %s } } }", fields);
    cJSON *variables = cJSON_CreateObject();
    cJSON_AddNumberToObject(variables, "id", atoi(s->id));
    return graphql(query, variables, "fetchMangaAndChapters", out);
}

static int cloud_state(const cJSON *chapter) {
    if (!cJSON_GetObjectItemCaseSensitive(chapter, "cloudWaiting")) return CLOUD_OFF;
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(chapter, "isDownloaded"))) return CLOUD_SAVED;
    return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(chapter, "cloudWaiting")) ? CLOUD_WAITING : CLOUD_NO;
}

static int sw_chapters(const struct series *s, struct chapters *out) {
    out->items = NULL;
    out->count = 0;
    cJSON *root, *list;
    int result = fetch_chapters(s, CHAPTER_FIELDS " isDownloaded cloudWaiting", &root);
    // Le Suwayomi du PC n'a pas de cloud : il ne connaît pas ce champ.
    if (result < 0 && strstr(source_error, "cloudWaiting")) result = fetch_chapters(s, CHAPTER_FIELDS, &root);
    if (result == 0) {
        list = cJSON_GetObjectItemCaseSensitive(root, "chapters");
    } else {
        // Sans le site : les chapitres que le serveur connaît.
        cJSON *variables = cJSON_CreateObject();
        cJSON_AddNumberToObject(variables, "id", atoi(s->id));
        if (graphql("query($id: Int!) { manga(id: $id) { chapters { nodes { " CHAPTER_FIELDS " } } } }", variables,
                    "manga", &root) < 0)
            return -1;
        list = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(root, "chapters"), "nodes");
    }
    int count = cJSON_GetArraySize(list);
    // Rangés du premier au dernier, d'après leur rang (l'ordre de la réponse n'est pas garanti).
    const cJSON **sorted = calloc(count ? count : 1, sizeof *sorted);
    out->items = calloc(count ? count : 1, sizeof *out->items);
    if (!sorted || !out->items) {
        free(sorted);
        cJSON_Delete(root);
        chapters_free(out);
        source_fail(tr("out of memory"));
        return -1;
    }
    int k = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, list) sorted[k++] = item;
    qsort(sorted, count, sizeof *sorted, by_order);
    for (k = 0; k < count; k++) {
        struct chapter *c = &out->items[out->count++];
        snprintf(c->id, sizeof c->id, "%d", (int)number(sorted[k], "id"));
        snprintf(c->name, sizeof c->name, "%s", string(sorted[k], "name") ? string(sorted[k], "name") : "?");
        c->cloud = cloud_state(sorted[k]);
        // chapterNumber : -1 quand l'extension ne le connaît pas.
        const cJSON *n = cJSON_GetObjectItemCaseSensitive(sorted[k], "chapterNumber");
        c->number = cJSON_IsNumber(n) && n->valuedouble >= 0 ? n->valuedouble : -1;
    }
    free(sorted);
    cJSON_Delete(root);
    if (out->count == 0) {
        source_fail(tr("no chapter on the server"));
        return -1;
    }
    return 0;
}

static int sw_fetch(struct page *p) {
    char base[400], url[1200], auth[AUTH_SIZE];
    server(base, sizeof base, auth);
    snprintf(url, sizeof url, "%s%s", base, p->url);
    return web_file(url, auth[0] ? auth : NULL, p->path);
}

static int sw_pages(const struct series *s, const struct chapter *c, struct pages *out) {
    (void)s;
    memset(out, 0, sizeof *out);
    int id = atoi(c->id);
    // Les adresses des pages de ce chapitre : le serveur demande la liste au site si besoin.
    cJSON *variables = cJSON_CreateObject(), *fetched;
    cJSON_AddNumberToObject(variables, "id", id);
    if (graphql("mutation($id: Int!) { fetchChapterPages(input: {chapterId: $id}) { pages } }", variables,
                "fetchChapterPages", &fetched) < 0)
        return -1;
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(fetched, "pages");
    int count = cJSON_GetArraySize(list);
    if (count <= 0) {
        cJSON_Delete(fetched);
        source_fail(tr("this chapter has no page"));
        return -1;
    }
    out->items = calloc(count, sizeof *out->items);
    if (!out->items) {
        cJSON_Delete(fetched);
        source_fail(tr("out of memory"));
        return -1;
    }
    char base[400];
    server(base, sizeof base, NULL);
    const cJSON *item;
    cJSON_ArrayForEach(item, list) {
        if (!cJSON_IsString(item)) continue;
        struct page *p = &out->items[out->count];
        snprintf(p->url, sizeof p->url, "%s", item->valuestring); // /api/v1/manga/…/chapter/…/page/n
        char key[700];
        snprintf(key, sizeof key, "suwayomi:%s:%d:%d", base, id, out->count); // par l'identifiant : il ne change pas
        cache_path(p->path, sizeof p->path, "cache", key, ".img");
        p->zip_entry = -1;
        p->fetch = sw_fetch;
        p->state = access(p->path, R_OK) == 0 ? PAGE_READY : PAGE_MISSING;
        out->count++;
    }
    cJSON_Delete(fetched);
    return 0;
}

// 1 si le fichier est une image que l'on sait lire (JPEG, PNG, WebP).
static int readable(const char *path) {
    int width, height;
    return image_size(path, &width, &height);
}

static int sw_cover(const struct series *s, char *path, size_t size) {
    // Le serveur éteint : on n'essaie plus pendant 30 s (la bibliothèque a une douzaine de couvertures).
    static long down_until;
    if (!s->cover[0]) {
        source_fail(tr("no cover"));
        return -1;
    }
    char base[400], url[1200], key[1300], auth[AUTH_SIZE];
    server(base, sizeof base, auth);
    snprintf(url, sizeof url, "%s%s", base, s->cover);
    snprintf(key, sizeof key, "suwayomi:%s", url);
    cache_path(path, size, "covers", key, ".img");
    if (access(path, R_OK) != 0) {
        if (now_ms() < down_until) return -1;
        if (web_file(url, auth[0] ? auth : NULL, path) < 0) {
            if (!strncmp(source_error, "no connection", 13)) down_until = now_ms() + 30000;
            return -1;
        }
    }
    if (readable(path)) return 0;
    source_fail(tr("cover in an unsupported format")); // gardée : on ne la redemande pas
    return -1;
}

const struct source source_suwayomi = {
    .id = "suwayomi",
    .name = "MesMangas",
    .lists = {"Popular", "Latest"},
    .search = sw_search,
    .details = sw_details,
    .chapters = sw_chapters,
    .pages = sw_pages,
    .cover = sw_cover,
};
