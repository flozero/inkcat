#include "forecast.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "cJSON.h"
#include "net.h"
#include "paths.h"
#include "json_file.h"

#define COPY(field, value) snprintf(field, sizeof field, "%s", value)

static char *data_file(char *out, size_t size, const char *name) {
    char dir[512];
    snprintf(out, size, "%s/%s", path_data(dir, sizeof dir, "meteo"), name);
    return out;
}

// Écrit à côté puis renomme : jamais un fichier à moitié écrit.
static void write_file(const char *path, const char *text) {
    char temporary[600];
    snprintf(temporary, sizeof temporary, "%s.tmp", path);
    FILE *f = fopen(temporary, "wb");
    if (!f) return;
    int ok = fputs(text, f) >= 0;
    if (fclose(f) == 0 && ok) rename(temporary, path);
    else remove(temporary);
}

static double number(const cJSON *object, const char *name) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, name);
    return cJSON_IsNumber(item) ? item->valuedouble : 0;
}

// Un nombre arrondi : la i-ème valeur du tableau name de object.
static int at(const cJSON *object, const char *name, int i) {
    const cJSON *item = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(object, name), i);
    return cJSON_IsNumber(item) ? (int)lround(item->valuedouble) : 0;
}

static const char *text_at(const cJSON *object, const char *name, int i) {
    const cJSON *item = cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(object, name), i);
    return cJSON_IsString(item) ? item->valuestring : "";
}

// ---------------------------------------------------------------------------
// La ville
// ---------------------------------------------------------------------------

int place_load(struct place *p) {
    char path[600];
    cJSON *root = json_read(data_file(path, sizeof path, "place.json"));
    if (!root) return 0;
    COPY(p->name, json_text(root, "name"));
    COPY(p->region, json_text(root, "region"));
    p->latitude = number(root, "latitude");
    p->longitude = number(root, "longitude");
    cJSON_Delete(root);
    return p->name[0] != 0;
}

void place_save(const struct place *p) {
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "name", p->name);
    cJSON_AddStringToObject(root, "region", p->region);
    cJSON_AddNumberToObject(root, "latitude", p->latitude);
    cJSON_AddNumberToObject(root, "longitude", p->longitude);
    char *json = cJSON_Print(root);
    char path[600];
    if (json) write_file(data_file(path, sizeof path, "place.json"), json);
    free(json);
    cJSON_Delete(root);
}

// name pour une adresse : les lettres et chiffres tels quels, le reste en %XX (UTF-8 compris).
static void url_encode(char *out, size_t size, const char *name) {
    size_t n = 0;
    for (const unsigned char *c = (const unsigned char *)name; *c && n + 4 < size; c++) {
        if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '-') {
            out[n++] = *c;
        } else {
            n += snprintf(out + n, size - n, "%%%02X", *c);
        }
    }
    out[n] = 0;
}

int place_search(const char *name, struct place *results, int max) {
    char query[300], url[512];
    url_encode(query, sizeof query, name);
    snprintf(url, sizeof url, "https://geocoding-api.open-meteo.com/v1/search?name=%s&count=%d&language=en&format=json",
             query, max);
    struct net_response r = {0};
    int ok = net_get(url, 1 << 20, &r) == 0 && r.status == 200;
    cJSON *root = ok ? cJSON_Parse(r.body) : NULL;
    net_free(&r);
    if (!root) return -1;
    int count = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, "results")) {
        if (count == max) break;
        struct place *p = &results[count++];
        COPY(p->name, json_text(item, "name"));
        // « Ontario, Canada » : la région et le pays, s'ils sont là.
        const char *admin = json_text(item, "admin1"), *country = json_text(item, "country");
        snprintf(p->region, sizeof p->region, "%s%s%s", admin, admin[0] && country[0] ? ", " : "", country);
        p->latitude = number(item, "latitude");
        p->longitude = number(item, "longitude");
    }
    cJSON_Delete(root);
    return count;
}

int place_default(struct place *p) {
    char zone[256];
    ssize_t n = readlink("/etc/localtime", zone, sizeof zone - 1);
    if (n <= 0) return 0;
    zone[n] = 0;
    // « …/America/Toronto » → « Toronto », « New_York » → « New York ».
    char *city = strrchr(zone, '/');
    city = city ? city + 1 : zone;
    for (char *c = city; *c; c++) *c = *c == '_' ? ' ' : *c;
    int found = city[0] ? place_search(city, p, 1) : 0;
    if (found == 1) place_save(p);
    return found;
}

