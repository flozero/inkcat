#include "wifi.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "paths.h"
#include "timing.h"

#define WIFI_OFF_FLAG "/tmp/kobo-os-wifi-off" // aussi dans tools/boot/boot.sh
#define WIFI_PAUSE_FLAG "/tmp/kobo-os-wifi-pause" // pareil ; dedans, le pid de l'app qui lit

// Lance « wpa_cli -i wlan0 args… » et garde ce qu'il écrit dans out. Sans shell : un nom de
// réseau ou un mot de passe avec des espaces ou des guillemets passe tel quel.
// Rend la longueur lue, -1 si wpa_cli n'a pas pu être lancé.
static int wpa(char *out, int size, const char *a, const char *b, const char *c, const char *d) {
    out[0] = 0;
    int pipe_fd[2];
    if (pipe(pipe_fd) < 0) return -1;
    pid_t pid = fork();
    if (pid == 0) {
        dup2(pipe_fd[1], 1);
        close(pipe_fd[0]);
        close(pipe_fd[1]);
        execlp("wpa_cli", "wpa_cli", "-i", "wlan0", a, b, c, d, (char *)NULL);
        _exit(127);
    }
    close(pipe_fd[1]);
    int length = 0;
    ssize_t n;
    while (pid > 0 && length < size - 1 && (n = read(pipe_fd[0], out + length, size - 1 - length)) > 0) length += n;
    out[length] = 0;
    close(pipe_fd[0]);
    int status = 0;
    if (pid > 0) waitpid(pid, &status, 0);
    if (pid < 0 || !WIFEXITED(status) || WEXITSTATUS(status) == 127) return -1;
    return length;
}

// La valeur de « key=… » dans la réponse de status (vide si absente).
static void field(const char *text, const char *key, char *value, int size) {
    value[0] = 0;
    size_t length = strlen(key);
    const char *line = text;
    while (line) {
        if (!strncmp(line, key, length) && line[length] == '=') {
            int n = (int)strcspn(line + length + 1, "\n");
            snprintf(value, size, "%.*s", n, line + length + 1);
            return;
        }
        line = strchr(line, '\n');
        if (line) line++;
    }
}

int wifi_bars(int dbm) {
    return dbm >= -60 ? 3 : dbm >= -72 ? 2 : 1;
}

int wifi_current(char *ssid, int size) {
    char out[2048], state[32];
    ssid[0] = 0;
    if (wpa(out, sizeof out, "status", NULL, NULL, NULL) < 0) return -1;
    field(out, "wpa_state", state, sizeof state);
    // Pendant une recherche (SCANNING), on reste connecté : le réseau est encore là.
    if (strcmp(state, "COMPLETED") && strcmp(state, "SCANNING")) return 0;
    field(out, "ssid", ssid, size);
    return ssid[0] != 0;
}

int wifi_connected(void) {
    char ssid[64];
    return wifi_current(ssid, sizeof ssid) != 0;
}

void wifi_scan(void) {
    char out[64];
    wpa(out, sizeof out, "scan", NULL, NULL, NULL);
}

int wifi_list(struct wifi_network *list, int max) {
    static char out[16384];
    if (wpa(out, sizeof out, "scan_results", NULL, NULL, NULL) < 0) return 0;
    int count = 0;
    // Une ligne : bssid, fréquence, signal, drapeaux, nom (séparés par des tabulations).
    char *line = strchr(out, '\n'); // la première ligne : les titres
    while (line && *++line) {
        char *end = strchr(line, '\n');
        if (end) *end = 0;
        char *columns[5] = {0};
        char *p = line;
        for (int i = 0; i < 5 && p; i++) {
            columns[i] = p;
            p = i < 4 ? strchr(p, '\t') : NULL;
            if (p) *p++ = 0;
        }
        line = end;
        if (!columns[4] || !columns[4][0]) continue; // réseau caché
        struct wifi_network n = {.dbm = atoi(columns[2]), .secured = strstr(columns[3], "WPA") != NULL};
        snprintf(n.ssid, sizeof n.ssid, "%s", columns[4]);
        // Un nom vu plusieurs fois (plusieurs bornes, 2,4 et 5 GHz) : on garde le plus fort.
        int same = -1;
        for (int i = 0; i < count; i++) {
            if (!strcmp(list[i].ssid, n.ssid)) same = i;
        }
        if (same >= 0) {
            if (n.dbm > list[same].dbm) list[same].dbm = n.dbm;
        } else if (count < max) {
            list[count++] = n;
        }
    }
    // Du plus fort au plus faible.
    for (int i = 1; i < count; i++) {
        for (int j = i; j > 0 && list[j].dbm > list[j - 1].dbm; j--) {
            struct wifi_network t = list[j];
            list[j] = list[j - 1];
            list[j - 1] = t;
        }
    }
    return count;
}

