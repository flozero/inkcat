// Le secours : deux appuis rapides sur le bouton de marche ramènent à l'accueil, quoi qu'il arrive à l'écran
// (une app bloquée, ou plus aucune app). Une app en vie attend 600 ms après un appui court avant la veille
// (lib/sleep.c) : le double appui ne l'endort pas. Bloquée, elle ne le voit même pas. Lancé par start.sh à côté de la boucle de l'accueil, il ne dépend d'aucune app : il lit
// lui-même le bouton (sans le prendre aux apps, qui le lisent aussi : tenu 2 s, elles montrent Restart / Power off).
// Alors : le groupe de l'app en cours (app.pid : l'accueil et l'app qu'il a lancée, ou celle de tools/kobo run)
// est arrêté, /tmp/kobo-os-manual retiré ; la boucle de start.sh relance l'accueil.
//
// Usage : bin/rescue (depuis le dossier de kobo-os, où est app.pid).

#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define CLICK_MS 600 // un appui court, et l'écart entre les deux appuis : au plus

static int has_power_key(int device) {
    unsigned long keys[KEY_MAX / (8 * sizeof(long)) + 1] = {0};
    if (ioctl(device, EVIOCGBIT(EV_KEY, sizeof keys), keys) < 0) return 0;
    return (keys[KEY_POWER / (8 * sizeof(long))] >> (KEY_POWER % (8 * sizeof(long)))) & 1;
}

static void rescue(void) {
    FILE *f = fopen("app.pid", "r");
    int pid = 0;
    if (f) {
        if (fscanf(f, "%d", &pid) != 1) pid = 0;
        fclose(f);
    }
    fprintf(stderr, "rescue: stopping group %d\n", pid);
    unlink("/tmp/kobo-os-manual");
    if (pid > 1) {
        // Voulu : start.sh ne le compte pas comme un plantage (sinon, au 3e : « Home keeps crashing »).
        FILE *restart = fopen("/tmp/kobo-os-restart", "w");
        if (restart) fclose(restart);
        kill(-pid, SIGTERM);
        sleep(2);
        kill(-pid, SIGKILL); // bloquée au point de ne pas finir : de force
    }
}

int main(void) {
    int devices[8], count = 0;
    for (int i = 0; i < 10 && count < 8; i++) {
        char path[32];
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int device = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (device < 0) continue;
        int clock = CLOCK_MONOTONIC; // l'heure des événements : celle du bouton, même lus après une veille
        if (has_power_key(device) && ioctl(device, EVIOCSCLOCKID, &clock) == 0) devices[count++] = device;
        else close(device);
    }
    if (!count) {
        fprintf(stderr, "rescue: no power button\n");
        return 1;
    }
    long pressed_at = 0;    // l'heure de l'appui (du bouton), 0 : relâché
    long last_release = 0;  // le relâché d'un appui court (du bouton), 0 : aucun
    for (;;) {
        struct pollfd p[8];
        for (int i = 0; i < count; i++) p[i] = (struct pollfd){devices[i], POLLIN, 0};
        if (poll(p, count, -1) < 0) continue;
        for (int i = 0; i < count; i++) {
            struct input_event e;
            while (read(devices[i], &e, sizeof e) == sizeof e) {
                if (e.type != EV_KEY || e.code != KEY_POWER) continue;
                long at = e.input_event_sec * 1000L + e.input_event_usec / 1000;
                if (e.value == 1) {
                    if (last_release && at - last_release <= CLICK_MS) { // le deuxième appui rapide
                        fprintf(stderr, "rescue: double press (%ld ms apart)\n", at - last_release);
                        last_release = 0;
                        rescue();
                        continue;
                    }
                    pressed_at = at;
                } else if (e.value == 0) {
                    last_release = pressed_at && at - pressed_at <= CLICK_MS ? at : 0;
                    pressed_at = 0;
                }
            }
        }
    }
}
