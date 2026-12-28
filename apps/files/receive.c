// « From phone » : envoyer et ranger les fichiers de la liseuse depuis le téléphone, par le wifi.
//   Tant que l'écran est ouvert, la liseuse sert une page (receive.html) sur http://<son adresse>/. Elle montre
//   les dossiers de « eReader » (ceux de Files, sans les cachés : .adds, et donc data/, reste hors d'atteinte) :
//   ouvrir, télécharger, envoyer, renommer, déplacer, supprimer, créer un dossier.
//   Un code de 4 chiffres, tiré à l'ouverture et affiché sur la liseuse, protège tout sauf la page elle-même :
//   le QR code le contient (http://<adresse>/#1234) ; tapé à la main, il est demandé. 10 erreurs : tout est
//   refusé jusqu'à la prochaine ouverture de l'écran.
//   Envoyé à la racine, un fichier va à sa place :
//     EPUB, PDF, FB2, MOBI, TXT…   Books/
//     MP3                           Audiobooks/ (un livre d'un fichier)
//     ZIP de MP3                    Audiobooks/<nom du zip>/ (dézippé : un livre d'un dossier)
//     CBZ, ZIP d'images             Mangas/<nom>/<nom>.cbz (une série d'un chapitre)
//     le reste                      Downloads/
//   Envoyé dans un dossier ouvert, il y reste tel quel.
//   Le serveur tourne dans son propre fil, chaque connexion dans le sien (plusieurs téléphones à la fois) ; il
//   s'arrête en quittant l'écran.

#define _GNU_SOURCE // nftw
#include <arpa/inet.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "cJSON.h"
#include "files.h"
#include "lang.h"
#include "miniz.h"
#include "qrcodegen/qrcodegen.h"
#include "sleep.h"
#include "sleep_image.h"
#include "storage.h"
#include "ui.h"
#include "wifi.h"

#define RECEIVED 6        // les dernières actions, à l'écran
#define MAX_FAILS 10      // les mauvais codes tolérés
#define MAX_CLIENTS 8     // les connexions à la fois (un navigateur en ouvre parfois d'avance, sans rien demander)
#define BUFFER (64 << 10)
#define SPARE (64 << 20)  // la place à laisser libre (64 Mo)

#ifdef __clang__
#pragma clang diagnostic ignored "-Wc23-extensions" // #embed : zig cc le connaît, en C17 aussi
#endif
static const char page[] = {
#embed "receive.html"
};

static struct {
    pthread_t thread;
    pthread_mutex_t lock;
    int listen_fd, port;
    int clients[MAX_CLIENTS]; // les connexions en cours (-1 : libre), sous lock
    int client_count;
    volatile int stop, changed;
    // Ce qu'on reçoit (name vide : rien) et les derniers reçus (le plus récent en premier).
    char name[200];
    volatile long long done, total;
    char received[RECEIVED][240];
    int received_count;
    char code[5]; // les 4 chiffres
    int fails;
} rx = {.lock = PTHREAD_MUTEX_INITIALIZER, .listen_fd = -1};

// Les listes et les changements de dossiers, un à la fois (storage_folder_size et nftw ne se partagent pas).
static pthread_mutex_t fs_lock = PTHREAD_MUTEX_INITIALIZER;

// Une action, à l'écran : le nom à gauche, ce qui s'est passé à droite (« Books », « Deleted »…).
static void received_add(const char *name, const char *what) {
    pthread_mutex_lock(&rx.lock);
    memmove(rx.received[1], rx.received[0], sizeof rx.received[0] * (RECEIVED - 1));
    snprintf(rx.received[0], sizeof rx.received[0], "%.200s\t%.30s", name, what);
    if (rx.received_count < RECEIVED) rx.received_count++;
    rx.name[0] = 0;
    rx.changed = 1;
    pthread_mutex_unlock(&rx.lock);
}

// ---------------------------------------------------------------------------
// Où va un fichier
// ---------------------------------------------------------------------------

static const char *extension(const char *name) {
    const char *dot = strrchr(name, '.');
    return dot ? dot + 1 : "";
}

static int has(const char *ext, const char *list) { // list : « epub pdf … »
    size_t n = strlen(ext);
    for (const char *p = list; n && *p;) {
        if (!strncasecmp(p, ext, n) && (p[n] == ' ' || !p[n])) return 1;
        p = strchr(p, ' ');
        if (!p) break;
        p++;
    }
    return 0;
}

