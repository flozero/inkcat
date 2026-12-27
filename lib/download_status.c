#include "download_status.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// Une ligne du fichier, sans son retour à la ligne.
static void line(FILE *f, char *out, int size) {
    if (!fgets(out, size, f)) out[0] = 0;
    out[strcspn(out, "\n")] = 0;
}

int download_status_read(const char *flag, struct download_status *s) {
    memset(s, 0, sizeof *s);
    FILE *f = fopen(flag, "r");
    if (!f) return 0;
    int pid = 0, ok = fscanf(f, "%d %d %d %d\n", &pid, &s->percent, &s->left, &s->total) == 4;
    line(f, s->source, sizeof s->source);
    line(f, s->series, sizeof s->series);
    line(f, s->chapter, sizeof s->chapter);
    line(f, s->title, sizeof s->title);
    line(f, s->name, sizeof s->name);
    fclose(f);
    return ok && pid > 0 && kill(pid, 0) == 0; // arrêté net : le fichier reste, pas le programme
}

int download_status(struct download_status *s) {
    return download_status_read(DOWNLOAD_FLAG, s) || download_status_read(DOWNLOAD_MEDIA_FLAG, s);
}

static int fresh(const char *flag) {
    struct stat st;
    return stat(flag, &st) == 0 && labs((long)(time(NULL) - st.st_mtime)) < 60;
}

int download_active(void) {
    return fresh(DOWNLOAD_FLAG) || fresh(DOWNLOAD_MEDIA_FLAG);
}

void download_status_write(const char *flag, const struct download_status *s) {
    char part[100];
    snprintf(part, sizeof part, "%s.part", flag);
    FILE *f = fopen(part, "w");
    if (!f) return;
    fprintf(f, "%d %d %d %d\n%s\n%s\n%s\n%s\n%s\n", (int)getpid(), s->percent, s->left, s->total, s->source, s->series,
            s->chapter, s->title, s->name);
    if (fclose(f) == 0) rename(part, flag); // jamais lu à moitié
}

int download_status_whole(const struct download_status *s) {
    return s->total ? ((s->total - s->left) * 100 + s->percent) / s->total : 0;
}
