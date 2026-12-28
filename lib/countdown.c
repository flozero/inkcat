#include "countdown.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "alarm.h"
#include "json_file.h"
#include "lang.h"
#include "paths.h"
#include "timing.h"

#define DAY_S 86400
#define DEFAULT_S 600
#define SNOOZE_S 300

// ---------------------------------------------------------------------------
// L'état
// ---------------------------------------------------------------------------

static struct countdown state;
static struct stat seen; // le fichier dont vient state

static const char *file(void) {
    static char path[600];
    char folder[512];
    if (!path[0]) snprintf(path, sizeof path, "%s/timer.json", path_data(folder, sizeof folder, "timer"));
    return path;
}

struct countdown countdown_read(void) {
    struct stat now;
    if (stat(file(), &now) < 0) memset(&now, 0, sizeof now);
    if (state.total && now.st_ino == seen.st_ino && now.st_mtime == seen.st_mtime && now.st_size == seen.st_size) return state;
    seen = now;
    cJSON *json = json_read(file());
    double total = json_number(json, "total"), end = json_number(json, "end"), left = json_number(json, "left");
    cJSON_Delete(json);
    state = (struct countdown){.total = DEFAULT_S};
    if (!(total >= 1 && total <= DAY_S)) return state;
    state.total = (long)total;
    if (end > 0 && end < 1e15) state.end = (long long)end;
    else if (left > 0 && left <= total * 1000) state.left = (long)left;
    return state;
}

static void save(struct countdown c) {
    cJSON *json = cJSON_CreateObject();
    cJSON_AddNumberToObject(json, "total", c.total);
    if (c.end) cJSON_AddNumberToObject(json, "end", (double)c.end);
    if (c.left) cJSON_AddNumberToObject(json, "left", c.left);
    if (json_write(file(), json) != 0) perror(file());
    if (stat(file(), &seen) < 0) memset(&seen, 0, sizeof seen);
    state = c;
}

void countdown_start(long seconds) {
    save((struct countdown){.total = seconds, .end = clock_ms() + seconds * 1000LL});
}

void countdown_pause(void) {
    long left = countdown_left_ms();
    if (left > 0) save((struct countdown){.total = state.total, .left = left});
}

void countdown_resume(void) {
    struct countdown c = countdown_read();
    if (c.left) save((struct countdown){.total = c.total, .end = clock_ms() + c.left});
}

void countdown_cancel(void) {
    save((struct countdown){.total = countdown_read().total});
}

long countdown_left_ms(void) {
    struct countdown c = countdown_read();
    if (!c.end) return -1;
    long long left = c.end - clock_ms();
    if (left > c.total * 1000LL) left = c.total * 1000LL; // l'horloge a reculé : jamais plus que la durée
    return left > 0 ? (long)left : 0;
}

void minutes_text(char *out, size_t size, long minutes) {
    if (minutes < 60) snprintf(out, size, tr("%ld min"), minutes);
    else snprintf(out, size, "%ld h %02ld", minutes / 60, minutes % 60);
}

int countdown_ring(void) {
    if (countdown_left_ms() != 0) return 0;
    struct countdown done = countdown_read();
    countdown_cancel(); // avant de sonner : une seule fois
    fprintf(stderr, "timer: time's up (%ld s)\n", done.total);
    char duration[32], text[64];
    minutes_text(duration, sizeof duration, done.total / 60);
    snprintf(text, sizeof text, tr("%s timer"), duration);
    if (clock_ms() - done.end > 60000) { // elle sonne en retard (la liseuse était éteinte) : l'heure de fin
        time_t end = (time_t)(done.end / 1000);
        struct tm t;
        localtime_r(&end, &t);
        snprintf(text, sizeof text, tr("%s timer, ended at %02d:%02d"), duration, t.tm_hour, t.tm_min);
    }
    if (alarm_window(tr("Time's up"), text, tr("+5 min"))) countdown_start(SNOOZE_S);
    return 1;
}
