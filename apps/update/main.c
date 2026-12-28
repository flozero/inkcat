// Les mises à jour de kobo-os (voir le README, « Mises à jour »). Pas d'écran : l'accueil le lance (apps/home/version.c)
// et montre ce qu'il laisse dans update/ (lib/update.h).
//
//   update check           cherche une version plus récente sur le serveur et la télécharge dans update/next
//   update check --force   pareil, même plus ancienne, déjà refusée, ou à la place d'une version dev
//   update install         vérifie update/next et demande à boot.sh de l'installer au prochain démarrage
//   update rollback        demande à boot.sh de revenir à la version d'avant (update/previous), pareil
//
// Rien de ce qui est en place n'est touché ici : seul boot.sh échange les fichiers, avant que rien ne tourne.

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "files.h"
#include "json_file.h"
#include "lang.h"
#include "miniz.h"
#include "net.h"
#include "paths.h"
#include "release.h"
#include "server.h"
#include "settings.h"
#include "storage.h"
#include "update.h"

#define SPARE (100LL << 20) // la place à laisser libre
#define RELEASE_MAX (1 << 20)

static char base[400], auth[600]; // le serveur (lib/server.h)

// Écrit un petit fichier de update/ ; 0 si ok.
static int put(const char *name, const char *text) {
    char path[600];
    return file_store(update_path(path, sizeof path, name), text, strlen(text));
}

static void drop(const char *name) {
    char path[600];
    file_remove(update_path(path, sizeof path, name));
}

// Ce que l'accueil montre, et le journal. say rend 0, fail -1 : pour « return fail(…) ».
static int say(const char *text) {
    printf("update: %s\n", text);
    fflush(stdout);
    put("status", text);
    return 0;
}

static int fail(const char *text) {
    say(text);
    return -1;
}

// ---------------------------------------------------------------------------
// check
// ---------------------------------------------------------------------------

// GET base/update/what. 0 si le serveur l'a donné (à libérer avec net_free, dans tous les cas).
static int get(const char *what, size_t max_size, struct net_response *response) {
    char url[600];
    snprintf(url, sizeof url, "%s/update/%s", base, what);
    net_set_header(auth);
    int result = net_get(url, max_size, response);
    net_set_header(NULL);
    if (result < 0) {
        printf("update: %s\n", net_error());
        return fail(tr("The server does not answer"));
    }
    if (response->status == 200) return 0;
    printf("update: %s: code %d\n", what, response->status);
    return fail(response->status == 401   ? tr("The server refused the password")
                : response->status == 404 ? tr("No update on the server")
                                          : tr("The server does not answer"));
}

static int refused(const char *version) {
    char path[600], line[UPDATE_VERSION_SIZE];
    FILE *f = fopen(update_path(path, sizeof path, "bad"), "r");
    int found = 0;
    while (f && !found && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        found = !strcmp(line, version);
    }
    if (f) fclose(f);
    return found;
}

// Faut-il cette version ? Plus récente seulement (un serveur piraté ne peut pas en resservir une vieille), et pas
// celle d'où l'on est revenu : elle est encore là (previous/), le menu du démarrage ou Settings la remettent.
static int wanted(const char *version, int force) {
    char current[UPDATE_VERSION_SIZE], previous[UPDATE_VERSION_SIZE];
    update_current(current);
    update_previous(previous);
    if (!strcmp(version, current)) return 0;
    if (force) return 1;
    return !update_is_dev(current) && !refused(version) && strcmp(version, previous) && strcmp(version, current) > 0;
}

// Oublie la version proposée et ce qui en est déjà téléchargé.
static void forget(void) {
    drop("ready");
    drop("next");
    drop("release");
}

// Le fichier path s'il a la bonne empreinte (à libérer), sinon NULL.
static char *load(const char *path, size_t size, const char *sha256) {
    struct stat st;
    if (stat(path, &st) < 0 || (size_t)st.st_size != size) return NULL;
    char *data = file_read_all(path);
    if (data && file_matches(data, size, sha256)) return data;
    free(data);
    return NULL;
}

static char *download(size_t size, size_t packed, const char *sha256) {
    char what[100];
    snprintf(what, sizeof what, "files/%s", sha256);
    struct net_response response;
    char *data = NULL;
    if (get(what, packed, &response) == 0) {
        mz_ulong length = size;
        data = malloc(size + 1);
        if (!data || mz_uncompress((unsigned char *)data, &length, (unsigned char *)response.body, response.size) != MZ_OK ||
            length != size || !file_matches(data, size, sha256)) {
            free(data);
            data = NULL;
            fail(tr("A damaged file on the server"));
        }
    }
    net_free(&response);
    return data;
}

// Met un fichier de la version dans next/ : il y est déjà, c'est le même que celui en place, ou il est téléchargé.
static int prepare(const cJSON *file) {
    const char *name = json_text(file, "path"), *sha256 = json_text(file, "sha256");
    size_t size = (size_t)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(file, "size"));
    size_t packed = (size_t)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(file, "packed"));
    char relative[600], next[700], current[700];
    snprintf(relative, sizeof relative, "next/%s", name);
    update_path(next, sizeof next, relative);
    snprintf(current, sizeof current, "%s/%s", path_root(), name);
    char *data = load(next, size, sha256);
    int stored = data != NULL;
    if (!data) data = load(current, size, sha256);
    if (!data) data = download(size, packed, sha256);
    if (!data) return -1;
    if (!stored && file_store(next, data, size) < 0) stored = -1;
    free(data);
    return stored < 0 ? fail(tr("Cannot write the update")) : 0;
}

