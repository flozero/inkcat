// MangaDex, par son API publique (https://api.mangadex.org/docs/) : seulement les séries
// « safe » et « suggestive », les chapitres dans la langue choisie (l'autre en secours).
// Les chapitres hébergés ailleurs (externalUrl) ou sans page sont ignorés.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "cJSON.h"
#include "fetch.h"
#include "lang.h"
#include "library.h"
#include "source.h"

#define API "https://api.mangadex.org"
#define RATINGS "contentRating%%5B%%5D=safe&contentRating%%5B%%5D=suggestive" // dans un format printf

static const char *other_language(const char *language) {
    return strcmp(language, "fr") ? "fr" : "en";
}

// Le texte pour une adresse : lettres et chiffres tels quels, le reste en %XX.
static void url_encode(char *out, size_t size, const char *text) {
    size_t n = 0;
    for (const unsigned char *c = (const unsigned char *)text; *c && n + 4 < size; c++) {
        if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || strchr("-_.~", *c)) {
            out[n++] = *c;
        } else {
            n += snprintf(out + n, size - n, "%%%02X", *c);
        }
    }
    out[n] = 0;
}

static const char *string(const cJSON *object, const char *name) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    return cJSON_IsString(item) ? item->valuestring : NULL;
}

// Dans un objet { "en": "…", "fr": "…" } : la langue voulue, sinon l'anglais, sinon la première.
static const char *localized(const cJSON *object, const char *language) {
    const char *text = string(object, language);
    if (!text || !*text) text = string(object, "en");
    if ((!text || !*text) && object && object->child && cJSON_IsString(object->child)) text = object->child->valuestring;
    return text ? text : "";
}

// Une série de la réponse de l'API (un élément de "data").
static void parse_series(const cJSON *manga, struct series *s) {
    memset(s, 0, sizeof *s);
    snprintf(s->source, sizeof s->source, "mangadex");
    snprintf(s->id, sizeof s->id, "%s", string(manga, "id") ? string(manga, "id") : "");
    const cJSON *a = cJSON_GetObjectItemCaseSensitive(manga, "attributes");
    // Le titre : en anglais s'il y en a un, sinon un autre titre dans notre langue ou en anglais
    // (« Solo Leveling » plutôt que « Na Honjaman Level-Up »), sinon l'original.
    const cJSON *titles = cJSON_GetObjectItemCaseSensitive(a, "title"), *alt;
    const char *title = string(titles, "en"), *wanted[] = {settings.language, "en"};
    for (int k = 0; k < 2 && !title; k++) {
        cJSON_ArrayForEach(alt, cJSON_GetObjectItemCaseSensitive(a, "altTitles")) {
            if (!title) title = string(alt, wanted[k]);
        }
    }
    snprintf(s->title, sizeof s->title, "%s", title ? title : localized(titles, "en"));
    snprintf(s->description, sizeof s->description, "%s",
             localized(cJSON_GetObjectItemCaseSensitive(a, "description"), settings.language));
    // La description de MangaDex est en Markdown : on coupe les liens et le gras les plus courants.
    for (char *c = s->description; *c; c++) {
        if (*c == '*' || *c == '_' || *c == '[' || *c == ']') *c = ' ';
        if (!strncmp(c, "---", 3)) { *c = 0; break; } // la suite : des liens vers d'autres sites
    }

    // Le mode : un webtoon (« Long Strip ») ou une œuvre coréenne ou chinoise : vertical ;
    // sinon horizontal (une page par écran).
    const char *original = string(a, "originalLanguage");
    s->direction = DIRECTION_HORIZONTAL;
    if (original && (!strcmp(original, "ko") || !strcmp(original, "zh") || !strcmp(original, "zh-hk"))) {
        s->direction = DIRECTION_VERTICAL;
    }
    const cJSON *tag;
    cJSON_ArrayForEach(tag, cJSON_GetObjectItemCaseSensitive(a, "tags")) {
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(tag, "attributes"), "name");
        const char *en = string(name, "en");
        if (en && !strcmp(en, "Long Strip")) s->direction = DIRECTION_VERTICAL;
    }

    const cJSON *relation;
    cJSON_ArrayForEach(relation, cJSON_GetObjectItemCaseSensitive(manga, "relationships")) {
        const char *type = string(relation, "type");
        const char *file = string(cJSON_GetObjectItemCaseSensitive(relation, "attributes"), "fileName");
        if (type && !strcmp(type, "cover_art") && file) {
            snprintf(s->cover, sizeof s->cover, "https://uploads.mangadex.org/covers/%s/%s.256.jpg", s->id, file);
        }
    }
}

