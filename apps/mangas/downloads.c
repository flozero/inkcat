#include "downloads.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>

#include "cJSON.h"
#include "download_status.h"
#include "fetch.h"
#include "json_file.h"
#include "lang.h"
#include "library.h"
#include "paths.h"
#include "timing.h"
#include "wifi.h"

#define SPARE (500LL << 20) // la place qu'on laisse toujours libre
#define TRIES 3             // une page ou un chapitre qui rate, avant d'abandonner
#define RETRY_S 5

#define QUEUE_LOCK "/tmp/kobo-os-downloads.lock"     // la liste : lue, changée et écrite d'un bloc
#define WORKER_LOCK "/tmp/kobo-os-downloader.lock"   // tenu par le programme qui télécharge : un seul à la fois
#define LOG "/tmp/kobo-os-downloads.log"

struct job {
    char source[16], series[256], chapter[256];
    int failed;
};

static struct job *queue; // la liste, relue de downloads.json par load_queue
static int queue_count;
static struct download_status running; // le chapitre en cours (chapter vide : aucun)

// ---------------------------------------------------------------------------
// Les fichiers
// ---------------------------------------------------------------------------

#define FOLDER_KEY "%s:%s:%s" // la source, la série, le chapitre
#define LIST_KEY "%s:%s"

static void folder_path(char *out, size_t size, const char *source, const char *series, const char *chapter) {
    char key[600];
    snprintf(key, sizeof key, FOLDER_KEY, source, series, chapter);
    cache_path(out, size, "downloads", key, "");
}

static void list_path(char *out, size_t size, const struct series *s) {
    char key[300];
    snprintf(key, sizeof key, LIST_KEY, s->source, s->id);
    cache_path(out, size, "downloads", key, ".json");
}

// Le nombre de pages d'un chapitre complet, 0 sinon.
static int complete(const char *folder) {
    char path[600];
    snprintf(path, sizeof path, "%s/pages", folder);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int count = 0;
    if (fscanf(f, "%d", &count) != 1) count = 0;
    fclose(f);
    return count;
}

static void remove_folder(const char *folder) {
    char path[900];
    snprintf(path, sizeof path, "%s/pages", folder); // d'abord : à moitié effacé, il n'est plus complet
    unlink(path);
    DIR *d = opendir(folder);
    if (!d) return;
    struct dirent *entry;
    while ((entry = readdir(d))) {
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        snprintf(path, sizeof path, "%s/%s", folder, entry->d_name);
        unlink(path);
    }
    closedir(d);
    rmdir(folder);
}

// Écrit à côté, puis renommé : jamais à moitié. 0 si ok.
static int write_file(const char *path, const char *text) {
    char partial[620];
    snprintf(partial, sizeof partial, "%s.part", path);
    FILE *f = fopen(partial, "w");
    if (!f) return -1;
    int ok = fputs(text, f) >= 0;
    ok &= fclose(f) == 0;
    return ok ? rename(partial, path) : -1;
}

static char *queue_path(char *out, size_t size) {
    char data[512];
    snprintf(out, size, "%s/downloads.json", path_data(data, sizeof data, "mangas"));
    return out;
}

static int append(const char *source, const char *series, const char *chapter, int failed) {
    struct job *grown = realloc(queue, (queue_count + 1) * sizeof *grown);
    if (!grown) return -1;
    queue = grown;
    struct job *job = &queue[queue_count++];
    snprintf(job->source, sizeof job->source, "%s", source);
    snprintf(job->series, sizeof job->series, "%s", series);
    snprintf(job->chapter, sizeof job->chapter, "%s", chapter);
    job->failed = failed;
    return 0;
}

static void load_queue(void) {
    char path[600];
    cJSON *root = json_read(queue_path(path, sizeof path));
    const cJSON *item;
    queue_count = 0;
    cJSON_ArrayForEach(item, root) {
        append(json_text(item, "source"), json_text(item, "series"), json_text(item, "chapter"),
               cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "failed")));
    }
    cJSON_Delete(root);
}

static void save_queue(void) {
    cJSON *root = cJSON_CreateArray();
    for (int i = 0; i < queue_count; i++) {
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "source", queue[i].source);
        cJSON_AddStringToObject(item, "series", queue[i].series);
        cJSON_AddStringToObject(item, "chapter", queue[i].chapter);
        if (queue[i].failed) cJSON_AddTrueToObject(item, "failed");
        cJSON_AddItemToArray(root, item);
    }
    char path[600];
    json_write(queue_path(path, sizeof path), root);
}