// Le dossier de name, sous la mémoire de la liseuse (« Books »…).
static const char *folder_for(const char *name) {
    const char *ext = extension(name);
    if (has(ext, "epub kepub pdf fb2 mobi azw3 txt djvu xps cbt")) return "Books";
    if (has(ext, "mp3")) return "Audiobooks";
    if (has(ext, "cbz")) return "Mangas";
    return "Downloads"; // un zip y attend d'être regardé
}

static void make_dir(const char *path) {
    char p[900];
    snprintf(p, sizeof p, "%s", path);
    for (char *c = p + 1; *c; c++) {
        if (*c != '/') continue;
        *c = 0;
        mkdir(p, 0755);
        *c = '/';
    }
    mkdir(p, 0755);
}

// Le nom sans son extension.
static void stem(const char *name, char *out, size_t size) {
    snprintf(out, size, "%s", name);
    char *dot = strrchr(out, '.');
    if (dot && dot != out) *dot = 0;
}

// Un zip reçu (dans Downloads) : des MP3 → un livre audio ; des images → un chapitre de manga ; sinon il reste.
// Rend le dossier où il est allé.
static const char *place_zip(const char *path, const char *name) {
    mz_zip_archive zip;
    memset(&zip, 0, sizeof zip);
    if (!mz_zip_reader_init_file(&zip, path, 0)) return "Downloads";
    int mp3 = 0, images = 0;
    mz_uint count = mz_zip_reader_get_num_files(&zip);
    for (mz_uint i = 0; i < count; i++) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&zip, i, &st) || st.m_is_directory) continue;
        const char *ext = extension(st.m_filename);
        if (has(ext, "mp3")) mp3++;
        else if (has(ext, "jpg jpeg png webp gif")) images++;
    }
    char base[200], dir[900], target[1200];
    stem(name, base, sizeof base);
    const char *folder = "Downloads";
    if (mp3) { // les MP3 seuls, à plat dans Audiobooks/<nom>/
        snprintf(dir, sizeof dir, "%s/Audiobooks/%s", ereader_root(), base);
        make_dir(dir);
        for (mz_uint i = 0; i < count; i++) {
            mz_zip_archive_file_stat st;
            if (!mz_zip_reader_file_stat(&zip, i, &st) || st.m_is_directory) continue;
            const char *file = strrchr(st.m_filename, '/');
            file = file ? file + 1 : st.m_filename;
            if (!has(extension(file), "mp3") || file[0] == '.') continue;
            snprintf(target, sizeof target, "%s/%.255s", dir, file);
            mz_zip_reader_extract_to_file(&zip, i, target, 0);
        }
        folder = "Audiobooks";
    }
    mz_zip_reader_end(&zip);
    if (mp3) {
        unlink(path);
    } else if (images) {
        snprintf(dir, sizeof dir, "%s/Mangas/%s", ereader_root(), base);
        make_dir(dir);
        snprintf(target, sizeof target, "%s/%s.cbz", dir, base);
        if (rename(path, target) == 0) folder = "Mangas";
    }
    return folder;
}

// ---------------------------------------------------------------------------
// HTTP
// ---------------------------------------------------------------------------

static int write_all(int fd, const void *data, size_t size) {
    const char *c = data;
    while (size > 0) {
        ssize_t n = send(fd, c, size, MSG_NOSIGNAL); // un téléphone parti : une erreur, pas SIGPIPE (qui tuerait Files)
        if (n <= 0) return -1;
        c += n, size -= (size_t)n;
    }
    return 0;
}

static void reply(int fd, int status, const char *type, const char *body, size_t size) {
    const char *reason = status == 200 ? "OK" : status == 403 ? "Forbidden" : status == 404 ? "Not Found" : "Error";
    char head[300];
    int n = snprintf(head, sizeof head,
                     "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n",
                     status, reason, type, size);
    if (write_all(fd, head, (size_t)n) < 0) return;
    write_all(fd, body, size);
}

static void reply_text(int fd, int status, const char *text) {
    reply(fd, status, "text/plain; charset=utf-8", text, strlen(text));
}

