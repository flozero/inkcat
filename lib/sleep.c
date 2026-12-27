#include "sleep.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "buttons.h"
#include "countdown.h"
#include "display.h"
#include "download_status.h"
#include "image.h"
#include "paths.h"
#include "power.h"
#include "settings.h"
#include "status.h"
#include "status_bar.h"
#include "stopwatch.h"
#include "timing.h"
#include "ui.h"
#include "weather.h"

#define SLEEP_AFTER_S 300  // 5 minutes sans rien toucher
#define SSH_RETRY_MS 60000 // une session ssh ouverte : on regarde de nouveau dans une minute
#define CAT_SCALE 14       // un point du chat = 14 × 14 pixels (net : un multiple entier)
#define CLOCK_SIZE 320     // l'heure, en grand
#define POWER_HOLD_MS 2000 // le bouton de marche tenu 2 s : le menu Restart / Power off
#define WEATHER_WAIT_MS 2000 // la météo vieille : on attend sa mise à jour au plus 2 s avant de dormir

// ---------------------------------------------------------------------------
// Le compte à rebours
// ---------------------------------------------------------------------------

static long last_activity; // now_ms du dernier geste (0 : pas encore commencé)
static const struct sleep_widget *widget; // la veille éveillée (lib/sleep.h), NULL : aucune
static int awake;      // la veille éveillée est à l'écran
static int awake_wake; // le bouton de marche pendant la veille éveillée : réveil

// Le délai, en millisecondes (-1 : jamais) : SLEEP_AFTER, sinon le réglage, lu une fois.
static long delay_ms(void) {
    static long delay = -2;
    if (delay != -2) return delay;
    long seconds = SLEEP_AFTER_S;
    cJSON *json = settings_read();
    cJSON *value = cJSON_GetObjectItem(json, "sleep_after");
    if (cJSON_IsNumber(value)) seconds = (long)value->valuedouble;
    cJSON_Delete(json);
    const char *env = getenv("SLEEP_AFTER");
    if (env && *env) seconds = atol(env);
    delay = seconds > 0 ? seconds * 1000 : -1;
    return delay;
}

void sleep_activity(void) {
    last_activity = now_ms();
}

long sleep_wait_ms(void) {
    // Le bouton de marche tenu : le menu arrive à POWER_HOLD_MS (aucun événement ne viendra d'ici là).
    long held = buttons_power_held_ms(), hold_left = -1;
    if (held > 0) hold_left = held >= POWER_HOLD_MS ? 0 : POWER_HOLD_MS - held;
    long delay = delay_ms();
    if (delay < 0) return hold_left;
    if (!last_activity) last_activity = now_ms();
    long left = last_activity + delay - now_ms();
    if (left < 0) left = 0;
    return hold_left >= 0 && hold_left < left ? hold_left : left;
}

static void draw_cat(void); // plus bas, avec l'écran de veille

// L'écran laissé sur la liseuse éteinte (l'encre reste) : le chat et « Off ».
static void draw_off(void) {
    struct ui_rect all = {0, 0, screen.width, screen.height};
    ui_fill(all, WHITE);
    const char *text = "Off";
    int size = CLOCK_SIZE / 2;
    ui_text((screen.width - ui_text_width(text, size, 1)) / 2, 320, text, size, 1, BLACK);
    draw_cat();
    ui_show(all);
    display_wait();
}

