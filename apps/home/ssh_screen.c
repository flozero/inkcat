#include "ssh_screen.h"

#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "buttons.h"
#include "lang.h"
#include "paths.h"
#include "ui.h"
#include "wifi.h"

#define PASSWORD_MIN 8

enum { SSH_ON, SSH_OFF, SSH_OPEN }; // ce que rend « ssh.sh state » ; SSH_OPEN : ouvert, sans mot de passe

// Lance ssh.sh et rend son code (-1 : il manque). Le mot de passe passe par son entrée : dans la commande, il se verrait
// dans la liste des programmes.
static int script(const char *action, const char *password) {
    char path[600], command[700];
    snprintf(path, sizeof path, "%s/ssh.sh", path_root());
    if (access(path, R_OK) != 0) return -1;
    snprintf(command, sizeof command, "sh '%s' %s > /dev/null 2>&1", path, action);
    FILE *p = popen(command, "w");
    if (!p) return -1;
    if (password) fprintf(p, "%s\n", password);
    int status = pclose(p);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static int state(void) {
    int code = script("state", NULL);
    return code == SSH_ON || code == SSH_OPEN ? code : SSH_OFF;
}

void ssh_screen_text(char *out, size_t size) {
    int now = state();
    snprintf(out, size, "%s", now == SSH_OFF ? tr("Off") : now == SSH_OPEN ? tr("No password") : tr("On"));
}

enum { ROW_SWITCH, ROW_PASSWORD, ROW_COMMAND, ROWS };

static struct ui_rect row_rect(int i) {
    return (struct ui_rect){UI_MARGIN, UI_BAR_HEIGHT + UI_GAP + i * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

static void draw_row(int i, const char *label, const char *detail) {
    struct ui_rect r = row_rect(i);
    int y = r.y + (r.h - UI_TEXT - UI_TEXT_SMALL - 8) / 2;
    ui_text(r.x, y, label, UI_TEXT, 1, BLACK);
    ui_text(r.x, y + UI_TEXT + 8, detail, UI_TEXT_SMALL, 0, BLACK);
    ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
}

static void show(void) {
    int now = state();
    ui_clear();
    ui_title_bar(tr("SSH"), NULL);
    draw_row(ROW_SWITCH, tr("Open SSH"), tr("A computer on the same Wi-Fi can control the reader"));
    ui_toggle(row_rect(ROW_SWITCH), now != SSH_OFF);
    ui_pressable_row(row_rect(ROW_SWITCH));
    if (now != SSH_OFF) {
        char address[64], command[96];
        wifi_address(address, sizeof address);
        snprintf(command, sizeof command, "ssh root@%s", address);
        draw_row(ROW_PASSWORD, tr("Password"), now == SSH_OPEN ? tr("Not set: anyone on this Wi-Fi can connect") : tr("Change it"));
        ui_chevron(row_rect(ROW_PASSWORD));
        ui_pressable_row(row_rect(ROW_PASSWORD));
        draw_row(ROW_COMMAND, tr("On the computer"), address[0] ? command : tr("Turn on Wi-Fi to see the address"));
    }
    ui_show((struct ui_rect){0, 0, screen.width, screen.height});
}

// Demande un mot de passe, puis lance ssh.sh (« on » ou « password »).
static void ask_password(const char *action) {
    char password[64] = "";
    if (!ui_keyboard(tr("Choose a password"), password, sizeof password)) return;
    if (strlen(password) < PASSWORD_MIN) {
        ui_say(tr("8 characters at least"), 2000);
        return;
    }
    if (script(action, password) != 0) ui_say(tr("Could not set the password"), 2000);
}

int ssh_screen(void) {
    show();
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_HOME) return 1;
        if (type == UI_BUTTON && e.down && e.button == BUTTON_BACK) return 0;
        if (type != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0;
        int off = state() == SSH_OFF;
        if (ui_inside(row_rect(ROW_SWITCH), e.x, e.y)) {
            if (off) ask_password("on");
            else script("off", NULL);
            show();
        } else if (!off && ui_inside(row_rect(ROW_PASSWORD), e.x, e.y)) {
            ask_password("password");
            show();
        }
    }
}
