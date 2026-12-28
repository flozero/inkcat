// Ce qu'on fait d'un fichier : l'ouvrir dans son app (livres ou mangas, lancée comme l'accueil lance
// les apps), l'ajouter à la bibliothèque, le renommer, le supprimer ; sur un drive : le télécharger.
//
// Add to library :
//   un livre : copié dans le dossier Books (l'app livres y trouve tout seule les livres) ; s'il est déjà
//   dans ce que livres parcourt (sur la liseuse, tout /mnt/onboard sauf Mangas), rien à faire ;
//   un manga (.cbz, dossier d'images) : copié dans Mangas/<Série>/ (le nom de la série au clavier),
//   puis « mangas --add <Série> » le met dans la bibliothèque de mangas.

#define _XOPEN_SOURCE 700 // nftw
#define _DEFAULT_SOURCE
#include <dirent.h>
#include <errno.h>
#include <ftw.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "files.h"
#include "lang.h"
#include "paths.h"
#include "timing.h"
#include "ui.h"

// Lance bin/<program> avec un ou deux arguments et attend qu'il se termine. Rend son code de sortie.
static int run_app(const char *program, const char *arg1, const char *arg2) {
    char path[512];
    path_join(path, sizeof path, "bin", program);
    printf("lance %s %s %s\n", path, arg1, arg2 ? arg2 : "");
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        execl(path, program, arg1, arg2, (char *)NULL);
        perror(path);
        _exit(127);
    }
    int status = 0;
    if (pid > 0) waitpid(pid, &status, 0);
    int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    printf("%s terminé (code %d)\n", program, code);
    fflush(stdout);
    // Ce que l'app a reçu, nous l'avons reçu aussi : on le jette.
    ui_flush_input();
    ui_app_ended(status); // la maison, touchée dans l'app : Files la suit
    return code;
}

int open_local(const struct item *it, const char *path) {
    if (it->kind == KIND_BOOK) {
        run_app("livres", path, NULL);
        return 1;
    }
    if (it->kind == KIND_MANGA) {
        run_app("mangas", path, NULL);
        return 1;
    }
    ui_say(tr("Can't open this file"), 1500);
    return 0;
}

// ---------------------------------------------------------------------------
// Copier, nommer
// ---------------------------------------------------------------------------

static long long file_size(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 ? (long long)st.st_size : -1;
}

// Un chemin libre dans dir pour name : « name », sinon « name (2).ext », « name (3).ext »…
static void free_path(const char *dir, const char *name, char *out, size_t size) {
    snprintf(out, size, "%s/%s", dir, name);
    const char *dot = strrchr(name, '.');
    int stem = dot && dot != name ? (int)(dot - name) : (int)strlen(name);
    for (int n = 2; access(out, F_OK) == 0 && n < 1000; n++) {
        snprintf(out, size, "%s/%.*s (%d)%s", dir, stem, name, n, name + stem);
    }
}

// Copie un fichier (écrit à côté, puis renommé). 0 si ok.
static int copy_file(const char *from, const char *to) {
    char partial[PATH_MAX + 16];
    snprintf(partial, sizeof partial, "%s.partial", to);
    FILE *in = fopen(from, "rb"), *out = in ? fopen(partial, "wb") : NULL;
    int ok = in && out;
    char buffer[65536];
    size_t n;
    while (ok && (n = fread(buffer, 1, sizeof buffer, in)) > 0) ok = fwrite(buffer, 1, n, out) == n;
    if (in && ferror(in)) ok = 0;
    if (in) fclose(in);
    if (out && fclose(out) != 0) ok = 0;
    if (ok && rename(partial, to) == 0) return 0;
    unlink(partial);
    return -1;
}

// Copie un dossier d'images (sans sous-dossiers ni fichiers cachés). 0 si ok.
static int copy_folder(const char *from, const char *to) {
    if (mkdir(to, 0755) < 0 && errno != EEXIST) return -1;
    DIR *d = opendir(from);
    if (!d) return -1;
    int result = 0;
    struct dirent *e;
    while (result == 0 && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char a[PATH_MAX], b[PATH_MAX];
        if (snprintf(a, sizeof a, "%s/%s", from, e->d_name) >= (int)sizeof a) continue;
        if (snprintf(b, sizeof b, "%s/%s", to, e->d_name) >= (int)sizeof b) continue;
        struct stat st;
        if (stat(a, &st) == 0 && S_ISREG(st.st_mode)) result = copy_file(a, b);
    }
    closedir(d);
    return result;
}

