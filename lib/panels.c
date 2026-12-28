#include "panels.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "buttons.h"
#include "display.h"
#include "download_status.h"
#include "lang.h"
#include "settings.h"
#include "status_bar.h"
#include "status.h"
#include "timing.h"
#include "ui.h"
#include "usb.h"
#include "wifi.h"

#define PAD UI_PAD // l'intérieur de la fenêtre

// Les fenêtres : ui_modal (lib/ui.h), de toute la largeur, sous la barre d'état.
static struct ui_rect with_shadow(struct ui_rect r) {
    return (struct ui_rect){r.x, r.y, r.w + UI_SHADOW, r.h + UI_SHADOW};
}

// ---------------------------------------------------------------------------
// Le centre de contrôle
// ---------------------------------------------------------------------------

#define LIGHT_ROW (UI_SLIDER_HEIGHT + UI_GAP / 2) // d'une ligne à la suivante
#define GROUP_GAP UI_GAP // en plus, entre deux groupes, avec un trait fin au milieu

static struct ui_rect screen_rect(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

// Trois groupes : la lumière (luminosité, chaleur, chaleur auto), l'affichage (Display, Colour), les boutons.
// Assez haute pour cacher toute l'horloge et la date : rien n'est coupé à moitié dessous.
enum { ROW_LIGHT, ROW_WARMTH, ROW_AUTO, ROW_DISPLAY, ROW_COLOUR, ROW_SWAP, ROWS };

static int group_start(int row) {
    return row == ROW_DISPLAY || row == ROW_SWAP;
}

static int row_top(int row) {
    int y = PAD + row * LIGHT_ROW;
    for (int i = 1; i <= row; i++) y += group_start(i) ? GROUP_GAP : 0;
    return y;
}

static struct ui_rect control_rect(int top) {
    return (struct ui_rect){UI_MODAL_SIDE, top, UI_MODAL_WIDTH, row_top(ROWS - 1) + UI_SLIDER_HEIGHT + PAD};
}

static struct ui_rect control_row(struct ui_rect panel, int row) {
    return (struct ui_rect){panel.x + PAD, panel.y + row_top(row), panel.w - 2 * PAD, UI_SLIDER_HEIGHT};
}

// Le trait fin au-dessus d'un groupe, au milieu de l'écart.
static void draw_group_line(struct ui_rect panel, int row) {
    struct ui_rect r = control_row(panel, row);
    int y = r.y - (UI_GAP / 2 + GROUP_GAP) / 2 - UI_HAIRLINE / 2;
    ui_fill((struct ui_rect){r.x, y, r.w, UI_HAIRLINE}, BLACK);
}

// Une ligne à interrupteur : le texte (et un sous-titre) à gauche, l'interrupteur à droite ; toute la ligne se touche.
static void draw_switch(struct ui_rect panel, int row) {
    struct ui_rect r = control_row(panel, row);
    ui_fill(r, WHITE);
    if (row == ROW_AUTO) {
        int top = r.y + (r.h - UI_TEXT - 8 - UI_TEXT_SMALL) / 2;
        ui_text(r.x, top, tr("Auto warmth"), UI_TEXT, 0, BLACK);
        ui_text(r.x, top + UI_TEXT + 8, tr("Warmer in the evening"), UI_TEXT_SMALL, 0, BLACK);
        ui_toggle(r, light_auto());
    } else {
        ui_text(r.x, r.y + (r.h - UI_TEXT) / 2, tr("Swap page buttons"), UI_TEXT, 0, BLACK);
        ui_toggle(r, buttons_swapped());
    }
    ui_pressable_as(r, (struct ui_rect){r.x - UI_GAP / 2, r.y, r.w + UI_GAP, r.h}, UI_RADIUS);
}

// Les lignes de choix (Display : Fast, Best ; Colour : Auto, Black & white, Colour) : le nom à gauche, puis
// les options dans un cadre arrondi, le choix actuel en noir. Elles changent l'affichage de tous les écrans
// (lib/display.h).
static int choice_count(int row) {
    return row == ROW_DISPLAY ? DISPLAY_MODES : DISPLAY_COLOURS;
}

static int choice_current(int row) {
    return row == ROW_DISPLAY ? display_mode() : display_colour();
}

static struct ui_rect choices_rect(struct ui_rect panel, int row) {
    struct ui_rect r = control_row(panel, row);
    int label = ui_text_width(tr("Display"), UI_TEXT, 0) + UI_GAP;
    return (struct ui_rect){r.x + label, r.y, r.w - label, r.h};
}

static struct ui_rect choice_rect(struct ui_rect panel, int row, int k) {
    struct ui_rect r = ui_inset(choices_rect(panel, row), UI_STROKE + 4);
    int count = choice_count(row), width = r.w / count;
    return (struct ui_rect){r.x + k * width, r.y, k == count - 1 ? r.w - k * width : width, r.h};
}

static void draw_choices(struct ui_rect panel, int row) {
    struct ui_rect r = control_row(panel, row);
    ui_fill(r, WHITE);
    ui_text(r.x, r.y + (r.h - UI_TEXT) / 2, row == ROW_DISPLAY ? tr("Display") : tr("Colour"), UI_TEXT, 0, BLACK);
    ui_frame_round(choices_rect(panel, row), UI_RADIUS + 4, UI_STROKE, BLACK);
    const char *const *names = row == ROW_DISPLAY ? display_mode_names : display_colour_names;
    for (int k = 0; k < choice_count(row); k++) ui_option(choice_rect(panel, row, k), tr(names[k]), k == choice_current(row));
}

// Le curseur de la lumière (0) ou de la chaleur (1) ; l'icône est à sa gauche.
static struct ui_rect light_rect(struct ui_rect panel, int which) {
    struct ui_rect r = control_row(panel, which);
    int left = r.x + UI_ICON + UI_GAP;
    return (struct ui_rect){left, r.y, r.x + r.w - left, r.h};
}

static void draw_light(struct ui_rect panel, int which) {
    struct ui_rect slider = light_rect(panel, which);
    int cx = panel.x + PAD + UI_ICON / 2, cy = slider.y + slider.h / 2;
    if (which == 0) {
        icon_sun(cx, cy, BLACK);
        ui_slider(slider, light_brightness(), 100);
    } else {
        icon_thermometer(cx, cy, BLACK, WHITE);
        ui_slider(slider, light_warmth(), light_warmth_max());
    }
}

static void set_light(struct ui_rect panel, int which, int x) {
    struct ui_rect r = light_rect(panel, which);
    int max = which == 0 ? 100 : light_warmth_max();
    int value = ui_slider_value(r, max, x);
    int current = which == 0 ? light_brightness() : light_warmth();
    if (value == current) return;
    if (which == 0) light_set_brightness(value);
    else light_set_warmth(value);
    ui_slider(r, value, max);
    ui_show_fast(r); // suit le doigt ; nettoyé au lever (ui_show)
}

void control_center(int top) {
    struct ui_rect panel = control_rect(top), area = with_shadow(panel);
    uint32_t *under = ui_save(area);
    ui_modal(panel);
    draw_light(panel, 0);
    draw_light(panel, 1);
    draw_switch(panel, ROW_AUTO);
    draw_group_line(panel, ROW_DISPLAY);
    draw_choices(panel, ROW_DISPLAY);
    draw_choices(panel, ROW_COLOUR);
    draw_group_line(panel, ROW_SWAP);
    draw_switch(panel, ROW_SWAP);
    ui_show(area);

    int held = -1; // le curseur que le doigt tient (-1 : aucun)
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_DOWN) {
            held = -1;
            for (int i = 0; i < 2; i++) {
                struct ui_rect zone = light_rect(panel, i);
                zone.y -= UI_GAP / 4, zone.h += UI_GAP / 2; // jusqu'à la ligne voisine
                zone.x -= UI_ICON + UI_GAP, zone.w += UI_ICON + UI_GAP; // l'icône aussi
                if (ui_inside(zone, e.x, e.y)) held = i;
            }
            if (held >= 0) set_light(panel, held, e.x);
            continue;
        }
        if (type == UI_MOVE) {
            if (held >= 0) set_light(panel, held, e.x);
            continue;
        }
        if (type != UI_TAP && type != UI_UP && type != UI_SWIPE) continue;
        if (held >= 0) { // le curseur, sans les traces du glissé
            draw_light(panel, held);
            ui_show(light_rect(panel, held));
            light_save();
            if (held == 1 && light_auto()) { // la chaleur à la main : plus d'auto
                light_set_auto(0);
                draw_switch(panel, ROW_AUTO);
                ui_show(control_row(panel, ROW_AUTO));
            }
            held = -1;
            continue;
        }
        int tapped = 0;
        for (int row = ROW_DISPLAY; type == UI_TAP && row <= ROW_COLOUR; row++) {
            for (int k = 0; k < choice_count(row); k++) {
                if (!ui_inside(choice_rect(panel, row, k), e.x, e.y)) continue;
                tapped = 1;
                if (k == choice_current(row)) break;
                if (row == ROW_DISPLAY) display_set_mode(k);
                else display_set_colour(k);
                draw_choices(panel, row);
                ui_show(control_row(panel, row));
            }
        }
        if (tapped) continue;
        if (type == UI_TAP && ui_inside(control_row(panel, ROW_SWAP), e.x, e.y)) {
            buttons_set_swapped(!buttons_swapped());
            draw_switch(panel, ROW_SWAP);
            ui_show(control_row(panel, ROW_SWAP));
            continue;
        }
        if (type == UI_TAP && ui_inside(control_row(panel, ROW_AUTO), e.x, e.y)) {
            light_set_auto(!light_auto()); // allumée : la chaleur de cette heure, tout de suite
            draw_switch(panel, ROW_AUTO);
            draw_light(panel, 1);
            ui_show((struct ui_rect){panel.x, panel.y + row_top(ROW_WARMTH), panel.w, row_top(ROW_AUTO) + UI_SLIDER_HEIGHT - row_top(ROW_WARMTH)});
            continue;
        }
        // Un toucher à côté, ou un glissé vers le haut : on ferme.
        if ((type == UI_TAP && !ui_inside(panel, e.x, e.y)) || (type == UI_SWIPE && e.direction == UI_SWIPE_UP)) break;
    }
    ui_restore(area, under);
    free(under);
    ui_show(area);
}