// Les genres de la page Discover : des tags de MangaDex (https://api.mangadex.org/manga/tag).
const struct genre genres[GENRES] = {
    {"All", NULL},
    {"Action", "391b0423-d847-456f-aff0-8b0cfc03066b"},
    {"Romance", "423e2eae-a7a2-4a8b-ac03-a8351462d71d"},
    {"Fantasy", "cdc58593-87dd-415e-bbc0-2ec27bf404cc"},
    {"Comedy", "4d32cc48-9f00-4cca-9b5a-a839f0764984"},
    {"Drama", "b9af3a63-f058-46de-a9a0-e0c13906197a"},
    {"Martial Arts", "799c202e-7daa-44eb-9cf7-8a3c0441531e"},
    {"Isekai", "ace04997-f6bd-436e-b261-779182193d3d"},
    {"Reincarnation", "0bc90acb-ccc1-44ca-a34a-b9f3a73259d0"},
    {"School Life", "caaa44eb-cd40-4177-b930-79d3ef2afe87"},
    {"Slice of Life", "e5301a23-ebd9-49dd-a0cb-2add944c7fe9"},
    {"Thriller", "07251805-a27e-4d59-b488-f0bfbec15168"},
    {"Horror", "cdad7e68-1419-41dd-bdce-27753074a640"},
    {"Mystery", "ee968100-4191-4968-93d3-f82d72be7e46"},
    {"Psychological", "3b60b75c-a2d7-4860-ab56-05f391bb889c"},
    {"Supernatural", "eabc5b4c-6aff-42f3-b657-3e90cbd00b75"},
    {"Historical", "33771934-028e-4cb3-8744-691e866a923e"},
    {"Villainess", "d14322ac-4d6f-4e9b-afd9-629d5f4d8a41"},
    {"Sports", "69964a64-2f90-4d33-beeb-f3ed2875eb4c"},
    {"Sci-Fi", "256c8bd9-4904-4360-bf4f-508a76d67183"},
};

static const struct genre *using; // NULL : tout MangaDex

void mangadex_use(const struct genre *g) {
    using = g;
}

const struct genre *mangadex_using(void) {
    return using;
}

static int md_search(int list, const char *query, int page, struct series *out, int max, int *more) {
    char url[1500], order[300], only[160] = "";
    if (using) {
        snprintf(only, sizeof only, "&originalLanguage%%5B%%5D=ko%s%s",
                 using->tag ? "&includedTags%5B%5D=" : "", using->tag ? using->tag : "");
    }
    if (query && *query) {
        char encoded[240];
        url_encode(encoded, sizeof encoded, query);
        snprintf(order, sizeof order, "title=%s&order%%5Brelevance%%5D=desc", encoded);
    } else if (list == 0) {
        snprintf(order, sizeof order, "order%%5BfollowedCount%%5D=desc");
    } else {
        snprintf(order, sizeof order, "order%%5BlatestUploadedChapter%%5D=desc");
    }
    snprintf(url, sizeof url,
             API "/manga?%s&limit=%d&offset=%d&includes%%5B%%5D=cover_art&" RATINGS
                 "&hasAvailableChapters=true&availableTranslatedLanguage%%5B%%5D=fr&availableTranslatedLanguage%%5B%%5D=en%s",
             order, max, page * max, only);
    cJSON *root;
    if (web_json(url, NULL, &root) < 0) return -1;
    int count = 0;
    const cJSON *manga;
    cJSON_ArrayForEach(manga, cJSON_GetObjectItemCaseSensitive(root, "data")) {
        if (count < max) parse_series(manga, &out[count++]);
    }
    int total = (int)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(root, "total"));
    *more = (page + 1) * max < total && (page + 1) * max < 10000; // l'API ne va pas plus loin
    cJSON_Delete(root);
    return count;
}

static int md_details(struct series *s) {
    char url[600];
    snprintf(url, sizeof url, API "/manga/%s?includes%%5B%%5D=cover_art", s->id);
    cJSON *root;
    if (web_json(url, NULL, &root) < 0) return -1;
    struct series fresh;
    parse_series(cJSON_GetObjectItemCaseSensitive(root, "data"), &fresh);
    cJSON_Delete(root);
    snprintf(s->description, sizeof s->description, "%s", fresh.description);
    if (fresh.cover[0]) snprintf(s->cover, sizeof s->cover, "%s", fresh.cover);
    if (fresh.title[0]) snprintf(s->title, sizeof s->title, "%s", fresh.title);
    s->direction = fresh.direction;
    return 0;
}

