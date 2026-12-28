#include "media.h"

#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "cJSON.h"
#include "download_status.h"
#include "json_file.h"
#include "lang.h"
#include "net.h"
#include "paths.h"
#include "server.h"
#include "storage.h"
#include "timing.h"
#include "ui.h"
#include "wifi.h"

#define FILE_MAX (1000u << 20) // un fichier téléchargé, au plus
#define SPARE (500LL << 20)    // la place qu'on laisse toujours libre
#define TRIES 3                // un fichier qui rate, avant d'abandonner
#define RETRY_S 5

#define QUEUE_LOCK "/tmp/kobo-os-media.lock"         // les listes : lues, changées et écrites d'un bloc
#define WORKER_LOCK "/tmp/kobo-os-media-worker.lock" // tenu par le programme qui télécharge : un seul à la fois
#define LOG "/tmp/kobo-os-media.log"

char media_error[200];

static const char *const kinds[] = {"book", "audio"};

// Un travail de queue.json, ou un livre de device.json. path : le fichier à envoyer, ou celui qui est sur la liseuse
// (vide : à télécharger).
struct entry {
    int kind, failed;
    struct media m;
    char path[900];
};

struct entries {
    struct entry *items;
    int count;
};

static struct entries queue, device;
static struct download_status running; // ce que fait le programme en fond (chapter vide : rien)

static int fail(const char *format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(media_error, sizeof media_error, tr(format), args);
    va_end(args);
    return -1;
}

// ---------------------------------------------------------------------------
// Les listes
// ---------------------------------------------------------------------------

static char *list_path(const char *name, char *out, size_t size) {
    char dir[500];
    snprintf(out, size, "%s/%s", path_data(dir, sizeof dir, "media"), name);
    return out;
}

static void read_media(const cJSON *item, struct media *m) {
    memset(m, 0, sizeof *m);
    snprintf(m->source, sizeof m->source, "%s", json_text(item, "source"));
    snprintf(m->key, sizeof m->key, "%s", json_text(item, "key"));
    snprintf(m->title, sizeof m->title, "%s", json_text(item, "title"));
    snprintf(m->author, sizeof m->author, "%s", json_text(item, "author"));
    snprintf(m->detail, sizeof m->detail, "%s", json_text(item, "detail"));
    const char *cloud = json_text(item, "cloud");
    m->cloud = !strcmp(cloud, "saved") ? CLOUD_SAVED : !strcmp(cloud, "waiting") ? CLOUD_WAITING : CLOUD_NO;
}

static void write_media(cJSON *item, int kind, const struct media *m) {
    cJSON_AddStringToObject(item, "kind", kinds[kind]);
    cJSON_AddStringToObject(item, "source", m->source);
    cJSON_AddStringToObject(item, "key", m->key);
    cJSON_AddStringToObject(item, "title", m->title);
    cJSON_AddStringToObject(item, "author", m->author);
    cJSON_AddStringToObject(item, "detail", m->detail);
}

static struct entry *append(struct entries *list) {
    struct entry *grown = realloc(list->items, (list->count + 1) * sizeof *grown);
    if (!grown) return NULL;
    list->items = grown;
    return memset(&grown[list->count++], 0, sizeof *grown);
}

static void load(struct entries *list, const char *name) {
    char path[600];
    cJSON *root = json_read(list_path(name, path, sizeof path));
    const cJSON *item;
    list->count = 0;
    cJSON_ArrayForEach(item, root) {
        struct entry *e = append(list);
        if (!e) break;
        e->kind = !strcmp(json_text(item, "kind"), "audio") ? MEDIA_AUDIO : MEDIA_BOOK;
        read_media(item, &e->m);
        snprintf(e->path, sizeof e->path, "%s", json_text(item, "path"));
        e->failed = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "failed"));
    }
    cJSON_Delete(root);
}

static void save(const struct entries *list, const char *name) {
    cJSON *root = cJSON_CreateArray();
    for (int i = 0; i < list->count; i++) {
        const struct entry *e = &list->items[i];
        cJSON *item = cJSON_CreateObject();
        write_media(item, e->kind, &e->m);
        cJSON_AddStringToObject(item, "path", e->path);
        if (e->failed) cJSON_AddTrueToObject(item, "failed");
        cJSON_AddItemToArray(root, item);
    }
    char path[600];
    json_write(list_path(name, path, sizeof path), root);
}