// ---------------------------------------------------------------------------
// Le wifi : une petite fenêtre avec le réseau actuel, puis une page avec tous les réseaux
// ---------------------------------------------------------------------------

#define HEADER (UI_TEXT_TITLE + UI_GAP / 2) // « Wi-Fi », en haut de la petite fenêtre
#define NETWORK_ROW UI_ROW_SMALL // une ligne de réseau

// Un petit cadenas : il faut un mot de passe.
static void draw_lock(int cx, int cy, uint32_t ink) {
    ui_arc(cx, cy - 8, 12, 4, 0, 180, ink);
    ui_fill((struct ui_rect){cx - 12, cy - 8, 4, 8}, ink);
    ui_fill((struct ui_rect){cx + 8, cy - 8, 4, 8}, ink);
    ui_fill_round((struct ui_rect){cx - 17, cy - 2, 34, 26}, 5, ink);
}

// Une ligne : le signal, le nom (en gras pour le réseau actuel), coché ou un cadenas à droite.
// line : un trait au-dessus. pressed : en blanc sur noir (le doigt est dessus).
static void draw_network(struct ui_rect r, const char *ssid, int bars, int here, int secured, int line, int pressed) {
    uint32_t ink = pressed ? WHITE : BLACK;
    ui_fill(r, pressed ? BLACK : WHITE);
    int right = r.x + r.w, middle = r.y + r.h / 2;
    icon_wifi(r.x + UI_ICON / 2, middle, bars, ink);
    if (here) ui_check(right - UI_ICON / 2, middle, ink);
    else if (secured) draw_lock(right - UI_ICON / 2, middle - 6, ink);
    int x = r.x + UI_ICON + UI_GAP;
    ui_text_fit(x, middle - UI_TEXT / 2, right - UI_ICON - UI_GAP - x, ssid, UI_TEXT, here, ink);
    if (line) ui_fill((struct ui_rect){r.x, r.y, r.w, UI_HAIRLINE}, BLACK);
}

