#include "power.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "buttons.h"
#include "countdown.h"
#include "cpu.h"
#include "paths.h"
#include "status.h"
#include "timing.h"
#include "wifi.h"
#include "bluetooth.h"

#define STATE "/sys/power/state"
#define STATE_EXTENDED "/sys/power/state-extended" // Kobo seulement : prévient les pilotes (écran, tactile…)
#define WAKEALARM "/sys/class/rtc/rtc0/wakealarm"
#define RTC_TIME "/sys/class/rtc/rtc0/since_epoch"
#define GOVERNOR "/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor"
#define SETTLE_MS 3000 // après un dessin, le pilote de l'écran (HWTCON) refuse la veille ~2,5 s : « xon off timer pending » dans dmesg
#define REFUSED_MOST 5 // les minutes de suite sans arriver à dormir, avant de rester éveillé
#define ASLEEP_FLAG "/tmp/kobo-os-asleep" // boot.sh ne relance pas le wifi pendant la veille

void power_log(const char *format, ...) {
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    struct tm t;
    localtime_r(&now.tv_sec, &t);
    fprintf(stderr, "%02d:%02d:%02d.%03ld sleep: ", t.tm_hour, t.tm_min, t.tm_sec, now.tv_nsec / 1000000);
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

// La vraie liseuse : state-extended n'existe que sur une Kobo (pas sur le PC, même dans l'émulateur).
static int real(void) {
    static int known = -1;
    if (known < 0) {
        // POWER_FAKE=1, ou le drapeau no-suspend à côté de boot.sh : la veille sans suspend ni wifi coupé.
        const char *fake = getenv("POWER_FAKE");
        char flag[600];
        snprintf(flag, sizeof flag, "%s/no-suspend", path_root());
        known = !(fake && *fake == '1') && access(flag, F_OK) != 0 && access(STATE_EXTENDED, F_OK) == 0;
        power_log(known ? "real suspend (Kobo)" : "fake suspend (emulator or POWER_FAKE=1)");
    }
    return known;
}

// Écrit text dans un fichier (sysfs). 0 si ok, -1 sinon (avec la raison dans le journal).
static int write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (!f) {
        power_log("write %s: %s", path, strerror(errno));
        return -1;
    }
    int ok = fputs(text, f) >= 0;
    ok = (fclose(f) == 0) && ok; // sysfs : l'erreur du noyau arrive souvent à la fermeture
    if (!ok) power_log("write %s = %s: %s", path, text, strerror(errno));
    return ok ? 0 : -1;
}

static void read_text(const char *path, char *out, int size) {
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    if (!fgets(out, size, f)) out[0] = 0;
    fclose(f);
    out[strcspn(out, "\n")] = 0;
}

int power_running(const char *name) {
    DIR *proc = opendir("/proc");
    if (!proc) return 0;
    struct dirent *d;
    int found = 0;
    while (!found && (d = readdir(proc))) {
        if (!isdigit((unsigned char)d->d_name[0])) continue;
        char path[300], comm[64];
        snprintf(path, sizeof path, "/proc/%s/comm", d->d_name);
        read_text(path, comm, sizeof comm);
        found = !strcmp(comm, name);
    }
    closedir(proc);
    return found;
}

int power_ssh_active(void) {
    DIR *proc = opendir("/proc");
    if (!proc) return 0;
    struct dirent *d;
    int sessions = 0, dropbears = 0;
    while ((d = readdir(proc))) {
        if (!isdigit((unsigned char)d->d_name[0])) continue;
        char path[300], text[128] = "";
        snprintf(path, sizeof path, "/proc/%s/cmdline", d->d_name);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        size_t n = fread(text, 1, sizeof text - 1, f);
        fclose(f);
        text[n] = 0; // le premier mot suffit : « sshd: root@pts/0 » y est tout entier
        if (!strncmp(text, "sshd: ", 6) && strchr(text, '@')) sessions++;
        const char *name = strrchr(text, '/') ? strrchr(text, '/') + 1 : text;
        if (!strcmp(name, "dropbear")) dropbears++;
    }
    closedir(proc);
    return sessions > 0 || dropbears > 1; // dropbear : un qui écoute, puis un par session
}

// Lance wifi.sh (lib/wifi.h), et le note dans le journal.
static void power_wifi(const char *action) {
    int status = wifi_script(action);
    if (status < 0) power_log("wifi %s: wifi.sh missing", action);
    else power_log("wifi %s: %s (status %d)", action, strcmp(action, "up") ? "done" : "started", status);
}

// ---------------------------------------------------------------------------
// Avant et après
// ---------------------------------------------------------------------------