// La page, dans la langue de la liseuse : <html lang>, puis receive.html.
static void reply_page(int fd) {
    char *html = malloc(sizeof page + 64);
    if (!html) return;
    int start = sprintf(html, "<!doctype html>\n<html lang=\"%s\">\n", lang_french() ? "fr" : "en");
    memcpy(html + start, page, sizeof page);
    reply(fd, 200, "text/html; charset=utf-8", html, (size_t)start + sizeof page);
    free(html);
}

static void url_decode(const char *in, char *out, size_t size) {
    size_t n = 0;
    for (; *in && n + 1 < size; in++) {
        if (*in == '%' && isxdigit((unsigned char)in[1]) && isxdigit((unsigned char)in[2])) {
            char hex[3] = {in[1], in[2], 0};
            out[n++] = (char)strtol(hex, NULL, 16);
            in += 2;
        } else {
            out[n++] = *in;
        }
    }
    out[n] = 0;
}

// Un nom de fichier sûr : sans dossier, sans point au début, sans caractère de contrôle.
static void safe_name(const char *in, char *out, size_t size) {
    const char *slash = strrchr(in, '/');
    if (slash) in = slash + 1;
    slash = strrchr(in, '\\');
    if (slash) in = slash + 1;
    while (*in == '.' || *in == ' ') in++;
    size_t n = 0;
    for (; *in && n + 1 < size; in++) {
        out[n++] = (unsigned char)*in < 32 || strchr(":*?\"<>|", *in) ? '_' : *in;
    }
    out[n] = 0;
}

// La valeur décodée du paramètre key de l'adresse (« /api/list?path=Books »), "" s'il manque. 1 s'il y est.
static int param(const char *target, const char *key, char *out, size_t size) {
    out[0] = 0;
    const char *q = strchr(target, '?');
    size_t n = strlen(key);
    for (const char *p = q; p; p = strchr(p + 1, '&')) {
        if (strncmp(p + 1, key, n) || p[1 + n] != '=') continue;
        char raw[1000];
        size_t len = strcspn(p + 2 + n, "&");
        if (len >= sizeof raw) len = sizeof raw - 1;
        memcpy(raw, p + 2 + n, len);
        raw[len] = 0;
        for (char *c = raw; *c; c++) {
            if (*c == '+') *c = ' ';
        }
        url_decode(raw, out, size);
        return 1;
    }
    return 0;
}

// Un chemin de la page (« Books/Sub », "" : la racine) → son chemin sur la liseuse. Refusé (-1) : « .. », un
// nom caché (« .adds »), un nom vide, un caractère de contrôle.
static int resolve(const char *rel, char *out, size_t size) {
    if (strlen(rel) > 600) return -1;
    for (const char *part = rel; *rel;) {
        size_t n = strcspn(part, "/");
        if (n == 0 || part[0] == '.' || part[0] == ' ') return -1;
        for (size_t i = 0; i < n; i++) {
            if ((unsigned char)part[i] < 32 || part[i] == '\\') return -1;
        }
        if (!part[n]) break;
        part += n + 1;
    }
    snprintf(out, size, "%s%s%s", ereader_root(), *rel ? "/" : "", rel);
    return 0;
}

static const char *last_name(const char *path) {
    const char *slash = strrchr(path, '/');
    return slash ? slash + 1 : path;
}

// GET /api/list?path= : les dossiers et fichiers (sans les cachés), en JSON.
static void api_list(int fd, const char *path) {
    DIR *d = opendir(path);
    if (!d) {
        reply_text(fd, 404, tr("Folder not found"));
        return;
    }
    cJSON *list = cJSON_CreateArray();
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char full[1300];
        snprintf(full, sizeof full, "%s/%s", path, e->d_name);
        struct stat st;
        if (stat(full, &st) < 0) continue;
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "name", e->d_name);
        cJSON_AddBoolToObject(item, "dir", S_ISDIR(st.st_mode));
        cJSON_AddNumberToObject(item, "size", (double)(S_ISDIR(st.st_mode) ? storage_folder_size(full) : st.st_size));
        cJSON_AddItemToArray(list, item);
    }
    closedir(d);
    char *text = cJSON_PrintUnformatted(list);
    reply(fd, 200, "application/json", text, strlen(text));
    free(text);
    cJSON_Delete(list);
}