static struct ui_rect popup_rect(int top) {
    return (struct ui_rect){UI_MODAL_SIDE, top, UI_MODAL_WIDTH,
                            PAD + HEADER + NETWORK_ROW + UI_GAP + UI_BUTTON_HEIGHT + PAD};
}

static struct ui_rect more_rect(struct ui_rect popup) {
    return (struct ui_rect){popup.x + PAD, popup.y + popup.h - PAD - UI_BUTTON_HEIGHT, popup.w - 2 * PAD,
                            UI_BUTTON_HEIGHT};
}

// Attend qu'une petite fenêtre (déjà dessinée et affichée) se ferme : un de ses boutons (rend 1 pour le premier,
// 2 pour le suivant ; l'écran n'est pas remis : l'appelant va le recouvrir), ou un toucher à côté (rend 0).
static int popup_wait(struct ui_rect popup, struct ui_rect area, uint32_t *under, const struct ui_rect *buttons, int count) {
    int result = -1;
    while (result < 0) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        for (int i = 0; type == UI_TAP && i < count; i++) {
            if (ui_inside(buttons[i], e.x, e.y)) result = i + 1;
        }
        if ((type == UI_TAP && !ui_inside(popup, e.x, e.y)) || (type == UI_SWIPE && e.direction == UI_SWIPE_UP)) result = 0;
    }
    ui_restore(area, under);
    free(under);
    if (!result) ui_show(area);
    return result;
}

