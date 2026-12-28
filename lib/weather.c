#include "weather.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "lang.h"
#include "settings.h"
#include "timing.h"
#include "weather_icons.h"
#include "wifi.h"

// ---------------------------------------------------------------------------
// L'unité
// ---------------------------------------------------------------------------

static int fahrenheit = -1; // -1 : pas encore lu

int weather_fahrenheit(void) {
    if (fahrenheit < 0) {
        cJSON *json = settings_read();
        const cJSON *unit = cJSON_GetObjectItemCaseSensitive(json, "temperature_unit");
        fahrenheit = cJSON_IsString(unit) && !strcmp(unit->valuestring, "F");
        cJSON_Delete(json);
    }
    return fahrenheit;
}

void weather_set_fahrenheit(int on) {
    fahrenheit = on != 0;
    settings_set_string("temperature_unit", on ? "F" : "C");
}

char *weather_degrees(char *out, size_t size, int celsius) {
    int value = celsius;
    if (weather_fahrenheit()) { // arrondi au plus près, des deux côtés de zéro
        int f10 = celsius * 18 + 320; // en dixièmes
        value = f10 >= 0 ? (f10 + 5) / 10 : -((-f10 + 5) / 10);
    }
    if (value < 0) snprintf(out, size, "−%d°", -value);
    else snprintf(out, size, "%d°", value);
    return out;
}

char *weather_age(char *out, size_t size, time_t updated) {
    long age = (long)(time(NULL) - updated);
    out[0] = 0;
    if (!updated || age < 3600) return out;
    if (age < 2 * 86400) snprintf(out, size, tr("%ld h ago"), age / 3600);
    else snprintf(out, size, tr("%ld d ago"), age / 86400);
    return out;
}

int weather_load(struct place *p, struct forecast *f) {
    memset(p, 0, sizeof *p);
    memset(f, 0, sizeof *f);
    if (!place_load(p)) return 0;
    if (!forecast_load(f)) {
        memset(f, 0, sizeof *f);
        return 0;
    }
    return 1;
}

// ---------------------------------------------------------------------------
// La mise à jour en fond
// ---------------------------------------------------------------------------

static pid_t child;        // le processus qui va chercher les prévisions (0 : aucun)
static time_t failed_at;   // le dernier essai raté
static int finished;       // une mise à jour a fini, pas encore dit par weather_refresh_poll

// Le réseau : sur la liseuse, le wifi connecté ; sur le PC, toujours (sauf WEATHER_OFFLINE=1).
static int online(void) {
    const char *offline = getenv("WEATHER_OFFLINE");
    if (offline && *offline == '1') return 0;
    if (access("/sys/power/state-extended", F_OK) != 0) return 1; // pas une Kobo
    return wifi_connected();
}

// Ce que fait le processus à part : la ville (celle du fuseau la première fois), puis les prévisions.
static void fetch(void) {
    struct place p;
    struct forecast f;
    int found = place_load(&p) ? 1 : place_default(&p);
    _exit(found == 1 && forecast_fetch(&p, &f) ? 0 : 1);
}

// Le processus a fini (status : sa sortie) : on retient s'il a réussi.
static int ended(int status) {
    child = 0;
    finished = 1;
    int ok = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (!ok) failed_at = time(NULL);
    printf("weather: refresh %s\n", ok ? "ok" : "failed");
    fflush(stdout);
    return ok;
}

int weather_refresh_start(const struct forecast *f, int force) {
    if (child) return 0;
    time_t now = time(NULL);
    if (!force && f && f->updated && now - f->updated < WEATHER_STALE) return 0;
    if (!force && failed_at && now - failed_at < WEATHER_RETRY) return 0;
    // Sans réseau : on regarde de nouveau dans une minute (wpa_cli n'est pas lancé à chaque geste).
    static time_t offline_at;
    if (!force && offline_at && now - offline_at < 60) return 0;
    offline_at = 0;
    if (!online()) {
        offline_at = now;
        return 0;
    }
    fflush(stdout);
    fflush(stderr);
    pid_t pid = fork();
    if (pid == 0) fetch();
    if (pid < 0) return 0;
    child = pid;
    printf("weather: refresh started\n");
    fflush(stdout);
    return 1;
}