// Arrêtée pendant la veille (tools/kobo stop, SIGTERM…) : on se réveille d'abord (éclairage, wifi), puis le
// signal suit son cours. Sinon la liseuse resterait sans wifi (sans ssh) et sans éclairage.
static volatile sig_atomic_t caught; // le signal reçu (0 : aucun)
static struct sigaction previous[3];
static const int signals[3] = {SIGTERM, SIGINT, SIGHUP};

static void on_signal(int sig) {
    caught = sig;
}

static int light_before;      // la luminosité d'avant (0 : éteint)
static int wifi_before;       // le wifi était là
static int wifi_cut;          // coupé par nous (branchée, on le laisse : la liseuse reste joignable)
static char governor[32];     // le gouverneur du processeur d'avant ("" : pas changé)
static int extended;          // « 1 » écrit dans state-extended
static int unexpected;        // réveils sans bouton ni alarme, de suite
static int refused;           // minutes sans dormir, de suite : le noyau a refusé

void power_sleep_begin(void) {
    caught = 0;
    struct sigaction stop = {.sa_handler = on_signal};
    for (int i = 0; i < 3; i++) sigaction(signals[i], &stop, &previous[i]);
    light_before = light_brightness();
    if (light_before > 0) light_set_brightness(0);
    power_log("light off (was %d)", light_before);
    extended = unexpected = refused = 0;
    if (!real()) return;
    FILE *flag = fopen(ASLEEP_FLAG, "w"); // notre pid dedans : boot.sh voit si on est encore là
    if (flag) fprintf(flag, "%d\n", (int)getpid()), fclose(flag);
    wifi_before = power_running("wpa_supplicant");
    wifi_cut = 0;
    if (!wifi_before) power_log("wifi already off");
    else if (status_charging()) power_log("charging: wifi stays on"); // pas de suspend : rien à gagner
    else power_wifi("down"), wifi_cut = 1;
    cpu_boost(0);
    read_text(GOVERNOR, governor, sizeof governor);
    if (governor[0] && write_text(GOVERNOR, "powersave") < 0) governor[0] = 0;
    power_log("cpu governor powersave (was %s)", governor[0] ? governor : "?");
}

void power_sleep_end(void) {
    if (real()) {
        if (extended) {
            write_text(STATE_EXTENDED, "0");
            extended = 0;
            sleep_ms(100); // comme KOReader : le noyau finit de réveiller les pilotes
        }
        write_text(WAKEALARM, "0");
        if (governor[0]) write_text(GOVERNOR, governor);
        unlink(ASLEEP_FLAG);
        if (wifi_cut) power_wifi("up");
        // La veille a coupé la puce (wifi et Bluetooth sont sur la même) : le démon Bluetooth est mort.
        if (bt_enabled()) {
            bt_enable(1);
            power_log("bluetooth: coming back");
        }
    }
    if (light_before > 0) light_set_brightness(light_before);
    power_log("awake: light %d, wifi %s", light_before, wifi_cut ? "coming back" : "unchanged");
    for (int i = 0; i < 3; i++) sigaction(signals[i], &previous[i], NULL);
    if (caught) {
        power_log("signal %d during sleep: passed on", (int)caught);
        raise(caught);
    }
}

// ---------------------------------------------------------------------------
// Attendre
// ---------------------------------------------------------------------------

// Attend éveillé un bouton, au plus ms. 1 si un bouton a été enfoncé.
static int wait_button(long ms) {
    long end = now_ms() + ms;
    for (;;) {
        if (buttons_pressed() || caught) return 1; // un signal : comme un bouton, on se réveille
        long left = end - now_ms();
        if (left <= 0) return 0;
        struct pollfd fds[2] = {{buttons_fd(), POLLIN, 0}, {buttons_power_fd(), POLLIN, 0}};
        poll(fds, 2, (int)left);
    }
}

// Le prochain réveil : la minute suivante, ou la fin de la minuterie (lib/countdown.h) si elle vient avant.
static long next_wake_ms(void) {
    long minute = status_ms_to_next_minute(), left = countdown_left_ms();
    return left >= 0 && left < minute ? left : minute;
}

// Sans suspend : un bouton, ou le prochain réveil. SLEEP_TICK_MS (pour essayer) : une « minute » plus courte.
static int wait_awake(void) {
    long ms = next_wake_ms();
    const char *tick = getenv("SLEEP_TICK_MS");
    if (tick && atol(tick) > 0 && atol(tick) < ms) ms = atol(tick);
    return wait_button(ms) ? POWER_BUTTON : POWER_MINUTE;
}

