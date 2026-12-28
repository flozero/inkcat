// WebDAV : la liste d'un dossier (PROPFIND, Depth 1) et le téléchargement d'un fichier (GET), sur
// lib/net, avec l'authentification Basic. C'est le protocole des drives sur les liseuses : Nextcloud,
// les NAS, et rclone (qui peut servir un dossier, Google Drive ou Dropbox en WebDAV).
//
// La réponse de PROPFIND (un « multistatus » XML) est lue simplement : chaque <response> donne
// href, displayname, getcontentlength, getlastmodified, et resourcetype (<collection/> : un dossier).
// Les préfixes d'espace de noms (D:, d:, lp1:…) sont ignorés.

#define _GNU_SOURCE // timegm, strptime
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "files.h"
#include "lang.h"
#include "mbedtls/base64.h"
#include "net.h"

#define MAX_LISTING (8 << 20)    // la réponse d'un PROPFIND, au plus
#define MAX_DOWNLOAD (2LL << 30) // un fichier, au plus (2 Go)

char dav_error[300];

static const char propfind_body[] =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
    "<d:propfind xmlns:d=\"DAV:\"><d:prop><d:displayname/><d:getcontentlength/><d:getlastmodified/>"
    "<d:resourcetype/></d:prop></d:propfind>\n";

// L'en-tête Authorization: Basic base64(user:password), pour la durée des requêtes.
static void use_auth(const struct drive *d) {
    if (!d->user[0]) {
        net_set_header(NULL);
        return;
    }
    char plain[300], encoded[420], header[460];
    snprintf(plain, sizeof plain, "%s:%s", d->user, d->password);
    size_t length = 0;
    if (mbedtls_base64_encode((unsigned char *)encoded, sizeof encoded, &length, (const unsigned char *)plain,
                              strlen(plain)) != 0) {
        length = 0;
    }
    encoded[length] = 0;
    snprintf(header, sizeof header, "Authorization: Basic %s", encoded);
    net_set_header(header);
}

static void http_fail(int status) {
    if (status == 401 || status == 403) snprintf(dav_error, sizeof dav_error, tr("Access denied (user or password?)"));
    else if (status == 404) snprintf(dav_error, sizeof dav_error, tr("Not found on the server"));
    else if (status == 405) snprintf(dav_error, sizeof dav_error, tr("This address is not a WebDAV folder"));
    else snprintf(dav_error, sizeof dav_error, tr("The server answered %d"), status);
}

// ---------------------------------------------------------------------------
// Les adresses
// ---------------------------------------------------------------------------

void dav_root(const struct drive *d, char *out, size_t size) {
    snprintf(out, size, "%s%s", d->url, d->url[0] && d->url[strlen(d->url) - 1] == '/' ? "" : "/");
}

static int hex(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// %20 → espace…
static void url_decode(const char *in, char *out, size_t size) {
    size_t n = 0;
    while (*in && n + 1 < size) {
        if (in[0] == '%' && hex(in[1]) >= 0 && hex(in[2]) >= 0) {
            out[n++] = (char)(hex(in[1]) * 16 + hex(in[2]));
            in += 3;
        } else {
            out[n++] = *in++;
        }
    }
    out[n] = 0;
}

// Encode pour une adresse : tout sauf les lettres, les chiffres et ceux de kept.
static void encode(const char *in, char *out, size_t size, const char *kept) {
    static const char digits[] = "0123456789ABCDEF";
    size_t n = 0;
    for (; *in && n + 4 < size; in++) {
        unsigned char c = *in;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr(kept, c)) {
            out[n++] = c;
        } else {
            out[n++] = '%';
            out[n++] = digits[c >> 4];
            out[n++] = digits[c & 15];
        }
    }
    out[n] = 0;
}

static void url_encode_path(const char *in, char *out, size_t size) {
    encode(in, out, size, "-._~/");
}

void url_encode(const char *in, char *out, size_t size) {
    encode(in, out, size, "-._~");
}

// « http://hôte:port » (origin) et le chemin (path, décodé) d'une adresse complète.
static void split_url(const char *url, char *origin, size_t origin_size, char *path, size_t path_size) {
    const char *start = strstr(url, "://");
    start = start ? start + 3 : url;
    const char *slash = strchr(start, '/');
    size_t length = slash ? (size_t)(slash - url) : strlen(url);
    snprintf(origin, origin_size, "%.*s", (int)length, url);
    url_decode(slash ? slash : "/", path, path_size);
}

static void strip_slash(char *path) {
    size_t n = strlen(path);
    while (n > 1 && path[n - 1] == '/') path[--n] = 0;
}

// ---------------------------------------------------------------------------
// Le XML
// ---------------------------------------------------------------------------

