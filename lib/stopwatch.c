#include "stopwatch.h"

#include <stdio.h>
#include <string.h>

#include "json_file.h"
#include "paths.h"
#include "timing.h"

static char *file(char *out, size_t size) {
    char folder[512];
    snprintf(out, size, "%s/stopwatch.json", path_data(folder, sizeof folder, "timer"));
    return out;
}

// Un temps du fichier, en ms (0 s'il n'a pas de sens).
static long long valid(double ms) {
    return ms > 0 && ms < 1e15 ? (long long)ms : 0;
}

void stopwatch_read(struct stopwatch *s) {
    memset(s, 0, sizeof *s);
    char path[600];
    cJSON *json = json_read(file(path, sizeof path));
    s->start = valid(json_number(json, "start"));
    s->before = valid(json_number(json, "before"));
    const cJSON *lap;
    cJSON_ArrayForEach(lap, cJSON_GetObjectItemCaseSensitive(json, "laps")) {
        if (s->count < STOPWATCH_LAPS && cJSON_IsNumber(lap)) s->laps[s->count++] = valid(lap->valuedouble);
    }
    cJSON_Delete(json);
}

void stopwatch_write(const struct stopwatch *s) {
    cJSON *json = cJSON_CreateObject();
    cJSON_AddNumberToObject(json, "start", (double)s->start);
    cJSON_AddNumberToObject(json, "before", (double)s->before);
    cJSON *laps = cJSON_AddArrayToObject(json, "laps");
    for (int i = 0; i < s->count; i++) cJSON_AddItemToArray(laps, cJSON_CreateNumber((double)s->laps[i]));
    char path[600];
    if (json_write(file(path, sizeof path), json) != 0) perror(path);
}

long long stopwatch_ms(const struct stopwatch *s) {
    long long running = s->start ? clock_ms() - s->start : 0;
    return s->before + (running > 0 ? running : 0); // l'horloge a reculé : pas de temps négatif
}