// Les écrans et le programme qui télécharge partagent la liste : la prendre, puis la rendre (close).
static int take_queue(void) {
    int fd = open(QUEUE_LOCK, O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (fd >= 0) flock(fd, LOCK_EX);
    load_queue();
    return fd;
}

// ---------------------------------------------------------------------------
// Le programme qui télécharge (mangas --downloads)
// ---------------------------------------------------------------------------

static int find(const char *source, const char *series, const char *chapter) {
    for (int i = 0; i < queue_count; i++) {
        if (!strcmp(queue[i].chapter, chapter) && !strcmp(queue[i].series, series) && !strcmp(queue[i].source, source)) return i;
    }
    return -1;
}

static void drop(int i) {
    memmove(&queue[i], &queue[i + 1], (--queue_count - i) * sizeof *queue);
}

static int next_job(void) {
    for (int i = 0; i < queue_count; i++) {
        if (!queue[i].failed) return i;
    }
    return -1;
}

static int is_running(const char *source, const char *series, const char *chapter) {
    return running.chapter[0] && !strcmp(running.chapter, chapter) && !strcmp(running.series, series) &&
           !strcmp(running.source, source);
}

// 1 si le chapitre en cours n'est plus dans la liste : annulé depuis l'écran.
static int stopped(void) {
    int fd = take_queue(), gone = find(running.source, running.series, running.chapter) < 0;
    close(fd);
    return gone;
}

static int enough_space(const char *folder) {
    struct statvfs v;
    return statvfs(folder, &v) != 0 || (long long)v.f_bavail * (long long)v.f_frsize > SPARE;
}

// Attend le wifi (coupé à la main, ou pendant la veille). 0 si annulé.
static int wait_wifi(void) {
    while (wifi_offline()) {
        if (stopped()) return 0;
        sleep_ms(3000);
    }
    return !stopped();
}

// Une page, en réessayant ; le wifi coupé ne compte pas comme un essai.
static int fetch_page(struct page *p) {
    for (int tries = 0; tries < TRIES; ) {
        if (!wait_wifi()) return -1;
        if (p->fetch(p) == 0) return 0;
        printf("téléchargement : %s\n", source_error);
        if (!wifi_offline()) tries++;
        sleep_ms(RETRY_S * 1000);
    }
    return -1;
}

static int list_pages(const struct download_status *job, struct pages *pages) {
    const struct source *src = source_find(job->source);
    if (!src) return -1;
    struct series s = {0};
    struct chapter c = {0};
    snprintf(s.source, sizeof s.source, "%s", job->source);
    snprintf(s.id, sizeof s.id, "%s", job->series);
    snprintf(c.id, sizeof c.id, "%s", job->chapter);
    for (int tries = 0; tries < TRIES; ) {
        if (!wait_wifi()) return -1;
        if (src->pages(&s, &c, pages) == 0) return 0;
        pages_free(pages);
        printf("téléchargement : %s\n", source_error);
        if (!wifi_offline()) tries++;
        sleep_ms(RETRY_S * 1000);
    }
    return -1;
}

// La page est déjà dans le cache (lue avant) : copiée, pas reprise sur Internet. 0 si ok.
static int copy_page(const char *from, const char *to) {
    char partial[620], data[65536];
    snprintf(partial, sizeof partial, "%s.part", to);
    FILE *in = fopen(from, "rb"), *out = in ? fopen(partial, "wb") : NULL;
    int ok = out != NULL;
    size_t n;
    while (ok && (n = fread(data, 1, sizeof data, in)) > 0) ok = fwrite(data, 1, n, out) == n;
    if (in) ok &= !ferror(in), fclose(in);
    if (out) ok &= fclose(out) == 0;
    return ok ? rename(partial, to) : -1;
}

static int download(const struct download_status *job, const char *folder) {
    struct pages pages = {0};
    if (list_pages(job, &pages) < 0) return -1;
    mkdir(folder, 0755);
    int result = 0;
    for (int i = 0; i < pages.count && result == 0; i++) {
        struct page *p = &pages.items[i];
        char cached[sizeof p->path];
        snprintf(cached, sizeof cached, "%s", p->path);
        snprintf(p->path, sizeof p->path, "%s/%04d.img", folder, i);
        if (access(p->path, R_OK) != 0) { // déjà là : prise avant une coupure
            if (!enough_space(folder)) result = -1, printf("téléchargement : plus assez de place\n");
            else if (access(cached, R_OK) != 0 || copy_page(cached, p->path) < 0) result = fetch_page(p);
        }
        running.percent = (i + 1) * 100 / pages.count;
        download_status_write(DOWNLOAD_FLAG, &running);
    }
    if (result == 0) {
        char path[600], text[16];
        snprintf(path, sizeof path, "%s/pages", folder);
        snprintf(text, sizeof text, "%d\n", pages.count);
        result = write_file(path, text);
    }
    pages_free(&pages);
    return result;
}

// Le prochain chapitre à prendre devient celui en cours ; ses noms, pour la barre d'état : ceux de la liste gardée.
static void start_job(const struct job *job, int finished) {
    memset(&running, 0, sizeof running);
    snprintf(running.source, sizeof running.source, "%s", job->source);
    snprintf(running.series, sizeof running.series, "%s", job->series);
    snprintf(running.chapter, sizeof running.chapter, "%s", job->chapter);
    for (int i = 0; i < queue_count; i++) running.left += !queue[i].failed;
    running.total = finished + running.left;
    struct series s = {0};
    snprintf(s.source, sizeof s.source, "%s", job->source);
    snprintf(s.id, sizeof s.id, "%s", job->series);
    char path[512];
    list_path(path, sizeof path, &s);
    cJSON *root = json_read(path);
    const cJSON *item;
    snprintf(running.title, sizeof running.title, "%s", json_text(root, "title"));
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, "chapters")) {
        if (!strcmp(json_text(item, "id"), job->chapter)) snprintf(running.name, sizeof running.name, "%s", json_text(item, "name"));
    }
    cJSON_Delete(root);
    download_status_write(DOWNLOAD_FLAG, &running);
}