// Tous les dossiers sous dir (rel : son chemin pour la page), 6 niveaux au plus.
static void add_folders(cJSON *list, const char *dir, const char *rel, int depth) {
    cJSON_AddItemToArray(list, cJSON_CreateString(rel));
    if (depth >= 6 || cJSON_GetArraySize(list) > 2000) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char full[1300], sub[800];
        snprintf(full, sizeof full, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(full, &st) < 0 || !S_ISDIR(st.st_mode)) continue;
        snprintf(sub, sizeof sub, "%s%s%s", rel, *rel ? "/" : "", e->d_name);
        add_folders(list, full, sub, depth + 1);
    }
    closedir(d);
}

static void api_folders(int fd) {
    cJSON *list = cJSON_CreateArray();
    add_folders(list, ereader_root(), "", 0);
    char *text = cJSON_PrintUnformatted(list);
    reply(fd, 200, "application/json", text, strlen(text));
    free(text);
    cJSON_Delete(list);
}

// GET /api/file?path= : le fichier, à télécharger.
static void api_file(int fd, const char *path) {
    int in = open(path, O_RDONLY);
    struct stat st;
    if (in < 0 || fstat(in, &st) < 0 || !S_ISREG(st.st_mode)) {
        if (in >= 0) close(in);
        reply_text(fd, 404, tr("File not found"));
        return;
    }
    char head[700], name[300];
    snprintf(name, sizeof name, "%.299s", last_name(path));
    for (char *c = name; *c; c++) {
        if (*c == '"') *c = '\'';
    }
    int n = snprintf(head, sizeof head,
                     "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: %lld\r\n"
                     "Content-Disposition: attachment; filename=\"%s\"\r\nConnection: close\r\n\r\n",
                     (long long)st.st_size, name);
    char *buffer = malloc(BUFFER);
    if (buffer && write_all(fd, head, (size_t)n) == 0) {
        ssize_t got;
        while (!rx.stop && (got = read(in, buffer, BUFFER)) > 0) {
            if (write_all(fd, buffer, (size_t)got) < 0) break;
        }
    }
    free(buffer);
    close(in);
}

static int remove_one(const char *path, const struct stat *st, int flag, struct FTW *ftw) {
    (void)st, (void)ftw;
    return flag == FTW_DP ? rmdir(path) : unlink(path);
}

// POST /api/delete?path=, /api/move?from=&to=, /api/mkdir?path=, /api/sleep?path= (les chemins de la page).
static void api_change(int fd, const char *action, const char *target) {
    char rel[700], path[1000], to_rel[700], to[1000];
    param(target, !strcmp(action, "move") ? "from" : "path", rel, sizeof rel);
    if (!rel[0] || resolve(rel, path, sizeof path) < 0) {
        reply_text(fd, 400, tr("Not allowed"));
        return;
    }
    struct stat st;
    if (!strcmp(action, "mkdir")) {
        if (mkdir(path, 0755) < 0) {
            reply_text(fd, 409, errno == EEXIST ? tr("Already exists") : tr("Cannot create the folder"));
            return;
        }
        received_add(last_name(path), tr("New folder"));
    } else if (!strcmp(action, "delete")) {
        if (lstat(path, &st) < 0) {
            reply_text(fd, 404, tr("Not found"));
            return;
        }
        if (nftw(path, remove_one, 16, FTW_DEPTH | FTW_PHYS) < 0) {
            reply_text(fd, 500, tr("Could not delete everything"));
            return;
        }
        received_add(last_name(path), tr("Deleted"));
    } else if (!strcmp(action, "sleep")) { // une image du dossier Sleep devient celle de l'écran de veille
        if (strncmp(rel, "Sleep/", 6) || strchr(rel + 6, '/') || !sleep_image_ok(path)) {
            reply_text(fd, 400, tr("Not allowed"));
            return;
        }
        sleep_image_choose(last_name(path));
    } else if (!strcmp(action, "move")) {
        param(target, "to", to_rel, sizeof to_rel);
        if (!to_rel[0] || resolve(to_rel, to, sizeof to) < 0) {
            reply_text(fd, 400, tr("Not allowed"));
            return;
        }
        if (lstat(to, &st) == 0) {
            reply_text(fd, 409, tr("Already exists there"));
            return;
        }
        if (rename(path, to) < 0) {
            reply_text(fd, 500, errno == EINVAL ? tr("Cannot move a folder into itself") : tr("Could not move"));
            return;
        }
        // Le même dossier : renommé ; sinon : déplacé, avec son nouveau dossier.
        const char *a = strrchr(rel, '/'), *b = strrchr(to_rel, '/');
        size_t la = a ? (size_t)(a - rel) : 0, lb = b ? (size_t)(b - to_rel) : 0;
        if (la == lb && !strncmp(rel, to_rel, la)) received_add(last_name(to), tr("Renamed"));
        else received_add(last_name(to), tr("Moved"));
    } else {
        reply_text(fd, 404, tr("Not found"));
        return;
    }
    reply(fd, 200, "application/json", "", 0);
}

