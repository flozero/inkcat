#include "events.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "alarm.h"
#include "clock.h"
#include "json_file.h"
#include "lang.h"
#include "paths.h"
#include "status.h"
#include "timing.h"

#define DAY_S 86400
#define SNOOZE_S 600

static struct event events[EVENTS_MAX];
static int count;
static struct stat seen; // le fichier dont vient events

static const char *file(void) {
    static char path[600];
    char folder[512];
    if (!path[0]) snprintf(path, sizeof path, "%s/events.json", path_data(folder, sizeof folder, "calendar"));
    return path;
}

// Le jour de l'événement à minutes depuis minuit, en secondes depuis 1970.
static time_t at(const struct event *e, int minutes) {
    struct tm t = {.tm_year = e->year - 1900, .tm_mon = e->month - 1, .tm_mday = e->day, .tm_min = minutes, .tm_isdst = -1};
    return mktime(&t);
}

static int by_time(const void *a, const void *b) {
    const struct event *x = a, *y = b;
    if (x->year != y->year) return x->year - y->year;
    if (x->month != y->month) return x->month - y->month;
    if (x->day != y->day) return x->day - y->day;
    return x->minutes - y->minutes; // toute la journée d'abord
}

int events_read(const struct event **list) {
    if (list) *list = events;
    struct stat now;
    if (stat(file(), &now) < 0) memset(&now, 0, sizeof now);
    if (now.st_ino == seen.st_ino && now.st_mtime == seen.st_mtime && now.st_size == seen.st_size) return count;
    seen = now;
    count = 0;
    cJSON *json = json_read(file());
    const cJSON *item;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(json, "events")) {
        if (count == EVENTS_MAX) break;
        struct event e = {.minutes = EVENT_ALL_DAY, .remind = EVENT_NO_REMINDER, .ring = (long long)json_number(item, "ring")};
        int hour, minute;
        snprintf(e.title, sizeof e.title, "%s", json_text(item, "title"));
        if (sscanf(json_text(item, "date"), "%4d-%2d-%2d", &e.year, &e.month, &e.day) != 3) continue;
        if (e.month < 1 || e.month > 12 || e.day < 1 || e.day > 31) continue;
        if (sscanf(json_text(item, "time"), "%2d:%2d", &hour, &minute) == 2) e.minutes = (hour * 60 + minute) % (24 * 60);
        if (cJSON_HasObjectItem(item, "remind")) e.remind = (int)json_number(item, "remind");
        events[count++] = e;
    }
    cJSON_Delete(json);
    qsort(events, (size_t)count, sizeof *events, by_time);
    return count;
}

static int save(void) {
    qsort(events, (size_t)count, sizeof *events, by_time);
    cJSON *json = cJSON_CreateObject(), *list = cJSON_AddArrayToObject(json, "events");
    for (int i = 0; i < count; i++) {
        const struct event *e = &events[i];
        char text[32];
        cJSON *item = cJSON_CreateObject();
        cJSON_AddItemToArray(list, item);
        cJSON_AddStringToObject(item, "title", e->title);
        snprintf(text, sizeof text, "%04d-%02d-%02d", e->year, e->month, e->day);
        cJSON_AddStringToObject(item, "date", text);
        snprintf(text, sizeof text, "%02d:%02d", e->minutes / 60, e->minutes % 60);
        if (e->minutes != EVENT_ALL_DAY) cJSON_AddStringToObject(item, "time", text);
        if (e->remind != EVENT_NO_REMINDER) cJSON_AddNumberToObject(item, "remind", e->remind);
        if (e->ring) cJSON_AddNumberToObject(item, "ring", (double)e->ring);
    }
    int result = json_write(file(), json);
    if (stat(file(), &seen) < 0) memset(&seen, 0, sizeof seen);
    return result;
}

static void set_ring(struct event *e) {
    e->ring = 0;
    if (e->remind == EVENT_NO_REMINDER) return;
    e->ring = at(e, e->minutes == EVENT_ALL_DAY ? EVENT_MORNING : e->minutes) - e->remind * 60LL;
    if (e->ring <= time(NULL)) e->ring = 0; // déjà passé
}