int downloads_work(void) {
    setpriority(PRIO_PROCESS, 0, 10); // l'affichage passe avant
    int alone = open(WORKER_LOCK, O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (alone < 0 || flock(alone, LOCK_EX | LOCK_NB) < 0) return 0; // un autre s'en occupe
    for (int finished = 0;; finished++) {
        int fd = take_queue(), next = next_job();
        if (next < 0) { // fini ; la liste encore tenue : un chapitre demandé juste après relance un programme
            unlink(DOWNLOAD_FLAG);
            close(alone);
            close(fd);
            return 0;
        }
        start_job(&queue[next], finished);
        close(fd);

        char folder[512];
        folder_path(folder, sizeof folder, running.source, running.series, running.chapter);
        long start = now_ms();
        int result = download(&running, folder);
        printf("chapitre %s : %s (%ld ms)\n", running.chapter, result == 0 ? "téléchargé" : "arrêté", now_ms() - start);
        fflush(stdout);

        fd = take_queue();
        int i = find(running.source, running.series, running.chapter);
        if (i < 0) remove_folder(folder); // annulé
        else if (result == 0) drop(i);
        else queue[i].failed = 1;
        save_queue();
        close(fd);
    }
}

// Lance le programme qui télécharge, détaché : il continue quand l'app se ferme. À appeler avec la liste.
static void launch(void) {
    if (next_job() < 0) return;
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        if (fork() != 0) _exit(0); // son parent est init : pas de zombie
        int log = open(LOG, O_CREAT | O_WRONLY | O_TRUNC, 0644), none = open("/dev/null", O_RDONLY);
        dup2(none, 0), dup2(log, 1), dup2(log, 2);
        for (int fd = 3; fd < 256; fd++) close(fd); // l'écran, le tactile
        execl("/proc/self/exe", "mangas", "--downloads", (char *)NULL);
        _exit(1);
    }
    if (pid > 0) waitpid(pid, NULL, 0);
}

// ---------------------------------------------------------------------------
// Pour les écrans
// ---------------------------------------------------------------------------

void downloads_start(void) {
    int fd = take_queue();
    launch();
    close(fd);
}

int downloads_busy(void) {
    close(take_queue());
    if (!download_status_read(DOWNLOAD_FLAG, &running)) running.chapter[0] = 0;
    return next_job() >= 0;
}

