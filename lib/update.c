#include "update.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

#include "json_file.h"
#include "paths.h"

char *update_path(char *out, size_t size, const char *name) {
    return path_join(out, size, "update", name);
}

int update_has(const char *name) {
    char path[600];
    return access(update_path(path, sizeof path, name), F_OK) == 0;
}

// La première ligne du fichier, vide s'il manque.
static void first_line(const char *path, char *out, size_t size) {
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (fgets(out, size, f)) out[strcspn(out, "\n")] = 0;
    fclose(f);
}

void update_current(char out[UPDATE_VERSION_SIZE]) {
    char path[600];
    snprintf(path, sizeof path, "%s/version", path_root());
    first_line(path, out, UPDATE_VERSION_SIZE);
    if (!out[0]) strcpy(out, "dev");
}

void update_previous(char out[UPDATE_VERSION_SIZE]) {
    char path[600];
    out[0] = 0;
    if (update_has("previous/start.sh")) first_line(update_path(path, sizeof path, "previous/version"), out, UPDATE_VERSION_SIZE);
}

int update_is_dev(const char *version) {
    return !strncmp(version, "dev", 3);
}

void update_short(const char *version, char *out, size_t size) {
    if (update_is_dev(version) || strlen(version) < 15) snprintf(out, size, "%s", version);
    else snprintf(out, size, "%.10s %.2s:%.2s", version, version + 11, version + 13);
}

cJSON *update_release(void) {
    char path[600];
    char *text = file_read_all(update_path(path, sizeof path, "release"));
    char *json = text ? strchr(text, '\n') : NULL; // après la signature
    cJSON *release = json ? cJSON_Parse(json) : NULL;
    free(text);
    return release;
}

int update_state(void) {
    char current[UPDATE_VERSION_SIZE];
    update_current(current);
    cJSON *release = update_release();
    const char *version = json_text(release, "version");
    int state = UPDATE_AVAILABLE;
    if (!version[0] || !strcmp(version, current)) state = UPDATE_NONE;
    else if (update_has("ready")) state = UPDATE_READY;
    cJSON_Delete(release);
    return state;
}

int update_busy(void) {
    char path[600];
    int fd = open(update_path(path, sizeof path, "lock"), O_RDWR | O_CLOEXEC);
    if (fd < 0) return 0;
    int busy = flock(fd, LOCK_EX | LOCK_NB) != 0;
    close(fd);
    return busy;
}

void update_status(char *out, size_t size) {
    char path[600];
    first_line(update_path(path, sizeof path, "status"), out, size);
}