int events_put(int index, const struct event *event) {
    events_read(NULL);
    if (index < 0 && count == EVENTS_MAX) { // plein : le plus vieux s'en va
        memmove(events, events + 1, (size_t)--count * sizeof *events);
    }
    struct event e = *event;
    set_ring(&e);
    events[index < 0 ? count++ : index] = e;
    return save();
}

void events_zone_changed(void) {
    if (!events_read(NULL)) return;
    for (int i = 0; i < count; i++) set_ring(&events[i]);
    save();
}

int events_remove(int index) {
    events_read(NULL);
    if (index < 0 || index >= count) return -1;
    memmove(&events[index], &events[index + 1], (size_t)(--count - index) * sizeof *events);
    return save();
}

// ---------------------------------------------------------------------------
// Le prochain
// ---------------------------------------------------------------------------

// Combien de jours d'ici à l'événement : 0 aujourd'hui, 1 demain, moins de 0 : passé.
static int days_until(const struct event *e) {
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    struct event today = {.year = t.tm_year + 1900, .month = t.tm_mon + 1, .day = t.tm_mday};
    double seconds = difftime(at(e, 12 * 60), at(&today, 12 * 60));
    return (int)((seconds + (seconds < 0 ? -DAY_S / 2 : DAY_S / 2)) / DAY_S); // au plus près : un changement d'heure compte 23 ou 25 h
}

const struct event *events_next(int days) {
    events_read(NULL);
    for (int i = 0; i < count; i++) {
        int until = days_until(&events[i]);
        if (until < 0 || until >= days) continue;
        if (events[i].minutes != EVENT_ALL_DAY && at(&events[i], events[i].minutes) + 3600 < time(NULL)) continue;
        return &events[i];
    }
    return NULL;
}

void event_time(const struct event *e, char *out, size_t size) {
    if (e->minutes == EVENT_ALL_DAY) snprintf(out, size, "%s", tr("All day"));
    else clock_text(e->minutes / 60, e->minutes % 60, out, size);
}

void event_when(const struct event *e, char *out, size_t size) {
    int until = days_until(e);
    char day[64], clock[CLOCK_TEXT];
    if (until == 0) snprintf(day, sizeof day, "%s", tr("Today"));
    else if (until == 1) snprintf(day, sizeof day, "%s", tr("Tomorrow"));
    else status_day(e->year, e->month, e->day, until < 0 || until > 6, day, sizeof day);
    if (e->minutes == EVENT_ALL_DAY) snprintf(out, size, "%s", day);
    else snprintf(out, size, "%s, %s", day, clock_text(e->minutes / 60, e->minutes % 60, clock, sizeof clock));
}

// ---------------------------------------------------------------------------
// Les rappels
// ---------------------------------------------------------------------------

// Celui qui sonne en premier, -1 si aucun.
static int first_ring(void) {
    events_read(NULL);
    int first = -1;
    for (int i = 0; i < count; i++) {
        if (events[i].ring && (first < 0 || events[i].ring < events[first].ring)) first = i;
    }
    return first;
}

long events_left_ms(void) {
    int first = first_ring();
    if (first < 0) return -1;
    long long left = events[first].ring * 1000 - clock_ms();
    if (left > DAY_S * 1000LL) left = DAY_S * 1000LL; // un long de la liseuse : 24 jours au plus
    return left > 0 ? (long)left : 0;
}

int events_ring(void) {
    int rang = 0;
    while (events_left_ms() == 0) {
        int i = first_ring();
        struct event e = events[i];
        events[i].ring = 0; // avant de sonner : une seule fois
        save();
        if (days_until(&e) < 0) continue; // passé, la liseuse était éteinte
        char when[96];
        event_when(&e, when, sizeof when);
        if (alarm_window(e.title, when, tr("+10 min"))) {
            events_read(NULL); // l'app Calendar a pu changer la liste
            for (int k = 0; k < count; k++) {
                if (strcmp(events[k].title, e.title) || by_time(&events[k], &e)) continue;
                events[k].ring = time(NULL) + SNOOZE_S;
                save();
                break;
            }
        }
        rang = 1;
    }
    return rang;
}