int downloads_state(const struct series *s, const char *chapter, int *percent) {
    int i = find(s->source, s->id, chapter);
    if (i >= 0) {
        if (queue[i].failed) return DOWNLOAD_FAILED;
        if (!running.percent || !is_running(s->source, s->id, chapter)) return DOWNLOAD_WAITING;
        *percent = running.percent;
        return DOWNLOAD_RUNNING;
    }
    char folder[512];
    folder_path(folder, sizeof folder, s->source, s->id, chapter);
    return complete(folder) ? DOWNLOAD_READY : DOWNLOAD_NONE;
}

void downloads_add(const struct series *s, const struct chapter *chapters, int count) {
    int fd = take_queue();
    for (int k = 0; k < count; k++) {
        int i = find(s->source, s->id, chapters[k].id);
        if (i >= 0) {
            queue[i].failed = 0;
            continue;
        }
        char folder[512];
        folder_path(folder, sizeof folder, s->source, s->id, chapters[k].id);
        if (!complete(folder)) append(s->source, s->id, chapters[k].id, 0);
    }
    save_queue();
    launch();
    close(fd);
}

void downloads_remove(const struct series *s, const struct chapter *chapters, int count) {
    downloads_busy(); // le chapitre en cours
    int fd = take_queue();
    for (int k = 0; k < count; k++) {
        int i = find(s->source, s->id, chapters[k].id);
        if (i >= 0) drop(i);
        if (i >= 0 && is_running(s->source, s->id, chapters[k].id)) continue; // le programme efface ce qu'il écrivait
        char folder[512];
        folder_path(folder, sizeof folder, s->source, s->id, chapters[k].id);
        remove_folder(folder);
    }
    save_queue();
    close(fd);
}

int downloads_pages(const struct source *src, const struct series *s, const struct chapter *c, struct pages *out) {
    char folder[512];
    folder_path(folder, sizeof folder, s->source, s->id, c->id);
    int count = complete(folder);
    if (!count) return src->pages(s, c, out);
    memset(out, 0, sizeof *out);
    out->items = calloc(count, sizeof *out->items);
    if (!out->items) {
        source_fail(tr("out of memory"));
        return -1;
    }
    out->count = count;
    for (int i = 0; i < count; i++) {
        struct page *p = &out->items[i];
        snprintf(p->path, sizeof p->path, "%s/%04d.img", folder, i);
        p->zip_entry = -1;
        p->state = PAGE_READY;
        if (access(p->path, R_OK) != 0) { // un fichier a disparu : la source
            pages_free(out);
            return src->pages(s, c, out);
        }
    }
    return 0;
}

void downloads_adopt(const struct series *s, const struct chapter *c, struct pages *pages) {
    char folder[512], path[540];
    folder_path(folder, sizeof folder, s->source, s->id, c->id);
    if (access(folder, F_OK) != 0) return;
    for (int i = 0; i < pages->count; i++) {
        if (fetch_state(&pages->items[i]) == PAGE_READY) continue;
        snprintf(path, sizeof path, "%s/%04d.img", folder, i);
        if (access(path, R_OK) == 0) fetch_found(&pages->items[i], path);
    }
}

void downloads_save_list(const struct series *s, const struct chapters *c) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "source", s->source);
    cJSON_AddStringToObject(root, "id", s->id);
    cJSON_AddStringToObject(root, "title", s->title);
    cJSON_AddStringToObject(root, "cover", s->cover);
    cJSON_AddNumberToObject(root, "direction", s->direction);
    cJSON_AddStringToObject(root, "description", s->description);
    cJSON *list = cJSON_AddArrayToObject(root, "chapters");
    for (int i = 0; i < c->count; i++) {
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "id", c->items[i].id);
        cJSON_AddStringToObject(item, "name", c->items[i].name);
        cJSON_AddNumberToObject(item, "number", c->items[i].number);
        cJSON_AddItemToArray(list, item);
    }
    char path[512];
    list_path(path, sizeof path, s);
    json_write(path, root);
}

int downloads_has_list(const struct series *s) {
    char path[512];
    list_path(path, sizeof path, s);
    return access(path, R_OK) == 0;
}

