#include "countdown.h"

#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "bluetooth.h"
#include "json_file.h"
#include "paths.h"
#include "pcm_out.h"
#include "power.h"
#include "sleep.h"
#include "status.h"
#include "status_bar.h"
#include "timing.h"
#include "ui.h"

#define DAY_S 86400
#define DEFAULT_S 600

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
    if (minutes < 60) snprintf(out, size, "%ld min", minutes);
    else snprintf(out, size, "%ld h %02ld", minutes / 60, minutes % 60);
}

// ---------------------------------------------------------------------------
// « Time's up »
// ---------------------------------------------------------------------------

#define BLINK_MS 60000
#define BLINK_PERIOD_MS 2000
#define BLINK_STEP 40 // de combien la lumière bouge, sur 100
#define SNOOZE_S 300

#define BEEP_HZ 22050
#define BEEPS 10 // une série de trois bips toutes les 2 s

// Trois bips courts, puis du silence : deux secondes.
static void beep_samples(int16_t *out) {
    memset(out, 0, 2 * BEEP_HZ * sizeof *out);
    int length = BEEP_HZ * 12 / 100, every = BEEP_HZ / 4;
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < length; k++) {
            double shape = sin(M_PI * k / length); // monte et descend : sans claquement
            out[i * every + k] = (int16_t)(8000 * shape * sin(2 * M_PI * 880 * k / BEEP_HZ));
        }
    }
}

// Les bips, dans un processus à part (écrire du son bloque). Rend son pid, -1 sans casque, ou si du son joue déjà
// (un livre audio, même dans l'app derrière celle-ci).
static pid_t beep_start(void) {
    char name[64];
    if (!bt_connected(name, sizeof name) || power_running("gst-launch-1.0")) return -1;
    pid_t pid = fork();
    if (pid != 0) return pid;
    signal(SIGTERM, SIG_DFL); // pas le gestionnaire de l'app
    static int16_t sound[2 * BEEP_HZ];
    beep_samples(sound);
    struct pcm_out out;
    if (pcm_open(&out, BEEP_HZ, 1) < 0) _exit(1);
    for (int i = 0; i < BEEPS && pcm_write(&out, sound, sizeof sound) == 0; i++) {}
    pcm_close(&out, 1);
    _exit(0);
}

// L'app arrêtée pendant que la lumière clignote : la lumière d'abord, puis le signal suit son cours (comme lib/power).
static volatile sig_atomic_t caught;

static void on_signal(int sig) {
    caught = sig;
}

// La lumière ms après le début : de base à BLINK_STEP plus haut (ou plus bas si elle est déjà forte), et retour.
static int blink_level(int base, long ms) {
    double part = (1 - cos(2 * M_PI * ms / BLINK_PERIOD_MS)) / 2;
    return base + (int)lround((base > 100 - BLINK_STEP ? -BLINK_STEP : BLINK_STEP) * part);
}

// La fenêtre : la durée, et l'heure de fin si elle sonne en retard (la liseuse était éteinte).
static void draw_window(struct ui_rect box, const struct countdown *c, struct ui_rect buttons[2]) {
    ui_modal(box);
    char duration[32], text[64];
    minutes_text(duration, sizeof duration, c->total / 60);
    snprintf(text, sizeof text, "%s timer", duration);
    if (clock_ms() - c->end > 60000) {
        time_t end = (time_t)(c->end / 1000);
        struct tm t;
        localtime_r(&end, &t);
        snprintf(text, sizeof text, "%s timer, ended at %02d:%02d", duration, t.tm_hour, t.tm_min);
    }
    ui_modal_header(box, "Time's up", text, 0);
    int width = (box.w - 2 * UI_PAD - UI_GAP) / 2, top = box.y + box.h - UI_PAD - UI_BUTTON_HEIGHT;
    buttons[0] = (struct ui_rect){box.x + UI_PAD, top, width, UI_BUTTON_HEIGHT};
    buttons[1] = (struct ui_rect){box.x + UI_PAD + width + UI_GAP, top, width, UI_BUTTON_HEIGHT};
    ui_button(buttons[0], "+5 min", UI_PLAIN);
    ui_button(buttons[1], "Stop", UI_FILLED);
}

int countdown_ring(void) {
    if (countdown_left_ms() != 0) return 0;
    struct countdown done = countdown_read();
    countdown_cancel(); // avant de sonner : une seule fois
    fprintf(stderr, "timer: time's up (%ld s)\n", done.total);

    int height = UI_PAD + UI_TEXT_TITLE + 8 + UI_TEXT_SMALL + UI_PAD + UI_BUTTON_HEIGHT + UI_PAD;
    struct ui_rect box = {UI_MODAL_SIDE, (screen.height - height) / 2, UI_MODAL_WIDTH, height}, buttons[2];
    struct ui_rect area = {box.x, box.y, box.w + UI_SHADOW, box.h + UI_SHADOW};
    int bar = status_bar_hold(1);
    uint32_t *under = ui_save(area);
    draw_window(box, &done, buttons);
    ui_show(area);
    sleep_activity(); // la veille automatique repart d'ici

    // Un livre audio continue (tick : la piste suivante) ; mais après une veille, l'app ne redessine pas sur la fenêtre.
    const struct sleep_widget *widget = sleep_set_widget(NULL);
    struct sleep_widget quiet = {0};
    if (widget) {
        quiet = *widget, quiet.woke = NULL;
        sleep_set_widget(&quiet);
    }

    pid_t beep = beep_start();
    static const int signals[3] = {SIGTERM, SIGINT, SIGHUP};
    struct sigaction previous[3], stop = {.sa_handler = on_signal};
    caught = 0;
    for (int i = 0; i < 3; i++) sigaction(signals[i], &stop, &previous[i]);
    int light = light_brightness(), blinking = 1, answer = -1;
    long start = now_ms();
    while (answer < 0 && !caught) {
        long ms = now_ms() - start;
        if (blinking) {
            blinking = ms < BLINK_MS;
            light_set_brightness(blinking ? blink_level(light, ms) : light);
        }
        if (widget && widget->tick) widget->tick();
        struct ui_event e;
        if (ui_wait(&e, blinking ? 100 : 500) != UI_TAP) continue;
        for (int i = 0; i < 2; i++) {
            if (ui_inside(buttons[i], e.x, e.y)) answer = i;
        }
    }
    if (blinking) light_set_brightness(light);
    if (beep > 0) {
        kill(beep, SIGTERM);
        waitpid(beep, NULL, 0);
    }
    for (int i = 0; i < 3; i++) sigaction(signals[i], &previous[i], NULL);
    if (caught) raise(caught);

    if (answer == 0) countdown_start(SNOOZE_S);
    sleep_set_widget(widget);
    ui_restore(area, under);
    free(under);
    status_bar_hold(bar);
    if (widget && widget->woke) { // la piste a pu changer, le son s'arrêter
        widget->woke();
        area = (struct ui_rect){0, 0, screen.width, screen.height};
    }
    ui_show(area);
    ui_flush_input();
    return 1;
}
