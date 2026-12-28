#include "backup.h"

#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <unistd.h>

#include <mbedtls/base64.h>
#include <mbedtls/sha256.h>

#include "backup_files.h"
#include "json_file.h"
#include "lang.h"
#include "net.h"
#include "paths.h"
#include "server.h"
#include "wifi.h"

#define LOCK "/tmp/kobo-os-backup.lock"
#define LOG "/tmp/kobo-os-backup.log"
#define RETRY 3600            // après un essai, pas d'autre avant une heure (en secondes)
#define CHUNK (1024 * 1024)   // un morceau de l'archive en base64 (MAX_CHUNK, server/src/backups.js)
#define LIST_MAX 200          // les sauvegardes de la liste, au plus

static char error[200];

const char *backup_error(void) {
    return error;
}

// Note l'erreur et rend -1.
static int fail(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(error, sizeof error, tr(format), args);
    va_end(args);
    return -1;
}

// ---------------------------------------------------------------------------
// data/system/backup.json
// ---------------------------------------------------------------------------

static char *state_path(char *out, size_t size) {
    char dir[500];
    snprintf(out, size, "%s/backup.json", path_data(dir, sizeof dir, "system"));
    return out;
}

static int state_write(const cJSON *state) {
    char path[600], partial[620];
    snprintf(partial, sizeof partial, "%s.new", state_path(path, sizeof path));
    char *text = cJSON_Print(state);
    FILE *f = text ? fopen(partial, "wb") : NULL;
    int ok = f && fputs(text, f) >= 0;
    if (f) ok = fclose(f) == 0 && ok;
    free(text);
    return ok && rename(partial, path) == 0 ? 0 : -1;
}

// Un nouvel identifiant, au hasard, et le nom qui va avec.
static cJSON *state_create(void) {
    unsigned char bytes[8];
    char id[17], name[BACKUP_NAME];
    FILE *f = fopen("/dev/urandom", "rb");
    int ok = f && fread(bytes, sizeof bytes, 1, f) == 1;
    if (f) fclose(f);
    if (!ok) return NULL;
    for (int i = 0; i < 8; i++) snprintf(id + 2 * i, 3, "%02x", bytes[i]);
    snprintf(name, sizeof name, "Kobo %02X%02X", bytes[0], bytes[1]);
    cJSON *state = cJSON_CreateObject();
    cJSON_AddStringToObject(state, "device", id);
    cJSON_AddStringToObject(state, "name", name);
    return state;
}

// Le fichier lu, créé la première fois. À libérer avec cJSON_Delete ; NULL s'il ne peut pas être gardé.
static cJSON *state_read(void) {
    char path[600];
    cJSON *state = json_read(state_path(path, sizeof path));
    if (json_text(state, "device")[0]) return state;
    cJSON_Delete(state);
    state = state_create();
    if (state && state_write(state) == 0) return state;
    cJSON_Delete(state);
    return NULL;
}

static time_t state_time(const char *key) {
    cJSON *state = state_read();
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(state, key);
    time_t t = cJSON_IsNumber(value) ? (time_t)value->valuedouble : 0;
    cJSON_Delete(state);
    return t;
}

// Remplace la valeur de key (les autres restent).
static void state_set(const char *key, cJSON *value) {
    cJSON *state = state_read();
    cJSON_DeleteItemFromObjectCaseSensitive(state, key);
    if (!cJSON_AddItemToObject(state, key, value)) cJSON_Delete(value);
    if (state) state_write(state);
    cJSON_Delete(state);
}

time_t backup_last(void) {
    return state_time("saved");
}

int backup_due(void) {
    time_t now = time(NULL), checked = state_time("checked");
    struct tm today = *localtime(&now), day = *localtime(&checked);
    return today.tm_yday != day.tm_yday || today.tm_year != day.tm_year;
}

char *backup_name(char *out, size_t size) {
    cJSON *state = state_read();
    snprintf(out, size, "%s", json_text(state, "name"));
    cJSON_Delete(state);
    return out;
}

void backup_set_name(const char *name) {
    state_set("name", cJSON_CreateString(name));
}

// ---------------------------------------------------------------------------
// En fond
// ---------------------------------------------------------------------------