// PUT /upload/<nom>[?dir=<dossier>] : le corps (length octets, dont have déjà lus dans start) va dans dir, ou
// à sa place sans dir.
static void upload(int fd, const char *target, long long length, const char *start, size_t have) {
    char encoded[600], decoded[300], name[200], into[700];
    snprintf(encoded, sizeof encoded, "%.*s", (int)strcspn(target + 8, "?"), target + 8);
    url_decode(encoded, decoded, sizeof decoded);
    safe_name(decoded, name, sizeof name);
    if (!name[0] || length < 0) {
        reply_text(fd, 400, tr("Bad file name"));
        return;
    }
    char dir[1000], path[1300], temp[1300];
    const char *folder;
    if (param(target, "dir", into, sizeof into) && into[0]) { // tel quel, dans le dossier ouvert
        if (resolve(into, dir, sizeof dir) < 0) {
            reply_text(fd, 400, tr("Not allowed"));
            return;
        }
        folder = last_name(into);
    } else {
        folder = folder_for(name);
        snprintf(dir, sizeof dir, "%s/%s", ereader_root(), folder);
    }
    int sorted = !into[0];
    if (sorted && !strcmp(folder, "Mangas")) { // une série d'un chapitre : Mangas/<nom>/<nom>.cbz
        char base[200];
        stem(name, base, sizeof base);
        snprintf(dir + strlen(dir), sizeof dir - strlen(dir), "/%s", base);
    }
    make_dir(dir);
    struct statvfs vfs;
    if (statvfs(dir, &vfs) == 0 && (long long)vfs.f_bavail * (long long)vfs.f_frsize < length + SPARE) {
        reply_text(fd, 507, tr("Not enough space on the eReader"));
        return;
    }
    snprintf(path, sizeof path, "%s/%s", dir, name);
    snprintf(temp, sizeof temp, "%s/.%s.part", dir, name);
    FILE *f = fopen(temp, "wb");
    if (!f) {
        reply_text(fd, 500, tr("Cannot write on the eReader"));
        return;
    }
    pthread_mutex_lock(&rx.lock);
    snprintf(rx.name, sizeof rx.name, "%s", name);
    rx.done = 0, rx.total = length;
    rx.changed = 1;
    pthread_mutex_unlock(&rx.lock);
    char *buffer = malloc(BUFFER);
    long long done = 0;
    int ok = buffer != NULL;
    if (have > (size_t)length) have = (size_t)length;
    if (have && fwrite(start, 1, have, f) != have) ok = 0;
    done = (long long)have;
    while (ok && done < length && !rx.stop) {
        size_t want = length - done < BUFFER ? (size_t)(length - done) : BUFFER;
        ssize_t n = read(fd, buffer, want);
        if (n <= 0) break;
        if (fwrite(buffer, 1, (size_t)n, f) != (size_t)n) ok = 0;
        done += n;
        rx.done = done;
    }
    free(buffer);
    if (fclose(f) != 0) ok = 0;
    if (!ok || done < length) {
        unlink(temp);
        pthread_mutex_lock(&rx.lock);
        rx.name[0] = 0, rx.changed = 1;
        pthread_mutex_unlock(&rx.lock);
        reply_text(fd, 500, ok ? tr("Interrupted") : tr("Cannot write on the eReader"));
        return;
    }
    rename(temp, path);
    if (sorted && !strcasecmp(extension(name), "zip")) {
        folder = place_zip(path, name);
        rmdir(dir); // Downloads, s'il est resté vide
    }
    received_add(name, folder);
    reply_text(fd, 200, folder);
}