static int remove_entry(const char *path, const struct stat *st, int flag, struct FTW *ftw) {
    (void)st, (void)ftw;
    return flag == FTW_DP ? rmdir(path) : unlink(path);
}

// 1 si path (réel) est dans dir (réel), ou est dir.
static int inside(const char *path, const char *dir) {
    char real[PATH_MAX];
    if (!realpath(dir, real)) return 0;
    size_t n = strlen(real);
    return !strncmp(path, real, n) && (path[n] == '/' || path[n] == 0);
}

// Le livre est-il déjà dans ce que l'app livres parcourt ?
static int in_books_library(const char *path) {
    if (inside(path, mangas_dir()) || strstr(path, "/.")) return 0;
    int txt = strrchr(path, '.') && !strcasecmp(strrchr(path, '.'), ".txt");
    if (!strncmp(path_root(), "/mnt/onboard/", 13) && !txt) return inside(path, "/mnt/onboard");
    return inside(path, books_dir()); // sur le PC (build/Books), et les TXT (seulement ceux de Books)
}

// Le nom de série proposé : le dossier où est le manga, sauf si c'est un dossier « de rangement »
// (la racine, Books, Downloads, Mangas, le cache) : alors le nom du fichier, sans l'extension.
static void default_series(const char *name, const char *folder_name, char *out, size_t size) {
    const char *generic[] = {"", "On device", "onboard", "Books", "Downloads", "Mangas", "cache"};
    int use_name = !folder_name;
    for (size_t i = 0; folder_name && i < sizeof generic / sizeof generic[0]; i++) {
        if (!strcmp(folder_name, generic[i])) use_name = 1;
    }
    snprintf(out, size, "%s", use_name ? name : folder_name);
    char *dot = strrchr(out, '.');
    if (use_name && dot && dot != out && strcasecmp(dot, ".cbz") == 0) *dot = 0;
}

// Demande le nom de la série et crée Mangas/<Série>. 0 si ok (series et dir remplis).
static int ask_series(const char *name, const char *folder_name, char *series, size_t series_size, char *dir,
                      size_t dir_size) {
    default_series(name, folder_name, series, series_size);
    if (!ui_keyboard(tr("Series name"), series, series_size) || !series[0]) return -1;
    if (strchr(series, '/') || series[0] == '.') {
        ui_say(tr("Not a valid name"), 1500);
        return -1;
    }
    mkdir(mangas_dir(), 0755);
    snprintf(dir, dir_size, "%s/%s", mangas_dir(), series);
    if (mkdir(dir, 0755) < 0 && errno != EEXIST) {
        ui_say(tr("Can't create the series folder"), 1500);
        return -1;
    }
    return 0;
}

static void register_series(const char *series) {
    char text[400];
    if (run_app("mangas", "--add", series) == 0) snprintf(text, sizeof text, tr("Added to Manga: %s"), series);
    else snprintf(text, sizeof text, tr("Copied, but Manga couldn't add %s"), series);
    ui_say(text, 1500);
}

// ---------------------------------------------------------------------------
// Sur la liseuse
// ---------------------------------------------------------------------------

static void add_book(const struct item *it, const char *path) {
    char real[PATH_MAX], target[PATH_MAX];
    if (!realpath(path, real)) snprintf(real, sizeof real, "%s", path);
    if (in_books_library(real)) {
        ui_say(tr("Already in Books"), 1500);
        return;
    }
    mkdir(books_dir(), 0755);
    snprintf(target, sizeof target, "%s/%s", books_dir(), it->name);
    if (file_size(target) == it->size) {
        ui_say(tr("Already in Books"), 1500);
        return;
    }
    free_path(books_dir(), it->name, target, sizeof target);
    ui_message(tr("Copying…"));
    int ok = copy_file(real, target) == 0;
    ui_message_hide();
    ui_say(ok ? tr("Added to Books") : tr("Copy failed"), 1500);
}

