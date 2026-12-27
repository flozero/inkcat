#include "paths.h"

#include <libgen.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const char *path_root(void) {
    static char root[PATH_MAX];
    if (root[0]) return root;
    char exe[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n < 0) {
        snprintf(root, sizeof root, "."); // sans /proc : le dossier courant
        return root;
    }
    exe[n] = 0;
    snprintf(root, sizeof root, "%s", dirname(dirname(exe))); // bin/app → bin → la racine
    return root;
}

char *path_join(char *out, size_t size, const char *folder, const char *name) {
    snprintf(out, size, "%s/%s/%s", path_root(), folder, name);
    return out;
}

char *path_data(char *out, size_t size, const char *app) {
    char data[PATH_MAX + 8];
    snprintf(data, sizeof data, "%s/data", path_root());
    mkdir(data, 0755); // déjà là : pas grave
    snprintf(out, size, "%s/%s", data, app);
    mkdir(out, 0755);
    return out;
}