// L'interrupteur du wifi, sur la ligne du titre ; toute la hauteur d'un toucher.
static struct ui_rect wifi_toggle_rect(struct ui_rect popup) {
    int middle = popup.y + PAD + UI_TEXT_TITLE / 2;
    return (struct ui_rect){popup.x + popup.w - PAD - UI_TOUCH, middle - UI_TOUCH / 2, UI_TOUCH, UI_TOUCH};
}

// Le bouton Reconnect de la fenêtre du wifi : la moitié gauche du bas (Other networks : la droite).
static struct ui_rect wifi_half(struct ui_rect popup, int right) {
    struct ui_rect r = more_rect(popup);
    r.w = (r.w - UI_GAP) / 2;
    if (right) r.x += r.w + UI_GAP;
    return r;
}

// Le contenu de la fenêtre du wifi : le titre et l'interrupteur, le réseau (ou « Off »), les boutons.
// reconnecting : « Reconnecting… » à la place du réseau.
static int reconnecting;

static void draw_wifi_popup(struct ui_rect popup, struct ui_rect more) {
    int on = wifi_enabled();
    ui_modal(popup);
    ui_modal_header(popup, tr("Wi-Fi"), NULL, UI_TOUCH);
    struct ui_rect toggle = wifi_toggle_rect(popup);
    ui_toggle((struct ui_rect){toggle.x, popup.y + PAD, toggle.w, UI_TEXT_TITLE}, on);
    ui_pressable_as(toggle, (struct ui_rect){toggle.x, popup.y + PAD - 4, toggle.w, 56}, 28);
    struct ui_rect row = {popup.x + PAD, popup.y + PAD + HEADER, popup.w - 2 * PAD, NETWORK_ROW};
    char ssid[64];
    if (on && wifi_current(ssid, sizeof ssid) == 1) {
        reconnecting = 0;
        draw_network(row, ssid, status_wifi(), 1, 0, 0, 0);
    } else {
        icon_wifi(row.x + UI_ICON / 2, row.y + row.h / 2, 0, BLACK);
        const char *state = !on ? tr("Off") : wifi_paused() ? tr("Paused while reading") : reconnecting ? tr("Reconnecting…") : tr("Not connected");
        ui_text(row.x + UI_ICON + UI_GAP, row.y + (row.h - UI_TEXT) / 2, state, UI_TEXT, 0, BLACK);
    }
    ui_button(wifi_half(popup, 0), tr("Reconnect"), on ? UI_PLAIN : UI_DISABLED);
    ui_button(more, tr("Other networks"), on ? UI_PLAIN : UI_DISABLED);
}

