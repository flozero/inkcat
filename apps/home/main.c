// L'accueil : en haut, la barre d'état (lib/status_bar.h, avec l'heure à gauche comme partout),
// la météo (widget.h : la toucher pour la ville, l'unité, l'app Météo), puis les apps, comme sur un
// téléphone : une rangée d'icônes, le nom dessous, sans cadre : Reading (les lecteurs), Drawing (bin/notes), Files,
// Games, Timer, Settings. Dessous : la dernière lecture et les nouveaux chapitres (resume.h).
// La météo n'a pas de tuile : son app s'ouvre par « Open Weather », dans la fenêtre de la météo.
// Settings : le wifi (allumé ou coupé), le réseau et l'adresse IP de la liseuse ; la mémoire (prise, libre, et
// la part de Books, Mangas, Audiobooks) ; l'adresse du serveur ; les apps à montrer ou non (apps_screen.h) ; la sauvegarde (backup_panel.h), qui se fait aussi
// seule, en fond ; la version de kobo-os et ses mises à jour (version.h).
// La maison de la barre d'état ramène ici d'où qu'on soit (une app la quitte avec UI_EXIT_HOME).
//
// Le centre de contrôle (luminosité, chaleur) et la liste des réseaux wifi s'ouvrent sous la barre
// d'état (lib/panels.h), comme dans toutes les apps. Reading ouvre un écran avec les apps de lecture (Manga, Books…)
// et le temps de lecture de la semaine (stats_panel.h).
// Une tuile lance bin/<programme> (à côté de bin/home) et attend qu'il se termine : l'app revient
// ici en quittant. Une app pas encore là : « soon » sous son nom.
// L'heure de la barre d'état se met à jour chaque minute, juste la barre.
//
// Usage : ./run.sh apps/home (l'émulateur) ou tools/kobo run (la liseuse).

#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "backup.h"
#include "backup_files.h"
#include "backup_panel.h"
#include "buttons.h"
#include "date_screen.h"
#include "display.h"
#include "icons.h"
#include "lang.h"
#include "paths.h"
#include "resume.h"
#include "server.h"
#include "settings.h"
#include "status_bar.h"
#include "status.h"
#include "stats_panel.h"
#include "switches.h"
#include "sleep_screen.h"
#include "ssh_screen.h"
#include "storage_screen.h"
#include "timing.h"
#include "ui.h"
#include "update_row.h"
#include "usb.h"
#include "version.h"
#include "widget.h"
#include "wifi.h"

struct tile {
    const char *label;
    const char *program; // dans bin/ (NULL : un écran de l'accueil)
    void (*icon)(struct ui_rect r, uint32_t ink, uint32_t paper);
    void (*screen)(void); // sans programme : l'écran à ouvrir
};
static void reading_screen(void), settings_screen(void);
static const struct tile home_tiles[] = {
    {"Reading", NULL, icon_reading, reading_screen},
    {"Drawing", "notes", icon_notes, NULL},
    {"Files", "files", icon_files, NULL},
    {"Games", "games", icon_games, NULL},
    {"Timer", "timer", icon_timer, NULL},
    {"Settings", NULL, icon_settings, settings_screen},
};
#define HOME_TILES 6
// L'app Météo : pas sur la grille, lancée par « Open Weather » (widget.h).
static const struct tile weather_app = {"Weather", "meteo", icon_weather, NULL};
// Les apps de lecture, dans l'écran Reading.
static const struct tile reading_tiles[] = {
    {"Manga", "mangas", icon_mangas, NULL},
    {"Books", "livres", icon_books, NULL},
    {"Audio", "audiobooks", icon_audiobooks, NULL},
    {"Words", "words", icon_words, NULL},
};
#define READING_TILES 4

// Celles à montrer : pas les apps éteintes dans Settings → Apps, ni Reading si toutes ses apps le sont.
static struct tile home_shown[HOME_TILES], reading_shown[READING_TILES];
static int home_count, reading_count, weather_on;

