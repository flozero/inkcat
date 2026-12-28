#include "fetch.h"

#include <dirent.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "lang.h"
#include "net.h"
#include "paths.h"
#include "timing.h"
#include "wifi.h"

#define MAX_JSON (8 << 20)  // une réponse JSON, au plus
#define MAX_IMAGE (40 << 20) // une image, au plus

// ---------------------------------------------------------------------------
// Les requêtes, une à la fois
// ---------------------------------------------------------------------------

static pthread_mutex_t net_lock = PTHREAD_MUTEX_INITIALIZER;

// MangaDex demande au plus 5 requêtes par seconde sur son API, et 40 par minute sur /at-home.
static void be_gentle(const char *url) {
    static long last_api, last_home;
    long *last = NULL, gap = 0;
    if (strstr(url, "api.mangadex.org/at-home")) last = &last_home, gap = 1500;
    else if (strstr(url, "api.mangadex.org")) last = &last_api, gap = 250;
    if (!last) return;
    long wait = *last + gap - now_ms();
    if (wait > 0) sleep_ms(wait);
    *last = now_ms();
}

// Un code HTTP qui n'est pas 200, en français.
static void http_fail(int status) {
    if (status == 401 || status == 403) source_fail(tr("access denied (user or password?)"));
    else if (status == 404) source_fail(tr("not found on the server"));
    else if (status == 429) source_fail(tr("too many requests: try again in a minute"));
    else if (status >= 500) source_fail(tr("server error (%d)"), status);
    else source_fail(tr("unexpected server response (code %d)"), status);
}

// Sans wifi : l'erreur tout de suite, pas après l'attente du DNS.
static int offline(void) {
    if (!wifi_offline()) return 0;
    source_fail(tr("no wifi"));
    return 1;
}

// Un GET (body NULL) ou un POST de JSON (body : le contenu), la réponse lue en JSON.
static int request_json(const char *url, const char *auth, const char *body, cJSON **out) {
    *out = NULL;
    if (offline()) return -1;
    pthread_mutex_lock(&net_lock);
    be_gentle(url);
    net_set_header(auth);
    struct net_response r;
    long start = now_ms();
    int result = body ? net_request("POST", url, "Content-Type: application/json\r\n", body, MAX_JSON, &r)
                      : net_get(url, MAX_JSON, &r);
    net_set_header(NULL);
    if (result < 0) source_fail(tr("no connection: %s"), net_error());
    pthread_mutex_unlock(&net_lock);
    printf("%s %s : %d, %zu octets, %ld ms\n", body ? "POST" : "GET", url, r.status, r.size, now_ms() - start);
    fflush(stdout);
    if (result == 0 && r.status != 200) {
        http_fail(r.status);
        result = -1;
    }
    if (result == 0) {
        *out = cJSON_Parse(r.body);
        if (!*out) {
            source_fail(tr("unreadable response"));
            result = -1;
        }
    }
    net_free(&r);
    return result;
}

int web_json(const char *url, const char *auth, cJSON **out) {
    return request_json(url, auth, NULL, out);
}

int web_post_json(const char *url, const char *auth, const char *body, cJSON **out) {
    return request_json(url, auth, body, out);
}

