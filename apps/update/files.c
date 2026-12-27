#define _GNU_SOURCE // nftw
#include "files.h"

#include <ftw.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <mbedtls/sha256.h>

int file_matches(const void *data, size_t size, const char *sha256) {
    unsigned char hash[32];
    char text[65];
    if (mbedtls_sha256(data, size, hash, 0) != 0) return 0;
    for (int i = 0; i < 32; i++) sprintf(text + 2 * i, "%02x", hash[i]);
    return !strcasecmp(text, sha256);
}

static void make_folders(const char *path) {
    char folder[1024];
    snprintf(folder, sizeof folder, "%s", path);
    for (char *slash = strchr(folder + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = 0;
        mkdir(folder, 0755); // déjà là : pas grave
        *slash = '/';
    }
}

int file_store(const char *path, const void *data, size_t size) {
    make_folders(path);
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    int ok = fwrite(data, 1, size, f) == size && fflush(f) == 0 && fsync(fileno(f)) == 0;
    if (fclose(f) != 0) ok = 0;
    if (ok) chmod(path, 0755); // sur la liseuse (vfat), tout est exécutable
    return ok ? 0 : -1;
}

static int remove_one(const char *path, const struct stat *st, int flag, struct FTW *ftw) {
    (void)st, (void)flag, (void)ftw;
    return remove(path);
}

void file_remove(const char *path) {
    nftw(path, remove_one, 16, FTW_DEPTH | FTW_PHYS);
}