// Le menu de marche (le bouton tenu 2 s) : Cancel, Restart, Power off. Un toucher à côté, ou un bouton de
// page, annule. Comme ui_confirm, avec trois boutons.
static void power_menu(void) {
    power_log("power menu");
    int pad = UI_PAD, height = pad + UI_TEXT_TITLE + UI_PAD + UI_BUTTON_HEIGHT + pad;
    struct ui_rect box = {UI_MODAL_SIDE, (screen.height - height) / 2, UI_MODAL_WIDTH, height};
    struct ui_rect area = {box.x, box.y, box.w + UI_SHADOW, box.h + UI_SHADOW};
    display_wait();
    uint32_t *under = ui_save(area);
    ui_modal(box);
    ui_modal_header(box, "Power", NULL, 0);
    const char *labels[3] = {"Cancel", "Restart", "Power off"};
    struct ui_rect buttons[3];
    int width = (box.w - 2 * pad - 2 * UI_GAP) / 3, top = box.y + box.h - pad - UI_BUTTON_HEIGHT;
    for (int i = 0; i < 3; i++) {
        buttons[i] = (struct ui_rect){box.x + pad + i * (width + UI_GAP), top, width, UI_BUTTON_HEIGHT};
        ui_button(buttons[i], labels[i], i == 2 ? UI_FILLED : UI_PLAIN);
    }
    ui_show(area);

    int answer = -1;
    while (answer < 0) {
        struct ui_event e;
        ui_wait(&e, -1);
        if (e.type == UI_TAP) {
            answer = 0;
            for (int i = 0; i < 3; i++)
                if (ui_inside(buttons[i], e.x, e.y)) answer = i;
        } else if (e.type == UI_BUTTON && e.down) {
            answer = 0;
        }
    }
    if (answer == 0) {
        if (under) ui_restore(area, under);
        free(under);
        ui_show(area);
        power_log("power menu: cancel");
        sleep_activity();
        return;
    }
    free(under);
    power_log("power menu: %s", answer == 1 ? "restart" : "power off");
    if (answer == 1) {
        ui_message("Restarting…");
        display_wait();
    } else {
        draw_off();
    }
    sync();
    // Par init (comme Nickel) : les disques démontés proprement.
    if (system(answer == 1 ? "reboot" : "poweroff") != 0) power_log("power menu: the command failed");
    for (;;) pause(); // la liseuse s'arrête
}

int sleep_check(void) {
    if (awake) { // la veille éveillée attend elle-même (ui_wait) : le bouton de marche la réveille
        if (buttons_power()) awake_wake = 1;
        return 0;
    }
    if (buttons_power_held_ms() >= POWER_HOLD_MS) {
        buttons_power_long_done();
        power_menu();
        return 1;
    }
    if (buttons_power()) {
        // Un deuxième appui rapide : bin/rescue ramène à l'accueil (et nous arrête) ; pas de veille avant.
        if (buttons_power_again(600)) {
            power_log("double press on power: rescue goes home");
            return 0;
        }
        sleep_now("power button");
        return 1;
    }
    if (sleep_wait_ms() != 0) return 0;
    if (power_ssh_active()) {
        static int told;
        if (!told) power_log("idle, but an ssh session is open: no auto-sleep");
        told = 1;
        last_activity = now_ms() - delay_ms() + SSH_RETRY_MS;
        return 0;
    }
    if (download_active()) {
        last_activity = now_ms() - delay_ms() + SSH_RETRY_MS;
        return 0;
    }
    sleep_now("idle");
    return 1;
}

// ---------------------------------------------------------------------------
// L'écran de veille
// ---------------------------------------------------------------------------

static struct ui_rect clock_rect(void) {
    return (struct ui_rect){0, 200, screen.width, 480}; // l'heure et la date dessous
}

// L'heure en grand et la date ; rend l'heure dessinée (pour ne redessiner qu'au changement).
static void draw_clock(char *clock, int size) {
    char date[64];
    status_date(date, sizeof date, clock, size);
    struct ui_rect r = clock_rect();
    ui_fill(r, WHITE);
    ui_text_center((struct ui_rect){r.x, r.y, r.w, CLOCK_SIZE + 40}, clock, CLOCK_SIZE, 1, BLACK);
    ui_text_center((struct ui_rect){r.x, r.y + CLOCK_SIZE + 60, r.w, UI_TEXT_TITLE}, date, UI_TEXT_TITLE, 0, BLACK);
}