// Les écrans et le programme en fond partagent les listes : les prendre, puis les rendre (close).
static int take(void) {
    int fd = open(QUEUE_LOCK, O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (fd >= 0) flock(fd, LOCK_EX);
    load(&queue, "queue.json");
    load(&device, "device.json");
    return fd;
}

static int find(const struct entries *list, int kind, const struct media *m) {
    for (int i = 0; i < list->count; i++) {
        const struct entry *e = &list->items[i];
        if (e->kind == kind && !strcmp(e->m.key, m->key) && !strcmp(e->m.source, m->source)) return i;
    }
    return -1;
}

static void drop(struct entries *list, int i) {
    memmove(&list->items[i], &list->items[i + 1], (--list->count - i) * sizeof *list->items);
}

// Le livre est là : retenir d'où il vient. À appeler avec les listes.
static void remember(int kind, const struct media *m, const char *path) {
    for (int i = device.count - 1; i >= 0; i--) { // celui qu'il remplace, et ceux qui ont été effacés
        if (!strcmp(device.items[i].path, path) || access(device.items[i].path, F_OK) != 0) drop(&device, i);
    }
    struct entry *e = append(&device);
    if (!e) return;
    e->kind = kind, e->m = *m;
    snprintf(e->path, sizeof e->path, "%s", path);
    save(&device, "device.json");
}

char *media_folder(int kind, char *out, int size) {
    const char *root = path_root(); // sur le PC : build/Books et build/onboard/Audiobooks
    const char *name = kind == MEDIA_BOOK ? "Books" : "Audiobooks";
    if (!strncmp(root, "/mnt/onboard/", 13)) snprintf(out, size, "/mnt/onboard/%s", name);
    else snprintf(out, size, "%s/%s%s", root, kind == MEDIA_BOOK ? "" : "onboard/", name);
    return out;
}

// ---------------------------------------------------------------------------
// Le serveur
// ---------------------------------------------------------------------------

static void url_encode(char *out, size_t size, const char *text) {
    size_t n = 0;
    for (; *text && n + 4 < size; text++) {
        unsigned char c = (unsigned char)*text;
        if (isalnum(c) || strchr("-_.~", c)) out[n++] = (char)c;
        else n += snprintf(out + n, size - n, "%%%02X", c);
    }
    out[n] = 0;
}

// Ajoute « &name=value » à url.
static void parameter(char *url, size_t size, const char *name, const char *value) {
    char encoded[2700];
    url_encode(encoded, sizeof encoded, value);
    size_t n = strlen(url);
    snprintf(url + n, size - n, "&%s=%s", name, encoded);
}

static int server(char *base, size_t base_size, char *auth, size_t auth_size) {
    if (server_address(base, base_size, auth, auth_size) == 0) return 0;
    return fail("No server: set its address in Settings");
}

static int check(int result, const struct net_response *response) {
    if (result < 0) return fail("%s", wifi_offline() ? tr("No wifi") : net_error());
    if (response->status == 200) return 0;
    if (response->status == 401) return fail("Wrong server password");
    if (response->status == 413) return fail("Too big for the cloud (over 100 MB)");
    if (response->status == 507) return fail("The cloud is full");
    return fail("Server error %d", response->status);
}

// Une requête à /api/media/ + path (POST si body, libéré ici). Le JSON de la réponse, ou NULL (media_error).
static cJSON *call(const char *path, cJSON *body) {
    static char url[8192];
    char base[400], auth[500], headers[520];
    char *text = body ? cJSON_PrintUnformatted(body) : NULL;
    cJSON_Delete(body);
    cJSON *root = NULL;
    if (server(base, sizeof base, auth, sizeof auth) == 0) {
        struct net_response response;
        snprintf(url, sizeof url, "%s/api/media/%s", base, path);
        snprintf(headers, sizeof headers, "%s%s", auth, auth[0] ? "\r\n" : "");
        int result = net_request(text ? "POST" : "GET", url, headers, text, 4 << 20, &response);
        if (check(result, &response) == 0) {
            root = cJSON_Parse(response.body);
            if (!root) fail("Unreadable response");
        }
        net_free(&response);
    }
    free(text);
    return root;
}

void media_clear(struct media_list *list) {
    free(list->items);
    memset(list, 0, sizeof *list);
}

static int read_list(cJSON *root, struct media_list *list) {
    media_clear(list);
    if (!root) return -1;
    const cJSON *items = cJSON_GetObjectItemCaseSensitive(root, "items"), *item;
    list->items = calloc(cJSON_GetArraySize(items) + 1, sizeof *list->items);
    cJSON_ArrayForEach(item, items) {
        if (list->items) read_media(item, &list->items[list->count++]);
    }
    list->more = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "more"));
    list->bytes = (long long)json_number(root, "bytes");
    list->max_bytes = (long long)json_number(root, "maxBytes");
    cJSON_Delete(root);
    return 0;
}

