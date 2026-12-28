#include "version.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "json_file.h"
#include "lang.h"
#include "paths.h"
#include "settings.h"
#include "timing.h"
#include "update.h"
#include "wifi.h"

#define HOME_UP "/tmp/kobo-os-home-up" // aussi dans tools/boot/start.sh
#define CHECK_EVERY 3600               // secondes
#define RETRY_MS (10 * 60 * 1000)      // après un essai (raté peut-être)
#define WAIT_MS (60 * 1000)            // pas de wifi, ou pas encore l'heure

// ---------------------------------------------------------------------------
// bin/update
// ---------------------------------------------------------------------------

// Lance « update command » et attend la fin. 1 s'il a réussi.
static int run(const char *command) {
    char path[600];
    path_join(path, sizeof path, "bin", "update");
    pid_t pid = fork();
    if (pid == 0) {
        execl(path, "update", command, (char *)NULL);
        _exit(127);
    }
    int status = -1;
    if (pid > 0) waitpid(pid, &status, 0);
    return status == 0;
}

// Lance la recherche, détachée : elle continue pendant qu'une app tourne. force : même sur une version dev.
static void start_check(int force) {
    char path[600];
    path_join(path, sizeof path, "bin", "update");
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        if (fork() != 0) _exit(0); // son parent est init : pas de zombie
        for (int fd = 3; fd < 256; fd++) close(fd); // l'écran, le tactile
        nice(10);
        execl(path, "update", "check", force ? "--force" : NULL, (char *)NULL);
        _exit(127);
    }
    if (pid > 0) waitpid(pid, NULL, 0);
}

// Une recherche est-elle à faire ?
static int check_due(void) {
    char version[UPDATE_VERSION_SIZE], path[600];
    update_current(version);
    if (update_is_dev(version)) return 0;
    cJSON *settings = settings_read();
    int off = cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(settings, "update_check"));
    cJSON_Delete(settings);
    if (off) return 0;
    char *text = file_read_all(update_path(path, sizeof path, "checked"));
    long long age = (long long)time(NULL) - (text ? atoll(text) : 0);
    free(text);
    return age < 0 || age >= CHECK_EVERY; // négatif : l'horloge a reculé
}

void version_tick(void) {
    static long next;
    if (now_ms() < next) return;
    int due = check_due() && !wifi_offline();
    next = now_ms() + (due ? RETRY_MS : WAIT_MS);
    if (due) start_check(0);
}

void version_started(void) {
    FILE *f = fopen(HOME_UP, "w");
    if (f) fclose(f);
    if (!update_has("undone")) return;
    char path[600];
    unlink(update_path(path, sizeof path, "undone"));
    ui_say(tr("The update did not work: back to the previous version"), 5000);
}

// ---------------------------------------------------------------------------
// La ligne de Settings
// ---------------------------------------------------------------------------

static const char *state_text(void) {
    static const char *texts[] = {"Up to date", "Update available", "Ready to install"};
    return tr(texts[update_state()]);
}

void version_text(char *out, size_t size) {
    char version[UPDATE_VERSION_SIZE], date[UPDATE_VERSION_SIZE];
    update_current(version);
    update_short(version, date, sizeof date);
    if (update_is_dev(version) && update_state() == UPDATE_NONE) snprintf(out, size, "%s", date);
    else snprintf(out, size, "%s · %s", date, state_text());
}

// ---------------------------------------------------------------------------
// La fenêtre
// ---------------------------------------------------------------------------

#define NOTES_HEIGHT 400

struct window {
    int kind;
    struct ui_rect box, area, notes, beta, left, action; // beta : sans hauteur dans la fenêtre d'une offre
    char current[UPDATE_VERSION_SIZE], previous[UPDATE_VERSION_SIZE];
    char status[128]; // sous le titre
    int state, busy;
};

static struct window layout(int kind) {
    struct window w = {.kind = kind};
    int beta = kind == VERSION_OFFER ? 0 : UI_ROW_SMALL;
    int height = UI_PAD + UI_TEXT_TITLE + UI_TEXT + 2 * UI_GAP + NOTES_HEIGHT + beta + UI_GAP + UI_BUTTON_HEIGHT + UI_PAD;
    w.box = (struct ui_rect){UI_MODAL_SIDE, (screen.height - height) / 2, UI_MODAL_WIDTH, height};
    w.area = (struct ui_rect){w.box.x, w.box.y, w.box.w + UI_SHADOW, w.box.h + UI_SHADOW};
    int x = w.box.x + UI_PAD, width = w.box.w - 2 * UI_PAD, half = (width - UI_GAP) / 2;
    int buttons = w.box.y + w.box.h - UI_PAD - UI_BUTTON_HEIGHT;
    w.beta = (struct ui_rect){x, buttons - UI_GAP - beta, width, beta};
    w.notes = (struct ui_rect){x, w.beta.y - NOTES_HEIGHT, width, NOTES_HEIGHT};
    w.left = (struct ui_rect){x, buttons, half, UI_BUTTON_HEIGHT};
    w.action = (struct ui_rect){x + half + UI_GAP, buttons, half, UI_BUTTON_HEIGHT};
    update_current(w.current);
    update_previous(w.previous);
    return w;
}