// Le chat (images/sleep-cat.png, un pixel par point), agrandi d'un nombre entier : chaque point reste net.
static void draw_cat(void) {
    char path[600];
    int w, h;
    uint8_t *rgb = image_load(path_join(path, sizeof path, "images", "sleep-cat.png"), &w, &h);
    if (!rgb) return; // sans le chat : l'heure seule
    int left = (screen.width - w * CAT_SCALE) / 2, top = screen.height - h * CAT_SCALE - 240;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const uint8_t *p = &rgb[(y * w + x) * 3];
            ui_fill((struct ui_rect){left + x * CAT_SCALE, top + y * CAT_SCALE, CAT_SCALE, CAT_SCALE}, RGB(p[0], p[1], p[2]));
        }
    }
    image_free(rgb);
    display_prepare(left, top, w * CAT_SCALE, h * CAT_SCALE); // la couleur, ou les gris, selon l'affichage
}

// La météo, sur une ligne entre la date et le chat : les dernières gardées, mises à jour d'abord si elles
// sont vieilles et le réseau là (au plus WEATHER_WAIT_MS ; pendant la veille, le wifi est coupé).
static void draw_weather(void) {
    if (app_hidden("meteo")) return;
    struct place p;
    struct forecast f;
    int have = weather_load(&p, &f);
    if (weather_refresh_start(have ? &f : NULL, 0) || weather_refreshing()) {
        long start = now_ms();
        if (weather_refresh_wait(WEATHER_WAIT_MS)) have = weather_load(&p, &f);
        power_log("weather refresh: %ld ms", now_ms() - start);
    }
    if (have) weather_draw_line((struct ui_rect){UI_MARGIN, 716, screen.width - 2 * UI_MARGIN, 96}, &p, &f);
}

// La minuterie et le chrono en marche, une ligne chacun, sous le chat (ou sous le widget).
static struct ui_rect running_rect(void) {
    return (struct ui_rect){UI_MARGIN, 1472, screen.width - 2 * UI_MARGIN, 2 * UI_TEXT_TITLE + UI_GAP / 2};
}

// Rend 1 si l'un des deux est en marche.
static int draw_running(void) {
    struct ui_rect r = running_rect(), line = {r.x, r.y, r.w, UI_TEXT_TITLE};
    long left = countdown_left_ms();
    struct stopwatch s;
    stopwatch_read(&s);
    ui_fill(r, WHITE);
    char duration[32], text[64];
    if (left > 0) {
        time_t end = time(NULL) + left / 1000;
        struct tm t;
        localtime_r(&end, &t);
        minutes_text(duration, sizeof duration, (left + 59999) / 60000);
        snprintf(text, sizeof text, "Timer: %s left, ends at %02d:%02d", duration, t.tm_hour, t.tm_min);
        ui_text_center(line, text, UI_TEXT, 1, BLACK);
        line.y += UI_TEXT_TITLE + UI_GAP / 2;
    }
    if (s.start) {
        minutes_text(duration, sizeof duration, (long)(stopwatch_ms(&s) / 60000));
        snprintf(text, sizeof text, "Stopwatch: %s", duration);
        ui_text_center(line, text, UI_TEXT, 1, BLACK);
    }
    return left > 0 || s.start;
}

const struct sleep_widget *sleep_set_widget(const struct sleep_widget *w) {
    const struct sleep_widget *before = widget;
    widget = w;
    return before;
}

int sleep_awake(void) {
    return awake;
}

#define WIDGET_RECT ((struct ui_rect){UI_MARGIN, 900, screen.width - 2 * UI_MARGIN, 440})