// ---------------------------------------------------------------------------
// Les prévisions
// ---------------------------------------------------------------------------

// La réponse d'Open-Meteo, lue dans f. 1 si elle a ce qu'il faut.
static int parse(const char *json, struct forecast *f) {
    cJSON *root = cJSON_Parse(json);
    if (!root) return 0;
    const cJSON *now = cJSON_GetObjectItemCaseSensitive(root, "current");
    const cJSON *hourly = cJSON_GetObjectItemCaseSensitive(root, "hourly");
    const cJSON *daily = cJSON_GetObjectItemCaseSensitive(root, "daily");
    int ok = now && hourly && daily;
    if (ok) {
        f->utc_offset = (int)number(root, "utc_offset_seconds");
        f->temperature = (int)lround(number(now, "temperature_2m"));
        f->feels_like = (int)lround(number(now, "apparent_temperature"));
        f->code = (int)number(now, "weather_code");
        f->wind = (int)lround(number(now, "wind_speed_10m"));
        f->rain = (int)lround(number(now, "precipitation_probability"));
        f->day = (int)number(now, "is_day");
        int hours = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(hourly, "time"));
        f->hour_count = hours < HOURS_MAX ? hours : HOURS_MAX;
        for (int i = 0; i < f->hour_count; i++) {
            struct hour *h = &f->hours[i];
            COPY(h->time, text_at(hourly, "time", i));
            h->temperature = at(hourly, "temperature_2m", i);
            h->code = at(hourly, "weather_code", i);
            h->day = at(hourly, "is_day", i);
        }
        int days = cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(daily, "time"));
        f->day_count = days < DAYS_MAX ? days : DAYS_MAX;
        for (int i = 0; i < f->day_count; i++) {
            struct day *d = &f->days[i];
            COPY(d->date, text_at(daily, "time", i));
            d->low = at(daily, "temperature_2m_min", i);
            d->high = at(daily, "temperature_2m_max", i);
            d->code = at(daily, "weather_code", i);
            d->rain = at(daily, "precipitation_probability_max", i);
        }
    }
    cJSON_Delete(root);
    return ok;
}

int forecast_load(struct forecast *f) {
    char path[600];
    data_file(path, sizeof path, "forecast.json");
    char *data = file_read_all(path);
    int ok = data && parse(data, f);
    free(data);
    struct stat s;
    f->updated = ok && stat(path, &s) == 0 ? s.st_mtime : 0;
    return ok && f->updated;
}

int forecast_fetch(const struct place *p, struct forecast *f) {
    char url[700];
    snprintf(url, sizeof url,
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,apparent_temperature,weather_code,wind_speed_10m,precipitation_probability,is_day"
             "&hourly=temperature_2m,weather_code,is_day&forecast_hours=%d"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max&forecast_days=%d"
             "&timezone=auto",
             p->latitude, p->longitude, HOURS_MAX, DAYS_MAX);
    struct net_response r = {0};
    struct forecast fresh = {0};
    int ok = net_get(url, 1 << 20, &r) == 0 && r.status == 200 && parse(r.body, &fresh);
    if (ok) {
        char path[600];
        write_file(data_file(path, sizeof path, "forecast.json"), r.body);
        fresh.updated = time(NULL);
        *f = fresh;
    } else {
        fprintf(stderr, "meteo : %s (%d)\n", net_error(), r.status);
    }
    net_free(&r);
    return ok;
}

void forecast_forget(void) {
    char path[600];
    remove(data_file(path, sizeof path, "forecast.json"));
}

// Maintenant, à l'heure de la ville : « 2026-12-19T18:00 » (l'heure commencée).
static void city_now(const struct forecast *f, char *out, size_t size) {
    time_t now = time(NULL) + f->utc_offset;
    struct tm t;
    gmtime_r(&now, &t);
    snprintf(out, size, "%04d-%02d-%02dT%02d:00", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour);
}

int forecast_first_hour(const struct forecast *f) {
    char now[64];
    city_now(f, now, sizeof now);
    int i = 0;
    while (i < f->hour_count && strcmp(f->hours[i].time, now) < 0) i++;
    return i;
}

int forecast_first_day(const struct forecast *f) {
    char now[64];
    city_now(f, now, sizeof now);
    now[10] = 0; // la date seulement
    int i = 0;
    while (i < f->day_count && strcmp(f->days[i].date, now) < 0) i++;
    return i;
}