int wifi_popup(int top) {
    struct ui_rect popup = popup_rect(top), area = with_shadow(popup), more = wifi_half(popup, 1);
    struct ui_rect again = wifi_half(popup, 0);
    uint32_t *under = ui_save(area);
    reconnecting = 0;
    draw_wifi_popup(popup, more);
    ui_show(area);
    int result = -1;
    while (result < 0) {
        struct ui_event e;
        char ssid[64];
        // Pas encore connecté : on regarde toutes les 2 s (après Reconnect, la connexion vient en quelques secondes).
        int waiting = wifi_enabled() && wifi_current(ssid, sizeof ssid) != 1;
        int type = ui_wait(&e, waiting ? 2000 : -1);
        if (type == UI_TIMEOUT) {
            if (wifi_current(ssid, sizeof ssid) == 1) {
                draw_wifi_popup(popup, more);
                ui_show(popup);
            }
            continue;
        }
        if (type == UI_TAP && wifi_enabled() && ui_inside(more, e.x, e.y)) {
            result = 1;
            continue;
        }
        if (type == UI_TAP && wifi_enabled() && ui_inside(again, e.x, e.y)) {
            reconnecting = 1; // couper puis rallumer : le réseau connu revient seul
            wifi_enable(0);
            wifi_enable(1);
            draw_wifi_popup(popup, more);
            ui_show(popup);
            continue;
        }
        if (type == UI_TAP && ui_inside(wifi_toggle_rect(popup), e.x, e.y)) {
            wifi_enable(!wifi_enabled()); // couper attend ~1 s ; rallumer : la connexion vient ensuite
            draw_wifi_popup(popup, more);
            ui_show(popup);
            continue;
        }
        if ((type == UI_TAP && !ui_inside(popup, e.x, e.y)) || (type == UI_SWIPE && e.direction == UI_SWIPE_UP)) {
            result = 0;
        }
    }
    ui_restore(area, under);
    free(under);
    if (!result) ui_show(area);
    return result;
}

// ---------------------------------------------------------------------------
// L'USB : charge seule ou données
// ---------------------------------------------------------------------------

static struct ui_rect usb_option(struct ui_rect popup, int k) {
    int y = popup.y + PAD + UI_TEXT_TITLE + 8 + UI_TEXT_SMALL + UI_GAP, width = (popup.w - 2 * PAD - UI_GAP) / 2;
    return (struct ui_rect){popup.x + PAD + k * (width + UI_GAP), y, width, UI_BUTTON_HEIGHT};
}