// Après un suspend : l'heure du système, reprise du RTC si elle a dérivé (comme KOReader, RTC:HCToSys).
static void fix_clock(void) {
    char text[32];
    read_text(RTC_TIME, text, sizeof text);
    long rtc = atol(text), now = (long)time(NULL), drift = rtc - now;
    if (rtc <= 0 || labs(drift) < 2 || labs(drift) > 86400L * 365) return;
    struct timeval tv = {.tv_sec = rtc};
    if (settimeofday(&tv, NULL) == 0) power_log("clock set from RTC (drift %ld s)", drift);
    else power_log("clock drift %ld s, settimeofday: %s", drift, strerror(errno));
}

// Le noyau ne veut pas dormir cette fois : on attend éveillé la minute suivante (éclairage et wifi restent coupés),
// puis on réessaie. POWER_FAILED seulement si ça dure.
static int refuse(void) {
    write_text(WAKEALARM, "0");
    write_text(STATE_EXTENDED, "0");
    extended = 0;
    if (++refused >= REFUSED_MOST) return POWER_FAILED;
    power_log("suspend refused: waiting awake for the next minute (%d)", refused);
    return wait_awake();
}

int power_wait(void) {
    if (!real()) return wait_awake();
    if (status_charging()) {
        // Sur MediaTek, endormir le noyau branché peut le bloquer (KOReader ne le fait pas non plus).
        power_log("charging: no suspend, waiting awake");
        return wait_awake();
    }
    if (buttons_pressed()) return POWER_BUTTON;
    // Débranchée pendant la veille : le wifi, laissé allumé tant qu'elle chargeait, est coupé avant de dormir.
    if (wifi_before && !wifi_cut) power_wifi("down"), wifi_cut = 1;

    // Le prochain réveil, armé avant tout (relatif : « +N » secondes à l'horloge du RTC).
    int seconds = (int)((next_wake_ms() + 999) / 1000);
    if (seconds < 5) return wait_awake(); // trop près : il arrive pendant qu'on s'endort
    char alarm[16];
    snprintf(alarm, sizeof alarm, "+%d", seconds);
    if (write_text(WAKEALARM, "0") < 0 || write_text(WAKEALARM, alarm) < 0) {
        power_log("no RTC alarm: no suspend, waiting awake");
        return wait_awake();
    }
    time_t wake_at = time(NULL) + seconds;

    // Comme KOReader : les pilotes prévenus (« 1 »), un temps pour finir (un bouton annule), sync, puis « mem ».
    if (write_text(STATE_EXTENDED, "1") < 0) {
        write_text(WAKEALARM, "0");
        return POWER_FAILED;
    }
    extended = 1;
    if (wait_button(SETTLE_MS)) return POWER_BUTTON; // power_sleep_end remet « 0 »
    sync();
    // sync a été lent : l'alarme est là ou déjà passée, plus rien ne réveillerait la liseuse. On ne s'endort pas.
    if (time(NULL) >= wake_at - 1) {
        write_text(WAKEALARM, "0");
        write_text(STATE_EXTENDED, "0");
        extended = 0;
        power_log("too late to suspend");
        return POWER_MINUTE;
    }

    power_log("suspend (alarm in %d s)", seconds);
    int tries = 0;
    while (write_text(STATE, "mem") < 0) {
        // Refusé : l'écran pas encore éteint, ou un bouton arrivé juste avant. On réessaie chaque seconde.
        if (wait_button(1000)) return POWER_BUTTON;
        if (++tries >= 5 || time(NULL) >= wake_at - 2) return refuse();
        power_log("suspend refused, retry %d", tries);
    }
    power_log("resumed");
    refused = 0;
    // Comme KOReader au réveil : « 0 », et 100 ms pour que les pilotes (l'écran) reviennent avant de dessiner.
    write_text(STATE_EXTENDED, "0");
    extended = 0;
    sleep_ms(100);
    fix_clock();
    // Pourquoi réveillé : un bouton (son événement arrive juste après), sinon l'alarme.
    if (wait_button(300)) {
        unexpected = 0;
        return POWER_BUTTON;
    }
    if (time(NULL) >= wake_at - 1) {
        unexpected = 0;
        return POWER_MINUTE;
    }
    // Ni l'un ni l'autre (le chargeur branché, une autre source) : l'heure est redessinée, puis on se rendort.
    power_log("unexpected wakeup %d (alarm in %ld s)", unexpected + 1, (long)(wake_at - time(NULL)));
    if (++unexpected > 20) {
        power_log("too many unexpected wakeups: staying awake");
        return POWER_FAILED;
    }
    return POWER_MINUTE;
}