// Lance bin/backup, détaché : il continue si l'accueil se ferme.
static void launch(void) {
    char path[600];
    path_join(path, sizeof path, "bin", "backup");
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        if (fork() != 0) _exit(0); // son parent est init : pas de zombie
        int log = open(LOG, O_CREAT | O_WRONLY | O_TRUNC, 0644), none = open("/dev/null", O_RDONLY);
        dup2(none, 0), dup2(log, 1), dup2(log, 2);
        for (int fd = 3; fd < 256; fd++) close(fd); // l'écran, le tactile
        execl(path, "backup", (char *)NULL);
        _exit(1);
    }
    if (pid > 0) waitpid(pid, NULL, 0);
}

void backup_tick(void) {
    static time_t next;
    time_t now = time(NULL);
    if (now < next) return;
    next = now + 60;
    if (!backup_due() || wifi_offline()) return;
    next = now + RETRY;
    launch();
}

// ---------------------------------------------------------------------------
// Le serveur
// ---------------------------------------------------------------------------

// Une requête à /api/backups + path. 0 si le serveur dit 200 (response à libérer avec net_free), -1 sinon.
static int call(const char *method, const char *path, const char *body, struct net_response *response) {
    char base[400], auth[500], url[500], headers[520];
    if (server_address(base, sizeof base, auth, sizeof auth) < 0) return fail("No server: set its address in Settings");
    snprintf(url, sizeof url, "%s/api/backups%s", base, path);
    snprintf(headers, sizeof headers, "%s%s", auth, auth[0] ? "\r\n" : "");
    int result = net_request(method, url, headers, body, 2 * CHUNK, response);
    if (result == 0 && response->status == 200) return 0;
    if (result < 0) fail("%s", net_error());
    else if (response->status == 401) fail("Wrong server password");
    else fail("Server error %d", response->status);
    net_free(response);
    return -1;
}

// Pareil, quand seul le résultat compte.
static int send_text(const char *method, const char *path, const char *body) {
    struct net_response response;
    if (call(method, path, body, &response) < 0) return -1;
    net_free(&response);
    return 0;
}

int backup_list(struct backup *out, int max) {
    struct net_response response;
    if (call("GET", "", NULL, &response) < 0) return -1;
    cJSON *root = cJSON_Parse(response.body), *state = state_read();
    net_free(&response);
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(root, "backups"), *item;
    int count = cJSON_IsArray(list) ? 0 : fail("Unreadable answer");
    cJSON_ArrayForEach(item, list) {
        if (count == max) break;
        struct backup *b = &out[count++];
        b->id = (long)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(item, "id"));
        b->mine = !strcmp(json_text(item, "device"), json_text(state, "device"));
        b->size = (size_t)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(item, "size"));
        b->created = (time_t)(cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(item, "created_at")) / 1000);
        snprintf(b->name, sizeof b->name, "%s", json_text(item, "name"));
        snprintf(b->hash, sizeof b->hash, "%s", json_text(item, "hash"));
    }
    cJSON_Delete(root);
    cJSON_Delete(state);
    return count;
}

// ---------------------------------------------------------------------------
// Envoyer
// ---------------------------------------------------------------------------

// Une sauvegarde ou une remise en place à la fois, dans tous les programmes : à fermer (close) à la fin.
static int take_lock(void) {
    int fd = open(LOCK, O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) == 0) return fd;
    if (fd >= 0) close(fd);
    return fail("A backup is already running");
}

static void sha256(const unsigned char *data, size_t size, char hex[65]) {
    unsigned char sum[32];
    mbedtls_sha256(data, size, sum, 0);
    for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", sum[i]);
}

static size_t base64_size(size_t size) {
    return (size + 2) / 3 * 4;
}

static char *to_base64(const unsigned char *data, size_t size) {
    size_t room = base64_size(size) + 1, length;
    char *text = malloc(room);
    if (text) mbedtls_base64_encode((unsigned char *)text, room, &length, data, size);
    return text;
}

// Annonce une sauvegarde au serveur. Rend son numéro, -1 si erreur.
static long begin(const char *hash, size_t size) {
    cJSON *state = state_read(), *body = cJSON_CreateObject();
    cJSON_AddStringToObject(body, "device", json_text(state, "device"));
    cJSON_AddStringToObject(body, "name", json_text(state, "name"));
    cJSON_AddStringToObject(body, "hash", hash);
    cJSON_AddNumberToObject(body, "size", (double)size);
    char *text = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    cJSON_Delete(state);
    struct net_response response;
    int result = call("POST", "", text, &response);
    free(text);
    if (result < 0) return -1;
    cJSON *answer = cJSON_Parse(response.body);
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(answer, "id");
    long number = cJSON_IsNumber(id) ? (long)id->valuedouble : fail("Unreadable answer");
    cJSON_Delete(answer);
    net_free(&response);
    return number;
}

