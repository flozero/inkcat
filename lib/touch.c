#include "touch.h"

#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#include "screen.h"

#define SLOTS 16          // les contacts suivis (la dalle en annonce 10)
#define PEN_NEAR_MS 2000  // un doigt posé moins de 2 s après le stylet est pris pour la paume

#ifndef MT_TOOL_PALM
#define MT_TOOL_PALM 2
#endif

// Un contact multi-touch, tel que la dalle le décrit.
struct contact {
    int tracking;    // 1 : sur la dalle
    int id;          // son ABS_MT_TRACKING_ID
    int raw_x, raw_y; // les axes de la dalle (pas encore tournés)
    int tool;        // MT_TOOL_FINGER, MT_TOOL_PEN ou MT_TOOL_PALM
    int pressure, distance;
    int palm;        // le stylet a été près pendant ce contact : il n'écrit pas
};

static int fd = -1;
static struct contact contacts[SLOTS];
static int slot;              // le contact dont parlent les événements ABS_MT_ qui suivent

// L'autre façon de signaler le stylet : des touches d'outil et les axes simples.
static struct {
    int tool_pen, tool_rubber; // BTN_TOOL_PEN, BTN_TOOL_RUBBER
    int touch;                 // BTN_TOUCH
    int raw_x, raw_y, has_xy;  // ABS_X, ABS_Y (has_xy : au moins une fois reçus)
    int pressure;              // ABS_PRESSURE
} single;
static int stylus_button[2];  // BTN_STYLUS, BTN_STYLUS2
static int upper_button = PEN_UPPER_BUTTON; // le code de la moitié haute (l'autre : la basse)

// Les bornes lues à l'ouverture (EVIOCGABS) : 0 si la dalle n'a pas cet axe.
static int mt_pressure_max, pressure_max;

static int64_t pen_seen_ms = -1; // la dernière fois que le stylet était à portée (-1 : jamais)

// Ce qui a été rendu la dernière fois : quel contact (-1 : aucun ; SLOTS : le stylet des axes
// simples ; sinon le numéro du slot) et l'état.
static int reported = -1;
static struct finger last;
// Un état prêt à rendre au prochain appel (après le lever d'un autre contact).
static struct finger waiting;
static int has_waiting;

static int axis_max(int code) {
    struct input_absinfo info;
    if (ioctl(fd, EVIOCGABS(code), &info) < 0) return 0;
    return info.maximum > info.minimum ? info.maximum : 0;
}

int touch_open(void) {
    // O_NONBLOCK : read() rend la main quand il n'y a plus rien à lire.
    fd = open("/dev/input/event1", O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        perror("open /dev/input/event1");
        return -1;
    }
    int clock = CLOCK_MONOTONIC; // l'heure des événements, comme now_ms()
    if (ioctl(fd, EVIOCSCLOCKID, &clock) < 0) perror("EVIOCSCLOCKID");
    const char *upper = getenv("PEN_UPPER");
    if (upper && !strcmp(upper, "stylus")) upper_button = BTN_STYLUS;
    if (upper && !strcmp(upper, "stylus2")) upper_button = BTN_STYLUS2;
    mt_pressure_max = axis_max(ABS_MT_PRESSURE);
    pressure_max = axis_max(ABS_PRESSURE);
    return 0;
}

int touch_fd(void) {
    return fd;
}

// Sur la Libra Colour, la dalle tactile est tournée d'un quart de tour :
// son X suit la hauteur de l'écran (à l'envers), son Y suit la largeur.
static void place(struct finger *f, int raw_x, int raw_y) {
    f->x = raw_y;
    f->y = screen.height - 1 - raw_x;
}

static float ratio(int value, int max) {
    if (max <= 0) return value > 0;
    float r = (float)value / max;
    return r < 0 ? 0 : r > 1 ? 1 : r;
}

// Le stylet, s'il est à portée : 1 et son état dans *f, *which : son contact.
static int pen_state(struct finger *f, int *which) {
    f->upper = stylus_button[upper_button == BTN_STYLUS2];
    f->lower = stylus_button[upper_button != BTN_STYLUS2];
    // Des axes simples.
    if (single.tool_pen || single.tool_rubber) {
        *which = SLOTS;
        f->pen = 1;
        f->pressure = ratio(single.pressure, pressure_max);
        // Posé : une pression, si la dalle en donne une ; sinon BTN_TOUCH.
        f->down = pressure_max > 0 ? single.pressure > 0 : single.touch;
        f->hover = !f->down;
        f->eraser = single.tool_rubber;
        if (single.has_xy) place(f, single.raw_x, single.raw_y);
        else if (contacts[0].tracking) place(f, contacts[0].raw_x, contacts[0].raw_y);
        return 1;
    }
    // Un contact multi-touch.
    for (int i = 0; i < SLOTS; i++) {
        struct contact *c = &contacts[i];
        if (!c->tracking || c->tool != MT_TOOL_PEN) continue;
        *which = i;
        f->pen = 1;
        f->pressure = ratio(c->pressure, mt_pressure_max);
        // Posé : une pression (en survol, la Libra Colour envoie 0, avec ABS_MT_DISTANCE à 15
        // et BTN_TOUCH à 1) ; sans axe de pression, une distance nulle.
        f->down = mt_pressure_max > 0 ? c->pressure > 0 : c->distance == 0;
        f->hover = !f->down;
        place(f, c->raw_x, c->raw_y);
        return 1;
    }
    return 0;
}