static void load_tiles(void) {
    home_count = reading_count = 0;
    for (int i = 0; i < READING_TILES; i++) {
        if (!app_hidden(reading_tiles[i].program)) reading_shown[reading_count++] = reading_tiles[i];
    }
    for (int i = 0; i < HOME_TILES; i++) {
        const struct tile *t = &home_tiles[i];
        if (t->program ? app_hidden(t->program) : t->screen == reading_screen && !reading_count) continue;
        home_shown[home_count++] = *t;
    }
    weather_on = !app_hidden(weather_app.program);
}

// La grille, sur toute la largeur entre les marges : une case = l'icône, puis son nom. L'accueil : une seule rangée.
#define READING_COLUMNS 4
// L'icône, dans un carré en haut de la case : plus petite sur l'accueil, pour six apps de front.
#define HOME_ICON 176
#define READING_ICON 224
#define CELL_HEIGHT(icon) ((icon) + 96)
#define HOME_TOP (UI_STATUS_HEIGHT + UI_GAP + (weather_on ? WIDGET_HEIGHT + 2 * UI_GAP : 0) + UI_GAP) // sous la météo et son trait
#define RESUME_TOP (HOME_TOP + CELL_HEIGHT(HOME_ICON) + UI_GAP) // sous les icônes (resume.h)
#define READING_TOP (UI_BAR_HEIGHT + 2 * UI_GAP)

static struct ui_rect cell_rect(int top, int columns, int icon, int i) {
    int width = (screen.width - 2 * UI_MARGIN) / columns, height = CELL_HEIGHT(icon);
    return (struct ui_rect){UI_MARGIN + (i % columns) * width, top + (i / columns) * height, width, height};
}

static struct ui_rect home_tile_rect(int i) {
    return cell_rect(HOME_TOP, home_count, HOME_ICON, i);
}

static struct ui_rect reading_tile_rect(int i) {
    return cell_rect(READING_TOP, READING_COLUMNS, READING_ICON, i);
}

static int installed(const struct tile *t) {
    if (!t->program) return 1;
    char path[512];
    return access(path_join(path, sizeof path, "bin", t->program), X_OK) == 0;
}

// ---------------------------------------------------------------------------
// Dessin
// ---------------------------------------------------------------------------

// Une case : l'icône (sur un fond noir arrondi quand le doigt est dessus), le nom centré dessous.
static void draw_tile(const struct tile *t, struct ui_rect r, int pressed) {
    ui_fill(r, WHITE);
    int size = r.h - CELL_HEIGHT(0);
    struct ui_rect icon = {r.x + (r.w - size) / 2, r.y, size, size};
    uint32_t ink = pressed ? WHITE : BLACK;
    if (pressed) ui_fill_round(icon, UI_RADIUS, BLACK);
    t->icon(icon, ink, pressed ? BLACK : WHITE);
    int y = icon.y + icon.h + UI_GAP / 2;
    ui_text_center((struct ui_rect){r.x, y, r.w, UI_TEXT}, tr(t->label), UI_TEXT, 1, BLACK);
    // Une clé USB branchée : « USB » sur l'icône de Files, en haut à droite.
    if (t->program && !strcmp(t->program, "files") && usb_key_mounted()) {
        struct ui_rect badge = {icon.x + icon.w - 84, icon.y + 4, 84, 44};
        ui_fill_round(badge, 22, ink);
        ui_text_center((struct ui_rect){badge.x, badge.y + (badge.h - UI_TEXT_SMALL) / 2, badge.w, UI_TEXT_SMALL}, tr("USB"),
                       UI_TEXT_SMALL, 1, pressed ? BLACK : WHITE);
    }
    if (!installed(t)) ui_text_center((struct ui_rect){r.x, y + UI_TEXT + 4, r.w, UI_TEXT_SMALL}, tr("soon"), UI_TEXT_SMALL, 0, BLACK);
}

