#include "stats.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "json_file.h"
#include "paths.h"
#include "timing.h"

#define LONGEST_MS (5 * 60 * 1000)  // entre deux signes : au-delà, on ne lisait plus (la veille vient aussi à 5 min)
#define SAVE_MS (2 * 60 * 1000)     // ce qu'on peut perdre si la liseuse s'éteint d'un coup
#define ENOUGH 60                   // un jour compte à partir d'une minute

static const char *const names[STATS_KINDS] = {"manga", "book", "audio"};

static int kind;
static long last;          // le dernier signe
static long unsaved_ms;    // du temps de kind
static int unsaved_chapters;

static char *file_path(char *out, size_t size) {
    char dir[512];
    snprintf(out, size, "%s/stats.json", path_data(dir, sizeof dir, "system"));
    return out;
}

// Le nom du jour, ago jours avant aujourd'hui. À midi : un changement d'heure ne fait pas sauter de jour.
static void day_name(int ago, char *out, size_t size) {
    time_t now = time(NULL);
    struct tm t = *localtime(&now);
    t.tm_mday -= ago, t.tm_hour = 12, t.tm_isdst = -1;
    mktime(&t);
    strftime(out, size, "%Y-%m-%d", &t);
}

static void add(cJSON *day, const char *name, double value) {
    double before = json_number(day, name);
    cJSON_DeleteItemFromObjectCaseSensitive(day, name);
    cJSON_AddNumberToObject(day, name, before + value);
}

void stats_save(void) {
    int seconds = (int)(unsaved_ms / 1000);
    if (!seconds && !unsaved_chapters) return;
    char path[600], today[16];
    cJSON *root = json_read(file_path(path, sizeof path));
    if (!root) root = cJSON_CreateObject();
    day_name(0, today, sizeof today);
    cJSON *day = cJSON_GetObjectItemCaseSensitive(root, today);
    if (!day) day = cJSON_AddObjectToObject(root, today);
    add(day, names[kind], seconds);
    add(day, "chapters", unsaved_chapters);
    json_write(path, root);
    unsaved_ms -= seconds * 1000L;
    unsaved_chapters = 0;
}

void stats_start(int of) {
    static int registered;
    if (!registered) atexit(stats_save); // la maison de la barre d'état quitte par exit
    registered = 1;
    kind = of;
    last = now_ms();
}

void stats_active(void) {
    long now = now_ms(), passed = now - last;
    last = now;
    if (passed < LONGEST_MS) unsaved_ms += passed;
    if (unsaved_ms >= SAVE_MS) stats_save();
}

void stats_chapter(void) {
    unsaved_chapters++;
}

int stats_total(const struct stats_day *day) {
    return day->seconds[STATS_MANGA] + day->seconds[STATS_BOOK] + day->seconds[STATS_AUDIO];
}

// Le jour ago (0 : aujourd'hui) dans le fichier lu.
static struct stats_day read_day(const cJSON *root, int ago) {
    char name[16];
    day_name(ago, name, sizeof name);
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, name);
    struct stats_day day = {.chapters = (int)json_number(item, "chapters")};
    for (int k = 0; k < STATS_KINDS; k++) day.seconds[k] = (int)json_number(item, names[k]);
    return day;
}

static int is_read(const cJSON *root, int ago) {
    struct stats_day day = read_day(root, ago);
    return stats_total(&day) >= ENOUGH;
}

int stats_read(struct stats_day *days, int count) {
    char path[600];
    cJSON *root = json_read(file_path(path, sizeof path));
    for (int i = 0; i < count; i++) days[i] = read_day(root, count - 1 - i);
    int streak = is_read(root, 0);
    for (int ago = 1; is_read(root, ago); ago++) streak++;
    cJSON_Delete(root);
    return streak;
}