// Les chapitres dans une langue. Rend leur nombre, -1 si erreur.
static int feed(const struct series *s, const char *language, struct chapters *out) {
    int capacity = 0, offset = 0, total = 1;
    char last_number[32] = "";
    while (offset < total) {
        char url[700];
        snprintf(url, sizeof url,
                 API "/manga/%s/feed?translatedLanguage%%5B%%5D=%s&order%%5Bchapter%%5D=asc&order%%5Bvolume%%5D=asc"
                     "&limit=500&offset=%d&includeExternalUrl=0&includeEmptyPages=0",
                 s->id, language, offset);
        cJSON *root;
        if (web_json(url, NULL, &root) < 0) return -1;
        total = (int)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(root, "total"));
        const cJSON *data = cJSON_GetObjectItemCaseSensitive(root, "data"), *item;
        int received = cJSON_GetArraySize(data);
        cJSON_ArrayForEach(item, data) {
            const cJSON *a = cJSON_GetObjectItemCaseSensitive(item, "attributes");
            const char *external = string(a, "externalUrl"), *number = string(a, "chapter");
            const char *title = string(a, "title"), *volume = string(a, "volume");
            int pages = (int)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(a, "pages"));
            if (external || pages <= 0 || cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(a, "isUnavailable"))) continue;
            // Plusieurs équipes traduisent parfois le même chapitre : on garde la première.
            if (number && !strcmp(number, last_number)) continue;
            snprintf(last_number, sizeof last_number, "%s", number ? number : "");
            if (out->count == capacity) {
                capacity = capacity ? capacity * 2 : 64;
                struct chapter *grown = realloc(out->items, capacity * sizeof *grown);
                if (!grown) break;
                out->items = grown;
            }
            struct chapter *c = &out->items[out->count++];
            memset(c, 0, sizeof *c);
            snprintf(c->id, sizeof c->id, "%s", string(item, "id") ? string(item, "id") : "");
            c->number = number && *number ? atof(number) : -1;
            char name[100];
            if (number) snprintf(name, sizeof name, tr("Chapter %s"), number);
            else if (volume) snprintf(name, sizeof name, tr("Volume %s"), volume);
            else snprintf(name, sizeof name, tr("Oneshot"));
            if (title && *title) snprintf(c->name, sizeof c->name, "%s: %.90s", name, title);
            else snprintf(c->name, sizeof c->name, "%s", name);
        }
        cJSON_Delete(root);
        if (received == 0) break;
        offset += received;
    }
    return out->count;
}

static int md_chapters(const struct series *s, struct chapters *out) {
    out->items = NULL;
    out->count = 0;
    int n = feed(s, settings.language, out);
    if (n == 0) n = feed(s, other_language(settings.language), out);
    if (n < 0) {
        chapters_free(out);
        return -1;
    }
    if (n == 0) {
        source_fail(tr("no chapter in French or English"));
        return -1;
    }
    return 0;
}

static int md_fetch(struct page *p) {
    return web_file(p->url, NULL, p->path);
}

static int md_pages(const struct series *s, const struct chapter *c, struct pages *out) {
    (void)s;
    memset(out, 0, sizeof *out);
    char url[600];
    snprintf(url, sizeof url, API "/at-home/server/%s", c->id);
    cJSON *root;
    if (web_json(url, NULL, &root) < 0) return -1;
    const char *base = string(root, "baseUrl");
    const cJSON *chapter = cJSON_GetObjectItemCaseSensitive(root, "chapter");
    const char *hash = string(chapter, "hash");
    const cJSON *files = cJSON_GetObjectItemCaseSensitive(chapter, "data"), *file;
    int count = cJSON_GetArraySize(files);
    if (!base || !hash || count == 0) {
        cJSON_Delete(root);
        source_fail(tr("this chapter has no page"));
        return -1;
    }
    out->items = calloc(count, sizeof *out->items);
    if (!out->items) {
        cJSON_Delete(root);
        source_fail(tr("out of memory"));
        return -1;
    }
    cJSON_ArrayForEach(file, files) {
        if (!cJSON_IsString(file)) continue;
        struct page *p = &out->items[out->count++];
        snprintf(p->url, sizeof p->url, "%s/data/%s/%s", base, hash, file->valuestring);
        char key[400];
        snprintf(key, sizeof key, "mangadex:%s:%s", c->id, file->valuestring);
        const char *dot = strrchr(file->valuestring, '.');
        cache_path(p->path, sizeof p->path, "cache", key, dot && strlen(dot) < 6 ? dot : ".img");
        p->zip_entry = -1;
        p->fetch = md_fetch;
        p->state = access(p->path, R_OK) == 0 ? PAGE_READY : PAGE_MISSING;
    }
    cJSON_Delete(root);
    return 0;
}

static int md_cover(const struct series *s, char *path, size_t size) {
    if (!s->cover[0]) {
        source_fail(tr("no cover"));
        return -1;
    }
    cache_path(path, size, "covers", s->cover, ".jpg");
    if (access(path, R_OK) == 0) return 0;
    return web_file(s->cover, NULL, path);
}

const struct source source_mangadex = {
    .id = "mangadex",
    .name = "MangaDex",
    .lists = {"Popular", "Latest"},
    .search = md_search,
    .details = md_details,
    .chapters = md_chapters,
    .pages = md_pages,
    .cover = md_cover,
};
