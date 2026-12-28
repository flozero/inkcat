#define _GNU_SOURCE // program_invocation_short_name
#include "status_bar.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "clock.h"
#include "countdown.h"
#include "display.h"
#include "download_status.h"
#include "panels.h"
#include "paths.h"
#include "power.h"
#include "status.h"
#include "timing.h"
#include "usb.h"
#include "bluetooth.h"

// ---------------------------------------------------------------------------
// Les icônes
// ---------------------------------------------------------------------------

// Toutes dans un carré de UI_ICON (la batterie : un peu plus large), au trait UI_STROKE.

void icon_wifi(int cx, int cy, int bars, uint32_t ink) {
    int base = cy + 16; // le centre des arcs, en bas
    ui_circle(cx, base - 2, 4, 0, ink);
    for (int i = 1; i <= 3; i++) {
        int thick = bars >= i ? UI_STROKE : UI_HAIRLINE; // les barres absentes : en trait fin
        ui_arc(cx, base, 2 + i * 11, thick, 45, 135, ink);
    }
    if (bars == 0) ui_line(cx - 20, cy - 18, cx + 20, cy + 18, UI_STROKE, ink); // barré
}

// Un petit éclair de 12 × 22, son coin haut gauche en (x, y).
static void icon_bolt(int x, int y, uint32_t ink) {
    int bolt[] = {x + 8, y, x, y + 13, x + 5, y + 13, x + 3, y + 22, x + 12, y + 8, x + 7, y + 8, x + 10, y};
    ui_polygon(bolt, 7, ink);
}

void icon_battery(int x, int cy, int level, int charging, uint32_t ink) {
    struct ui_rect body = {x, cy - 18, 72, 36};
    ui_frame_round(body, 8, UI_STROKE, ink);
    ui_fill_round((struct ui_rect){x + 74, cy - 7, 6, 14}, 2, ink); // le bout
    char text[8];
    snprintf(text, sizeof text, level < 0 ? "?" : "%d", level > 100 ? 100 : level);
    int size = level >= 100 ? 22 : 26;
    if (!charging) {
        ui_text_center(body, text, size, 1, ink);
        return;
    }
    // En charge : le chiffre puis l'éclair, centrés ensemble.
    size = 20;
    int gap = 2, width = ui_text_width(text, size, 1) + gap + 12, left = x + (body.w - width) / 2;
    ui_text(left, cy - size / 2, text, size, 1, ink);
    icon_bolt(left + width - 12, cy - 11, ink);
}

void icon_bluetooth(int cx, int cy, int state, uint32_t ink) {
    int t = state ? UI_STROKE : UI_HAIRLINE;
    ui_line(cx - 2, cy - 21, cx - 2, cy + 21, t, ink);
    ui_line(cx - 2, cy - 21, cx + 10, cy - 10, t, ink);
    ui_line(cx + 10, cy - 10, cx - 13, cy + 10, t, ink);
    ui_line(cx - 13, cy - 10, cx + 10, cy + 10, t, ink);
    ui_line(cx + 10, cy + 10, cx - 2, cy + 21, t, ink);
    if (state == 2) { // un appareil connecté : un point de chaque côté
        ui_circle(cx - 19, cy, 3, 0, ink);
        ui_circle(cx + 17, cy, 3, 0, ink);
    }
}

// Une clé USB : la prise en haut (deux petits trous), le corps dessous.
static void icon_usb(int cx, int cy, uint32_t ink) {
    ui_frame_round((struct ui_rect){cx - 10, cy - 22, 20, 14}, 2, UI_STROKE, ink);
    ui_fill((struct ui_rect){cx - 5, cy - 17, 3, 4}, ink);
    ui_fill((struct ui_rect){cx + 2, cy - 17, 3, 4}, ink);
    ui_fill_round((struct ui_rect){cx - 15, cy - 9, 30, 31}, 6, ink);
}

