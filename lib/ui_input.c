// Les gestes (lib/ui.h : ui_wait et la suite) : le doigt, le stylet et les boutons en événements.
#include "ui.h"

#include <stdlib.h>
#include <string.h>

#include "buttons.h"
#include "alarm.h"
#include "display.h"
#include "input.h"
#include "sleep.h"
#include "status.h"
#include "status_bar.h"
#include "timing.h"
#include "touch.h"
#include "ui_press.h"

// ---------------------------------------------------------------------------
// Gestes
// ---------------------------------------------------------------------------

#define QUEUE 32
static struct ui_event queue[QUEUE];
static int queued;

static struct {
    int down, x, y, start_x, start_y;
    long down_ms;
    int moved;      // il s'est éloigné de plus de UI_TAP_SLOP
    int long_done;  // UI_LONG_PRESS déjà envoyé
} finger_state;

static void push(int type) {
    struct ui_event e = {
        .type = type, .x = finger_state.x, .y = finger_state.y,
        .start_x = finger_state.start_x, .start_y = finger_state.start_y, .time_ms = now_ms(),
    };
    // Plusieurs mouvements de suite : seul le dernier compte.
    if (type == UI_MOVE && queued > 0 && queue[queued - 1].type == UI_MOVE) queue[queued - 1] = e;
    else if (queued < QUEUE) queue[queued++] = e;
}

static int double_tap;             // ui_double_tap
static long last_tap_ms;           // le lever du dernier UI_TAP (0 : aucun à compléter)
static int last_tap_x, last_tap_y;

void ui_double_tap(int on) {
    double_tap = on;
    last_tap_ms = 0;
}

// Un toucher court fini : UI_DOUBLE_TAP s'il complète le précédent, sinon UI_TAP.
static void push_tap(void) {
    int dx = finger_state.start_x - last_tap_x, dy = finger_state.start_y - last_tap_y;
    if (double_tap && last_tap_ms && finger_state.down_ms - last_tap_ms <= UI_DOUBLE_TAP_MS &&
        dx * dx + dy * dy <= UI_DOUBLE_TAP_SLOP * UI_DOUBLE_TAP_SLOP) {
        last_tap_ms = 0;
        push(UI_DOUBLE_TAP);
        return;
    }
    last_tap_ms = now_ms();
    last_tap_x = finger_state.start_x, last_tap_y = finger_state.start_y;
    push(UI_TAP);
}

static int (*pen_hook)(const struct finger *f);

void ui_pen_hook(int (*hook)(const struct finger *f)) {
    pen_hook = hook;
}

// Lit ce qui est arrivé du tactile et des boutons, et en fait des gestes.
static void read_input(void) {
    struct finger f;
    while (touch_read(&f)) {
        sleep_activity(); // la veille automatique attend 5 minutes sans geste
        int hooked = pen_hook ? pen_hook(&f) : 0;
        if (hooked > 1 && queued < QUEUE) {
            push(UI_PEN);
            queue[queued - 1].button = hooked;
        }
        if (hooked) continue;
        if (f.down && !finger_state.down) {
            finger_state.down = 1;
            finger_state.x = finger_state.start_x = f.x;
            finger_state.y = finger_state.start_y = f.y;
            finger_state.down_ms = now_ms();
            finger_state.moved = finger_state.long_done = 0;
            push(UI_DOWN);
        } else if (f.down) {
            if (f.x == finger_state.x && f.y == finger_state.y) continue;
            finger_state.x = f.x;
            finger_state.y = f.y;
            int dx = f.x - finger_state.start_x, dy = f.y - finger_state.start_y;
            if (dx * dx + dy * dy > UI_TAP_SLOP * UI_TAP_SLOP) finger_state.moved = 1;
            push(UI_MOVE);
        } else if (finger_state.down) {
            finger_state.down = 0;
            int dx = finger_state.x - finger_state.start_x, dy = finger_state.y - finger_state.start_y;
            int held = now_ms() - finger_state.down_ms >= UI_LONG_PRESS_MS;
            if (finger_state.long_done) {
                push(UI_UP);
            } else if (!finger_state.moved) {
                if (held) push(UI_LONG_PRESS); // pas encore vu : il arrive avec le lever
                if (held) push(UI_UP);
                else push_tap();
            } else if (abs(dx) >= UI_SWIPE_DISTANCE || abs(dy) >= UI_SWIPE_DISTANCE) {
                push(UI_SWIPE);
                queue[queued - 1].direction = abs(dx) > abs(dy) ? (dx < 0 ? UI_SWIPE_LEFT : UI_SWIPE_RIGHT)
                                                                : (dy < 0 ? UI_SWIPE_UP : UI_SWIPE_DOWN);
            } else {
                push(UI_UP);
            }
        }
    }
    struct button b;
    while (buttons_read(&b)) {
        sleep_activity();
        push(UI_BUTTON);
        queue[queued - 1].button = b.which;
        queue[queued - 1].down = b.down;
        queue[queued - 1].time_ms = b.time_ms; // l'heure de l'appui, pas celle de la lecture
    }
}