// Envoie l'archive, morceau par morceau. Elle ne compte qu'après « done » : un envoi coupé ne change rien.
static int upload(const unsigned char *archive, size_t size, const char *hash) {
    long id = begin(hash, size);
    if (id < 0) return -1;
    char *text = to_base64(archive, size), path[64];
    if (!text) return fail("Out of memory");
    size_t length = strlen(text);
    int result = 0;
    for (size_t n = 0; result == 0 && n * CHUNK < length; n++) {
        char *chunk = strndup(text + n * CHUNK, CHUNK);
        snprintf(path, sizeof path, "/%ld/%zu", id, n);
        result = chunk ? send_text("PUT", path, chunk) : fail("Out of memory");
        free(chunk);
    }
    free(text);
    snprintf(path, sizeof path, "/%ld/done", id);
    return result == 0 ? send_text("POST", path, "") : -1;
}

// La dernière sauvegarde de cette liseuse, si elle est la même que hash : sa date ; 0 sinon ; -1 si erreur.
static time_t already_saved(const char *hash) {
    struct backup *list = calloc(LIST_MAX, sizeof *list);
    if (!list) return fail("Out of memory");
    int count = backup_list(list, LIST_MAX), i = 0;
    while (i < count && !list[i].mine) i++;
    time_t date = count < 0 ? -1 : i < count && !strcmp(list[i].hash, hash) ? list[i].created : 0;
    free(list);
    return date;
}

static int save(void) {
    cJSON *state = state_read();
    if (!state) return fail("Cannot write data/system/backup.json");
    cJSON_Delete(state);
    const char *why = "";
    size_t size;
    unsigned char *archive = backup_pack(&size, &why);
    if (!archive) return fail("%s", why);
    char hash[65];
    sha256(archive, size, hash);
    time_t date = already_saved(hash);
    int result = date < 0 ? -1 : 0;
    if (date == 0) result = upload(archive, size, hash) < 0 ? -1 : 1;
    free(archive);
    if (result < 0) return -1;
    time_t now = time(NULL);
    state_set("saved", cJSON_CreateNumber((double)(result ? now : date)));
    state_set("checked", cJSON_CreateNumber((double)now));
    return result;
}

int backup_now(void) {
    int lock = take_lock();
    if (lock < 0) return -1;
    int result = save();
    close(lock);
    return result;
}

// ---------------------------------------------------------------------------
// Remettre
// ---------------------------------------------------------------------------

// Les morceaux de b à la suite dans text (length caractères en tout, et un 0). 0 si tout est là.
static int download_text(const struct backup *b, char *text, size_t length) {
    size_t received = 0;
    for (int n = 0; received < length; n++) {
        struct net_response response;
        char path[64];
        snprintf(path, sizeof path, "/%ld/%d", b->id, n);
        if (call("GET", path, NULL, &response) < 0) return -1;
        size_t size = response.size;
        int fits = size > 0 && size <= length - received;
        if (fits) memcpy(text + received, response.body, size);
        net_free(&response);
        if (!fits) return fail("Damaged backup");
        received += size;
    }
    text[length] = 0;
    return 0;
}

// L'archive de b, téléchargée et vérifiée (à libérer), ou NULL.
static unsigned char *download(const struct backup *b) {
    if (b->size > BACKUP_MAX) {
        fail("Damaged backup");
        return NULL;
    }
    size_t length = base64_size(b->size), size = 0;
    char *text = malloc(length + 1), hash[65] = "";
    unsigned char *archive = malloc(b->size + 1);
    int result = text && archive ? download_text(b, text, length) : fail("Out of memory");
    if (result == 0 && mbedtls_base64_decode(archive, b->size + 1, &size, (unsigned char *)text, length) == 0) {
        sha256(archive, size, hash);
    }
    if (result == 0 && strcmp(hash, b->hash)) result = fail("Damaged backup");
    free(text);
    if (result == 0) return archive;
    free(archive);
    return NULL;
}

int backup_restore(const struct backup *b) {
    int lock = take_lock();
    if (lock < 0) return -1;
    unsigned char *archive = download(b);
    const char *why = "";
    int result = archive ? backup_unpack(archive, b->size, &why) : -1;
    if (archive && result < 0) fail("%s", why);
    free(archive);
    close(lock);
    return result;
}
