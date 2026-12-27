#include "buttons.h"

#include <fcntl.h>
#include <poll.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "settings.h"
#include "timing.h"

// Sur la Libra Colour, comme dans KOReader : KEY_F23 recule, KEY_F24 avance (vérifié sur la liseuse).
#define KEY_BACK_PAGE KEY_F23
#define KEY_FORWARD_PAGE KEY_F24

static int fd = -1;
static int power_fd = -1;  // le bouton de marche, s'il n'est pas dans event0
static int power_pressed;  // appuyé puis relâché (un appui court), pas encore vu par buttons_power
static long power_down_ms; // tenu depuis (now_ms), 0 : relâché
static int power_long;     // tenu assez longtemps pour le menu : son relâché ne compte pas

// ---------------------------------------------------------------------------
// Le réglage partagé : data/system/settings.json, { "swap_buttons": true }
// ---------------------------------------------------------------------------

static int swapped;
static long read_mtime = -1; // la date du fichier lu (-1 : pas encore lu)

// Relit le fichier s'il a changé depuis la dernière lecture (un stat : rien de cher).
static void load(void) {
    char path[600];
    struct stat st;
    long mtime = stat(settings_path(path, sizeof path), &st) == 0 ? (long)st.st_mtime : 0;
    if (mtime == read_mtime) return;
    read_mtime = mtime;
    cJSON *json = settings_read();
    swapped = cJSON_IsTrue(cJSON_GetObjectItem(json, "swap_buttons"));
    cJSON_Delete(json);
}

int buttons_swapped(void) {
    load();
    return swapped;
}

void buttons_set_swapped(int on) {
    settings_set_bool("swap_buttons", on);
    swapped = on;
    char path[600];
    struct stat st;
    read_mtime = stat(settings_path(path, sizeof path), &st) == 0 ? (long)st.st_mtime : 0;
}

// 1 si ce périphérique a la touche KEY_POWER.
static int has_power_key(int device) {
    unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = {0};
    if (ioctl(device, EVIOCGBIT(EV_KEY, sizeof keys), keys) < 0) return 0;
    return (keys[KEY_POWER / (8 * sizeof(long))] >> (KEY_POWER % (8 * sizeof(long)))) & 1;
}

// Le bouton de marche : dans event0, ou dans un autre périphérique (le PMIC, sur certaines Kobo).
// Le tactile (event1) est sauté.
static void find_power(void) {
    if (has_power_key(fd)) {
        fprintf(stderr, "boutons : marche dans event0\n");
        return;
    }
    for (int i = 2; i < 10; i++) {
        char path[32];
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int device = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (device < 0) continue;
        if (has_power_key(device)) {
            power_fd = device;
            fprintf(stderr, "boutons : marche dans %s\n", path);
            return;
        }
        close(device);
    }
    fprintf(stderr, "boutons : pas de bouton de marche trouvé\n");
}

int buttons_open(void) {
    fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        perror("open /dev/input/event0");
        return -1;
    }
    int clock = CLOCK_MONOTONIC; // l'heure des événements, comme now_ms()
    if (ioctl(fd, EVIOCSCLOCKID, &clock) < 0) perror("EVIOCSCLOCKID");
    find_power();
    return 0;
}

// Le prochain événement brut des boutons (event0, puis le bouton de marche à part). 1 si lu.
static int read_raw(struct input_event *raw) {
    if (fd >= 0 && read(fd, raw, sizeof *raw) == sizeof *raw) return 1;
    return power_fd >= 0 && read(power_fd, raw, sizeof *raw) == sizeof *raw;
}

int buttons_power(void) {
    int pressed = power_pressed;
    power_pressed = 0;
    return pressed;
}

int buttons_power_again(int ms) {
    long end = now_ms() + ms;
    for (long left = ms; left > 0; left = end - now_ms()) {
        struct pollfd p[2] = {{fd, POLLIN, 0}, {power_fd, POLLIN, 0}};
        if (poll(p, 2, (int)left) <= 0) continue;
        struct input_event raw;
        while (read_raw(&raw)) {
            if (raw.type == EV_KEY && raw.code == KEY_POWER && raw.value == 1) return 1;
        }
    }
    return 0;
}

long buttons_power_held_ms(void) {
    if (!power_down_ms || power_long) return 0;
    long held = now_ms() - power_down_ms;
    return held > 0 ? held : 1;
}

void buttons_power_long_done(void) {
    power_long = 1;
}

int buttons_pressed(void) {
    struct input_event raw;
    int pressed = 0;
    while (read_raw(&raw)) {
        if (raw.type == EV_KEY && raw.value == 1) pressed = 1;
    }
    power_pressed = 0;
    power_down_ms = 0;
    return pressed;
}

int buttons_read(struct button *event) {
    struct input_event raw;
    while (read_raw(&raw)) {
        if (raw.type != EV_KEY || raw.value == 2) continue; // 2 : la répétition, quand on reste appuyé
        // La marche : un appui court compte au relâché (tenu, c'est le menu : buttons_power_held_ms).
        // L'appui qui réveille est lu pendant la veille (buttons_pressed) : son relâché, seul, est ignoré.
        if (raw.code == KEY_POWER) {
            if (raw.value == 1) {
                power_down_ms = now_ms(); // lu tout de suite (ui_wait attend sur ce fichier)
                power_long = 0;
            } else {
                if (power_down_ms && !power_long) power_pressed = 1;
                power_down_ms = 0;
                power_long = 0;
            }
            continue;
        }
        int which = raw.code == KEY_FORWARD_PAGE ? BUTTON_FORWARD : raw.code == KEY_BACK_PAGE ? BUTTON_BACK : 0;
        if (!which) continue;
        if (buttons_swapped()) which = which == BUTTON_FORWARD ? BUTTON_BACK : BUTTON_FORWARD;
        event->which = which;
        event->down = raw.value == 1;
        event->time_ms = (long)raw.input_event_sec * 1000 + raw.input_event_usec / 1000;
        return 1;
    }
    return 0;
}

int buttons_fd(void) {
    return fd;
}

int buttons_power_fd(void) {
    return power_fd;
}

void buttons_flush(void) {
    struct input_event raw;
    while (read_raw(&raw)) {}
    power_pressed = 0;
    power_down_ms = 0;
}