static void draw_home(void) {
    load_tiles();
    ui_clear();
    ui_status_bar(1);
    if (weather_on) {
        widget_load(); // une app a pu changer les données (Météo) ou l'unité
        widget_draw();
        struct ui_rect w = widget_rect();
        ui_fill((struct ui_rect){w.x, w.y + w.h + UI_GAP, w.w, UI_HAIRLINE}, BLACK);
    }
    for (int i = 0; i < home_count; i++) draw_tile(&home_shown[i], home_tile_rect(i), 0);
    resume_load(); // pareil : ce qu'on vient de lire
    resume_draw(RESUME_TOP);
    update_row_draw();
}

static void draw_reading(void) {
    ui_clear();
    ui_title_bar(tr("Reading"), NULL);
    for (int i = 0; i < reading_count; i++) draw_tile(&reading_shown[i], reading_tile_rect(i), 0);
    stats_panel_draw(READING_TOP + CELL_HEIGHT(READING_ICON) + UI_GAP);
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

// Lance une app (son programme dans bin/, ses arguments, NULL) et attend qu'elle se termine. L'appelant redessine
// son écran. Rend 1 si l'app est sortie par la maison de la barre d'état (UI_EXIT_HOME).
static int run(char *const command[]) {
    char path[512];
    path_join(path, sizeof path, "bin", command[0]);
    printf("lance %s\n", path);
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        execv(path, command);
        perror(path);
        _exit(127);
    }
    int status = 0;
    if (pid > 0) waitpid(pid, &status, 0);
    printf("%s terminé (code %d)\n", command[0], WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    fflush(stdout);
    // Ce que l'app a reçu, nous l'avons reçu aussi (chaque lecteur du tactile a sa copie) : on le jette.
    ui_flush_input();
    display_forget(); // l'app a dessiné : l'état des points est à relire
    return WIFEXITED(status) && WEXITSTATUS(status) == UI_EXIT_HOME;
}

static int launch(const struct tile *t) {
    return run((char *[]){(char *)t->program, NULL});
}

// Une grille de tuiles : le doigt posé (enfoncée), levé dessus (1 : lancer) ou à côté (0).
// Rend la tuile choisie, ou -1. Les tuiles « soon » ne s'enfoncent pas.
static int tile_down(const struct tile *tiles, int count, struct ui_rect (*rect)(int), int x, int y) {
    for (int i = 0; i < count; i++) {
        if (!ui_inside(rect(i), x, y)) continue;
        if (installed(&tiles[i])) {
            draw_tile(&tiles[i], rect(i), 1);
            ui_show_fast(rect(i));
        }
        return i;
    }
    return -1;
}

static int tile_up(const struct tile *tiles, struct ui_rect (*rect)(int), int i, const struct ui_event *e) {
    if (i < 0) return 0;
    int chosen = e->type != UI_SWIPE && ui_inside(rect(i), e->x, e->y);
    if (!installed(&tiles[i])) {
        if (chosen) ui_say(tr("Coming soon"), 1500);
        return 0;
    }
    if (!chosen) {
        draw_tile(&tiles[i], rect(i), 0);
        ui_show(rect(i));
    }
    return chosen;
}

// L'écran Reading : les apps de lecture. Revient à l'accueil avec la flèche (ou le bouton de page arrière).
static void reading_screen(void) {
    draw_reading();
    ui_show((struct ui_rect){0, 0, screen.width, screen.height});
    int held = -1;
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_HOME || (type == UI_BUTTON && e.down && e.button == BUTTON_BACK)) return;
        if (type == UI_DOWN) {
            held = tile_down(reading_shown, reading_count, reading_tile_rect, e.x, e.y);
            continue;
        }
        if (type != UI_TAP && type != UI_UP && type != UI_SWIPE) continue;
        int i = held;
        held = -1;
        if (i < 0 && type == UI_TAP && ui_title_bar_hit(e.x, e.y) == UI_BACK) return;
        if (tile_up(reading_shown, reading_tile_rect, i, &e)) {
            if (launch(&reading_shown[i])) return; // la maison : tout droit à l'accueil
            draw_reading();
            ui_show_open(); // le retour d'une app : avec un flash
        }
    }
}