// Le numéro du réseau enregistré sous ce nom, -1 s'il n'y en a pas.
static int known_id(const char *ssid) {
    char out[4096];
    if (wpa(out, sizeof out, "list_networks", NULL, NULL, NULL) < 0) return -1;
    // Une ligne : numéro, nom, bssid, drapeaux.
    for (char *line = strchr(out, '\n'); line && *++line; line = strchr(line, '\n')) {
        int id;
        char name[64];
        if (sscanf(line, "%d\t%63[^\t\n]", &id, name) == 2 && !strcmp(name, ssid)) return id;
    }
    return -1;
}

int wifi_known(const char *ssid) {
    return known_id(ssid) >= 0;
}

// Attend d'être connecté à ssid, au plus timeout_ms.
static int wait_for(const char *ssid, int timeout_ms) {
    long end = now_ms() + timeout_ms;
    while (now_ms() < end) {
        char out[2048], state[32], current[64];
        wpa(out, sizeof out, "status", NULL, NULL, NULL);
        field(out, "wpa_state", state, sizeof state);
        field(out, "ssid", current, sizeof current);
        if (!strcmp(state, "COMPLETED") && !strcmp(current, ssid)) return 1;
        sleep_ms(500);
    }
    return 0;
}

int wifi_connect(const char *ssid, const char *password) {
    char out[256], id[16], value[200];
    int added = 0, number = known_id(ssid);
    if (number >= 0) {
        snprintf(id, sizeof id, "%d", number);
    } else {
        if (wpa(out, sizeof out, "add_network", NULL, NULL, NULL) < 0) return 0;
        number = atoi(out);
        snprintf(id, sizeof id, "%d", number);
        added = 1;
        snprintf(value, sizeof value, "\"%s\"", ssid); // wpa_supplicant veut le nom entre guillemets
        wpa(out, sizeof out, "set_network", id, "ssid", value);
        if (password && password[0]) {
            snprintf(value, sizeof value, "\"%s\"", password);
            wpa(out, sizeof out, "set_network", id, "psk", value);
        } else {
            wpa(out, sizeof out, "set_network", id, "key_mgmt", "NONE");
        }
    }
    // select_network coupe les autres réseaux : on les remet ensuite, pour pouvoir y revenir.
    wpa(out, sizeof out, "select_network", id, NULL, NULL);
    int ok = wait_for(ssid, 20000);
    if (!ok && added) wpa(out, sizeof out, "remove_network", id, NULL, NULL);
    wpa(out, sizeof out, "enable_network", "all", NULL, NULL);
    if (ok && added) wpa(out, sizeof out, "save_config", NULL, NULL, NULL);
    if (!ok) wpa(out, sizeof out, "reassociate", NULL, NULL, NULL);
    return ok;
}

int wifi_enabled(void) {
    return access(WIFI_OFF_FLAG, F_OK) != 0;
}

static int run_script(const char *action, int background) {
    char script[600], command[700];
    snprintf(script, sizeof script, "%s/wifi.sh", path_root());
    if (access(script, R_OK) != 0) return -1;
    // Dans sa propre session : wpa_supplicant et dhcpcd survivent à l'app.
    snprintf(command, sizeof command, "setsid sh '%s' %s 1>&2%s", script, action, background ? " &" : "");
    return system(command);
}