int usb_popup(int top) {
    struct ui_rect popup = {UI_MODAL_SIDE, top, UI_MODAL_WIDTH,
                            2 * PAD + UI_TEXT_TITLE + 8 + UI_TEXT_SMALL + UI_GAP + UI_BUTTON_HEIGHT};
    struct ui_rect area = with_shadow(popup);
    uint32_t *under = ui_save(area);
    ui_modal(popup);
    int ready = usb_data_ready();
    ui_modal_header(popup, tr("USB"), ready ? tr("Connected to a computer") : tr("Connected to a computer · restart for Data"), 0);
    ui_button(usb_option(popup, 0), tr("Charge only"), UI_FILLED);
    ui_button(usb_option(popup, 1), tr("Data"), ready ? UI_PLAIN : UI_DISABLED);
    ui_show(area);
    int result = -1;
    while (result < 0) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_TAP && ready && ui_inside(usb_option(popup, 1), e.x, e.y)) {
            usb_request_data();
            result = 1;
        } else if ((type == UI_TAP && !ui_inside(popup, e.x, e.y)) || (type == UI_SWIPE && e.direction == UI_SWIPE_UP)) {
            result = 0;
        } else if (type == UI_TAP && ui_inside(usb_option(popup, 0), e.x, e.y)) {
            result = 0; // déjà en charge seule
        }
    }
    ui_restore(area, under);
    free(under);
    if (!result) ui_show(area);
    return result;
}

// ---------------------------------------------------------------------------
// Les téléchargements en fond
// ---------------------------------------------------------------------------

#define BAR_HEIGHT 24

// Rend les pour cent montrés (-1 : fini).
static int draw_downloads(struct ui_rect popup) {
    struct download_status s;
    int on = download_status(&s), whole = on ? download_status_whole(&s) : 100;
    char what[300], text[64];
    if (!on) snprintf(what, sizeof what, tr("All done"));
    else if (wifi_offline()) snprintf(what, sizeof what, tr("Waiting for wifi"));
    else snprintf(what, sizeof what, "%s%s%s", s.title, s.title[0] && s.name[0] ? " · " : "", s.name);
    ui_modal(popup);
    ui_modal_header(popup, tr("Downloads"), what, 0);
    struct ui_rect bar = {popup.x + PAD, popup.y + PAD + UI_TEXT_TITLE + 8 + UI_TEXT_SMALL + UI_GAP, popup.w - 2 * PAD, BAR_HEIGHT};
    ui_frame_round(bar, BAR_HEIGHT / 2, UI_STROKE, BLACK);
    int filled = bar.w * whole / 100;
    if (filled >= BAR_HEIGHT) ui_fill_round((struct ui_rect){bar.x, bar.y, filled, bar.h}, BAR_HEIGHT / 2, BLACK);
    int y = bar.y + bar.h + UI_GAP;
    snprintf(text, sizeof text, "%d%%", whole);
    ui_text(bar.x, y, text, UI_TEXT, 1, BLACK);
    if (on) {
        snprintf(text, sizeof text, tr("%d left"), s.left);
        ui_text(bar.x + bar.w - ui_text_width(text, UI_TEXT, 0), y, text, UI_TEXT, 0, BLACK);
    }
    return on ? whole * 10000 + s.left : -1;
}

void download_popup(int top) {
    struct ui_rect popup = {UI_MODAL_SIDE, top, UI_MODAL_WIDTH,
                            2 * PAD + UI_TEXT_TITLE + 8 + UI_TEXT_SMALL + UI_GAP + BAR_HEIGHT + UI_GAP + UI_TEXT};
    struct ui_rect area = with_shadow(popup);
    uint32_t *under = ui_save(area);
    int shown = draw_downloads(popup);
    ui_show(area);
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, shown < 0 ? -1 : 3000);
        if ((type == UI_TAP && !ui_inside(popup, e.x, e.y)) || (type == UI_SWIPE && e.direction == UI_SWIPE_UP)) break;
        if (type != UI_TIMEOUT) continue;
        int now = draw_downloads(popup);
        if (now != shown) ui_show(popup);
        shown = now;
    }
    ui_restore(area, under);
    free(under);
    ui_show(area);
}

// ---------------------------------------------------------------------------
// L'heure : la date en entier, « Calendar » et « Timer »
// ---------------------------------------------------------------------------