// ---------------------------------------------------------------------------
// Settings : le wifi, le réseau, la langue, l'heure, la veille, le serveur, les apps, ce qui est automatique, la sauvegarde, la mémoire, le SSH, la version
// ---------------------------------------------------------------------------

#define SETTINGS_TOP (UI_BAR_HEIGHT + UI_GAP)
enum { ROW_WIFI, ROW_NETWORK, ROW_LANGUAGE, ROW_DATE, ROW_SLEEP, ROW_SERVER, ROW_APPS, ROW_AUTOMATIC, ROW_BACKUP, ROW_STORAGE, ROW_SSH, ROW_VERSION, SETTINGS_ROWS };

static struct ui_rect settings_row(int i) {
    return (struct ui_rect){UI_MARGIN, SETTINGS_TOP + i * UI_ROW_SMALL, screen.width - 2 * UI_MARGIN, UI_ROW_SMALL};
}

// L'adresse du serveur, sans « https:// » ni mot de passe.
static void server_text(char *out, size_t size) {
    char base[400], auth[500];
    if (server_address(base, sizeof base, auth, sizeof auth) < 0) snprintf(out, size, tr("Not set"));
    else snprintf(out, size, "%s", strstr(base, "://") + 3);
}

// Le réseau et l'adresse IP : « Home · 192.168.1.20 », "" sans connexion.
static void network_text(char *out, size_t size) {
    char name[64], address[64];
    out[0] = 0;
    if (wifi_current(name, sizeof name) != 1) return;
    wifi_address(address, sizeof address);
    snprintf(out, size, "%.24s%s%s", name, address[0] ? " · " : "", address);
}

// Une ligne : le nom à gauche, la valeur à droite (ou l'interrupteur), un trait fin dessous. Celles qui ouvrent
// quelque chose ont une flèche ›.
static void draw_setting(int i) {
    struct ui_rect r = settings_row(i);
    ui_fill(r, WHITE);
    static const char *names[SETTINGS_ROWS] = {"Wi-Fi", "Network",   "Language", "Date and time", "Sleep", "Server",
                                               "Apps",  "Automatic", "Backup",   "Storage",       "SSH",   "Version"};
    int middle = r.y + (r.h - UI_TEXT) / 2;
    ui_text(r.x, middle, tr(names[i]), UI_TEXT, 0, BLACK);
    char value[400] = "";
    int on = wifi_enabled();
    if (i == ROW_WIFI) ui_toggle(r, on);
    if (i == ROW_NETWORK && on) network_text(value, sizeof value);
    if (i == ROW_LANGUAGE) snprintf(value, sizeof value, "%s", lang_french() ? "Français" : "English");
    if (i == ROW_DATE) date_screen_text(value, sizeof value);
    if (i == ROW_SERVER) server_text(value, sizeof value);
    if (i == ROW_SLEEP) sleep_screen_text(value, sizeof value);
    if (i == ROW_APPS) switches_text(SWITCHES_APPS, value, sizeof value);
    if (i == ROW_AUTOMATIC) switches_text(SWITCHES_AUTOMATIC, value, sizeof value);
    if (i == ROW_STORAGE) storage_screen_text(value, sizeof value);
    if (i == ROW_SSH) ssh_screen_text(value, sizeof value);
    if (i == ROW_BACKUP) backup_panel_last(value, sizeof value);
    if (i == ROW_VERSION) version_text(value, sizeof value);
    if (i != ROW_WIFI) {
        if (!value[0]) snprintf(value, sizeof value, "%s", on ? tr("Not connected") : tr("Off"));
        int right = r.x + r.w - (i >= ROW_LANGUAGE ? UI_ICON : 0), room = right - r.x - 260;
        int width = ui_text_width(value, UI_TEXT, 1);
        ui_text_fit(right - (width < room ? width : room), middle, room, value, UI_TEXT, 1, BLACK);
    }
    ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
    if (i >= ROW_LANGUAGE) ui_chevron(r);
    if (i >= ROW_LANGUAGE || i == ROW_WIFI) ui_pressable_row(r);
}