int web_file(const char *url, const char *auth, const char *path) {
    if (offline()) return -1;
    pthread_mutex_lock(&net_lock);
    be_gentle(url);
    net_set_header(auth);
    int status = net_get_file(url, path, MAX_IMAGE);
    net_set_header(NULL);
    if (status < 0) source_fail(tr("no connection: %s"), net_error());
    pthread_mutex_unlock(&net_lock);
    if (status < 0) return -1;
    if (status != 200) {
        http_fail(status);
        return -1;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Le cache
// ---------------------------------------------------------------------------

// L'empreinte FNV-1a de la clé (64 bits), sans caractère gênant pour le disque.
void cache_name(char out[17], const char *key) {
    uint64_t hash = 14695981039346656037ULL;
    for (const unsigned char *k = (const unsigned char *)key; *k; k++) hash = (hash ^ *k) * 1099511628211ULL;
    snprintf(out, 17, "%016llx", (unsigned long long)hash);
}

char *cache_path(char *out, size_t size, const char *folder, const char *key, const char *ext) {
    char data[512], dir[600], name[17];
    path_data(data, sizeof data, "mangas");
    snprintf(dir, sizeof dir, "%s/%s", data, folder);
    mkdir(dir, 0755);
    cache_name(name, key);
    snprintf(out, size, "%s/%s%s", dir, name, ext);
    return out;
}

struct cached {
    char name[64];
    long size;
    time_t time;
};

static int oldest_first(const void *a, const void *b) {
    time_t ta = ((const struct cached *)a)->time, tb = ((const struct cached *)b)->time;
    return ta < tb ? -1 : ta > tb;
}

void cache_trim(void) {
    char data[512], dir[600];
    path_data(data, sizeof data, "mangas");
    snprintf(dir, sizeof dir, "%s/cache", data);
    DIR *d = opendir(dir);
    if (!d) return;
    struct cached *files = NULL;
    int count = 0, capacity = 0;
    long total = 0;
    struct dirent *entry;
    while ((entry = readdir(d))) {
        if (entry->d_name[0] == '.' || strlen(entry->d_name) >= sizeof files[0].name) continue;
        char path[700];
        snprintf(path, sizeof path, "%s/%s", dir, entry->d_name);
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (count == capacity) {
            capacity = capacity ? capacity * 2 : 256;
            struct cached *grown = realloc(files, capacity * sizeof *files);
            if (!grown) break;
            files = grown;
        }
        snprintf(files[count].name, sizeof files[count].name, "%s", entry->d_name);
        files[count].size = st.st_size;
        files[count].time = st.st_mtime;
        total += st.st_size;
        count++;
    }
    closedir(d);
    qsort(files, count, sizeof *files, oldest_first);
    int removed = 0;
    for (int i = 0; i < count && total > (long)CACHE_MB << 20; i++, removed++) {
        char path[700];
        snprintf(path, sizeof path, "%s/%s", dir, files[i].name);
        unlink(path);
        total -= files[i].size;
    }
    printf("cache : %d fichiers, %ld Mo (%d effacés)\n", count - removed, total >> 20, removed);
    fflush(stdout);
    free(files);
}

// ---------------------------------------------------------------------------
// Le téléchargeur
// ---------------------------------------------------------------------------

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; // les états des pages et la liste voulue
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static struct page **wanted;
static int wanted_count;
static struct page *current; // celle qu'on va chercher en ce moment
static int started;

static void *work(void *unused) {
    (void)unused;
    // Moins prioritaire que l'affichage : un appui passe toujours avant.
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
    pthread_mutex_lock(&lock);
    for (;;) {
        struct page *p = NULL;
        for (int i = 0; i < wanted_count && !p; i++) {
            if (wanted[i]->state == PAGE_MISSING) p = wanted[i];
        }
        if (!p) {
            pthread_cond_wait(&changed, &lock);
            continue;
        }
        p->state = PAGE_LOADING;
        current = p;
        pthread_mutex_unlock(&lock);
        long start = now_ms();
        int ok = p->fetch(p) == 0;
        printf("page %s : %s (%ld ms)\n", p->url[0] ? p->url : p->path, ok ? "ok" : source_error,
               now_ms() - start);
        fflush(stdout);
        pthread_mutex_lock(&lock);
        p->state = ok ? PAGE_READY : PAGE_FAILED;
        current = NULL;
        pthread_cond_broadcast(&changed);
    }
    return NULL;
}

void fetch_want(struct page **pages, int count) {
    pthread_mutex_lock(&lock);
    if (!started) {
        pthread_t thread;
        started = pthread_create(&thread, NULL, work, NULL) == 0;
        if (started) pthread_detach(thread);
    }
    struct page **copy = realloc(wanted, (count ? count : 1) * sizeof *copy);
    if (copy) {
        wanted = copy;
        memcpy(wanted, pages, count * sizeof *pages);
        wanted_count = count;
    }
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}

int fetch_state(const struct page *p) {
    pthread_mutex_lock(&lock);
    int state = p->state;
    pthread_mutex_unlock(&lock);
    return state;
}

int fetch_wait(struct page *p, int timeout_ms) {
    long end = now_ms() + timeout_ms;
    pthread_mutex_lock(&lock);
    while (p->state == PAGE_MISSING || p->state == PAGE_LOADING) {
        long left = end - now_ms();
        if (left <= 0) break;
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += left / 1000;
        until.tv_nsec += (left % 1000) * 1000000;
        if (until.tv_nsec >= 1000000000) until.tv_sec++, until.tv_nsec -= 1000000000;
        pthread_cond_timedwait(&changed, &lock, &until);
    }
    int state = p->state;
    pthread_mutex_unlock(&lock);
    return state;
}

int fetch_busy(void) {
    pthread_mutex_lock(&lock);
    int busy = current != NULL;
    for (int i = 0; i < wanted_count && !busy; i++) busy = wanted[i]->state == PAGE_MISSING;
    pthread_mutex_unlock(&lock);
    return busy;
}

void fetch_release(struct pages *pages) {
    if (!pages->items) return;
    struct page *first = pages->items, *last = pages->items + pages->count;
    pthread_mutex_lock(&lock);
    int kept = 0;
    for (int i = 0; i < wanted_count; i++) {
        if (wanted[i] < first || wanted[i] >= last) wanted[kept++] = wanted[i];
    }
    wanted_count = kept;
    while (current >= first && current < last) pthread_cond_wait(&changed, &lock);
    pthread_mutex_unlock(&lock);
}

void fetch_found(struct page *p, const char *path) {
    pthread_mutex_lock(&lock);
    if (p->state == PAGE_MISSING || p->state == PAGE_FAILED) {
        snprintf(p->path, sizeof p->path, "%s", path);
        p->state = PAGE_READY;
        pthread_cond_broadcast(&changed);
    }
    pthread_mutex_unlock(&lock);
}

void fetch_retry(struct page *p) {
    pthread_mutex_lock(&lock);
    if (p->state == PAGE_FAILED) p->state = PAGE_MISSING;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
}