const char *clock_popup(int top) {
    static const char *const programs[] = {"calendar", "timer"}, *const labels[] = {"Calendar", "Timer"};
    int shown[2], count = 0; // sans les apps éteintes dans Settings
    for (int i = 0; i < 2; i++) {
        if (!app_hidden(programs[i])) shown[count++] = i;
    }
    struct ui_rect popup = {UI_MODAL_SIDE, top, UI_MODAL_WIDTH, PAD + UI_TEXT_TITLE + PAD};
    if (count) popup.h += UI_GAP + UI_BUTTON_HEIGHT;
    struct ui_rect area = with_shadow(popup), buttons[2];
    uint32_t *under = ui_save(area);
    ui_modal(popup);
    char date[64], clock[16];
    status_date(date, sizeof date, clock, sizeof clock);
    ui_modal_header(popup, date, NULL, 0);
    for (int i = 0; i < count; i++) {
        buttons[i] = count == 1 ? more_rect(popup) : wifi_half(popup, i);
        ui_button(buttons[i], tr(labels[shown[i]]), UI_PLAIN);
    }
    ui_show(area);
    int chosen = popup_wait(popup, area, under, buttons, count);
    return chosen ? programs[shown[chosen - 1]] : NULL;
}

// La page des réseaux : une liste, page par page (ui_pager).

#define MAX_NETWORKS 64
#define LIST_TOP (UI_BAR_HEIGHT + UI_GAP)
#define ROWS_PER_PAGE ((screen.height - UI_PAGER_HEIGHT - LIST_TOP) / NETWORK_ROW)

struct wifi_page {
    struct wifi_network list[MAX_NETWORKS];
    int count;
    char current[64]; // le réseau où l'on est
    int page;
    int searching;    // 1 : la recherche n'est pas finie
};

static int pages(const struct wifi_page *w) {
    int n = (w->count + ROWS_PER_PAGE - 1) / ROWS_PER_PAGE;
    return n > 0 ? n : 1;
}

// La ligne i de la page affichée.
static struct ui_rect row_rect(int i) {
    return (struct ui_rect){UI_MARGIN, LIST_TOP + i * NETWORK_ROW, screen.width - 2 * UI_MARGIN, NETWORK_ROW};
}

static struct ui_rect content_rect(void) {
    return (struct ui_rect){0, UI_BAR_HEIGHT, screen.width, screen.height - UI_BAR_HEIGHT};
}

static void draw_row(const struct wifi_page *w, int i, int pressed) {
    const struct wifi_network *n = &w->list[w->page * ROWS_PER_PAGE + i];
    draw_network(row_rect(i), n->ssid, wifi_bars(n->dbm), !strcmp(n->ssid, w->current), n->secured, i > 0, pressed);
}

static int rows_shown(const struct wifi_page *w) {
    int left = w->count - w->page * ROWS_PER_PAGE;
    return left < ROWS_PER_PAGE ? left : ROWS_PER_PAGE;
}

static void draw_page(const struct wifi_page *w) {
    ui_title_bar(tr("Wi-Fi"), NULL);
    if (w->searching) {
        const char *text = tr("Searching…");
        int width = ui_text_width(text, UI_TEXT_SMALL, 0);
        ui_text(screen.width - UI_MARGIN - width, UI_STATUS_HEIGHT + (UI_TITLE_HEIGHT - UI_TEXT_SMALL) / 2, text,
                UI_TEXT_SMALL, 0, BLACK);
    }
    ui_fill(content_rect(), WHITE);
    for (int i = 0; i < rows_shown(w); i++) draw_row(w, i, 0);
    if (w->count == 0 && !w->searching) {
        struct ui_rect r = row_rect(0);
        ui_text(r.x, r.y + (r.h - UI_TEXT) / 2, tr("No network found"), UI_TEXT, 0, BLACK);
    }
    ui_pager(w->page, pages(w), 0);
}