// La langue : un menu avec les deux. 1 si elle a changé.
static int choose_language(void) {
    struct ui_filter menu = {tr("Language"), {"English", "Français"}, lang_french()};
    if (!ui_filter_menu(&menu, 1)) return 0;
    lang_set_french(menu.current);
    return 1;
}

// L'adresse du serveur (Manga, Books, Audio, Backup, les mises à jour), au clavier, puis un essai.
static void edit_server(void) {
    char url[400], before[400], error[200];
    server_url(url, sizeof url);
    strcpy(before, url);
    if (!ui_keyboard(tr("Server address"), url, sizeof url) || !url[0]) return;
    if (strcmp(url, before) && server_set_url(url) < 0) {
        ui_say(tr("Could not save the address"), 2000);
        return;
    }
    draw_setting(ROW_SERVER);
    ui_show(settings_row(ROW_SERVER));
    ui_message(tr("Connecting…"));
    int ok = server_check(error, sizeof error) == 0;
    ui_message_hide();
    ui_say(ok ? tr("The server answers") : error, 2000);
}

// Les lignes qui ouvrent un écran : celle sous (x, y), 0 sinon. open_page l'ouvre, et rend 1 si on repart à l'accueil.
static int page_at(int x, int y) {
    static const int pages[] = {ROW_DATE, ROW_SLEEP, ROW_APPS, ROW_AUTOMATIC, ROW_STORAGE, ROW_SSH};
    for (int i = 0; i < 6; i++) {
        if (ui_inside(settings_row(pages[i]), x, y)) return pages[i];
    }
    return 0;
}

static int open_page(int row) {
    if (row == ROW_DATE) return date_screen();
    if (row == ROW_SLEEP) return sleep_screen();
    if (row == ROW_STORAGE) return storage_screen();
    if (row == ROW_SSH) return ssh_screen();
    return switches_screen(row == ROW_APPS ? SWITCHES_APPS : SWITCHES_AUTOMATIC);
}

static void draw_settings(void) {
    ui_clear();
    ui_title_bar(tr("Settings"), NULL);
    for (int i = 0; i < SETTINGS_ROWS; i++) draw_setting(i);
}

// Revient à l'accueil avec la flèche (ou le bouton de page arrière). Le réseau et l'adresse arrivent quelques
// secondes après avoir rallumé le wifi : relus toutes les 2 s.
static void settings_screen(void) {
    char shown[2][64]; // le réseau et l'adresse affichés
    if (wifi_current(shown[0], 64) != 1) shown[0][0] = 0;
    wifi_address(shown[1], 64);
    int on = wifi_enabled();
    draw_settings();
    ui_show((struct ui_rect){0, 0, screen.width, screen.height});
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, 2000);
        if (type == UI_HOME || (type == UI_BUTTON && e.down && e.button == BUTTON_BACK)) return;
        if (type == UI_TIMEOUT) { // seulement si le wifi, le réseau ou l'adresse ont changé
            char now[2][64];
            if (wifi_current(now[0], 64) != 1) now[0][0] = 0;
            wifi_address(now[1], 64);
            if (on != wifi_enabled() || strcmp(now[0], shown[0]) || strcmp(now[1], shown[1])) {
                on = wifi_enabled();
                memcpy(shown, now, sizeof shown);
                for (int i = 0; i < SETTINGS_ROWS; i++) draw_setting(i);
                ui_show((struct ui_rect){0, SETTINGS_TOP, screen.width, SETTINGS_ROWS * UI_ROW_SMALL});
            }
            continue;
        }
        if (type != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return;
        if (ui_inside(settings_row(ROW_LANGUAGE), e.x, e.y) && choose_language()) {
            draw_settings();
            ui_show((struct ui_rect){0, 0, screen.width, screen.height});
            continue;
        }
        if (ui_inside(settings_row(ROW_SERVER), e.x, e.y)) edit_server();
        int page = page_at(e.x, e.y);
        if (page) {
            if (open_page(page)) return; // la maison
            draw_settings();
            ui_show((struct ui_rect){0, 0, screen.width, screen.height});
            continue;
        }
        if (ui_inside(settings_row(ROW_BACKUP), e.x, e.y)) backup_panel(draw_settings);
        if (ui_inside(settings_row(ROW_VERSION), e.x, e.y)) {
            version_window(VERSION_SETTINGS);
            draw_setting(ROW_VERSION);
            ui_show(settings_row(ROW_VERSION));
        }
        if (ui_inside(settings_row(ROW_WIFI), e.x, e.y)) {
            wifi_enable(!wifi_enabled()); // couper attend ~1 s ; rallumer : la connexion vient ensuite
            on = wifi_enabled();
            for (int i = 0; i < SETTINGS_ROWS; i++) draw_setting(i);
            status_bar_redraw(); // l'icône du wifi
            ui_show((struct ui_rect){0, 0, screen.width, settings_row(SETTINGS_ROWS - 1).y + UI_ROW_SMALL});
        }
    }
}