// Un nuage et une flèche vers le bas : des chapitres se téléchargent.
static void icon_download(int cx, int cy, uint32_t ink, uint32_t paper) {
    static const int puffs[3][3] = {{-13, 0, 11}, {0, -8, 14}, {14, 1, 10}};
    for (int k = 0; k < 2; k++) { // le contour, puis l'intérieur
        int in = k ? UI_STROKE : 0;
        for (int i = 0; i < 3; i++) ui_circle(cx + puffs[i][0], cy + puffs[i][1], puffs[i][2] - in, 0, k ? paper : ink);
        ui_fill((struct ui_rect){cx - 13, cy - 2, 27, 13 - in}, k ? paper : ink);
    }
    ui_line(cx, cy - 6, cx, cy + 14, UI_STROKE, paper); // la flèche passe devant le bas du nuage
    ui_fill((struct ui_rect){cx - 6, cy + 5, 12, 8}, paper);
    ui_line(cx, cy - 6, cx, cy + 14, UI_STROKE, ink);
    int head[] = {cx - 10, cy + 12, cx + 10, cy + 12, cx, cy + 23};
    ui_polygon(head, 3, ink);
}

// Un terminal, « >_ » dans un cadre : quelqu'un est connecté par ssh.
static void icon_ssh(int cx, int cy, uint32_t ink) {
    ui_frame_round((struct ui_rect){cx - 23, cy - 19, 46, 38}, 8, UI_STROKE, ink);
    ui_line(cx - 12, cy - 8, cx - 4, cy, UI_STROKE, ink);
    ui_line(cx - 4, cy, cx - 12, cy + 8, UI_STROKE, ink);
    ui_line(cx + 2, cy + 9, cx + 12, cy + 9, UI_STROKE, ink);
}

// Une maison : le toit en pointe, les murs, la porte (revenir à l'accueil).
static void icon_home(int cx, int cy, uint32_t ink) {
    ui_line(cx - 22, cy - 2, cx, cy - 22, UI_STROKE, ink);
    ui_line(cx, cy - 22, cx + 22, cy - 2, UI_STROKE, ink);
    ui_line(cx - 16, cy - 6, cx - 16, cy + 20, UI_STROKE, ink);
    ui_line(cx + 16, cy - 6, cx + 16, cy + 20, UI_STROKE, ink);
    ui_line(cx - 16, cy + 20, cx + 16, cy + 20, UI_STROKE, ink);
    ui_fill((struct ui_rect){cx - 5, cy + 6, 10, 14}, ink); // la porte
}

// Trois réglages, chacun un trait et son bouton rond (le centre de contrôle).
static void icon_sliders(int cx, int cy, uint32_t ink, uint32_t paper) {
    int knobs[] = {8, -10, 2};
    for (int i = 0; i < 3; i++) {
        int y = cy - 15 + i * 15;
        ui_line(cx - 22, y, cx + 22, y, UI_STROKE, ink);
        ui_circle(cx + knobs[i], y, 7, 0, paper);
        ui_circle(cx + knobs[i], y, 7, UI_STROKE, ink);
    }
}

// Une flèche qui tourne (rafraîchir l'écran).
void icon_refresh(int cx, int cy, uint32_t ink) {
    ui_arc(cx, cy + 2, 19, UI_STROKE, 100, 395, ink);
    // La pointe, au bout de l'arc (en haut, vers la droite).
    int tip[] = {cx - 4, cy - 27, cx + 10, cy - 17, cx - 4, cy - 7};
    ui_polygon(tip, 3, ink);
}

void icon_sun(int cx, int cy, uint32_t ink) {
    ui_circle(cx, cy, 10, UI_STROKE, ink);
    for (int i = 0; i < 8; i++) {
        float a = i * (float)M_PI / 4;
        ui_line(cx + (int)(16 * cosf(a)), cy + (int)(16 * sinf(a)), cx + (int)(23 * cosf(a)),
                cy + (int)(23 * sinf(a)), UI_STROKE, ink);
    }
}

