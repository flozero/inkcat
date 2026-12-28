#include "clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "json_file.h"
#include "settings.h"

static int twelve = -1; // -1 : pas encore lu

// Le fichier du fuseau : là où le met Kobo, puis là où le met un PC. 1 s'il existe.
static int zone_known(const char *zone) {
    char path[160];
    if (!zone[0] || strstr(zone, "..")) return 0;
    snprintf(path, sizeof path, "/etc/zoneinfo/%s", zone);
    if (access(path, R_OK) == 0) return 1;
    snprintf(path, sizeof path, "/usr/share/zoneinfo/%s", zone);
    return access(path, R_OK) == 0;
}

static void apply(const char *zone) {
    char value[100];
    snprintf(value, sizeof value, ":%s", zone);
    setenv("TZ", value, 1);
    tzset();
}

void clock_zone_apply(void) {
    cJSON *json = settings_read();
    const char *zone = json_text(json, "timezone");
    if (zone_known(zone)) apply(zone);
    cJSON_Delete(json);
}

int clock_zone_set(const char *zone, const char *city) {
    // La liste de Kobo est plus vieille que celle d'Internet : Kiev y a encore son ancien nom.
    if (!strcmp(zone, "Europe/Kyiv") && !zone_known(zone)) zone = "Europe/Kiev";
    if (!zone_known(zone)) return -1;
    settings_set_string("timezone", zone);
    settings_set_string("timezone_city", city);
    apply(zone);
    return 0;
}

void clock_zone_city(char *out, size_t size) {
    cJSON *json = settings_read();
    snprintf(out, size, "%s", json_text(json, "timezone_city"));
    cJSON_Delete(json);
    if (out[0]) return;
    char zone[256];
    ssize_t n = readlink("/etc/localtime", zone, sizeof zone - 1);
    if (n <= 0) return;
    zone[n] = 0;
    // « …/America/Toronto » → « Toronto », « New_York » → « New York ».
    char *city = strrchr(zone, '/');
    snprintf(out, size, "%s", city ? city + 1 : zone);
    for (char *c = out; *c; c++) *c = *c == '_' ? ' ' : *c;
}

int clock_12(void) {
    if (twelve < 0) {
        cJSON *json = settings_read();
        twelve = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "clock_12"));
        cJSON_Delete(json);
    }
    return twelve;
}

void clock_set_12(int on) {
    twelve = on;
    settings_set_bool("clock_12", on);
}

char *clock_text(int hour, int minute, char *out, size_t size) {
    if (clock_12()) snprintf(out, size, "%d:%02d %s", hour % 12 ? hour % 12 : 12, minute, hour < 12 ? "AM" : "PM");
    else snprintf(out, size, "%02d:%02d", hour, minute);
    return out;
}

char *clock_text_at(time_t when, char *out, size_t size) {
    struct tm t;
    localtime_r(&when, &t);
    return clock_text(t.tm_hour, t.tm_min, out, size);
}
