#include "media_screen.h"

#include <stdio.h>
#include <string.h>

#include "lang.h"
#include "media.h"
#include "storage.h"
#include "ui.h"
#include "wifi.h"

enum { ENGLISH, FRENCH, CLOUD, TABS };
static const char *const tab_names[TABS] = {"English", "French", "Cloud"};
static const char *const languages[] = {"en", "fr"};
static const char *const sources[] = {"Project Gutenberg", "LibriVox"}; // par sorte

#define TAB_RECT ((struct ui_rect){UI_MARGIN, UI_BAR_HEIGHT + UI_GAP, screen.width - 2 * UI_MARGIN, UI_BUTTON_HEIGHT})
#define STATE_TOP (UI_BAR_HEIGHT + UI_GAP + UI_BUTTON_HEIGHT + UI_GAP) // sous les onglets : ce qui est montré, ou la place du cloud
#define STATE_HEIGHT (UI_GAUGE_HEIGHT + 20 + UI_TEXT_SMALL)
#define LIST_TOP (STATE_TOP + STATE_HEIGHT + UI_GAP / 2)
#define ROWS ((screen.height - UI_PAGER_HEIGHT - LIST_TOP) / UI_ROW_HEIGHT)
#define MAX_ROWS 20
#define SERVER_PAGE 25 // les livres d'une page du serveur (server/src/catalog.js)
#define ICON_WIDTH 110 // à droite d'une ligne : où est le livre
#define REFRESH_MS 2000

static int kind, tab;
static char query[200];
static struct media_list list;   // une page du serveur, ou tout le cloud
static int server_page, page;    // celle du serveur (à partir de 1), et celle de l'écran dans list
static int failed;
static int shown[MAX_ROWS];      // ce que montre chaque ligne (row_value)