void icon_thermometer(int cx, int cy, uint32_t ink, uint32_t paper) {
    ui_fill_round((struct ui_rect){cx - 8, cy - 24, 16, 36}, 8, ink);
    ui_fill_round((struct ui_rect){cx - 4, cy - 20, 8, 28}, 4, paper);
    ui_circle(cx, cy + 13, 11, 0, ink);
    ui_fill((struct ui_rect){cx - 2, cy - 8, 4, 20}, ink); // le liquide
}

// ---------------------------------------------------------------------------
// La barre
// ---------------------------------------------------------------------------

// Les icônes, de gauche à droite, chacune au milieu d'une case de UI_TOUCH (la batterie : plus large),
// collées : toute la case répond au doigt. La dernière finit sur la marge droite.
enum { SSH, DOWNLOAD, USB, HOME, CONTROL, BLUETOOTH, WIFI, REFRESH, BATTERY, ICONS }; // SSH, DOWNLOAD, USB : pas toujours là (visible)
#define CLOCK ICONS // l'heure, à gauche : elle se touche aussi (held, open_panel)
static const int icon_widths[ICONS] = {UI_ICON, UI_ICON, UI_ICON, UI_ICON, UI_ICON, UI_ICON, UI_ICON, UI_ICON, 80};

static int shown;       // la barre est à l'écran : ses touchers sont pour elle
static int home_wanted; // l'accueil : la maison touchée, ui_wait rendra UI_HOME
static int with_clock;  // l'heure à gauche
static int held = -1;   // l'icône sous le doigt (-1 : aucune)
static int busy;        // une fenêtre de la barre est ouverte : ses touchers vont à elle
#define BUSY_PAGE 2      // busy : une page entière (les réseaux, le Bluetooth) ; seule la maison marche
static long next_minute; // quand remettre l'heure à jour (now_ms)
static long next_check;  // quand relire la batterie (now_ms) : le chargeur se voit en quelques secondes
static int battery_shown = -2, charging_shown = -1; // ce que l'icône montre
static int wifi_shown = -1;
static int usb_shown;   // la clé USB est dans la barre : branchée à un PC
static int ssh_shown;   // le terminal est dans la barre : quelqu'un est connecté par ssh
static int download_shown; // le nuage est dans la barre : des chapitres se téléchargent
static int bt_shown = -1; // le Bluetooth montré : 0 éteint, 1 allumé, 2 connecté
static long bt_next;      // quand relire la connexion Bluetooth (bt.sh : ~100 ms, pas toutes les 5 s)
#define BT_CHECK_MS 15000

static int bt_state(void) {
    char name[64];
    if (!bt_enabled()) return 0;
    bt_next = now_ms() + BT_CHECK_MS;
    return bt_connected(name, sizeof name) ? 2 : 1;
}
#define CHECK_MS 5000

static int downloading(void) {
    struct download_status s;
    return download_status(&s);
}

static int visible(int i) {
    return i == SSH ? ssh_shown : i == USB ? usb_shown : i == DOWNLOAD ? download_shown : 1;
}

// La case de l'icône i : UI_TOUCH de côté (la batterie : sa largeur et une demi-marge), toute la barre en hauteur.
static struct ui_rect icon_hit(int i) {
    int right = screen.width - UI_MARGIN + (UI_TOUCH - UI_ICON) / 2;
    for (int j = ICONS - 1; j >= i; j--) {
        int w = j == BATTERY ? icon_widths[j] + (UI_TOUCH - UI_ICON) : !visible(j) ? 0 : UI_TOUCH;
        if (j == i) return (struct ui_rect){right - w, 0, w, UI_STATUS_HEIGHT};
        right -= w;
    }
    return (struct ui_rect){0, 0, 0, 0};
}

// La place de l'icône i, centrée dans sa case.
static struct ui_rect icon_rect(int i) {
    struct ui_rect h = icon_hit(i);
    return (struct ui_rect){h.x + (h.w - icon_widths[i]) / 2, (UI_STATUS_HEIGHT - UI_ICON) / 2, icon_widths[i], UI_ICON};
}

// Le fond noir d'une icône touchée ou ouverte.
static struct ui_rect icon_back(int i) {
    return ui_inset(icon_rect(i), -12);
}