static void add_manga(const struct item *it, const char *path) {
    char real[PATH_MAX], parent[PATH_MAX], series[200], dir[PATH_MAX];
    if (!realpath(path, real)) snprintf(real, sizeof real, "%s", path);
    snprintf(parent, sizeof parent, "%s", real);
    char *slash = strrchr(parent, '/');
    if (slash) *slash = 0;
    // Déjà rangé dans Mangas/<Série>/<Chapitre>, ou Mangas/<Série> (des images) : il suffit de
    // l'ajouter à la bibliothèque.
    char mangas[PATH_MAX];
    size_t n = realpath(mangas_dir(), mangas) ? strlen(mangas) : 0;
    if (n && !strncmp(real, mangas, n) && real[n] == '/') {
        const char *rest = real + n + 1, *slash = strchr(rest, '/');
        if (!slash || !strchr(slash + 1, '/')) {
            snprintf(series, sizeof series, "%.*s", slash ? (int)(slash - rest) : (int)strlen(rest), rest);
            register_series(series);
            return;
        }
    }
    const char *folder_name = strrchr(parent, '/') ? strrchr(parent, '/') + 1 : parent;
    if (ask_series(it->name, folder_name, series, sizeof series, dir, sizeof dir) < 0) return;
    char target[PATH_MAX];
    free_path(dir, it->name, target, sizeof target);
    ui_message(tr("Copying…"));
    int ok = (it->folder ? copy_folder(real, target) : copy_file(real, target)) == 0;
    ui_message_hide();
    if (!ok) {
        ui_say(tr("Copy failed"), 1500);
        return;
    }
    register_series(series);
}

static int rename_item(const struct item *it, const char *path) {
    char name[256];
    snprintf(name, sizeof name, "%s", it->name);
    if (!ui_keyboard("New name", name, sizeof name) || !name[0] || !strcmp(name, it->name)) return 0;
    if (strchr(name, '/') || name[0] == '.') {
        ui_say(tr("Not a valid name"), 1500);
        return 0;
    }
    char target[PATH_MAX];
    snprintf(target, sizeof target, "%s", path);
    char *slash = strrchr(target, '/');
    snprintf(slash + 1, sizeof target - (slash + 1 - target), "%s", name);
    if (access(target, F_OK) == 0) {
        ui_say(tr("This name is already taken"), 1500);
        return 0;
    }
    if (rename(path, target) < 0) {
        ui_say(tr("Rename failed"), 1500);
        return 0;
    }
    return 1;
}

static int delete_item(const struct item *it, const char *path) {
    char question[400];
    snprintf(question, sizeof question, tr("Delete %s?"), it->name);
    if (!ui_confirm(question, tr("Delete"), tr("Cancel"))) return 0;
    int ok = it->folder ? nftw(path, remove_entry, 16, FTW_DEPTH | FTW_PHYS) == 0 : unlink(path) == 0;
    if (!ok) ui_say(tr("Delete failed"), 1500);
    return 1;
}

// Le menu : les actions de la liste, dans ui_filter_menu (le menu des appuis longs dans toutes les apps).
static int choose(const char *title, const char *const *actions, int count) {
    struct ui_filter menu = {title, {NULL}, -1};
    for (int i = 0; i < count && i < UI_FILTER_OPTIONS; i++) menu.options[i] = actions[i];
    if (!ui_filter_menu(&menu, 1)) return -1;
    return menu.current;
}

enum { ACT_OPEN, ACT_ADD, ACT_RENAME, ACT_DELETE, ACT_DOWNLOAD };
static const char *const action_names[] = {"Open", "Add to library", "Rename", "Delete", "Download"};

int local_actions(const struct item *it, const char *path) {
    const char *labels[5];
    int acts[5], n = 0;
    if (it->kind != KIND_OTHER) acts[n++] = ACT_OPEN;
    if (it->kind == KIND_BOOK || it->kind == KIND_MANGA) acts[n++] = ACT_ADD;
    acts[n++] = ACT_RENAME;
    acts[n++] = ACT_DELETE;
    for (int i = 0; i < n; i++) labels[i] = tr(action_names[acts[i]]);
    int chosen = choose(it->name, labels, n);
    if (chosen < 0) return ACTION_NONE;
    switch (acts[chosen]) {
    case ACT_OPEN:
        if (it->folder && it->kind == KIND_FOLDER) return ACTION_ENTER;
        return open_local(it, path) ? ACTION_CLEAN : ACTION_NONE;
    case ACT_ADD:
        if (it->kind == KIND_BOOK) add_book(it, path);
        else add_manga(it, path);
        return ACTION_RELOAD;
    case ACT_RENAME:
        return rename_item(it, path) ? ACTION_RELOAD : ACTION_NONE;
    case ACT_DELETE:
        return delete_item(it, path) ? ACTION_RELOAD : ACTION_NONE;
    }
    return ACTION_NONE;
}

