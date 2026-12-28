#include "backup_files.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "json_file.h"
#include "lang.h"
#include "miniz.h"
#include "paths.h"

// Ce qui est gardé, dans data/ : des fichiers, et des dossiers entiers. Pas les caches ni ce qui se
// retélécharge (couvertures, chapitres, prévisions), ni la charge de l'écran, propre à chaque liseuse, ni
// files/drives.json : il a les mots de passe des drives.
static const char *const saved[] = {
    "audiobooks/progress.json", "audiobooks/settings.json",
    "calendar/events.json",
    "files/settings.json",
    "games",
    "livres/library.json", "livres/marks", "livres/words.json",
    "mangas/library.json",
    "meteo/place.json",
    "notes",
    "system/settings.json", "system/stats.json",
};
#define SAVED (int)(sizeof saved / sizeof saved[0])

// La bibliothèque des mangas a l'adresse du serveur, avec le mot de passe.
#define MANGAS "mangas/library.json"
#define SERVER_KEY "suwayomi_url"

#define PATH_SIZE 1024

// « data/name ».
static char *data_path(char *out, const char *name) {
    snprintf(out, PATH_SIZE, "%s/data/%s", path_root(), name);
    return out;
}

static int exists(const char *path) {
    return access(path, F_OK) == 0;
}

// ---------------------------------------------------------------------------
// Parcourir les fichiers gardés
// ---------------------------------------------------------------------------

// Appelée pour chaque fichier, name : son nom depuis data/ (« notes/20261224-1200/page-001.txt »). -1 : arrêter.
typedef int (*visitor)(const char *name, void *arg);

// Un fichier caché, ou qu'une app est en train d'écrire à côté.
static int ignored(const char *name) {
    const char *dot = strrchr(name, '.');
    return name[0] == '.' || (dot && (!strcmp(dot, ".new") || !strcmp(dot, ".tmp") || !strcmp(dot, ".partiel")));
}

// Le fichier folder/name, ou tout ce que contient ce dossier, dans l'ordre des noms.
static int walk(const char *folder, const char *name, visitor visit, void *arg) {
    char path[PATH_SIZE];
    struct stat st;
    snprintf(path, sizeof path, "%s/%s", folder, name);
    if (stat(path, &st) < 0) return 0; // rien : cette app n'a pas encore servi
    if (!S_ISDIR(st.st_mode)) return visit(name, arg);
    struct dirent **entries;
    int count = scandir(path, &entries, NULL, alphasort), result = count < 0 ? -1 : 0;
    for (int i = 0; i < count; i++) {
        char inside[PATH_SIZE];
        int length = snprintf(inside, sizeof inside, "%s/%s", name, entries[i]->d_name);
        if (result == 0 && !ignored(entries[i]->d_name) && length < (int)sizeof inside) {
            result = walk(folder, inside, visit, arg);
        }
        free(entries[i]);
    }
    if (count >= 0) free(entries);
    return result;
}

static int each_saved(const char *folder, visitor visit, void *arg) {
    for (int i = 0; i < SAVED; i++) {
        if (walk(folder, saved[i], visit, arg) < 0) return -1;
    }
    return 0;
}