static struct ui_rect clock_rect(void) {
    return (struct ui_rect){UI_MARGIN, (UI_STATUS_HEIGHT - UI_ICON) / 2, 200, UI_ICON};
}

// Le fond noir de l'heure touchée ou ouverte : la largeur de « 00:00 », pour qu'il ne bouge pas d'une minute à l'autre.
static struct ui_rect clock_back(void) {
    struct ui_rect r = clock_rect();
    r.w = ui_text_width(clock_12() ? "00:00 PM" : "00:00", UI_TEXT, 1);
    return ui_inset(r, -12);
}

// La minuterie en marche, à droite de l'heure.
static struct ui_rect timer_rect(void) {
    struct ui_rect back = clock_back();
    return (struct ui_rect){back.x + back.w, back.y, 172, back.h};
}

// La case de l'heure (et de la minuterie) : du bord de l'écran à un demi-écart après, toute la barre en hauteur.
static struct ui_rect clock_hit(void) {
    struct ui_rect last = countdown_left_ms() > 0 ? timer_rect() : clock_back();
    return (struct ui_rect){0, 0, last.x + last.w + UI_GAP / 2, UI_STATUS_HEIGHT};
}

// L'icône i ; active : en blanc sur noir (le doigt est dessus, ou sa fenêtre est ouverte).
static void draw_clock(int active);

static void draw_icon(int i, int active) {
    if (i == CLOCK) {
        draw_clock(active);
        return;
    }
    struct ui_rect back = icon_back(i), r = icon_rect(i);
    if (!visible(i)) return;
    ui_fill(back, WHITE);
    if (active) ui_fill_round(back, UI_RADIUS, BLACK);
    uint32_t ink = active ? WHITE : BLACK, paper = active ? BLACK : WHITE;
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    if (i == SSH) icon_ssh(cx, cy, ink);
    if (i == DOWNLOAD) icon_download(cx, cy, ink, paper);
    if (i == USB) icon_usb(cx, cy, ink);
    if (i == HOME) icon_home(cx, cy, ink);
    if (i == CONTROL) icon_sliders(cx, cy, ink, paper);
    if (i == BLUETOOTH) {
        bt_shown = bt_state();
        icon_bluetooth(cx, cy, bt_shown, ink);
    }
    if (i == WIFI) {
        wifi_shown = status_wifi();
        icon_wifi(cx, cy, wifi_shown, ink);
    }
    if (i == REFRESH) icon_refresh(cx, cy, ink);
    if (i == BATTERY) {
        battery_shown = status_battery(), charging_shown = status_charging();
        icon_battery(r.x, cy, battery_shown, charging_shown, ink);
        next_check = now_ms() + CHECK_MS;
    }
}

// Un petit chronomètre et les minutes qui restent (« 12 min »), si une minuterie est en marche.
static void draw_timer(void) {
    struct ui_rect r = timer_rect();
    ui_fill(r, WHITE);
    long left = countdown_left_ms();
    if (left <= 0) return;
    int cx = r.x + 24, cy = r.y + r.h / 2 + 2;
    ui_circle(cx, cy, 13, 3, BLACK);
    ui_line(cx, cy, cx, cy - 7, 3, BLACK);
    ui_fill((struct ui_rect){cx - 5, cy - 20, 10, 4}, BLACK);
    char text[32];
    minutes_text(text, sizeof text, (left + 59999) / 60000);
    ui_text(cx + 22, r.y + (r.h - UI_TEXT_SMALL) / 2, text, UI_TEXT_SMALL, 0, BLACK);
}

// L'heure ; active : en blanc sur noir, comme une icône.
static void draw_clock(int active) {
    struct ui_rect r = clock_rect(), back = clock_back();
    ui_fill(r, WHITE);
    ui_fill(back, WHITE);
    if (active) ui_fill_round(back, UI_RADIUS, BLACK);
    char date[64], clock[16];
    status_date(date, sizeof date, clock, sizeof clock);
    ui_text(r.x, r.y + (r.h - UI_TEXT) / 2, clock, UI_TEXT, 1, active ? WHITE : BLACK);
    draw_timer();
    next_minute = now_ms() + status_ms_to_next_minute();
}

