// Le Bluetooth dans la barre d'état : une petite fenêtre (l'interrupteur, l'appareil connecté, « Devices »),
// puis une page avec les appareils trouvés (toucher : appairer et connecter ; appui long : oublier).

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "bluetooth.h"
#include "lang.h"
#include "panels.h"
#include "status_bar.h"
#include "timing.h"
#include "ui.h"

#define PAD UI_PAD
#define HEADER (UI_TEXT_TITLE + UI_GAP / 2)
#define DEVICE_ROW UI_ROW_SMALL

static struct ui_rect with_shadow(struct ui_rect r) {
    return (struct ui_rect){r.x, r.y, r.w + UI_SHADOW, r.h + UI_SHADOW};
}

static struct ui_rect screen_rect(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

// Une ligne d'appareil : le symbole Bluetooth, le nom, une coche s'il est connecté ; pressed : sur fond noir.
static void draw_device(struct ui_rect r, const char *name, const char *detail, int connected, int line, int pressed) {
    ui_fill(r, pressed ? BLACK : WHITE);
    uint32_t ink = pressed ? WHITE : BLACK;
    if (line) ui_fill((struct ui_rect){r.x, r.y, r.w, UI_HAIRLINE}, ink);
    icon_bluetooth(r.x + UI_ICON / 2, r.y + r.h / 2, connected ? 2 : 1, ink);
    int x = r.x + UI_ICON + UI_GAP, right = connected ? UI_ICON + UI_GAP : 0;
    if (detail && detail[0]) {
        int top = r.y + (r.h - UI_TEXT - 4 - UI_TEXT_SMALL) / 2;
        ui_text_fit(x, top, r.x + r.w - x - right, name, UI_TEXT, 1, ink);
        ui_text_fit(x, top + UI_TEXT + 4, r.x + r.w - x - right, detail, UI_TEXT_SMALL, 0, ink);
    } else {
        ui_text_fit(x, r.y + (r.h - UI_TEXT) / 2, r.x + r.w - x - right, name, UI_TEXT, 1, ink);
    }
    if (connected) ui_check(r.x + r.w - UI_ICON / 2, r.y + r.h / 2, ink);
}

// ---------------------------------------------------------------------------
// La petite fenêtre
// ---------------------------------------------------------------------------

static struct ui_rect popup_rect(int top) {
    return (struct ui_rect){UI_MODAL_SIDE, top, UI_MODAL_WIDTH, PAD + HEADER + DEVICE_ROW + UI_GAP + UI_BUTTON_HEIGHT + PAD};
}

// Les deux boutons du bas : Reconnect à gauche, Devices à droite.
static struct ui_rect devices_rect(struct ui_rect popup) {
    int w = (popup.w - 2 * PAD - UI_GAP) / 2;
    return (struct ui_rect){popup.x + popup.w - PAD - w, popup.y + popup.h - PAD - UI_BUTTON_HEIGHT, w, UI_BUTTON_HEIGHT};
}

static struct ui_rect reconnect_rect(struct ui_rect popup) {
    struct ui_rect r = devices_rect(popup);
    r.x = popup.x + PAD;
    return r;
}

static struct ui_rect toggle_rect(struct ui_rect popup) {
    int middle = popup.y + PAD + UI_TEXT_TITLE / 2;
    return (struct ui_rect){popup.x + popup.w - PAD - UI_TOUCH, middle - UI_TOUCH / 2, UI_TOUCH, UI_TOUCH};
}

static int reconnecting; // Reconnect touché : « Reconnecting… » jusqu'à l'appareil revenu

// connected : le nom de l'appareil connecté (vide : aucun).
static void draw_popup(struct ui_rect popup, const char *connected) {
    int on = bt_enabled();
    ui_modal(popup);
    ui_modal_header(popup, tr("Bluetooth"), NULL, UI_TOUCH);
    struct ui_rect toggle = toggle_rect(popup);
    ui_toggle((struct ui_rect){toggle.x, popup.y + PAD, toggle.w, UI_TEXT_TITLE}, on);
    ui_pressable_as(toggle, (struct ui_rect){toggle.x, popup.y + PAD - 4, toggle.w, 56}, 28);
    struct ui_rect row = {popup.x + PAD, popup.y + PAD + HEADER, popup.w - 2 * PAD, DEVICE_ROW};
    if (on && connected[0]) reconnecting = 0, draw_device(row, connected, NULL, 1, 0, 0);
    else draw_device(row, !on ? tr("Off") : reconnecting ? tr("Reconnecting…") : tr("Not connected"), NULL, 0, 0, 0);
    ui_button(reconnect_rect(popup), tr("Reconnect"), on ? UI_PLAIN : UI_DISABLED);
    ui_button(devices_rect(popup), tr("Devices"), on ? UI_PLAIN : UI_DISABLED);
}

int bt_popup(int top) {
    struct ui_rect popup = popup_rect(top), area = with_shadow(popup), more = devices_rect(popup);
    struct ui_rect again = reconnect_rect(popup);
    reconnecting = 0;
    uint32_t *under = ui_save(area);
    char connected[64] = "";
    bt_connected(connected, sizeof connected);
    draw_popup(popup, connected);
    ui_show(area);
    int result = -1;
    while (result < 0) {
        struct ui_event e;
        // Allumé il y a peu : l'appareil se reconnecte en quelques secondes ; on regarde toutes les 2 s.
        int type = ui_wait(&e, bt_enabled() && !connected[0] ? 2000 : -1);
        if (type == UI_TIMEOUT) {
            if (bt_connected(connected, sizeof connected)) {
                draw_popup(popup, connected);
                ui_show(popup);
            }
            continue;
        }
        if (type == UI_TAP && bt_enabled() && ui_inside(more, e.x, e.y)) {
            result = 1;
            continue;
        }
        if (type == UI_TAP && bt_enabled() && ui_inside(again, e.x, e.y)) {
            // Éteindre puis rallumer : la puce repart de zéro, l'appareil connu se reconnecte seul.
            connected[0] = 0;
            reconnecting = 1;
            draw_popup(popup, connected);
            ui_show(popup);
            bt_enable(0);
            bt_enable(1);
            continue;
        }
        if (type == UI_TAP && ui_inside(toggle_rect(popup), e.x, e.y)) {
            bt_enable(!bt_enabled());
            connected[0] = 0;
            draw_popup(popup, connected);
            ui_show(popup);
            continue;
        }
        if ((type == UI_TAP && !ui_inside(popup, e.x, e.y)) || (type == UI_SWIPE && e.direction == UI_SWIPE_UP)) result = 0;
    }
    ui_restore(area, under);
    free(under);
    if (!result) ui_show(area);
    return result;
}

// ---------------------------------------------------------------------------
// La page des appareils
// ---------------------------------------------------------------------------

#define MAX_DEVICES 48
#define LIST_TOP (UI_BAR_HEIGHT + UI_GAP)
#define PAGE_ROW UI_ROW_HEIGHT
#define ROWS_PER_PAGE ((screen.height - UI_PAGER_HEIGHT - LIST_TOP) / PAGE_ROW)

static struct bt_device devices[MAX_DEVICES];
static int count, page, searching;

static int pages(void) {
    int n = (count + ROWS_PER_PAGE - 1) / ROWS_PER_PAGE;
    return n > 0 ? n : 1;
}

static struct ui_rect row_rect(int i) {
    return (struct ui_rect){UI_MARGIN, LIST_TOP + i * PAGE_ROW, screen.width - 2 * UI_MARGIN, PAGE_ROW};
}

static int rows_shown(void) {
    int left = count - page * ROWS_PER_PAGE;
    return left < ROWS_PER_PAGE ? left : ROWS_PER_PAGE;
}

static void draw_row(int i, int pressed) {
    const struct bt_device *d = &devices[page * ROWS_PER_PAGE + i];
    const char *detail = d->connected ? tr("Connected") : d->paired ? tr("Paired · hold to forget") : d->audio ? tr("Audio") : "";
    draw_device(row_rect(i), d->name, detail, d->connected, i > 0, pressed);
}

static void draw_page(void) {
    ui_title_bar(tr("Bluetooth"), NULL);
    if (searching) {
        const char *text = tr("Searching…");
        ui_text(screen.width - UI_MARGIN - ui_text_width(text, UI_TEXT_SMALL, 0),
                UI_STATUS_HEIGHT + (UI_TITLE_HEIGHT - UI_TEXT_SMALL) / 2, text, UI_TEXT_SMALL, 0, BLACK);
    }
    ui_fill((struct ui_rect){0, UI_BAR_HEIGHT, screen.width, screen.height - UI_BAR_HEIGHT}, WHITE);
    for (int i = 0; i < rows_shown(); i++) draw_row(i, 0);
    if (count == 0 && !searching) {
        struct ui_rect r = row_rect(0);
        ui_text(r.x, r.y + (r.h - UI_TEXT) / 2, tr("No device found"), UI_TEXT, 0, BLACK);
    }
    ui_pager(page, pages(), 0);
}

// Seulement les appareils avec un nom : connectés, puis appairés, puis audio, puis les autres.
static int rank(const struct bt_device *d) {
    return d->connected ? 0 : d->paired ? 1 : d->audio ? 2 : 3;
}

static int by_rank(const void *a, const void *b) {
    int r = rank(a) - rank(b);
    return r ? r : strcasecmp(((const struct bt_device *)a)->name, ((const struct bt_device *)b)->name);
}

static void reload(void) {
    static struct bt_device all[MAX_DEVICES];
    int n = bt_list(all, MAX_DEVICES);
    count = 0;
    for (int i = 0; i < n; i++) {
        if (all[i].name[0] && strncmp(all[i].name, "LE-", 3)) devices[count++] = all[i];
    }
    qsort(devices, count, sizeof devices[0], by_rank);
    if (page >= pages()) page = pages() - 1;
}

static void refresh(void) {
    reload();
    draw_page();
    ui_show(screen_rect());
}

int bt_page(void) {
    page = 0;
    searching = 1;
    reload();
    ui_clear();
    draw_page();
    ui_show(screen_rect());
    bt_scan(8); // l'écran ne bouge pas pendant ce temps : « Searching… » est affiché
    searching = 0;
    refresh();
    int pressed = -1;
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_HOME) return 1;
        if (type == UI_DOWN) {
            pressed = -1;
            for (int i = 0; i < rows_shown(); i++) {
                if (ui_inside(row_rect(i), e.x, e.y)) pressed = i;
            }
            if (pressed >= 0) {
                draw_row(pressed, 1);
                ui_show_fast(row_rect(pressed));
            }
            continue;
        }
        if (pressed < 0 && ui_pager_turn(&e)) {
            int next = page + ui_pager_turn(&e);
            if (next >= 0 && next < pages()) {
                page = next;
                draw_page();
                ui_show(screen_rect());
            }
            continue;
        }
        if (type == UI_LONG_PRESS && pressed >= 0) {
            struct bt_device d = devices[page * ROWS_PER_PAGE + pressed];
            pressed = -1;
            char question[120];
            snprintf(question, sizeof question, tr("Forget %s?"), d.name);
            if (d.paired && ui_confirm(question, tr("Forget"), tr("Cancel"))) bt_forget(d.address);
            refresh();
            continue;
        }
        if (type != UI_TAP && type != UI_UP && type != UI_SWIPE) continue;
        int chosen = pressed;
        pressed = -1;
        if (chosen >= 0) {
            struct bt_device d = devices[page * ROWS_PER_PAGE + chosen];
            if (type == UI_TAP && ui_inside(row_rect(chosen), e.x, e.y)) {
                ui_message(d.connected ? tr("Disconnecting…") : tr("Connecting…"));
                int ok = 1;
                if (d.connected) bt_disconnect(d.address);
                else ok = bt_connect(d.address) == 0;
                ui_message_hide();
                if (!ok) ui_say(tr("Cannot connect"), 1500);
                status_bar_redraw();
                refresh();
            } else {
                draw_row(chosen, 0);
                ui_show(row_rect(chosen));
            }
            continue;
        }
        if (type == UI_TAP && ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0;
    }
}