int media_search(int kind, const char *query, const char *lang, int page, struct media_list *list) {
    char path[3000];
    snprintf(path, sizeof path, "search?kind=%s&lang=%s&page=%d", kinds[kind], lang, page);
    parameter(path, sizeof path, "q", query);
    return read_list(call(path, NULL), list);
}

int media_cloud(int kind, struct media_list *list) {
    char path[60];
    snprintf(path, sizeof path, "cloud?kind=%s", kinds[kind]);
    return read_list(call(path, NULL), list);
}

// Rend 0 si demandé, 1 s'il y était déjà, -1 si erreur.
static int save_from_source(int kind, const struct media *m) {
    cJSON *body = cJSON_CreateObject();
    write_media(body, kind, m);
    cJSON *root = call("save", body);
    if (!root) return -1;
    int full = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "full"));
    int already = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "already"));
    cJSON_Delete(root);
    return full ? fail("The cloud is full") : already;
}

int media_save(int kind, struct media *m) {
    int result = save_from_source(kind, m);
    if (result == 0) m->cloud = CLOUD_WAITING;
    return result < 0 ? -1 : 0;
}

int media_remove(int kind, struct media *m) {
    cJSON *body = cJSON_CreateObject();
    write_media(body, kind, m);
    cJSON *root = call("remove", body);
    cJSON_Delete(root);
    if (!root) return -1;
    m->cloud = CLOUD_NO;
    return 0;
}

// ---------------------------------------------------------------------------
// Le programme en fond (--downloads)
// ---------------------------------------------------------------------------

static int next_job(void) {
    for (int i = 0; i < queue.count; i++) {
        if (!queue.items[i].failed) return i;
    }
    return -1;
}

// 1 si le travail en cours n'est plus dans la liste : annulé depuis l'écran.
static int stopped(const struct entry *job) {
    int fd = take(), gone = find(&queue, job->kind, &job->m) < 0;
    close(fd);
    return gone;
}

// Attend le wifi (coupé à la main, ou pendant la veille). 0 si annulé.
static int wait_wifi(const struct entry *job) {
    while (wifi_offline()) {
        if (stopped(job)) return 0;
        sleep_ms(3000);
    }
    return !stopped(job);
}

// Où en est le livre : les fichiers finis, et la part de celui en cours ; annulé, la requête s'arrête.
static struct {
    const struct entry *job;
    int file, files;
    long written; // quand (ms) la barre d'état a été mise à jour
} step;

static void show_progress(long long done, long long total, void *arg) {
    (void)arg;
    if (now_ms() - step.written < 1000) return;
    step.written = now_ms();
    if (stopped(step.job)) net_stop();
    int part = total > 0 ? (int)(done * 100 / total) : 0;
    running.percent = (step.file * 100 + part) / (step.files ? step.files : 1);
    download_status_write(DOWNLOAD_MEDIA_FLAG, &running);
}

void media_erase(const char *path) {
    DIR *d = opendir(path);
    if (!d) {
        unlink(path);
        return;
    }
    struct dirent *e;
    while ((e = readdir(d))) {
        char file[1200];
        snprintf(file, sizeof file, "%s/%s", path, e->d_name);
        unlink(file); // . et .. et un sous-dossier : refusé
    }
    closedir(d);
    rmdir(path);
}