struct ui_rect ui_status_rect(void) {
    return (struct ui_rect){0, 0, screen.width, UI_STATUS_HEIGHT};
}

void ui_status_bar(int clock) {
    usb_shown = usb_state() == USB_PC;
    download_shown = downloading();
    ssh_shown = power_ssh_active();
    ui_fill(ui_status_rect(), WHITE);
    with_clock = clock;
    if (clock) draw_clock(0);
    for (int i = 0; i < ICONS; i++) draw_icon(i, 0);
    shown = 1;
    held = -1;
}

void ui_status_bar_off(void) {
    ui_pressable_none(); // un autre écran
    shown = 0;
    held = -1;
}

long status_bar_wait_ms(void) {
    if (!shown || busy) return -1;
    long next = with_clock && next_minute < next_check ? next_minute : next_check;
    long left = next - now_ms();
    return left > 0 ? left : 0;
}

// Une nouvelle minute : l'heure, la batterie et le wifi. Entre deux : la batterie et le wifi,
// réaffichés seulement s'ils ont changé (chargeur branché, wifi connecté ou perdu).
void status_bar_tick(void) {
    if (!shown || busy) return;
    long now = now_ms();
    if (with_clock && now >= next_minute) {
        draw_clock(0);
        for (int i = 0; i < ICONS; i++) draw_icon(i, 0);
        ui_show(ui_status_rect());
        return;
    }
    next_check = now + CHECK_MS;
    // La clé USB (branchée à un PC), le nuage (un téléchargement) ou le terminal (ssh) apparaît ou part.
    if ((usb_state() == USB_PC) != usb_shown || downloading() != download_shown || power_ssh_active() != ssh_shown) {
        usb_shown = usb_state() == USB_PC, download_shown = downloading(), ssh_shown = power_ssh_active();
        ui_fill(ui_status_rect(), WHITE); // les places changent
        status_bar_redraw();
        ui_show(ui_status_rect());
    }
    // Le Bluetooth : allumé ou éteint d'ailleurs, un appareil connecté ou parti.
    if (bt_enabled() != (bt_shown > 0) || (bt_enabled() && now >= bt_next && bt_state() != bt_shown)) {
        draw_icon(BLUETOOTH, 0);
        ui_show(icon_back(BLUETOOTH));
    }
    // Le wifi aussi : au démarrage, l'accueil arrive avant que le wifi soit connecté.
    if (status_wifi() != wifi_shown) {
        draw_icon(WIFI, 0);
        ui_show(icon_back(WIFI));
    }
    if (status_battery() == battery_shown && status_charging() == charging_shown) return;
    draw_icon(BATTERY, 0);
    ui_show(icon_back(BATTERY));
}

void status_bar_redraw(void) {
    if (!shown || busy) return;
    if (with_clock) draw_clock(0);
    for (int i = 0; i < ICONS; i++) draw_icon(i, 0);
    held = -1;
}

// La zone à réafficher pour l'icône i (ou l'heure).
static struct ui_rect target_back(int i) {
    return i == CLOCK ? clock_back() : icon_back(i);
}

// Lance bin/<name> (calendar, timer) et attend qu'il se termine (comme l'accueil lance une app), puis remet l'écran
// de l'app. Dans cette app même : rien, on y est déjà.
static void open_app(const char *name, int clock) {
    if (strcmp(program_invocation_short_name, name) != 0) {
        char path[512];
        path_join(path, sizeof path, "bin", name);
        pid_t pid = fork();
        if (pid == 0) {
            execl(path, name, (char *)NULL);
            perror(path);
            _exit(127);
        }
        int status = 0;
        if (pid > 0) waitpid(pid, &status, 0);
        // Ce que l'app a reçu, nous l'avons reçu aussi : on le jette. Elle a dessiné : l'état des points est à relire.
        ui_flush_input();
        display_forget();
        ui_app_ended(status); // la maison, touchée dans l'app
    }
    ui_status_bar(clock);
    ui_show_open(); // le retour d'une app : avec un flash
}