static void serve(int fd) {
    struct timeval timeout = {30, 0}; // un téléphone parti ne bloque pas le serveur
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);
    char head[8192];
    size_t have = 0;
    char *end = NULL;
    while (have < sizeof head - 1 && !end) {
        ssize_t n = read(fd, head + have, sizeof head - 1 - have);
        if (n <= 0) return;
        have += (size_t)n;
        head[have] = 0;
        end = strstr(head, "\r\n\r\n");
    }
    if (!end) return;
    *end = 0;
    char method[8], target[600];
    if (sscanf(head, "%7s %599s", method, target) != 2) return;
    long long length = -1;
    for (char *line = strstr(head, "\r\n"); line; line = strstr(line + 2, "\r\n")) {
        if (!strncasecmp(line + 2, "Content-Length:", 15)) length = atoll(line + 17);
    }
    const char *body = end + 4;
    size_t body_have = have - (size_t)(body - head);
    if (!strcmp(method, "GET") && !strcmp(target, "/")) {
        reply_page(fd);
        return;
    }
    // Le reste : le code (l'en-tête X-Code, ou ?code= pour un téléchargement).
    char code[16] = "";
    for (char *line = strstr(head, "\r\n"); line; line = strstr(line + 2, "\r\n")) {
        if (!strncasecmp(line + 2, "X-Code:", 7)) sscanf(line + 9, " %15[0-9]", code);
    }
    if (!code[0]) param(target, "code", code, sizeof code);
    if (rx.fails >= MAX_FAILS) {
        reply_text(fd, 403, tr("Too many wrong codes: reopen From phone on the eReader"));
        return;
    }
    if (strcmp(code, rx.code)) {
        rx.fails++;
        reply_text(fd, 403, tr("Wrong code"));
        return;
    }
    char rel[700], path[1000];
    if (!strcmp(method, "PUT") && !strncmp(target, "/upload/", 8)) {
        upload(fd, target, length, body, body_have);
    } else if (!strcmp(method, "GET") && !strncmp(target, "/api/folders", 12)) {
        pthread_mutex_lock(&fs_lock);
        api_folders(fd);
        pthread_mutex_unlock(&fs_lock);
    } else if (!strcmp(method, "GET") && (!strncmp(target, "/api/list?", 10) || !strncmp(target, "/api/file?", 10))) {
        param(target, "path", rel, sizeof rel);
        if (resolve(rel, path, sizeof path) < 0) {
            reply_text(fd, 400, tr("Not allowed"));
        } else if (target[5] == 'l') {
            pthread_mutex_lock(&fs_lock);
            api_list(fd, path);
            pthread_mutex_unlock(&fs_lock);
        } else {
            api_file(fd, path);
        }
    } else if (!strcmp(method, "POST") && !strncmp(target, "/api/", 5)) {
        char action[16];
        snprintf(action, sizeof action, "%.*s", (int)strcspn(target + 5, "?"), target + 5);
        pthread_mutex_lock(&fs_lock);
        api_change(fd, action, target);
        pthread_mutex_unlock(&fs_lock);
    } else {
        reply_text(fd, 404, tr("Not found"));
    }
}

// Une connexion, dans son propre fil : sa place est rendue (sous lock) avant de fermer, pour que
// server_stop ne coupe jamais un numéro déjà réutilisé.
static void *client(void *arg) {
    int fd = (int)(intptr_t)arg;
    serve(fd);
    pthread_mutex_lock(&rx.lock);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (rx.clients[i] == fd) rx.clients[i] = -1;
    }
    rx.client_count--;
    pthread_mutex_unlock(&rx.lock);
    close(fd);
    return NULL;
}

static void *run(void *unused) {
    (void)unused;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 512 << 10);
    while (!rx.stop) {
        struct pollfd p = {rx.listen_fd, POLLIN, 0};
        if (poll(&p, 1, 500) <= 0) continue;
        int fd = accept(rx.listen_fd, NULL, NULL);
        if (fd < 0) continue;
        int slot = -1;
        pthread_mutex_lock(&rx.lock);
        for (int i = 0; i < MAX_CLIENTS && slot < 0; i++) {
            if (rx.clients[i] < 0) slot = i;
        }
        if (slot >= 0) rx.clients[slot] = fd, rx.client_count++;
        pthread_mutex_unlock(&rx.lock);
        pthread_t thread;
        if (slot < 0) { // trop de connexions : celle-ci attendra que le navigateur réessaie
            close(fd);
        } else if (pthread_create(&thread, &attr, client, (void *)(intptr_t)fd) != 0) {
            pthread_mutex_lock(&rx.lock);
            rx.clients[slot] = -1, rx.client_count--;
            pthread_mutex_unlock(&rx.lock);
            close(fd);
        }
    }
    pthread_attr_destroy(&attr);
    return NULL;
}