// Un nom donné par le serveur : jamais hors du dossier.
static int safe_name(const char *name) {
    return name[0] && name[0] != '.' && !strchr(name, '/');
}

// Un fichier. from : une adresse complète (la source), ou un chemin du serveur (le cloud).
static int fetch(const struct entry *job, const char *from, const char *path) {
    char base[400], auth[500], url[3000];
    if (server(base, sizeof base, auth, sizeof auth) < 0) return -1;
    int cloud = from[0] == '/';
    snprintf(url, sizeof url, "%s%s", cloud ? base : "", from);
    for (int tries = 0; tries < TRIES;) {
        if (!wait_wifi(job)) return -1;
        net_set_header(cloud && auth[0] ? auth : NULL); // le mot de passe : seulement pour notre serveur
        int status = net_get_file(url, path, FILE_MAX);
        net_set_header(NULL);
        if (status == 200) return 0;
        printf("téléchargement : %d %s\n", status, status < 0 ? net_error() : "");
        if (!wifi_offline()) tries++;
        if (stopped(job)) return -1;
        sleep_ms(RETRY_S * 1000);
    }
    return -1;
}

static int enough_space(const char *folder, double needed) {
    long long total, available;
    return storage_space(folder, &total, &available) != 0 || available > SPARE + (long long)needed;
}

// Télécharge tous les fichiers dans folder. 0 si ok.
static int fetch_all(const struct entry *job, const cJSON *files, const char *folder) {
    const cJSON *file;
    double needed = 0;
    cJSON_ArrayForEach(file, files) needed += json_number(file, "size");
    if (!enough_space(folder, needed)) {
        printf("téléchargement : plus assez de place\n");
        return -1;
    }
    step.file = 0, step.files = cJSON_GetArraySize(files);
    cJSON_ArrayForEach(file, files) {
        const char *name = json_text(file, "name");
        char path[1200];
        if (!safe_name(name)) return -1;
        snprintf(path, sizeof path, "%s/%s", folder, name);
        if (access(path, F_OK) != 0 && fetch(job, json_text(file, "url"), path) < 0) return -1; // déjà là : avant une coupure
        step.file++;
    }
    return step.files > 0 ? 0 : -1;
}

// Le livre, rangé à sa place (dans out). Un livre audio : un dossier caché, qui prend son nom une fois complet.
static int download(const struct entry *job, char *out, size_t size) {
    char path[4000], home[700];
    snprintf(path, sizeof path, "files?kind=%s", kinds[job->kind]);
    parameter(path, sizeof path, "source", job->m.source);
    parameter(path, sizeof path, "key", job->m.key);
    parameter(path, sizeof path, "title", job->m.title);
    parameter(path, sizeof path, "author", job->m.author);
    cJSON *root = NULL;
    for (int tries = 0; !root && tries < TRIES;) {
        if (!wait_wifi(job)) return -1;
        root = call(path, NULL);
        if (root) break;
        printf("téléchargement : %s\n", media_error);
        if (!wifi_offline()) tries++;
        if (stopped(job)) return -1;
        sleep_ms(RETRY_S * 1000);
    }
    const cJSON *files = cJSON_GetObjectItemCaseSensitive(root, "files");
    const char *folder = json_text(root, "folder");
    mkdir(media_folder(job->kind, home, sizeof home), 0755);
    int result = -1;
    if (safe_name(folder)) {
        char partial[1000];
        snprintf(out, size, "%s/%s", home, folder);
        snprintf(partial, sizeof partial, "%s/.%s.part", home, folder);
        if (access(out, F_OK) == 0) {
            result = 0;
        } else {
            mkdir(partial, 0755);
            result = fetch_all(job, files, partial);
            if (result == 0) result = rename(partial, out);
            else if (stopped(job)) media_erase(partial);
        }
    } else if (!folder[0] && cJSON_GetArraySize(files) == 1) {
        snprintf(out, size, "%s/%s", home, json_text(cJSON_GetArrayItem(files, 0), "name"));
        result = fetch_all(job, files, home);
        if (result == 0 && stopped(job)) media_erase(out);
    }
    cJSON_Delete(root);
    return result;
}