int downloads_load_list(struct series *s, struct chapters *out) {
    char path[512];
    list_path(path, sizeof path, s);
    cJSON *root = json_read(path);
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(root, "chapters"), *item;
    int count = cJSON_GetArraySize(list);
    struct chapter *items = count ? calloc(count, sizeof *items) : NULL;
    if (!items) {
        cJSON_Delete(root);
        return -1;
    }
    if (!s->description[0]) snprintf(s->description, sizeof s->description, "%s", json_text(root, "description"));
    out->items = items;
    out->count = 0;
    cJSON_ArrayForEach(item, list) {
        struct chapter *c = &items[out->count++];
        snprintf(c->id, sizeof c->id, "%s", json_text(item, "id"));
        snprintf(c->name, sizeof c->name, "%s", json_text(item, "name"));
        c->number = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(item, "number"));
    }
    cJSON_Delete(root);
    return 0;
}

// ---------------------------------------------------------------------------
// Les séries qui ont des téléchargements : le dossier fait foi, pas un index à tenir à jour. Lu une seule fois ;
// seuls les chapitres qui y ont un dossier sont regardés.
// ---------------------------------------------------------------------------

#define NAME 24 // « 0123456789abcdef.json »

static int by_name(const void *a, const void *b) {
    return strcmp(a, b);
}

// Les noms du dossier, rangés (malloc). Rend leur nombre.
static int read_names(const char *folder, char (**out)[NAME]) {
    char (*names)[NAME] = NULL;
    int count = 0, capacity = 0;
    DIR *d = opendir(folder);
    struct dirent *entry;
    while (d && (entry = readdir(d))) {
        if (entry->d_name[0] == '.' || strlen(entry->d_name) >= NAME) continue;
        if (count == capacity) {
            capacity = capacity ? capacity * 2 : 256;
            char (*grown)[NAME] = realloc(names, capacity * sizeof *names);
            if (!grown) break;
            names = grown;
        }
        strcpy(names[count++], entry->d_name);
    }
    if (d) closedir(d);
    if (count) qsort(names, count, sizeof *names, by_name);
    *out = names;
    return count;
}

// La série d'une liste gardée. Les listes d'avant ne disent pas laquelle : alors celle de la bibliothèque qui a ce nom.
static int series_of(const cJSON *root, const char *name, struct series *s) {
    memset(s, 0, sizeof *s);
    if (json_text(root, "id")[0]) {
        snprintf(s->source, sizeof s->source, "%s", json_text(root, "source"));
        snprintf(s->id, sizeof s->id, "%s", json_text(root, "id"));
        snprintf(s->title, sizeof s->title, "%s", json_text(root, "title"));
        snprintf(s->cover, sizeof s->cover, "%s", json_text(root, "cover"));
        s->direction = cJSON_GetObjectItemCaseSensitive(root, "direction")->valueint;
        return 1;
    }
    const struct entry *e;
    for (int i = 0; (e = library_at(i)); i++) {
        char key[300], found[17];
        snprintf(key, sizeof key, LIST_KEY, e->series.source, e->series.id);
        cache_name(found, key);
        if (strncmp(found, name, 16)) continue;
        *s = e->series;
        return 1;
    }
    return 0;
}

static int by_title(const void *a, const void *b) {
    return strcasecmp(((const struct shelved *)a)->series.title, ((const struct shelved *)b)->series.title);
}

int downloads_series(struct shelved *out, int max) {
    char data[512], folder[600], path[700], (*names)[NAME];
    snprintf(folder, sizeof folder, "%s/downloads", path_data(data, sizeof data, "mangas"));
    int count = 0, files = read_names(folder, &names);
    for (int i = 0; i < files && count < max; i++) {
        struct shelved *item = &out[count];
        const struct series *s = &item->series;
        if (strcmp(names[i] + strlen(names[i]) - 5, ".json")) continue;
        snprintf(path, sizeof path, "%s/%s", folder, names[i]);
        cJSON *root = json_read(path);
        const cJSON *chapter, *chapters = cJSON_GetObjectItemCaseSensitive(root, "chapters");
        item->chapters = 0;
        if (!series_of(root, names[i], &item->series)) chapters = NULL;
        cJSON_ArrayForEach(chapter, chapters) {
            char key[600], name[NAME];
            snprintf(key, sizeof key, FOLDER_KEY, s->source, s->id, json_text(chapter, "id"));
            cache_name(name, key);
            if (!bsearch(name, names, files, sizeof *names, by_name)) continue;
            snprintf(path, sizeof path, "%s/%s", folder, name);
            item->chapters += complete(path);
        }
        cJSON_Delete(root);
        count += item->chapters > 0;
    }
    free(names);
    qsort(out, count, sizeof *out, by_title);
    return count;
}