int weather_refreshing(void) {
    return child != 0;
}

int weather_refresh_poll(void) {
    int status;
    if (child && waitpid(child, &status, WNOHANG) == child) ended(status);
    int done = finished;
    finished = 0;
    return done;
}

int weather_refresh_wait(int ms) {
    long end = now_ms() + ms;
    int status;
    while (child) {
        if (waitpid(child, &status, WNOHANG) == child) return ended(status);
        if (now_ms() >= end) {
            kill(child, SIGKILL);
            waitpid(child, &status, 0);
            printf("weather: refresh too slow, stopped\n");
            ended(status);
            return 0;
        }
        sleep_ms(20);
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Le choix de la ville
// ---------------------------------------------------------------------------

int weather_find_city(struct place *p) {
    char name[96] = "";
    if (!ui_keyboard(tr("City"), name, sizeof name) || !name[0]) return -1;
    ui_message(tr("Searching…"));
    struct place results[8];
    int count = place_search(name, results, 8);
    ui_message_hide();
    if (count <= 0) {
        ui_say(count < 0 ? tr("No connection") : tr("No city found"), 1500);
        return -1;
    }
    ui_clear();
    ui_title_bar(tr("Choose a city"), NULL);
    struct ui_rect rows[8];
    for (int i = 0; i < count; i++) {
        rows[i] = (struct ui_rect){UI_MARGIN, UI_BAR_HEIGHT + UI_GAP + i * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN,
                                   UI_ROW_HEIGHT};
        ui_row(rows[i], results[i].name, results[i].region[0] ? results[i].region : NULL);
    }
    ui_show((struct ui_rect){0, 0, screen.width, screen.height});
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_HOME) ui_go_home(); // l'écran d'avant se ferme aussi
        if (type == UI_HOME) return 0;
        if (type != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0;
        for (int i = 0; i < count; i++) {
            if (!ui_inside(rows[i], e.x, e.y)) continue;
            *p = results[i];
            return 1;
        }
    }
}

int weather_choose_city(struct place *p) {
    int chosen = weather_find_city(p);
    if (chosen != 1) return chosen;
    place_save(p);
    forecast_forget();
    return 1;
}

// ---------------------------------------------------------------------------
// Une ligne
// ---------------------------------------------------------------------------

void weather_draw_line(struct ui_rect r, const struct place *p, const struct forecast *f) {
    int size = UI_TEXT_TITLE, icon = r.h;
    char temperature[16], rest[256], high[16], low[16];
    weather_degrees(temperature, sizeof temperature, f->temperature);
    int today = forecast_first_day(f);
    if (today < f->day_count) {
        snprintf(rest, sizeof rest, "%s  ·  H %s  L %s  ·  %s", weather_condition(f->code),
                 weather_degrees(high, sizeof high, f->days[today].high),
                 weather_degrees(low, sizeof low, f->days[today].low), p->name);
    } else {
        snprintf(rest, sizeof rest, "%s  ·  %s", weather_condition(f->code), p->name);
    }
    int big = size * 2; // la température, plus grande
    int width = icon + UI_GAP + ui_text_width(temperature, big, 1) + UI_GAP + ui_text_width(rest, size, 0);
    int x = r.x + (r.w - width) / 2;
    if (x < r.x) x = r.x;
    weather_icon(x + icon / 2, r.y + r.h / 2, icon, f->code, f->day);
    x += icon + UI_GAP;
    ui_text(x, r.y + (r.h - big) / 2, temperature, big, 1, BLACK);
    x += ui_text_width(temperature, big, 1) + UI_GAP;
    ui_text_fit(x, r.y + (r.h - size) / 2, r.x + r.w - x, rest, size, 0, BLACK);
}