int main(void) {
    backup_unpack_finish(); // une remise en place coupée, avant de lire les réglages
    if (ui_open() < 0) return 1;
    draw_home();
    display_boot(); // au démarrage : rien ne doit rester de l'écran d'avant (« Starting… »)
    version_started();

    // La tuile que le doigt a commencé à toucher (la barre d'état : lib/ui s'en occupe).
    int held_tile = -1, key = usb_key_mounted();
    for (;;) {
        // « Data » choisi dans la barre (ici ou dans une app) : boot.sh donne la mémoire au PC (lib/usb.h).
        if (usb_requested()) return 0;
        // Une clé USB branchée ou retirée : le badge de Files.
        if (usb_key_mounted() != key) {
            key = !key;
            draw_home();
            ui_show((struct ui_rect){0, 0, screen.width, screen.height});
        }
        backup_tick();
        update_row_tick(); // une nouvelle version de kobo-os : une ligne tout en bas
        struct ui_event e;
        int minute = status_ms_to_next_minute();
        int wait = weather_on ? widget_tick(minute) : minute; // la météo : une mise à jour finie, ou des données qui vieillissent
        if (wait < 0 || wait > 3000) wait = 3000; // la clé USB
        if (resume_tick()) ui_show(resume_rect()); // de nouveaux chapitres
        int type = ui_wait(&e, wait);
        if (type == UI_TIMEOUT) {
            if (wait < minute) continue; // on regardait seulement la météo
            // Une nouvelle minute.
            ui_status_bar(1); // l'heure, la batterie et le wifi
            ui_show(ui_status_rect());
            continue;
        }
        if (type == UI_DOWN) {
            held_tile = tile_down(home_shown, home_count, home_tile_rect, e.x, e.y);
            continue;
        }
        if (type != UI_TAP && type != UI_UP && type != UI_SWIPE) continue;
        if (type == UI_TAP && held_tile < 0 && update_row_tap(e.x, e.y)) continue;
        if (type == UI_TAP && held_tile < 0 && weather_on && ui_inside(widget_rect(), e.x, e.y)) {
            if (widget_panel(draw_home)) {
                launch(&weather_app);
                draw_home();
                ui_show_open(); // le retour d'une app : avec un flash
            }
            continue;
        }
        char *const *command = type == UI_TAP && held_tile < 0 ? resume_tap(e.x, e.y) : NULL;
        if (command) {
            run(command);
            draw_home();
            ui_show_open();
            continue;
        }

        // Le doigt se lève : on agit s'il est encore sur ce qu'il a touché.
        int tile = held_tile;
        held_tile = -1;
        if (tile_up(home_shown, home_tile_rect, tile, &e)) {
            if (home_shown[tile].screen) home_shown[tile].screen();
            else launch(&home_shown[tile]);
            draw_home();
            ui_show_open(); // de retour à l'accueil : toujours avec un flash
        }
    }
}