static int enough_space(const cJSON *files) {
    long long total, available, needed = SPARE;
    const cJSON *file;
    cJSON_ArrayForEach(file, files) needed += (long long)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(file, "size"));
    return storage_space(path_root(), &total, &available) < 0 || available > needed;
}

static int prepare_all(const cJSON *release) {
    const cJSON *files = cJSON_GetObjectItemCaseSensitive(release, "files"), *file;
    if (!enough_space(files)) return fail(tr("Not enough space for the update"));
    int count = cJSON_GetArraySize(files), i = 0;
    cJSON_ArrayForEach(file, files) {
        char text[64];
        snprintf(text, sizeof text, tr("Downloading %d of %d…"), ++i, count);
        say(text);
        if (prepare(file) < 0) return -1;
    }
    sync();
    if (put("ready", "") < 0) return fail(tr("Cannot write the update"));
    sync();
    return say(tr("Ready to install"));
}

static void checked(void) {
    char text[32];
    snprintf(text, sizeof text, "%lld\n", (long long)time(NULL));
    put("checked", text);
}

// La version text (déjà ouverte : release) : la retenir et la télécharger, si on la veut.
static int take(const char *text, const cJSON *release, int force) {
    char path[600];
    if (!wanted(json_text(release, "version"), force)) {
        char current[UPDATE_VERSION_SIZE];
        update_current(current);
        forget();
        if (!strcmp(json_text(release, "version"), current)) put("release", text); // ses notes
        return say(tr("Up to date"));
    }
    char *known = file_read_all(update_path(path, sizeof path, "release"));
    int same = known && !strcmp(known, text);
    free(known);
    if (!same) {
        forget();
        put("release", text);
    }
    if (same && update_has("ready")) return say(tr("Ready to install"));
    return prepare_all(release);
}

// Le canal : les versions stables, ou aussi les beta (Settings → Version). Une beta devient stable sans changer.
static int beta(void) {
    cJSON *settings = settings_read();
    int on = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(settings, UPDATE_BETA));
    cJSON_Delete(settings);
    return on;
}

static int check(int force) {
    say(tr("Checking…"));
    if (server_address(base, sizeof base, auth, sizeof auth) < 0) return fail(tr("No server: set its address in Settings"));
    struct net_response response;
    int result = get(beta() ? "beta" : "release", RELEASE_MAX, &response);
    if (result == 0) {
        cJSON *release = release_open(response.body);
        result = release ? take(response.body, release, force) : fail(tr("This update is not signed by us"));
        cJSON_Delete(release);
    }
    net_free(&response);
    if (result == 0) checked();
    return result;
}

// ---------------------------------------------------------------------------
// install, rollback
// ---------------------------------------------------------------------------

// Tous les fichiers de next/ sont-ils toujours bons ?
static int complete(const cJSON *release) {
    const cJSON *file;
    cJSON_ArrayForEach(file, cJSON_GetObjectItemCaseSensitive(release, "files")) {
        char relative[600], path[700];
        snprintf(relative, sizeof relative, "next/%s", json_text(file, "path"));
        size_t size = (size_t)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(file, "size"));
        char *data = load(update_path(path, sizeof path, relative), size, json_text(file, "sha256"));
        if (!data) return 0;
        free(data);
    }
    return 1;
}

// Laisse un drapeau à boot.sh, une fois tout le reste sur le disque.
static int request(const char *flag) {
    sync();
    if (put(flag, "") < 0) return fail(tr("Cannot write the update"));
    sync();
    return 0;
}

static int install(void) {
    char path[600];
    char *text = file_read_all(update_path(path, sizeof path, "release"));
    cJSON *release = text ? release_open(text) : NULL;
    int ok = release && update_has("ready") && complete(release);
    cJSON_Delete(release);
    free(text);
    if (!ok) {
        forget();
        return fail(tr("The update was damaged, check again"));
    }
    return request("install-next");
}

static int rollback(void) {
    if (!update_has("previous/start.sh")) return fail(tr("No previous version"));
    forget();
    return request("install-previous");
}

int main(int argc, char **argv) {
    const char *command = argc > 1 ? argv[1] : "";
    char path[600];
    mkdir(update_path(path, sizeof path, ""), 0755); // déjà là : pas grave
    int lock = open(update_path(path, sizeof path, "lock"), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0) {
        printf("update: already running\n");
        return 1;
    }
    if (!strcmp(command, "check")) return check(argc > 2 && !strcmp(argv[2], "--force")) < 0;
    // Une version encore à l'essai : la version quittée (outgoing/) doit d'abord devenir previous/.
    if (update_has("outgoing/start.sh")) return fail(tr("Try again in a minute")) < 0;
    if (!strcmp(command, "install")) return install() < 0;
    if (!strcmp(command, "rollback")) return rollback() < 0;
    printf("usage: update check [--force] | install | rollback\n");
    return 1;
}