// Le geste qui a commencé est-il déjà fini (l'app était occupée) ? Alors rien à enfoncer.
static int gesture_over(void) {
    for (int k = 0; k < queued; k++) {
        if (queue[k].type != UI_MOVE && queue[k].type != UI_BUTTON) return 1;
    }
    return 0;
}

// La minuterie finie, ou un rappel : sa fenêtre. Le crochet du stylet et le double toucher de l'app ne la gênent pas.
static void ring(void) {
    int (*hook)(const struct finger *f) = pen_hook, twice = double_tap;
    pen_hook = NULL;
    ui_double_tap(0);
    alarm_ring();
    pen_hook = hook;
    ui_double_tap(twice);
}

int ui_wait(struct ui_event *e, int timeout_ms) {
    long start = now_ms();
    ui_press_flush();
    for (;;) {
        if (status_bar_home()) {
            memset(e, 0, sizeof *e);
            e->type = UI_HOME;
            e->time_ms = now_ms();
            return UI_HOME;
        }
        light_auto_tick(0); // la chaleur auto, une fois par minute
        if (queued == 0) read_input();
        if (sleep_check()) continue; // le bouton de marche, ou 5 minutes sans geste : la veille, puis le même écran
        if (queued > 0) {
            *e = queue[0];
            memmove(queue, queue + 1, --queued * sizeof queue[0]);
            if (status_bar_take(e)) continue; // la barre d'état s'en est occupée
            if (e->type != UI_BUTTON && !(e->type == UI_DOWN && gesture_over())) ui_press_event(e);
            return e->type;
        }
        // La minuterie ou un rappel : jamais sous un doigt posé ; pendant la veille éveillée, le réveil d'abord (lib/sleep.c).
        long ringing = finger_state.down || sleep_awake() ? -1 : alarm_left_ms();
        if (ringing == 0) {
            ring();
            continue;
        }
        long now = now_ms();
        // Un élément enfoncé : la fin du délai attend le lever (au plus tard l'appui long), rien ne se redessine dessous.
        if (ui_press_held() && !finger_state.down) ui_press_release();
        int limited = timeout_ms >= 0 && !ui_press_held();
        long wait = !limited ? -1 : start + timeout_ms - now;
        // L'heure de la barre d'état, à chaque nouvelle minute.
        long minute = status_bar_wait_ms();
        if (minute == 0) {
            status_bar_tick();
            continue;
        }
        if (minute > 0 && (wait < 0 || minute < wait)) wait = minute;
        long idle = sleep_wait_ms();
        if (idle >= 0 && (wait < 0 || idle < wait)) wait = idle;
        if (ringing >= 0 && (wait < 0 || ringing < wait)) wait = ringing;
        // Fast : la passe d'après un changement, sans geste depuis (display_pass).
        long pass = display_pass_wait_ms();
        if (pass == 0) {
            display_pass(ui_pending);
            continue;
        }
        if (pass > 0 && (wait < 0 || pass < wait)) wait = pass;
        // Un doigt posé sans bouger : l'appui long arrive à UI_LONG_PRESS_MS.
        if (finger_state.down && !finger_state.moved && !finger_state.long_done) {
            long until_long = finger_state.down_ms + UI_LONG_PRESS_MS - now;
            if (until_long <= 0) {
                finger_state.long_done = 1;
                push(UI_LONG_PRESS);
                continue;
            }
            if (wait < 0 || until_long < wait) wait = until_long;
        }
        if (limited && start + timeout_ms - now <= 0) {
            *e = (struct ui_event){.type = UI_TIMEOUT, .time_ms = now};
            return UI_TIMEOUT;
        }
        input_wait((int)wait);
    }
}

int ui_pending(void) {
    return queued > 0 || input_wait(0);
}

int ui_pressed(void) {
    read_input();
    for (int k = 0; k < queued; k++) {
        if ((queue[k].type == UI_BUTTON && queue[k].down) || queue[k].type == UI_DOWN) return 1;
    }
    return 0;
}

void ui_flush_input(void) {
    touch_flush();
    buttons_flush();
    queued = 0;
    finger_state.down = 0;
    ui_press_release();
    sleep_activity(); // au retour d'une autre app : le compte à rebours de la veille repart d'ici
}