static struct ui_rect full(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

static struct ui_rect tab_rect(int i) {
    struct ui_rect r = TAB_RECT;
    return (struct ui_rect){r.x + i * r.w / TABS, r.y, r.w / TABS, r.h};
}

static struct ui_rect row_rect(int row) {
    return (struct ui_rect){UI_MARGIN, LIST_TOP + row * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

static struct ui_rect icon_rect(int row) {
    struct ui_rect r = row_rect(row);
    return (struct ui_rect){r.x + r.w - ICON_WIDTH, r.y, ICON_WIDTH, r.h - UI_HAIRLINE};
}

// Le livre de cette ligne, ou NULL.
static struct media *at(int row) {
    int i = page * ROWS + row;
    return row < ROWS && i < list.count ? &list.items[i] : NULL;
}

static int pages(void) {
    return list.count ? (list.count + ROWS - 1) / ROWS : 1;
}

static int row_value(const struct media *m) {
    int percent = 0, state = media_state(kind, m, &percent);
    return state * 10000 + m->cloud * 1000 + (state == MEDIA_RUNNING ? percent : 0);
}

static void draw_icon(int row) {
    struct media *m = at(row);
    struct ui_rect r = icon_rect(row);
    int value = shown[row] = row_value(m), state = value / 10000;
    ui_fill(r, WHITE);
    char text[16] = "";
    if (state == MEDIA_QUEUED) snprintf(text, sizeof text, "…");
    if (state == MEDIA_RUNNING) snprintf(text, sizeof text, "%d%%", value % 1000);
    if (state == MEDIA_FAILED) snprintf(text, sizeof text, tr("Retry"));
    if (text[0]) ui_text_center(r, text, UI_TEXT_SMALL, 1, BLACK);
    else place_icon(r.x + r.w - 36, r.y + r.h / 2, state == MEDIA_READY, m->cloud, BLACK, WHITE);
}

static void draw_row(int row) {
    const struct media *m = at(row);
    struct ui_rect r = row_rect(row);
    char detail[200];
    snprintf(detail, sizeof detail, "%s%s%s", m->author, m->author[0] && m->detail[0] ? " · " : "", m->detail);
    int width = r.w - ICON_WIDTH - UI_GAP, top = r.y + (r.h - UI_TEXT - 8 - UI_TEXT_SMALL) / 2;
    ui_text_fit(r.x, detail[0] ? top : r.y + (r.h - UI_TEXT) / 2, width, m->title, UI_TEXT, 1, BLACK);
    ui_text_fit(r.x, top + UI_TEXT + 8, width, detail, UI_TEXT_SMALL, 0, BLACK);
    ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
    draw_icon(row);
    ui_pressable_row(r);
}

// Sous les onglets : la place du cloud, ou ce que montre la liste.
static void draw_state(void) {
    int width = screen.width - 2 * UI_MARGIN;
    char text[300];
    if (tab == CLOUD) {
        char used[32], max[32];
        storage_text(list.bytes, used, sizeof used);
        storage_text(list.max_bytes, max, sizeof max);
        snprintf(text, sizeof text, tr("%s of %s"), used, max);
        ui_gauge(UI_MARGIN, STATE_TOP, width, list.max_bytes > 0 ? (double)list.bytes / list.max_bytes : 0);
        if (!failed) ui_text(UI_MARGIN, STATE_TOP + UI_GAUGE_HEIGHT + 20, text, UI_TEXT_SMALL, 0, BLACK);
        return;
    }
    if (query[0]) snprintf(text, sizeof text, tr("« %s » on %s"), query, sources[kind]);
    else snprintf(text, sizeof text, tr("Popular on %s"), sources[kind]);
    ui_text_fit(UI_MARGIN, STATE_TOP + (STATE_HEIGHT - UI_TEXT_SMALL) / 2, width, text, UI_TEXT_SMALL, 0, BLACK);
}

static void draw(void) {
    ui_clear();
    ui_title_bar(tr("Discover"), tr("Search"));
    for (int i = 0; i < TABS; i++) ui_option(tab_rect(i), tr(tab_names[i]), i == tab);
    draw_state();
    if (page >= pages()) page = pages() - 1;
    if (list.count == 0) {
        struct ui_rect r = {UI_MARGIN, LIST_TOP + 200, screen.width - 2 * UI_MARGIN, UI_TEXT};
        ui_text_center(r, failed ? media_error : tab == CLOUD ? tr("Nothing in the cloud") : tr("Nothing found"), UI_TEXT, 1, BLACK);
        return;
    }
    for (int row = 0; at(row); row++) draw_row(row);
    if (tab == CLOUD) ui_pager(page, pages(), 0);
    else ui_pager((server_page - 1) * ((SERVER_PAGE + ROWS - 1) / ROWS) + page, 0, page + 1 < pages() || list.more);
}

// Demande la liste au serveur (n : sa page) et montre l'écran.
static void load(int n) {
    ui_message(tab == CLOUD ? tr("Loading…") : tr("Searching…"));
    struct media_list fresh = {0};
    int result = tab == CLOUD ? media_cloud(kind, &fresh) : media_search(kind, query, languages[tab], n, &fresh);
    ui_message_hide();
    if (result < 0 && n > 1) { // la page suivante rate : on garde celle-ci
        ui_say(media_error, 2000);
        return;
    }
    media_clear(&list);
    list = fresh;
    failed = result < 0;
    server_page = n, page = 0;
    media_refresh();
    draw();
    ui_show(full());
}

static void turn(int by) {
    if (page + by >= 0 && page + by < pages()) {
        page += by;
        draw();
        ui_show(full());
    } else if (tab != CLOUD && by > 0 && list.more) {
        load(server_page + 1);
    } else if (tab != CLOUD && by < 0 && server_page > 1) {
        load(server_page - 1);
        if (list.count > ROWS) turn(pages() - 1 - page); // la fin de cette page-là
    }
}

// Montre ce qui a changé sur la liseuse ou dans le cloud, sans redessiner le reste.
static void refresh_icons(void) {
    media_refresh();
    for (int row = 0; at(row); row++) {
        if (row_value(at(row)) == shown[row]) continue;
        draw_icon(row);
        ui_show(icon_rect(row));
    }
}

static void change_cloud(struct media *m) {
    int saved = m->cloud == CLOUD_SAVED;
    if (saved && !ui_confirm(tr("Remove it from the cloud, for everyone?"), tr("Remove"), tr("Keep"))) return;
    ui_message(tr("Asking the cloud…"));
    int result = m->cloud == CLOUD_NO ? media_save(kind, m) : media_remove(kind, m);
    ui_message_hide();
    if (result < 0) ui_say(media_error, 2000);
    else if (tab == CLOUD) load(1);
}

static void menu(struct media *m) {
    int percent, state = media_state(kind, m, &percent);
    int going = state == MEDIA_QUEUED || state == MEDIA_RUNNING;
    struct ui_filter choices = {.title = m->title, .current = -1};
    choices.options[0] = m->cloud == CLOUD_SAVED ? tr("Remove from the cloud") :
                         m->cloud == CLOUD_WAITING ? tr("Stop saving to the cloud") : tr("Save to the cloud");
    // Un envoi pas fini ne se télécharge pas ; un livre déjà là s'efface depuis la bibliothèque.
    int here = state != MEDIA_READY && (strcmp(m->source, "upload") || m->cloud == CLOUD_SAVED);
    if (here) choices.options[1] = choices.options[0], choices.options[0] = going ? tr("Stop the download") : tr("Download on device");
    if (!ui_filter_menu(&choices, 1)) return;
    if (!here || choices.current == 1) change_cloud(m);
    else if (going) media_cancel(kind, m);
    else media_download(kind, m);
}

static void search(void) {
    char text[sizeof query];
    snprintf(text, sizeof text, "%s", query);
    if (!ui_keyboard(tr("A title or an author"), text, sizeof text)) return;
    snprintf(query, sizeof query, "%s", text);
    if (tab == CLOUD) tab = ENGLISH;
    load(1);
}

void media_screen(int of) {
    kind = of, query[0] = 0;
    load(1);
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, media_refresh() ? REFRESH_MS : -1);
        if (type == UI_TIMEOUT) refresh_icons();
        int by = ui_pager_turn(&e);
        if (by) turn(by);
        if (by || type != UI_TAP) continue;
        int hit = ui_title_bar_hit(e.x, e.y);
        if (hit == UI_BACK) break;
        if (hit == UI_ACTION) search();
        for (int i = 0; !hit && i < TABS; i++) {
            if (!ui_inside(tab_rect(i), e.x, e.y) || (i == tab && !failed)) continue;
            tab = i;
            load(1);
            break;
        }
        for (int row = 0; !hit && at(row); row++) {
            if (!ui_inside(row_rect(row), e.x, e.y)) continue;
            menu(at(row));
            refresh_icons();
            break;
        }
    }
    media_clear(&list);
}