// Un doigt (ou la paume) : celui déjà rendu s'il est toujours là, sinon le premier. 1 s'il y en a un.
static int finger_state(struct finger *f, int *which) {
    int chosen = -1;
    if (reported >= 0 && reported < SLOTS && contacts[reported].tracking && contacts[reported].tool != MT_TOOL_PEN)
        chosen = reported;
    for (int i = 0; i < SLOTS && chosen < 0; i++) {
        if (contacts[i].tracking && contacts[i].tool != MT_TOOL_PEN) chosen = i;
    }
    if (chosen < 0) return 0;
    struct contact *c = &contacts[chosen];
    *which = chosen;
    f->down = 1;
    f->pressure = 1;
    f->palm = c->palm || c->tool == MT_TOOL_PALM;
    place(f, c->raw_x, c->raw_y);
    return 1;
}

// L'état complet (SYN_REPORT) : quel contact rendre, et comment. Le stylet posé d'abord ; puis
// un doigt (un doigt pendant le survol reste utile : la barre d'outils) ; puis le stylet en survol.
static struct finger compose(int64_t time_ms, int *which) {
    struct finger pen = {.time_ms = time_ms}, finger = {.time_ms = time_ms};
    int pen_which = -1, finger_which = -1;
    int has_pen = pen_state(&pen, &pen_which), has_finger = finger_state(&finger, &finger_which);
    if (has_pen && (pen.down || !has_finger)) {
        *which = pen_which;
        return pen;
    }
    *which = finger_which;
    if (!has_finger) finger.x = last.x, finger.y = last.y; // rien sur la dalle
    return finger;
}

// Un SYN_REPORT : met à jour la paume, compose l'état et le rend (1), ou rien (0).
static int report(int64_t time_ms, struct finger *finger) {
    int pen_near = single.tool_pen || single.tool_rubber;
    for (int i = 0; i < SLOTS; i++) pen_near |= contacts[i].tracking && contacts[i].tool == MT_TOOL_PEN;
    if (pen_near) pen_seen_ms = time_ms;
    int recent = pen_seen_ms >= 0 && time_ms - pen_seen_ms < PEN_NEAR_MS;
    for (int i = 0; i < SLOTS; i++) {
        if (contacts[i].tracking && contacts[i].tool != MT_TOOL_PEN && recent) contacts[i].palm = 1;
    }

    int which;
    struct finger f = compose(time_ms, &which);
    if (which != reported && last.down) {
        // Un autre contact : l'ancien d'abord levé, là où il était, puis le nouveau.
        struct finger up = last;
        up.down = 0;
        up.hover = 0;
        up.time_ms = time_ms;
        reported = which;
        last = f;
        if (which >= 0) waiting = f, has_waiting = 1;
        *finger = up;
        return 1;
    }
    if (which < 0 && reported < 0) return 0; // rien sur la dalle, déjà dit
    reported = which;
    last = f;
    *finger = f;
    return 1;
}

int touch_read(struct finger *finger) {
    if (has_waiting) {
        has_waiting = 0;
        *finger = waiting;
        return 1;
    }
    struct input_event event;
    while (read(fd, &event, sizeof event) == sizeof event) {
        struct contact *c = &contacts[slot];
        if (event.type == EV_ABS) {
            switch (event.code) {
            case ABS_MT_SLOT: slot = event.value >= 0 && event.value < SLOTS ? event.value : 0; break;
            case ABS_MT_TRACKING_ID:
                if (event.value < 0) {
                    c->tracking = 0;
                } else if (!c->tracking || c->id != event.value) {
                    // Un nouveau contact. L'outil reste celui d'avant : le noyau ne renvoie pas
                    // une valeur qui n'a pas changé (un stylet reposé n'envoie pas MT_TOOL_PEN).
                    c->tracking = 1;
                    c->id = event.value;
                    c->palm = 0;
                }
                break;
            case ABS_MT_POSITION_X: c->raw_x = event.value; break;
            case ABS_MT_POSITION_Y: c->raw_y = event.value; break;
            case ABS_MT_TOOL_TYPE: c->tool = event.value; break;
            case ABS_MT_PRESSURE: c->pressure = event.value; break;
            case ABS_MT_DISTANCE: c->distance = event.value; break;
            case ABS_X: single.raw_x = event.value, single.has_xy = 1; break;
            case ABS_Y: single.raw_y = event.value, single.has_xy = 1; break;
            case ABS_PRESSURE: single.pressure = event.value; break;
            }
        } else if (event.type == EV_KEY) {
            switch (event.code) {
            case BTN_TOOL_PEN: single.tool_pen = event.value != 0; break;
            case BTN_TOOL_RUBBER: single.tool_rubber = event.value != 0; break;
            case BTN_TOUCH: single.touch = event.value != 0; break;
            case BTN_STYLUS:
            case BTN_STYLUS2: {
                int second = event.code == BTN_STYLUS2;
                stylus_button[second] = event.value != 0;
                printf("pen button %s %s (%s)\n", second ? "BTN_STYLUS2" : "BTN_STYLUS", event.value ? "down" : "up",
                       event.code == upper_button ? "upper" : "lower");
                fflush(stdout);
                break;
            }
            }
        } else if (event.type == EV_SYN && event.code == SYN_REPORT) {
            int64_t time_ms = (int64_t)event.input_event_sec * 1000 + event.input_event_usec / 1000;
            if (report(time_ms, finger)) return 1;
        }
    }
    return 0;
}

void touch_flush(void) {
    struct input_event event;
    while (fd >= 0 && read(fd, &event, sizeof event) == sizeof event) {}
    // Considéré levé : ce qui est encore sur la dalle ne sera plus rendu jusqu'à son prochain contact.
    for (int i = 0; i < SLOTS; i++) contacts[i].tracking = 0; // l'outil reste connu (voir plus haut)
    single.tool_pen = single.tool_rubber = single.touch = 0;
    stylus_button[0] = stylus_button[1] = 0;
    reported = -1;
    last = (struct finger){0};
    has_waiting = 0;
}