static int is_mp3(const struct dirent *e) {
    size_t n = strlen(e->d_name);
    return e->d_name[0] != '.' && n > 4 && !strcasecmp(e->d_name + n - 4, ".mp3");
}

static int by_name(const struct dirent **a, const struct dirent **b) {
    return strcasecmp((*a)->d_name, (*b)->d_name);
}

// Envoie un fichier du livre, le n-ième des step.files.
static int send_one(const struct entry *job, const char *path, const char *folder, int n) {
    static char url[12000];
    char base[400], auth[500], number[16];
    if (server(base, sizeof base, auth, sizeof auth) < 0) return -1;
    snprintf(url, sizeof url, "%s/api/media/upload?kind=%s", base, kinds[job->kind]);
    parameter(url, sizeof url, "key", job->m.key);
    parameter(url, sizeof url, "title", job->m.title);
    parameter(url, sizeof url, "author", job->m.author);
    parameter(url, sizeof url, "folder", folder);
    parameter(url, sizeof url, "name", strrchr(path, '/') + 1);
    snprintf(number, sizeof number, "%d", n);
    parameter(url, sizeof url, "n", number);
    snprintf(number, sizeof number, "%d", step.files);
    parameter(url, sizeof url, "count", number);
    for (int tries = 0; tries < TRIES;) {
        if (!wait_wifi(job)) return -1;
        struct net_response response;
        net_set_header(auth[0] ? auth : NULL);
        int result = net_put_file(url, path, &response);
        net_set_header(NULL);
        result = check(result, &response);
        int status = response.status;
        net_free(&response);
        if (result == 0) return 0;
        printf("envoi : %s\n", media_error);
        if (status > 0) return -1; // le serveur a refusé : recommencer n'y changerait rien
        if (!wifi_offline()) tries++;
        if (stopped(job)) return -1;
        sleep_ms(RETRY_S * 1000);
    }
    return -1;
}

static int upload(const struct entry *job) {
    struct dirent **names;
    int count = scandir(job->path, &names, is_mp3, by_name), result = 0;
    step.file = 0;
    if (count < 0) { // un fichier seul
        step.files = 1;
        return send_one(job, job->path, "", 0);
    }
    step.files = count;
    for (int i = 0; i < count; i++) {
        char path[1200];
        snprintf(path, sizeof path, "%s/%s", job->path, names[i]->d_name);
        if (result == 0) result = send_one(job, path, strrchr(job->path, '/') + 1, i);
        step.file++;
        free(names[i]);
    }
    free(names);
    return count > 0 ? result : -1;
}

static int work(void) {
    setpriority(PRIO_PROCESS, 0, 10); // l'affichage passe avant
    int alone = open(WORKER_LOCK, O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (alone < 0 || flock(alone, LOCK_EX | LOCK_NB) < 0) return 0; // un autre s'en occupe
    net_set_timeout(30000);
    net_set_progress(show_progress, NULL);
    for (int finished = 0;; finished++) {
        int fd = take(), next = next_job();
        if (next < 0) { // fini ; les listes encore tenues : un livre demandé juste après relance un programme
            unlink(DOWNLOAD_MEDIA_FLAG);
            close(alone);
            close(fd);
            return 0;
        }
        struct entry job = queue.items[next];
        step.job = &job;
        memset(&running, 0, sizeof running);
        for (int i = 0; i < queue.count; i++) running.left += !queue.items[i].failed;
        running.total = finished + running.left;
        snprintf(running.source, sizeof running.source, "%s", job.m.source);
        snprintf(running.series, sizeof running.series, "%s", kinds[job.kind]);
        snprintf(running.chapter, sizeof running.chapter, "%.255s", job.m.key);
        snprintf(running.title, sizeof running.title, "%.127s", job.m.title);
        snprintf(running.name, sizeof running.name, "%s", job.path[0] ? "to the cloud" : "");
        download_status_write(DOWNLOAD_MEDIA_FLAG, &running);
        close(fd);

        char path[900];
        snprintf(path, sizeof path, "%s", job.path);
        long start = now_ms();
        int result = job.path[0] ? upload(&job) : download(&job, path, sizeof path);
        printf("%s : %s (%ld ms)\n", job.m.title, result == 0 ? "fini" : "arrêté", now_ms() - start);
        fflush(stdout);

        fd = take();
        int i = find(&queue, job.kind, &job.m);
        if (i >= 0 && result == 0) {
            remember(job.kind, &job.m, path);
            drop(&queue, i);
        } else if (i >= 0) {
            queue.items[i].failed = 1;
        }
        save(&queue, "queue.json");
        close(fd);
    }
}

int media_worker(int argc, char **argv) {
    if (argc != 2 || strcmp(argv[1], "--downloads")) return 0;
    work();
    return 1;
}

// Lance ce programme avec --downloads, détaché : il continue quand l'app se ferme. À appeler avec les listes.
static void launch(void) {
    if (next_job() < 0) return;
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        if (fork() != 0) _exit(0); // son parent est init : pas de zombie
        int log = open(LOG, O_CREAT | O_WRONLY | O_TRUNC, 0644), none = open("/dev/null", O_RDONLY);
        dup2(none, 0), dup2(log, 1), dup2(log, 2);
        for (int fd = 3; fd < 256; fd++) close(fd); // l'écran, le tactile, le son
        execl("/proc/self/exe", "media", "--downloads", (char *)NULL);
        _exit(1);
    }
    if (pid > 0) waitpid(pid, NULL, 0);
}