// La veille éveillée. Rend 1 au réveil (l'écran de l'app est revenu), 0 s'il faut finir en vraie veille
// (5 minutes sans son) : l'écran de l'app est remis en mémoire, sleep_now continue.
static int awake_sleep(const char *why) {
    power_log("awake sleep (%s): audio playing, nothing is cut", why);
    struct ui_rect all = {0, 0, screen.width, screen.height};
    display_wait();
    uint32_t *before = ui_save(all);
    status_bar_hold(1);
    int light = light_brightness();
    light_set_brightness(0);
    ui_fill(all, WHITE);
    char clock[16];
    draw_clock(clock, sizeof clock);
    draw_weather();
    widget->draw(WIDGET_RECT);
    draw_running();
    ui_show(all);
    awake = 1, awake_wake = 0;
    long silent_since = 0;
    int deep = 0;
    while (!awake_wake) {
        struct ui_event e;
        int type = ui_wait(&e, 500);
        if (awake_wake || countdown_left_ms() == 0) break; // la minuterie : sa fenêtre s'ouvre sur l'écran de l'app
        if (widget->tick) widget->tick();
        if (type == UI_TAP && ui_inside(WIDGET_RECT, e.x, e.y)) {
            widget->tap(e.x, e.y);
            widget->draw(WIDGET_RECT);
            ui_show(WIDGET_RECT);
        }
        char now[16], date[64];
        status_date(date, sizeof date, now, sizeof now);
        if (strcmp(now, clock)) { // une nouvelle minute : l'heure et le widget (le temps écoulé)
            draw_clock(clock, sizeof clock);
            widget->draw(WIDGET_RECT);
            ui_show(clock_rect());
            ui_show(WIDGET_RECT);
            if (draw_running()) ui_show(running_rect());
        }
        if (widget->active()) silent_since = 0;
        else if (!silent_since) silent_since = now_ms();
        else if (now_ms() - silent_since > SLEEP_AFTER_S * 1000L) deep = 1;
        if (deep) break;
    }
    awake = 0;
    light_set_brightness(light);
    if (before) ui_restore(all, before);
    free(before);
    status_bar_hold(0);
    if (deep) {
        power_log("awake sleep: no sound for 5 minutes, real sleep");
        return 0;
    }
    if (widget->woke) widget->woke();
    status_bar_redraw();
    ui_flush_input();
    display_refresh();
    sleep_activity();
    power_log("awake sleep: previous screen back");
    return 1;
}

void sleep_now(const char *why) {
    if (widget && widget->active() && awake_sleep(why)) return;
    power_log("going to sleep (%s)", why);
    struct ui_rect all = {0, 0, screen.width, screen.height};
    display_wait();
    uint32_t *before = ui_save(all); // l'écran de l'app, remis tel quel au réveil

    ui_fill(all, WHITE); // pas ui_clear : la barre d'état de l'app reste à elle
    char clock[16];
    draw_clock(clock, sizeof clock);
    draw_weather();
    draw_cat();
    draw_running();
    display_rest(ui_pressed); // la charge se vide ici, quand on ne lit plus
    display_wait();
    power_log("sleep screen shown");
    power_sleep_begin();

    for (;;) {
        if (countdown_left_ms() == 0) { // sa fenêtre s'ouvre au retour (ui_wait)
            power_log("woken by the timer");
            break;
        }
        int woken = power_wait();
        if (woken == POWER_BUTTON) {
            power_log("woken by a button");
            break;
        }
        if (woken == POWER_FAILED) {
            power_log("suspend failed: staying awake");
            break;
        }
        char now[16], date[64];
        status_date(date, sizeof date, now, sizeof now);
        if (strcmp(now, clock)) { // une nouvelle minute : l'heure seule, sans flash
            draw_clock(clock, sizeof clock);
            ui_show(clock_rect());
            if (draw_running()) ui_show(running_rect());
            display_wait();
            power_log("clock %s", clock);
        }
    }

    power_sleep_end();
    if (before) ui_restore(all, before);
    free(before);
    if (widget && widget->woke) widget->woke(); // l'app redessine (le son a pu s'arrêter : la puce coupée)
    status_bar_redraw(); // l'heure et le wifi de la barre, à jour
    ui_flush_input(); // le bouton du réveil et les touchers pendant la veille ne comptent pas
    display_refresh(); // sans la trace de l'horloge et du chat
    sleep_activity();
    power_log("previous screen back");
}
