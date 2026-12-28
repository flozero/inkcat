#define _GNU_SOURCE // nftw
#include "storage.h"
#include "lang.h"

#include <ftw.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/statvfs.h>

int storage_space(const char *path, long long *total, long long *free) {
    struct statvfs v;
    if (statvfs(path, &v) < 0) return -1;
    *total = (long long)v.f_blocks * (long long)v.f_frsize;
    *free = (long long)v.f_bavail * (long long)v.f_frsize;
    return 0;
}

static long long sum; // nftw n'a pas d'argument pour l'appelant

static int add(const char *path, const struct stat *st, int flag, struct FTW *ftw) {
    (void)path, (void)ftw;
    if (flag == FTW_F && S_ISREG(st->st_mode)) sum += st->st_size;
    return 0;
}

long long storage_folder_size(const char *path) {
    sum = 0;
    nftw(path, add, 16, FTW_PHYS);
    return sum;
}

void storage_text(long long bytes, char *out, int size) {
    if (bytes < 1024) snprintf(out, size, tr("%lld B"), bytes);
    else if (bytes < 1024 * 1024) snprintf(out, size, tr("%.0f KB"), bytes / 1024.0);
    else if (bytes < 1024LL * 1024 * 1024) snprintf(out, size, tr("%.1f MB"), bytes / (1024.0 * 1024));
    else snprintf(out, size, tr("%.1f GB"), bytes / (1024.0 * 1024 * 1024));
}