// Relit où en est la mise à jour. asked : une recherche a été demandée ici, son résultat compte plus que l'état.
static void refresh(struct window *w, int asked) {
    w->state = update_state();
    w->busy = update_busy();
    if (w->busy || asked) update_status(w->status, sizeof w->status);
    else if (update_is_dev(w->current) && w->state == UPDATE_NONE) strcpy(w->status, tr("Development build, not updated by itself"));
    else snprintf(w->status, sizeof w->status, "%s", state_text());
}

// Ce qui change dans la version proposée (ou, à jour, dans celle-ci).
static void draw_notes(const struct window *w) {
    cJSON *release = update_release();
    const char *version = json_text(release, "version");
    if (version[0]) {
        char title[UPDATE_VERSION_SIZE + 16], date[UPDATE_VERSION_SIZE];
        update_short(version, date, sizeof date);
        snprintf(title, sizeof title, "%s%s", w->state == UPDATE_NONE ? tr("In ") : tr("New: "), date);
        struct ui_rect r = w->notes;
        ui_text_fit(r.x, r.y, r.w, title, UI_TEXT, 1, BLACK);
        r.y += UI_TEXT + UI_GAP / 2, r.h -= UI_TEXT + UI_GAP / 2;
        ui_text_wrap(r, json_text(release, "notes"), UI_TEXT, 0, 0, BLACK);
    }
    cJSON_Delete(release);
}

static int beta_on(void) {
    cJSON *settings = settings_read();
    int on = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(settings, UPDATE_BETA));
    cJSON_Delete(settings);
    return on;
}

static void draw(const struct window *w) {
    ui_modal(w->box);
    char title[UPDATE_VERSION_SIZE + 16];
    snprintf(title, sizeof title, tr("Version %s"), w->current);
    ui_modal_header(w->box, w->kind == VERSION_OFFER ? tr("Update available") : title, w->status, 0);
    draw_notes(w);
    if (w->beta.h) {
        ui_text(w->beta.x, w->beta.y + (w->beta.h - UI_TEXT) / 2, tr("Beta versions"), UI_TEXT, 1, BLACK);
        ui_toggle(w->beta, beta_on());
    }
    if (w->kind == VERSION_OFFER) {
        ui_button(w->left, tr("Later"), UI_PLAIN);
    } else if (w->previous[0]) {
        char date[UPDATE_VERSION_SIZE], label[UPDATE_VERSION_SIZE + 16];
        update_short(w->previous, date, sizeof date);
        // Après un retour, l'autre version est la plus récente.
        snprintf(label, sizeof label, "%s %s", strcmp(w->previous, w->current) < 0 ? "Go back to" : "Switch to", date);
        ui_button(w->left, label, w->busy ? UI_DISABLED : UI_PLAIN);
    }
    ui_button(w->action, w->state == UPDATE_READY ? tr("Install") : tr("Check now"), w->busy ? UI_DISABLED : UI_FILLED);
}

// bin/update a laissé sa demande à boot.sh : l'accueil se ferme et start.sh redémarre la liseuse.
static void restart_with(const char *command, const char *message) {
    ui_message(message);
    int ok = run(command);
    if (ok) exit(0);
    char status[128];
    update_status(status, sizeof status);
    ui_message_hide();
    ui_say(status, 2500);
}

static void go_back(const struct window *w) {
    char date[UPDATE_VERSION_SIZE], question[100];
    update_short(w->previous, date, sizeof date);
    snprintf(question, sizeof question, tr("Restart with %s?"), date);
    if (ui_confirm(question, tr("Restart"), tr("Cancel"))) restart_with("rollback", tr("Restarting…"));
}

void version_window(int kind) {
    struct window w = layout(kind);
    uint32_t *under = ui_save(w.area);
    int asked = 0;
    refresh(&w, asked);
    draw(&w);
    ui_show(w.area);
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, 1000);
        if ((type == UI_BUTTON && e.down) || type == UI_HOME) break;
        if (type == UI_TAP) {
            if (!ui_inside(w.box, e.x, e.y)) break; // à côté : fermer
            int left = ui_inside(w.left, e.x, e.y);
            if (left && kind == VERSION_OFFER) break; // Later
            if (w.busy) continue;
            if (left && w.previous[0]) go_back(&w);
            if (w.beta.h && ui_inside(w.beta, e.x, e.y)) { // l'autre canal : regarder tout de suite ce qu'il propose
                settings_set_bool(UPDATE_BETA, !beta_on());
                draw(&w);
                ui_show(w.box);
                if (!update_is_dev(w.current)) start_check(0), asked = 1;
            }
            if (ui_inside(w.action, e.x, e.y)) {
                if (w.state == UPDATE_READY) restart_with("install", tr("Installing, then restarting…"));
                else start_check(update_is_dev(w.current)), asked = 1;
            }
        } else if (type != UI_TIMEOUT) {
            continue;
        }
        struct window before = w;
        refresh(&w, asked);
        if (w.busy == before.busy && w.state == before.state && !strcmp(w.status, before.status)) continue;
        draw(&w);
        ui_show(w.box);
    }
    if (under) ui_restore(w.area, under);
    free(under);
    ui_show(w.area);
}
