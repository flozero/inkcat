#include "status.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "lang.h"
#include "settings.h"
#include "timing.h"
#include "wifi.h"

#define BATTERY "/sys/class/power_supply/bd71827_bat/"
#define LIGHT "/sys/class/backlight/lm3630a_led/"

static const char *days[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
static const char *months[] = {"January", "February", "March", "April", "May", "June", "July",
                               "August", "September", "October", "November", "December"};

void status_day(int year, int month, int day, int full, char *out, size_t size) {
    struct tm t = {.tm_year = year - 1900, .tm_mon = month - 1, .tm_mday = day, .tm_hour = 12, .tm_isdst = -1};
    mktime(&t); // le jour de la semaine
    char name[16];
    snprintf(name, sizeof name, "%s", tr(months[t.tm_mon]));
    if (lang_french()) name[0] |= 32; // la minuscule : « Samedi 19 décembre »
    if (full) snprintf(out, size, tr("%s, %s %d"), tr(days[t.tm_wday]), name, t.tm_mday); // Saturday, December 19
    else snprintf(out, size, "%s", tr(days[t.tm_wday]));
}

void status_date(char *date, int date_size, char *clock, int clock_size) {
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t); // le fuseau : /etc/localtime (Toronto sur la liseuse)
    status_day(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, 1, date, (size_t)date_size);
    snprintf(clock, clock_size, "%02d:%02d", t.tm_hour, t.tm_min);
}

int status_ms_to_next_minute(void) {
    struct timespec now;
    clock_gettime(CLOCK_REALTIME, &now);
    return (int)(60000 - (now.tv_sec % 60) * 1000 - now.tv_nsec / 1000000) + 50; // un peu après
}

// Lit un nombre dans un fichier (sysfs). -1 si impossible.
static int read_number(const char *path) {
    FILE *f = fopen(path, "r");
    int value = -1;
    if (f) {
        if (fscanf(f, "%d", &value) != 1) value = -1;
        fclose(f);
    }
    return value;
}

static void write_number(const char *path, int value) {
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "%d", value);
    fclose(f);
}

// La jauge du pilote (capacity) peut rester bloquée : le 20 décembre, 49 % toute la journée en charge,
// à 4,40 V. On l'estime donc aussi d'après la tension, et on montre la plus haute des deux (jamais moins
// que la jauge). Les tables sont celles du pilote (batt_params, batterie 29) :
// - en fin de charge (tension tenue à 4,40 V), le courant qui entre dit le niveau (calc_soc_table) ;
// - sinon, la tension à vide (la tension moins la chute dans la batterie, ~0,2 ohm, à vue) sur ocv_table,
//   un point tous les 5 % de 100 à -5 (le premier et le deuxième valent 100).
static const int ocv_table[] = {4400000, 4387283, 4333795, 4279773, 4224246, 4169662, 4117493, 4068692,
                                4023949, 3982687, 3931147, 3887223, 3857455, 3835101, 3816777, 3801194,
                                3783395, 3761440, 3736508, 3710244, 3680065, 3579898, 2950991};
#define OCV_POINTS (int)(sizeof ocv_table / sizeof ocv_table[0])

static int soc_of_ocv(int uv) {
    if (uv >= ocv_table[0]) return 100;
    for (int i = 1; i < OCV_POINTS; i++) {
        if (uv >= ocv_table[i]) { // entre le point i (105 - 5i %) et le point i - 1
            int high = i == 1 ? 100 : 110 - 5 * i, low = 105 - 5 * i;
            int soc = low + (high - low) * (uv - ocv_table[i]) / (ocv_table[i - 1] - ocv_table[i]);
            return soc < 0 ? 0 : soc;
        }
    }
    return 0;
}

// En fin de charge : 90 % à 350 mA, puis 95 % à 212 mA … 100 % à 75 mA.
static int soc_of_charge_current(int ua) {
    static const int ma[] = {350, 212, 185, 157, 130, 102, 75}, soc[] = {90, 95, 96, 97, 98, 99, 100};
    int i = ua / 1000;
    if (i >= ma[0]) return soc[0];
    for (int k = 1; k < 7; k++) {
        if (i >= ma[k]) return soc[k - 1] + (soc[k] - soc[k - 1]) * (ma[k - 1] - i) / (ma[k - 1] - ma[k]);
    }
    return 100;
}