// Écoute sur le port 80 (l'adresse sans « :port » à taper), 8080 si pris. 0 si c'est parti.
static int server_start(void) {
    unsigned int r = 0;
    int urandom = open("/dev/urandom", O_RDONLY);
    if (urandom >= 0) {
        if (read(urandom, &r, sizeof r) < 0) r = 0;
        close(urandom);
    }
    if (!r) r = (unsigned int)time(NULL) * 2654435761u;
    snprintf(rx.code, sizeof rx.code, "%04u", r % 10000);
    rx.fails = 0;
    signal(SIGPIPE, SIG_IGN); // en plus de MSG_NOSIGNAL : aucune écriture ne doit tuer Files
    for (int i = 0; i < MAX_CLIENTS; i++) rx.clients[i] = -1;
    rx.client_count = 0;
    int ports[] = {80, 8080};
    for (int i = 0; i < 2; i++) {
        int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) return -1;
        int yes = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
        struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(ports[i]), .sin_addr.s_addr = INADDR_ANY};
        if (bind(fd, (struct sockaddr *)&a, sizeof a) == 0 && listen(fd, 4) == 0) {
            rx.listen_fd = fd, rx.port = ports[i], rx.stop = 0;
            if (pthread_create(&rx.thread, NULL, run, NULL) == 0) return 0;
        }
        close(fd);
    }
    return -1;
}

static void server_stop(void) {
    rx.stop = 1;
    pthread_join(rx.thread, NULL);
    // Les connexions en cours s'arrêtent (un envoi aussi), et on attend leurs fils (3 s au plus).
    for (int tries = 0; tries < 60; tries++) {
        pthread_mutex_lock(&rx.lock);
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (rx.clients[i] >= 0) shutdown(rx.clients[i], SHUT_RDWR);
        }
        int left = rx.client_count;
        pthread_mutex_unlock(&rx.lock);
        if (!left) break;
        usleep(50 * 1000);
    }
    close(rx.listen_fd);
    rx.listen_fd = -1;
}

// ---------------------------------------------------------------------------
// L'écran
// ---------------------------------------------------------------------------

#define QR_TOP 330
#define QR_SIZE 440
#define LIST_Y 1090

static char url[64]; // « http://192.168.1.20 », vide sans wifi

static void draw_qr(const char *text, struct ui_rect r) {
    uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(6)], temp[qrcodegen_BUFFER_LEN_FOR_VERSION(6)];
    if (!qrcodegen_encodeText(text, temp, qr, qrcodegen_Ecc_MEDIUM, 1, 6, qrcodegen_Mask_AUTO, 1)) return;
    int n = qrcodegen_getSize(qr), cell = r.w / (n + 4); // 2 modules blancs autour
    int x0 = r.x + (r.w - n * cell) / 2, y0 = r.y + (r.h - n * cell) / 2;
    for (int y = 0; y < n; y++) {
        for (int x = 0; x < n; x++) {
            if (qrcodegen_getModule(qr, x, y)) ui_fill((struct ui_rect){x0 + x * cell, y0 + y * cell, cell, cell}, BLACK);
        }
    }
}

static void address(void) {
    char ip[32];
    wifi_address(ip, sizeof ip);
    if (!ip[0]) url[0] = 0;
    else if (rx.port == 80) snprintf(url, sizeof url, "http://%s", ip);
    else snprintf(url, sizeof url, "http://%s:%d", ip, rx.port);
}