// Remplace les entités (&amp; &lt; &gt; &quot; &apos; &#nn; &#xhh;) dans text, sur place.
static void xml_unescape(char *text) {
    char *in = text, *out = text;
    while (*in) {
        if (*in != '&') {
            *out++ = *in++;
            continue;
        }
        char *end = strchr(in, ';');
        if (!end || end - in > 10) {
            *out++ = *in++;
            continue;
        }
        long code = -1;
        if (!strncmp(in, "&amp;", 5)) code = '&';
        else if (!strncmp(in, "&lt;", 4)) code = '<';
        else if (!strncmp(in, "&gt;", 4)) code = '>';
        else if (!strncmp(in, "&quot;", 6)) code = '"';
        else if (!strncmp(in, "&apos;", 6)) code = '\'';
        else if (in[1] == '#') code = in[2] == 'x' ? strtol(in + 3, NULL, 16) : strtol(in + 2, NULL, 10);
        if (code <= 0) {
            *out++ = *in++;
            continue;
        }
        // En UTF-8.
        if (code < 0x80) *out++ = (char)code;
        else if (code < 0x800) *out++ = (char)(0xC0 | code >> 6), *out++ = (char)(0x80 | (code & 0x3F));
        else if (code < 0x10000) {
            *out++ = (char)(0xE0 | code >> 12), *out++ = (char)(0x80 | ((code >> 6) & 0x3F));
            *out++ = (char)(0x80 | (code & 0x3F));
        } else {
            *out++ = (char)(0xF0 | code >> 18), *out++ = (char)(0x80 | ((code >> 12) & 0x3F));
            *out++ = (char)(0x80 | ((code >> 6) & 0x3F)), *out++ = (char)(0x80 | (code & 0x3F));
        }
        in = end + 1;
    }
    *out = 0;
}

// Le nom d'une balise sans son préfixe : « D:href » → « href ». Copié dans out.
static void local_name(const char *tag, size_t length, char *out, size_t size) {
    size_t n = 0;
    while (n < length && tag[n] && !strchr(" \t\r\n/>", tag[n])) n++;
    const char *colon = memchr(tag, ':', n);
    if (colon) {
        n -= colon + 1 - tag;
        tag = colon + 1;
    }
    snprintf(out, size, "%.*s", (int)n, tag);
}

// Ce qu'on lit d'une <response>.
struct entry {
    char href[1024], name[256], length[32], modified[64];
    int collection;
};

static long parse_date(const char *text) {
    struct tm tm = {0};
    if (!strptime(text, "%a, %d %b %Y %H:%M:%S", &tm)) return 0;
    return (long)timegm(&tm);
}

// Une <response> lue : l'ajoute à out, sauf le dossier lui-même et les fichiers cachés.
static void add_entry(const struct entry *e, const char *origin, const char *self, struct items *out) {
    if (!e->href[0]) return;
    char href[1024], path[1024], decoded[1024];
    xml_unescape(strcpy(href, e->href));
    // L'adresse peut être complète (http://hôte/chemin) ou un chemin.
    if (strstr(href, "://")) {
        char ignored[300];
        split_url(href, ignored, sizeof ignored, decoded, sizeof decoded);
    } else {
        url_decode(href, decoded, sizeof decoded);
    }
    snprintf(path, sizeof path, "%s", decoded);
    strip_slash(path);
    if (!strcmp(path, self)) return; // le dossier demandé
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (!base[0] || base[0] == '.') return;
    struct item *it = items_add(out);
    if (!it) return;
    char name[256];
    snprintf(name, sizeof name, "%s", e->name);
    xml_unescape(name);
    snprintf(it->name, sizeof it->name, "%s", name[0] && !strchr(name, '/') ? name : base);
    it->folder = e->collection;
    it->size = it->folder ? 0 : atoll(e->length);
    it->mtime = parse_date(e->modified);
    it->kind = it->folder ? KIND_FOLDER : kind_of(base);
    // L'adresse : l'origine et le chemin, réencodé (certains serveurs n'encodent pas les espaces).
    char encoded[3000];
    url_encode_path(decoded, encoded, sizeof encoded);
    snprintf(it->url, sizeof it->url, "%s%s%s", origin, encoded,
             it->folder && encoded[strlen(encoded) - 1] != '/' ? "/" : "");
}