// ---------------------------------------------------------------------------
// Sur un drive
// ---------------------------------------------------------------------------

struct progress {
    long last_ms;
};

static void show_progress(long long done, long long total, void *arg) {
    struct progress *p = arg;
    if (now_ms() - p->last_ms < 1000) return;
    p->last_ms = now_ms();
    char text[100];
    if (total > 0) snprintf(text, sizeof text, tr("Downloading… %lld%%"), done * 100 / total);
    else snprintf(text, sizeof text, tr("Downloading… %.1f MB"), done / (1024.0 * 1024));
    ui_message(text);
}

// Télécharge le fichier dans path. 0 si ok (sinon le message a été montré).
static int download(const struct drive *d, const struct item *it, const char *path) {
    struct progress p = {now_ms()};
    ui_message(tr("Downloading…"));
    int result = dav_download(d, it->url, path, show_progress, &p);
    ui_message_hide();
    if (result < 0) ui_say(dav_error, 1500);
    return result;
}

// Download ou Add to library : dans Books, Mangas/<Série> ou Downloads. add : 1 pour ajouter le manga.
static void download_to_library(const struct drive *d, const struct item *it, const char *folder_name, int add) {
    char dir[PATH_MAX], series[200] = "", target[PATH_MAX];
    if (it->kind == KIND_MANGA) {
        if (ask_series(it->name, folder_name, series, sizeof series, dir, sizeof dir) < 0) return;
    } else {
        snprintf(dir, sizeof dir, "%s", it->kind == KIND_BOOK ? books_dir() : downloads_dir());
        mkdir(dir, 0755);
    }
    if (snprintf(target, sizeof target, "%s/%s", dir, it->name) >= (int)sizeof target) return;
    int already = file_size(target) == it->size;
    if (!already) {
        free_path(dir, it->name, target, sizeof target);
        if (download(d, it, target) < 0) return;
    }
    if (it->kind == KIND_MANGA && add) {
        register_series(series);
        return;
    }
    const char *where = it->kind == KIND_BOOK ? "Books" : it->kind == KIND_MANGA ? "Mangas" : "Downloads";
    char text[300];
    if (already) snprintf(text, sizeof text, tr("Already in %s"), where);
    else snprintf(text, sizeof text, add ? tr("Added to %s") : tr("Saved in %s"), where);
    ui_say(text, 1500);
}

int open_remote(const struct drive *d, const struct item *it) {
    if (it->kind != KIND_BOOK && it->kind != KIND_MANGA) {
        ui_say(tr("Can't open this file"), 1500);
        return 0;
    }
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/%s", cache_dir(), it->name);
    if (file_size(path) != it->size) {
        // Un seul fichier dans le cache : le dernier ouvert.
        DIR *dir = opendir(cache_dir());
        struct dirent *e;
        while (dir && (e = readdir(dir))) {
            char old[PATH_MAX];
            snprintf(old, sizeof old, "%s/%s", cache_dir(), e->d_name);
            if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) unlink(old);
        }
        if (dir) closedir(dir);
        if (download(d, it, path) < 0) return 0;
    }
    return open_local(it, path);
}

int remote_actions(const struct drive *d, const struct item *it, const char *folder_name) {
    if (it->folder) {
        const char *labels[] = {tr("Open")};
        return choose(it->name, labels, 1) == 0 ? ACTION_ENTER : ACTION_NONE;
    }
    const char *labels[3];
    int acts[3], n = 0;
    if (it->kind != KIND_OTHER) acts[n++] = ACT_OPEN;
    acts[n++] = ACT_DOWNLOAD;
    if (it->kind != KIND_OTHER) acts[n++] = ACT_ADD;
    for (int i = 0; i < n; i++) labels[i] = tr(action_names[acts[i]]);
    int chosen = choose(it->name, labels, n);
    if (chosen < 0) return ACTION_NONE;
    if (acts[chosen] == ACT_OPEN) return open_remote(d, it) ? ACTION_CLEAN : ACTION_NONE;
    download_to_library(d, it, folder_name, acts[chosen] == ACT_ADD);
    return ACTION_RELOAD; // le clavier (nom de série) a pu couvrir la liste
}