// La liste : ce qui arrive (avec son pourcentage), puis les dernières actions (reçu dans Books, Deleted…).
static void draw_list(void) {
    struct ui_rect r = {UI_MARGIN, LIST_Y, screen.width - 2 * UI_MARGIN, screen.height - LIST_Y};
    ui_fill(r, WHITE);
    ui_text(r.x, r.y, tr("Activity"), UI_TEXT_SMALL, 1, BLACK);
    int y = r.y + UI_TEXT_SMALL + 24, row = UI_TEXT + 36;
    pthread_mutex_lock(&rx.lock);
    char lines[RECEIVED + 1][240];
    int count = 0;
    if (rx.name[0]) {
        int percent = rx.total > 0 ? (int)(rx.done * 100 / rx.total) : 0;
        snprintf(lines[count++], sizeof lines[0], "%.200s\t%d %%", rx.name, percent);
    }
    for (int i = 0; i < rx.received_count && count < RECEIVED; i++) memcpy(lines[count++], rx.received[i], sizeof lines[0]);
    rx.changed = 0;
    pthread_mutex_unlock(&rx.lock);
    if (!count) ui_text(r.x, y, tr("Nothing yet"), UI_TEXT, 0, BLACK);
    for (int i = 0; i < count; i++, y += row) {
        char *tab = strchr(lines[i], '\t');
        const char *where = "";
        if (tab) *tab = 0, where = tab + 1;
        int right = ui_text_width(where, UI_TEXT, 1);
        ui_text_fit(r.x, y, r.w - right - UI_GAP, lines[i], UI_TEXT, 0, BLACK);
        ui_text(r.x + r.w - right, y, where, UI_TEXT, 1, BLACK);
        ui_fill((struct ui_rect){r.x, y + row - 18, r.w, UI_HAIRLINE}, BLACK);
    }
}

static void draw(void) {
    ui_clear();
    ui_title_bar(tr("From phone"), NULL);
    struct ui_rect qr = {(screen.width - QR_SIZE) / 2, QR_TOP, QR_SIZE, QR_SIZE};
    struct ui_rect line = {UI_MARGIN, 0, screen.width - 2 * UI_MARGIN, UI_TEXT_TITLE};
    if (!url[0]) {
        line.y = QR_TOP + 160;
        ui_text_center(line, tr("Connect the eReader to Wi-Fi"), UI_TEXT_TITLE, 1, BLACK);
        line.y += UI_TEXT_TITLE + 24;
        ui_text_center(line, tr("The phone must be on the same network."), UI_TEXT, 0, BLACK);
    } else {
        ui_text_center((struct ui_rect){line.x, QR_TOP - UI_TEXT - 30, line.w, UI_TEXT},
                       tr("Scan with the phone's camera"), UI_TEXT, 0, BLACK);
        char with_code[80], code[32];
        snprintf(with_code, sizeof with_code, "%s/#%s", url, rx.code); // le scan n'a rien à taper
        draw_qr(with_code, qr);
        line.y = QR_TOP + QR_SIZE + 30;
        ui_text_center(line, url + 7, UI_TEXT_TITLE, 1, BLACK); // sans « http:// »
        line.y += UI_TEXT_TITLE + 16;
        snprintf(code, sizeof code, tr("Code %s"), rx.code);
        ui_text_center(line, code, UI_TEXT_TITLE, 1, BLACK);
        line.y += UI_TEXT_TITLE + 20;
        ui_text_center((struct ui_rect){line.x, line.y, line.w, UI_TEXT_SMALL},
                       tr("Same Wi-Fi as the eReader · keep this page open"), UI_TEXT_SMALL, 0, BLACK);
    }
    draw_list();
}

void receive_screen(void) {
    if (server_start() < 0) {
        ui_say(tr("Could not start the transfer"), 2000);
        return;
    }
    address();
    draw();
    ui_show_open();
    int receiving = 0;
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, 1000);
        if (rx.name[0]) sleep_activity(); // pas de veille pendant un envoi
        if (type == UI_TIMEOUT) {
            char before[64];
            snprintf(before, sizeof before, "%s", url);
            address();
            if (strcmp(before, url)) { // le wifi est arrivé (ou parti)
                draw();
                ui_show((struct ui_rect){0, 0, screen.width, screen.height});
                continue;
            }
            // Pendant un envoi : le pourcentage toutes les secondes ; à la fin, la liste au propre.
            if (rx.changed || rx.name[0] || receiving) {
                receiving = rx.name[0] != 0;
                draw_list();
                struct ui_rect r = {0, LIST_Y, screen.width, screen.height - LIST_Y};
                if (receiving) ui_show_fast(r);
                else ui_show(r);
            }
            continue;
        }
        if (type == UI_TAP && ui_title_bar_hit(e.x, e.y) == UI_BACK) break; // la maison : exit, le serveur part avec
    }
    server_stop();
}