int wifi_script(const char *action) {
    return run_script(action, !strcmp(action, "up"));
}

// ---------------------------------------------------------------------------
// La pause pendant la lecture : un fil coupe et rallume, un ordre après l'autre (couper prend ~1 s, rallumer ~5 s)
// ---------------------------------------------------------------------------

static pthread_mutex_t pause_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pause_done = PTHREAD_COND_INITIALIZER;
static int pause_wanted, pause_now, pause_busy; // pause_busy : le fil travaille
static int kept_on; // allumé à la main : plus de pause dans cette app

static void *pause_work(void *unused) {
    (void)unused;
    pthread_mutex_lock(&pause_lock);
    while (pause_now != pause_wanted) {
        int on = pause_now = pause_wanted;
        pthread_mutex_unlock(&pause_lock);
        if (on) {
            FILE *flag = fopen(WIFI_PAUSE_FLAG, "w");
            if (flag) fprintf(flag, "%d\n", (int)getpid()), fclose(flag);
            run_script("down", 0);
        } else {
            unlink(WIFI_PAUSE_FLAG);
            if (wifi_enabled()) run_script("up", 0);
        }
        printf("wifi : %s\n", on ? "en pause pendant la lecture" : "rallumé");
        fflush(stdout);
        pthread_mutex_lock(&pause_lock);
    }
    pause_busy = 0;
    pthread_cond_broadcast(&pause_done);
    pthread_mutex_unlock(&pause_lock);
    return NULL;
}

// L'app se ferme pendant la pause : le wifi revient (en fond, une fois fini de le couper).
static void pause_end(void) {
    pthread_mutex_lock(&pause_lock);
    int cut = pause_now;
    pause_wanted = pause_now; // le fil s'arrête après ce qu'il fait
    while (cut && pause_busy) pthread_cond_wait(&pause_done, &pause_lock);
    pthread_mutex_unlock(&pause_lock);
    if (!cut) return;
    unlink(WIFI_PAUSE_FLAG);
    if (wifi_enabled()) run_script("up", 1);
}

void wifi_pause(int on) {
    static int registered;
    if (on && (kept_on || !wifi_enabled())) return;
    if (!registered) registered = atexit(pause_end) == 0;
    pthread_mutex_lock(&pause_lock);
    pause_wanted = on;
    pthread_t thread;
    if (!pause_busy && pause_now != on && pthread_create(&thread, NULL, pause_work, NULL) == 0) {
        pthread_detach(thread);
        pause_busy = 1;
    }
    pthread_mutex_unlock(&pause_lock);
}

int wifi_paused(void) {
    pthread_mutex_lock(&pause_lock);
    int paused = pause_wanted;
    pthread_mutex_unlock(&pause_lock);
    return paused;
}

void wifi_enable(int on) {
    if (on) {
        unlink(WIFI_OFF_FLAG);
        kept_on = 1;
        if (wifi_paused()) wifi_pause(0);
        else wifi_script("up");
    } else {
        FILE *flag = fopen(WIFI_OFF_FLAG, "w");
        if (flag) fclose(flag);
        wifi_script("down");
    }
}

char *wifi_address(char *out, int size) {
    out[0] = 0;
    struct ifaddrs *list;
    if (getifaddrs(&list) < 0) return out;
    for (struct ifaddrs *a = list; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET || strcmp(a->ifa_name, "wlan0")) continue;
        inet_ntop(AF_INET, &((struct sockaddr_in *)a->ifa_addr)->sin_addr, out, size);
        break;
    }
    freeifaddrs(list);
    return out;
}

int wifi_offline(void) {
    if (!wifi_enabled()) return 1;
    char script[600], address[64];
    snprintf(script, sizeof script, "%s/wifi.sh", path_root());
    if (access(script, R_OK) != 0) return 0; // l'émulateur
    return !wifi_address(address, sizeof address)[0];
}
