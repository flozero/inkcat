#include "bluetooth.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "paths.h"

int bt_enabled(void) {
    return access(BT_FLAG, F_OK) == 0;
}

// Lance bt.sh avec args ; sa sortie dans out (si non NULL). Rend le code de sortie, -1 si bt.sh manque.
static int script(const char *args, char *out, int size) {
    char path[600], command[800];
    snprintf(path, sizeof path, "%s/bt.sh", path_root());
    if (access(path, R_OK) != 0) return -1;
    snprintf(command, sizeof command, "sh '%s' %s 2>/dev/null", path, args);
    FILE *p = popen(command, "r");
    if (!p) return -1;
    int n = 0;
    char line[256];
    while (fgets(line, sizeof line, p)) {
        if (out && n < size - 1) {
            snprintf(out + n, size - n, "%s", line);
            n += (int)strlen(out + n);
        }
    }
    if (out && size) out[n < size ? n : size - 1] = 0;
    int status = pclose(p);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

void bt_enable(int on) {
    if (on) {
        FILE *flag = fopen(BT_FLAG, "w");
        if (flag) fclose(flag);
        char path[600], command[800];
        snprintf(path, sizeof path, "%s/bt.sh", path_root());
        snprintf(command, sizeof command, "setsid sh '%s' on > /dev/null 2>&1 &", path);
        system(command);
    } else {
        unlink(BT_FLAG);
        script("off", NULL, 0);
    }
}

int bt_list(struct bt_device *out, int max) {
    static char text[16384];
    if (script("list", text, sizeof text) < 0) return 0;
    int count = 0;
    for (char *line = strtok(text, "\n"); line && count < max; line = strtok(NULL, "\n")) {
        struct bt_device *d = &out[count];
        memset(d, 0, sizeof *d);
        char *field[5] = {0};
        int k = 0;
        for (char *c = line; k < 5; k++) {
            field[k] = c;
            char *bar = strchr(c, '|');
            if (!bar) break;
            *bar = 0;
            c = bar + 1;
        }
        if (k < 4) continue;
        snprintf(d->address, sizeof d->address, "%s", field[0]);
        snprintf(d->name, sizeof d->name, "%s", field[1]);
        d->paired = atoi(field[2]), d->connected = atoi(field[3]), d->audio = atoi(field[4]);
        count++;
    }
    return count;
}

int bt_connected(char *name, int size) {
    if (!bt_enabled()) return 0;
    struct bt_device list[32];
    int count = bt_list(list, 32);
    for (int i = 0; i < count; i++) {
        if (!list[i].connected || !list[i].audio) continue;
        snprintf(name, size, "%s", list[i].name[0] ? list[i].name : list[i].address);
        return 1;
    }
    return 0;
}

void bt_scan(int seconds) {
    char args[32];
    snprintf(args, sizeof args, "scan %d", seconds);
    script(args, NULL, 0);
}

int bt_connect(const char *address) {
    char args[64];
    snprintf(args, sizeof args, "connect %s", address);
    return script(args, NULL, 0) == 0 ? 0 : -1;
}

void bt_disconnect(const char *address) {
    char args[64];
    snprintf(args, sizeof args, "disconnect %s", address);
    script(args, NULL, 0);
}

void bt_forget(const char *address) {
    char args[64];
    snprintf(args, sizeof args, "forget %s", address);
    script(args, NULL, 0);
}