// Lit le multistatus. self : le chemin demandé (décodé, sans / à la fin).
static void parse_multistatus(char *xml, const char *origin, const char *self, struct items *out) {
    struct entry e;
    int in_response = 0, in_type = 0;
    char capture[64] = "", text[1024] = "";
    size_t text_length = 0;
    char *p = xml;
    while (*p) {
        if (*p != '<') { // du texte : gardé s'il est dans une balise qui nous intéresse
            if (capture[0] && text_length + 1 < sizeof text) text[text_length++] = *p;
            p++;
            continue;
        }
        if (!strncmp(p, "<!--", 4)) { // un commentaire
            char *end = strstr(p, "-->");
            p = end ? end + 3 : p + strlen(p);
            continue;
        }
        if (!strncmp(p, "<![CDATA[", 9)) {
            char *end = strstr(p + 9, "]]>");
            size_t n = end ? (size_t)(end - p - 9) : 0;
            if (capture[0] && text_length + n < sizeof text) memcpy(text + text_length, p + 9, n), text_length += n;
            p = end ? end + 3 : p + strlen(p);
            continue;
        }
        // Une balise : jusqu'au > (hors des guillemets des attributs).
        char *end = p + 1, quote = 0;
        while (*end && (quote || *end != '>')) {
            if (*end == '"' || *end == '\'') quote = quote == *end ? 0 : quote ? quote : *end;
            end++;
        }
        if (!*end) break;
        int closing = p[1] == '/', empty = end[-1] == '/', special = p[1] == '?' || p[1] == '!';
        char name[64];
        local_name(p + 1 + closing, end - p - 1 - closing, name, sizeof name);
        p = end + 1;
        if (special) continue;
        if (!closing) {
            if (!strcmp(name, "response")) {
                memset(&e, 0, sizeof e);
                in_response = 1;
            } else if (!strcmp(name, "resourcetype")) {
                in_type = !empty;
            } else if (!strcmp(name, "collection") && in_type) {
                e.collection = 1;
            } else if (in_response && !empty && (!strcmp(name, "href") || !strcmp(name, "displayname") ||
                                                 !strcmp(name, "getcontentlength") || !strcmp(name, "getlastmodified"))) {
                snprintf(capture, sizeof capture, "%s", name);
                text_length = 0;
            }
            continue;
        }
        if (!strcmp(name, "resourcetype")) in_type = 0;
        if (capture[0] && !strcmp(name, capture)) {
            text[text_length] = 0;
            // Sans les espaces autour.
            char *t = text;
            while (*t == ' ' || *t == '\n' || *t == '\r' || *t == '\t') t++;
            size_t n = strlen(t);
            while (n > 0 && strchr(" \n\r\t", t[n - 1])) t[--n] = 0;
            // Une valeur vide (une propriété absente, dans un propstat 404) ne remplace rien.
            if (t[0]) {
                if (!strcmp(name, "href")) snprintf(e.href, sizeof e.href, "%s", t);
                else if (!strcmp(name, "displayname")) snprintf(e.name, sizeof e.name, "%s", t);
                else if (!strcmp(name, "getcontentlength")) snprintf(e.length, sizeof e.length, "%s", t);
                else snprintf(e.modified, sizeof e.modified, "%s", t);
            }
            capture[0] = 0;
        }
        if (!strcmp(name, "response") && in_response) {
            add_entry(&e, origin, self, out);
            in_response = 0;
        }
    }
}

// ---------------------------------------------------------------------------
// Les requêtes
// ---------------------------------------------------------------------------

int dav_list(const struct drive *d, const char *url, struct items *out) {
    if (d->token[0]) return google_list(d, out);
    dav_error[0] = 0;
    use_auth(d);
    struct net_response r;
    int result = net_request("PROPFIND", url, "Depth: 1\r\nContent-Type: application/xml; charset=utf-8\r\n",
                             propfind_body, MAX_LISTING, &r);
    net_set_header(NULL);
    printf("PROPFIND %s : %d, %zu octets\n", url, r.status, r.size);
    fflush(stdout);
    if (result < 0) {
        snprintf(dav_error, sizeof dav_error, tr("No connection: %s"), net_error());
    } else if (r.status != 207) {
        http_fail(r.status);
        result = -1;
    } else {
        char origin[300], self[1024];
        split_url(url, origin, sizeof origin, self, sizeof self);
        strip_slash(self);
        parse_multistatus(r.body, origin, self, out);
    }
    net_free(&r);
    return result < 0 ? -1 : 0;
}

int dav_download(const struct drive *d, const char *url, const char *path,
                 void (*progress)(long long done, long long total, void *arg), void *arg) {
    dav_error[0] = 0;
    if (d->token[0]) {
        if (google_auth(d) < 0) return -1;
    } else {
        use_auth(d);
    }
    net_set_progress(progress, arg);
    net_set_timeout(30000);
    int status = net_get_file(url, path, MAX_DOWNLOAD);
    net_set_timeout(15000);
    net_set_progress(NULL, NULL);
    net_set_header(NULL);
    printf("GET %s : %d\n", url, status);
    fflush(stdout);
    if (status < 0) {
        snprintf(dav_error, sizeof dav_error, tr("Download failed: %s"), net_error());
        return -1;
    }
    if (status != 200) {
        http_fail(status);
        return -1;
    }
    return 0;
}