// ---------------------------------------------------------------------------
// Pour les écrans
// ---------------------------------------------------------------------------

void media_start(void) {
    int fd = take();
    launch();
    close(fd);
}

int media_refresh(void) {
    close(take());
    if (!download_status_read(DOWNLOAD_MEDIA_FLAG, &running)) running.chapter[0] = 0;
    return next_job() >= 0;
}

static void add_job(int kind, const struct media *m, const char *path) {
    int fd = take(), i = find(&queue, kind, m);
    if (i >= 0) drop(&queue, i); // il avait raté : en dernier
    struct entry *e = append(&queue);
    if (e) {
        e->kind = kind, e->m = *m;
        snprintf(e->path, sizeof e->path, "%s", path);
    }
    save(&queue, "queue.json");
    launch();
    close(fd);
}

void media_download(int kind, const struct media *m) {
    add_job(kind, m, "");
}

void media_cancel(int kind, const struct media *m) {
    int fd = take(), i = find(&queue, kind, m);
    if (i >= 0) drop(&queue, i);
    save(&queue, "queue.json");
    close(fd);
}

int media_state(int kind, const struct media *m, int *percent) {
    int i = find(&queue, kind, m);
    if (i >= 0 && !queue.items[i].path[0]) { // pas un envoi
        int now = !strcmp(running.chapter, m->key) && !strcmp(running.source, m->source) && !strcmp(running.series, kinds[kind]);
        *percent = running.percent;
        return queue.items[i].failed ? MEDIA_FAILED : now ? MEDIA_RUNNING : MEDIA_QUEUED;
    }
    i = find(&device, kind, m);
    return i >= 0 && access(device.items[i].path, F_OK) == 0 ? MEDIA_READY : MEDIA_NONE;
}

void media_save_file(int kind, const char *path, const char *title, const char *author) {
    struct entry e = {.kind = kind};
    close(take());
    for (int i = 0; i < device.count; i++) {
        if (!strcmp(device.items[i].path, path)) e = device.items[i];
    }
    if (e.m.key[0] && strcmp(e.m.source, "upload")) {
        ui_message(tr("Asking the cloud…"));
        int result = save_from_source(kind, &e.m);
        ui_message_hide();
        ui_say(result < 0 ? media_error : result ? tr("Already in the cloud") : tr("The cloud will save it"), 2000);
        return;
    }
    snprintf(e.m.source, sizeof e.m.source, "upload");
    snprintf(e.m.key, sizeof e.m.key, "%.255s", strrchr(path, '/') + 1);
    snprintf(e.m.title, sizeof e.m.title, "%s", title);
    snprintf(e.m.author, sizeof e.m.author, "%s", author);
    add_job(kind, &e.m, path);
    ui_say(wifi_offline() ? tr("It will be sent when wifi is back") : tr("Sending it to the cloud"), 2000);
}