// Relit le réseau actuel et la liste (le réseau actuel en premier).
static void reload(struct wifi_page *w) {
    wifi_current(w->current, sizeof w->current);
    w->count = wifi_list(w->list, MAX_NETWORKS);
    for (int i = 1; i < w->count; i++) {
        if (strcmp(w->list[i].ssid, w->current)) continue;
        struct wifi_network here = w->list[i];
        memmove(&w->list[1], &w->list[0], i * sizeof here);
        w->list[0] = here;
    }
    if (w->page >= pages(w)) w->page = pages(w) - 1;
}

// Le doigt a choisi la ligne i : mot de passe si besoin, puis connexion.
static void join(struct wifi_page *w, int i) {
    struct wifi_network n = w->list[w->page * ROWS_PER_PAGE + i];
    char password[128] = "";
    if (n.secured && !wifi_known(n.ssid)) {
        char prompt[96];
        snprintf(prompt, sizeof prompt, tr("Password for %s"), n.ssid);
        if (!ui_keyboard(prompt, password, sizeof password)) { // annulé
            draw_row(w, i, 0);
            ui_show(row_rect(i));
            return;
        }
    }
    ui_message(tr("Connecting…"));
    int ok = wifi_connect(n.ssid, password[0] ? password : NULL);
    ui_message_hide();
    ui_say(ok ? tr("Connected") : tr("Cannot connect"), 1500);
    reload(w);
    draw_page(w);
    ui_show(screen_rect());
}

// Passe à la page d'à côté (step : -1 ou +1), si elle existe.
static void turn(struct wifi_page *w, int step) {
    int page = w->page + step;
    if (page < 0 || page >= pages(w)) return;
    w->page = page;
    draw_page(w);
    ui_show(content_rect());
}

int wifi_page(void) {
    static struct wifi_page w; // 64 réseaux : pas sur la pile
    memset(&w, 0, sizeof w);
    w.searching = 1;
    // D'abord les derniers résultats connus, tout de suite ; puis ceux de la nouvelle recherche.
    wifi_scan();
    reload(&w);
    ui_clear();
    draw_page(&w);
    ui_show(screen_rect());
    long search_end = now_ms() + 3500;

    int pressed = -1; // la ligne sous le doigt, -1 : aucune
    for (;;) {
        struct ui_event e;
        int wait = w.searching ? (int)(search_end - now_ms()) : -1;
        int type = ui_wait(&e, w.searching && wait < 0 ? 0 : wait);
        if (type == UI_HOME) return 1;
        if (type == UI_TIMEOUT) {
            w.searching = 0;
            reload(&w);
            draw_page(&w);
            ui_show(screen_rect());
            continue;
        }
        if (type == UI_DOWN) {
            pressed = -1;
            for (int i = 0; i < rows_shown(&w); i++) {
                const char *ssid = w.list[w.page * ROWS_PER_PAGE + i].ssid;
                if (ui_inside(row_rect(i), e.x, e.y) && strcmp(ssid, w.current)) pressed = i;
            }
            if (pressed >= 0) {
                draw_row(&w, pressed, 1);
                ui_show_fast(row_rect(pressed));
            }
            continue;
        }
        if (pressed < 0 && ui_pager_turn(&e)) { // Previous, Next, les boutons de page
            turn(&w, ui_pager_turn(&e));
            continue;
        }
        if (type != UI_TAP && type != UI_UP && type != UI_SWIPE) continue;
        int chosen = pressed;
        pressed = -1;
        if (chosen >= 0) {
            if (type == UI_TAP && ui_inside(row_rect(chosen), e.x, e.y)) {
                join(&w, chosen);
            } else {
                draw_row(&w, chosen, 0);
                ui_show(row_rect(chosen));
            }
            continue;
        }
        if (type == UI_TAP && ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0;
    }
}