static int battery_from_voltage(void) {
    int uv = read_number(BATTERY "voltage_now"), ua = read_number(BATTERY "current_now"); // ua > 0 : elle charge
    if (uv <= 0) return -1;
    FILE *f = fopen(BATTERY "status", "r");
    char state[32] = "";
    if (f) {
        if (!fgets(state, sizeof state, f)) state[0] = 0;
        fclose(f);
    }
    if (!strncmp(state, "Full", 4)) return 100;
    if (ua > 0 && uv >= 4380000) return soc_of_charge_current(ua);
    return soc_of_ocv(uv - ua / 5); // 0,2 ohm : 1 µA donne 0,2 µV
}

int status_battery(void) {
    int gauge = read_number(BATTERY "capacity"), voltage = battery_from_voltage();
    return voltage > gauge ? voltage : gauge;
}

// Branchée : le chargeur est là (même batterie pleine, où le pilote dit « Full » et ne charge plus).
// online vaut 1 ou 2 selon le chargeur (2 : un port USB d'ordinateur, vu le 20 décembre), 0 sans rien.
int status_charging(void) {
    if (read_number("/sys/class/power_supply/bd71827_ac/online") > 0) return 1;
    FILE *f = fopen(BATTERY "status", "r");
    char state[32] = "";
    if (f) {
        if (!fgets(state, sizeof state, f)) state[0] = 0;
        fclose(f);
    }
    return !strncmp(state, "Charging", 8);
}

int status_wifi(void) {
    // /proc/net/wireless : une ligne « wlan0: … » quand l'interface est là, le niveau en 4e colonne.
    // Les nombres finissent par un point quand ils viennent d'être mis à jour, sinon non.
    FILE *f = fopen("/proc/net/wireless", "r");
    if (!f) return 0;
    char line[256];
    int level = 0, found = 0;
    while (fgets(line, sizeof line, f)) {
        if (sscanf(line, " wlan0: %*s %*d%*[. ]%d", &level) == 1) found = 1;
    }
    fclose(f);
    if (!found || !wifi_connected()) return 0;
    return wifi_bars(level > 0 ? level - 256 : level); // 214 → -42 dBm
}

int light_brightness(void) {
    int value = read_number(LIGHT "brightness");
    return value < 0 ? 0 : value;
}

void light_set_brightness(int value) {
    write_number(LIGHT "brightness", value);
}

int light_warmth_max(void) {
    int max = read_number(LIGHT "max_color");
    return max > 0 ? max : 10;
}

// Le fichier color va à l'envers : max_color = le plus froid, 0 = le plus chaud (comme KOReader).
int light_warmth(void) {
    int color = read_number(LIGHT "color");
    return color < 0 ? 0 : light_warmth_max() - color;
}

void light_set_warmth(int value) {
    write_number(LIGHT "color", light_warmth_max() - value);
}

void light_save(void) {
    settings_set_number("brightness", light_brightness());
    settings_set_number("warmth", light_warmth());
}

int light_auto(void) {
    cJSON *all = settings_read();
    int on = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(all, "auto_warmth"));
    cJSON_Delete(all);
    return on;
}

void light_set_auto(int on) {
    settings_set_bool("auto_warmth", on);
    if (on) light_auto_tick(1);
}

// La chaleur voulue à cette heure (en heures, 13.5 = 13 h 30), de 0 à max.
static int auto_warmth(double hour, int max) {
    if (hour < 6) return max;
    if (hour < 7) return (int)(max * (7 - hour) + 0.5);
    if (hour < 18) return 0;
    if (hour < 22) return (int)(max * (hour - 18) / 4 + 0.5);
    return max;
}

void light_auto_tick(int force) {
    static long next;
    long now = now_ms();
    if (!force && now < next) return;
    next = now + 60000;
    if (!light_auto()) return;
    time_t t = time(NULL);
    struct tm local;
    localtime_r(&t, &local);
    int target = auto_warmth(local.tm_hour + local.tm_min / 60.0, light_warmth_max());
    if (target == light_warmth()) return;
    light_set_warmth(target);
    settings_set_number("warmth", target); // start.sh et le réveil la remettent
}