// Ouvre la fenêtre de l'icône i, sous la barre (son icône reste en noir tant qu'elle est ouverte).
// La page des réseaux recouvre tout l'écran : il est gardé, puis remis.
static void open_panel(int i) {
    int go_home = 0;
    busy = 1;
    int top = icon_back(CONTROL).y + icon_back(CONTROL).h + 16, clock = with_clock;
    struct ui_rect all = {0, 0, screen.width, screen.height};
    if (i == CONTROL) {
        control_center(top);
    } else if (i == CLOCK) {
        const char *app = clock_popup(top);
        if (app) open_app(app, clock);
    } else if (i == BLUETOOTH) {
        uint32_t *before = ui_save(all);
        if (bt_popup(top)) {
            busy = BUSY_PAGE;
            go_home = bt_page();
            if (before) ui_restore(all, before);
            ui_status_bar(clock);
            ui_show(all);
        }
        free(before);
    } else if (i == DOWNLOAD) {
        download_popup(top);
    } else if (i == USB) {
        go_home = usb_popup(top); // « Data » : l'accueil se ferme, start.sh donne la mémoire au PC
    } else {
        uint32_t *before = ui_save(all);
        if (wifi_popup(top)) {
            busy = BUSY_PAGE;
            go_home = wifi_page();
            if (before) ui_restore(all, before);
            ui_status_bar(clock); // le wifi a pu changer
            ui_show(all);
        }
        free(before);
    }
    shown = 1, with_clock = clock;
    draw_icon(i, 0);
    ui_show(target_back(i));
    busy = 0;
    if (go_home) ui_go_home();
}

int status_bar_take(const struct ui_event *e) {
    if (!shown || (busy && busy != BUSY_PAGE)) return 0;
    if (e->type == UI_DOWN) {
        held = -1;
        if (e->y >= UI_STATUS_HEIGHT) return 0;
        for (int i = DOWNLOAD; i < BATTERY; i++) { // le terminal ne s'ouvre pas
            if ((!busy || i == HOME) && visible(i) && ui_inside(icon_hit(i), e->x, e->y)) held = i;
        }
        if (with_clock && !busy && ui_inside(clock_hit(), e->x, e->y)) held = CLOCK;
        if (held < 0) return 0;
        draw_icon(held, 1);
        ui_show_fast(target_back(held));
        return 1;
    }
    if (held < 0) return 0;
    if (e->type == UI_MOVE || e->type == UI_LONG_PRESS || e->type == UI_DOUBLE_TAP) return 1;
    if (e->type != UI_TAP && e->type != UI_UP && e->type != UI_SWIPE) return 0;
    // Le doigt se lève : on agit s'il est encore sur l'icône.
    int i = held;
    held = -1;
    int chosen = e->type != UI_SWIPE && ui_inside(i == CLOCK ? clock_hit() : icon_hit(i), e->x, e->y);
    if (chosen && i == HOME) {
        draw_icon(i, 0);
        ui_show(target_back(i));
        ui_go_home();
    } else if (chosen && i == REFRESH) {
        draw_icon(i, 0);
        display_flash(); // un flash, voulu : il efface toutes les traces
    } else if (chosen) {
        draw_icon(i, 1);
        ui_show(target_back(i));
        open_panel(i);
    } else {
        draw_icon(i, 0);
        ui_show(target_back(i));
    }
    return 1;
}

static int in_home(void) {
    return strcmp(program_invocation_short_name, "home") == 0;
}

void ui_go_home(void) {
    if (in_home()) home_wanted = 1;
    else exit(UI_EXIT_HOME);
}

void ui_app_ended(int status) {
    if (WIFEXITED(status) && WEXITSTATUS(status) == UI_EXIT_HOME) ui_go_home();
}

int status_bar_home(void) {
    int wanted = home_wanted;
    home_wanted = 0;
    return wanted;
}

int status_bar_hold(int on) {
    int before = busy;
    busy = on;
    held = -1;
    next_minute = 0; // à la reprise, tout de suite à jour
    return before;
}