// Un nom lu dans une archive : seulement ce qu'on garde, jamais ailleurs dans la mémoire.
static int is_saved(const char *name) {
    if (strstr(name, "..")) return 0;
    for (int i = 0; i < SAVED; i++) {
        size_t n = strlen(saved[i]);
        if (!strncmp(name, saved[i], n) && (name[n] == 0 || name[n] == '/')) return 1;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// L'adresse du serveur
// ---------------------------------------------------------------------------

// Remplace l'adresse du serveur dans la bibliothèque des mangas (text, libéré) ; url NULL : l'enlève.
// Rend le nouveau texte (à libérer), NULL si text n'est pas du JSON.
static char *set_server(char *text, const char *url) {
    cJSON *root = cJSON_Parse(text);
    free(text);
    if (!root) return NULL;
    cJSON *settings = cJSON_GetObjectItemCaseSensitive(root, "settings");
    cJSON_DeleteItemFromObjectCaseSensitive(root, SERVER_KEY); // sa place d'avant
    cJSON_DeleteItemFromObjectCaseSensitive(settings, SERVER_KEY);
    if (url && !settings) settings = cJSON_AddObjectToObject(root, "settings");
    if (url) cJSON_AddStringToObject(settings, SERVER_KEY, url);
    char *out = cJSON_Print(root);
    cJSON_Delete(root);
    return out;
}

// L'adresse réglée sur cette liseuse (à libérer), ou NULL.
static char *current_server(void) {
    char path[PATH_SIZE];
    cJSON *root = json_read(data_path(path, MANGAS));
    const char *url = json_text(cJSON_GetObjectItemCaseSensitive(root, "settings"), SERVER_KEY);
    if (!url[0]) url = json_text(root, SERVER_KEY);
    char *copy = url[0] ? strdup(url) : NULL;
    cJSON_Delete(root);
    return copy;
}

// ---------------------------------------------------------------------------
// L'archive
// ---------------------------------------------------------------------------

struct pack {
    mz_zip_archive zip;
    char data[PATH_SIZE]; // le dossier data/
    const char *error;
};

static int pack_file(const char *name, void *arg) {
    struct pack *p = arg;
    char path[PATH_SIZE];
    size_t size;
    char *data = file_read(data_path(path, name), &size);
    if (data && !strcmp(name, MANGAS)) {
        data = set_server(data, NULL);
        size = data ? strlen(data) : 0;
    }
    if (!data) { // effacé entre-temps, ou abîmé : les autres sont gardés
        printf("backup: %s unreadable, skipped\n", name);
        return 0;
    }
    MZ_TIME_T date = 1577880000; // toujours la même : les mêmes données font la même archive
    int ok = mz_zip_writer_add_mem_ex_v2(&p->zip, name, data, size, NULL, 0, MZ_DEFAULT_LEVEL, 0, 0, &date, NULL, 0, NULL, 0);
    free(data);
    if (!ok) p->error = tr("Out of memory");
    else if (p->zip.m_archive_size > BACKUP_MAX) p->error = tr("Too much data: over 50 MB");
    return p->error ? -1 : 0;
}

unsigned char *backup_pack(size_t *size, const char **error) {
    struct pack p = {0};
    data_path(p.data, "");
    void *archive = NULL;
    if (!mz_zip_writer_init_heap(&p.zip, 0, 0)) p.error = tr("Out of memory");
    else if (each_saved(p.data, pack_file, &p) < 0 && !p.error) p.error = tr("Cannot read the data");
    if (!p.error && !mz_zip_writer_finalize_heap_archive(&p.zip, &archive, size)) p.error = tr("Out of memory");
    mz_zip_writer_end(&p.zip);
    if (!p.error && *size > BACKUP_MAX) p.error = tr("Too much data: over 50 MB");
    if (p.error) {
        *error = p.error;
        free(archive);
        return NULL;
    }
    return archive;
}

// ---------------------------------------------------------------------------
// La remise en place
// ---------------------------------------------------------------------------

// Crée les dossiers de path, sauf le dernier nom.
static void make_folders(const char *path) {
    char folder[PATH_SIZE];
    snprintf(folder, sizeof folder, "%s", path);
    for (char *slash = strchr(folder + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = 0;
        mkdir(folder, 0755); // déjà là : pas grave
        *slash = '/';
    }
}

static int write_file(const char *path, const char *data, size_t size) {
    make_folders(path);
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    int ok = fwrite(data, 1, size, f) == size;
    return fclose(f) == 0 && ok ? 0 : -1;
}

static void remove_tree(const char *path) {
    struct dirent **entries;
    int count = scandir(path, &entries, NULL, NULL);
    for (int i = 0; i < count; i++) {
        char inside[PATH_SIZE];
        const char *name = entries[i]->d_name;
        if (strcmp(name, ".") && strcmp(name, "..") &&
            snprintf(inside, sizeof inside, "%s/%s", path, name) < (int)sizeof inside) {
            remove_tree(inside);
        }
        free(entries[i]);
    }
    if (count >= 0) free(entries);
    remove(path);
}

struct move {
    char from[PATH_SIZE], to[PATH_SIZE];
};

static int move_file(const char *name, void *arg) {
    const struct move *m = arg;
    char from[2 * PATH_SIZE], to[2 * PATH_SIZE];
    snprintf(from, sizeof from, "%s/%s", m->from, name);
    snprintf(to, sizeof to, "%s/%s", m->to, name);
    make_folders(to);
    if (rename(from, to) < 0) return -1;
    *strrchr(from, '/') = 0;
    rmdir(from); // le dossier du dernier fichier (un carnet) ; pas vide : il reste
    return 0;
}

// Déplace les fichiers gardés d'un dossier à l'autre. Coupé puis relancé : il déplace ceux qui restent.
static int move_saved(const char *from, const char *to) {
    struct move m;
    snprintf(m.from, sizeof m.from, "%s", from);
    snprintf(m.to, sizeof m.to, "%s", to);
    int result = each_saved(from, move_file, &m);
    sync();
    return result;
}

int backup_unpack_finish(void) {
    char folder[PATH_SIZE], data[PATH_SIZE], new[PATH_SIZE], old[PATH_SIZE], ready[PATH_SIZE], cleared[PATH_SIZE];
    data_path(data, "");
    data_path(folder, "restore");
    data_path(new, "restore/new");
    data_path(old, "restore/old");
    data_path(ready, "restore/ready");     // tout est écrit dans new
    data_path(cleared, "restore/cleared"); // les données d'avant sont toutes dans old
    if (exists(ready) && (move_saved(data, old) < 0 || rename(ready, cleared) < 0)) return -1;
    if (exists(cleared)) {
        if (move_saved(new, data) < 0) return -1;
        char name[64], kept[PATH_SIZE];
        time_t now = time(NULL);
        strftime(name, sizeof name, "before-restore/%Y%m%d-%H%M%S", localtime(&now));
        make_folders(data_path(kept, name));
        if (exists(old) && rename(old, kept) < 0) return -1;
    }
    remove_tree(folder); // sans ready ni cleared : une remise en place coupée avant d'avoir rien changé
    sync();
    return 0;
}

// Écrit name dans data/restore/new. La bibliothèque des mangas reçoit l'adresse du serveur.
static int write_new(const char *name, const char *data, size_t size, const char *server) {
    char inside[600], path[PATH_SIZE];
    snprintf(inside, sizeof inside, "restore/new/%s", name);
    data_path(path, inside);
    if (strcmp(name, MANGAS)) return write_file(path, data, size);
    char *copy = strndup(data, size);
    char *text = copy ? set_server(copy, server) : NULL;
    int result = text ? write_file(path, text, strlen(text)) : -1;
    free(text);
    return result;
}

static int unpack_file(mz_zip_archive *zip, int i, const char *server) {
    char name[512];
    mz_zip_reader_get_filename(zip, i, name, sizeof name);
    if (!is_saved(name)) return 0;
    size_t size;
    char *data = mz_zip_reader_extract_to_heap(zip, i, &size, 0);
    if (!data) return -1;
    int result = write_new(name, data, size, server);
    free(data);
    return result;
}

int backup_unpack(const unsigned char *archive, size_t size, const char **error) {
    char path[PATH_SIZE];
    mz_zip_archive zip = {0};
    if (backup_unpack_finish() < 0) { // une remise en place d'avant, coupée
        *error = tr("Cannot write");
        return -1;
    }
    if (!mz_zip_reader_init_mem(&zip, archive, size, 0)) {
        *error = tr("Damaged backup");
        return -1;
    }
    char *server = current_server();
    int count = (int)mz_zip_reader_get_num_files(&zip);
    int result = write_new(MANGAS, "{}", 2, server); // l'adresse est gardée, même sans bibliothèque dans l'archive
    for (int i = 0; result == 0 && i < count; i++) result = unpack_file(&zip, i, server);
    free(server);
    mz_zip_reader_end(&zip);
    sync(); // tout est sur le disque avant ready
    if (result == 0) result = write_file(data_path(path, "restore/ready"), "", 0);
    if (result < 0) {
        remove_tree(data_path(path, "restore"));
        *error = tr("Cannot write the backup");
        return -1;
    }
    sync();
    if (backup_unpack_finish() == 0) return 0;
    *error = tr("Not finished: restart the eReader");
    return -1;
}
