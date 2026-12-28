// La bibliothèque, la liste des sources, une source (ses listes et la recherche), les réglages.

#include "screens.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "downloads.h"
#include "draw.h"
#include "grid.h"
#include "lang.h"
#include "library.h"
#include "storage.h"
#include "timing.h"
#include "ui.h"
#include "wifi.h"

#define COVER_BUDGET_MS 600 // les couvertures déjà là, dessinées avant le premier affichage

static struct ui_rect full(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

// ---------------------------------------------------------------------------
// La bibliothèque : trois vues, au choix dans la barre de titre. Library : les séries gardées ; On device : celles
// qui ont des chapitres téléchargés ; Cloud : celles que le serveur garde, qui que ce soit qui les ait lues.
// ---------------------------------------------------------------------------

#define SHELF_MAX 1000
#define DEVICE_MAX 500
#define CONTINUE_TOP (UI_BAR_HEIGHT + UI_GAP)
#define CONTINUE_H UI_CONTINUE_HEIGHT
#define VIEW_H (UI_TITLE_HEIGHT - UI_GAP)

enum { VIEW_LIBRARY, VIEW_DEVICE, VIEW_CLOUD, VIEWS };
static const char *view_names[VIEWS] = {"Library", "On device", "Cloud"};

static int view;
static struct entry *shelf[SHELF_MAX]; // Library
static struct shelved *device;         // On device, relue à chaque fois qu'on y revient
static struct cloud cloud;             // Cloud, demandée au serveur quand on touche la vue
static char cloud_error[200];          // pourquoi il n'a pas répondu
static int shelf_count, shelf_page;
static struct entry *last; // « Continue reading », dans Library seulement
static struct grid shelf_grid;

static struct ui_rect continue_rect(void) {
    return (struct ui_rect){UI_MARGIN, CONTINUE_TOP, screen.width - 2 * UI_MARGIN, CONTINUE_H};
}

// Les trois vues, à la place du titre.
static struct ui_rect view_rect(int v) {
    struct ui_rect r = {UI_BACK_WIDTH + UI_GAP / 2, UI_STATUS_HEIGHT + UI_GAP / 2, 0, VIEW_H};
    for (int i = 0; i <= v; i++) {
        r.x += r.w;
        r.w = ui_text_width(tr(view_names[i]), UI_TEXT, 1) + 2 * UI_GAP;
    }
    return r;
}

static int shelf_pages(void) {
    return (shelf_count + GRID_PAGE - 1) / GRID_PAGE;
}

static struct series *shelf_series(int i) {
    if (view == VIEW_LIBRARY) return &shelf[i]->series;
    return view == VIEW_DEVICE ? &device[i].series : &cloud.items[i].series;
}

// La pastille : les chapitres pas lus, ou ceux qui sont là.
static int shelf_badge(int i) {
    if (view == VIEW_LIBRARY) return library_unread(shelf[i]);
    return view == VIEW_DEVICE ? device[i].chapters : cloud.items[i].chapters;
}

// Ce que montre la vue, relu : la liseuse, ou le serveur.
static void load_view(void) {
    if (view == VIEW_DEVICE) {
        if (!device) device = malloc(DEVICE_MAX * sizeof *device);
        long start = now_ms();
        shelf_count = device ? downloads_series(device, DEVICE_MAX) : 0;
        printf("sur la liseuse : %d séries (%ld ms)\n", shelf_count, now_ms() - start);
        fflush(stdout);
    } else if (view == VIEW_CLOUD) {
        ui_message(tr("Loading…"));
        if (suwayomi_cloud(&cloud) < 0) cloud.count = -1; // rien à montrer
        ui_message_hide();
        snprintf(cloud_error, sizeof cloud_error, "%.199s", source_error);
    }
}

// « Continue reading » : la couverture, le titre, le chapitre (lib/ui.h).
static void draw_continue(void) {
    struct ui_rect cover = ui_continue(continue_rect(), last->series.title, last->chapter_name);
    const struct source *src = source_find(last->series.source);
    char path[700];
    int found = src && src->cover(&last->series, path, sizeof path) == 0;
    draw_cover(cover, found ? path : NULL, last->series.title);
}

// La place que prend le cloud : une jauge, et une ligne dessous (ou pourquoi la liste est vieille), au-dessus de la grille.
#define CLOUD_STATE_HEIGHT (UI_GAUGE_HEIGHT + 20 + UI_TEXT_SMALL)
static void draw_cloud_state(int y) {
    char used[32], max[32], waiting[60] = "", text[400];
    storage_text(cloud.bytes, used, sizeof used);
    storage_text(cloud.max_bytes, max, sizeof max);
    if (cloud.waiting) snprintf(waiting, sizeof waiting, tr_count(cloud.waiting, " · %d chapter still to save", " · %d chapters still to save"), cloud.waiting);
    if (cloud.old) snprintf(text, sizeof text, tr("Last known list (%s)"), cloud_error);
    else if (cloud.bytes >= cloud.max_bytes) snprintf(text, sizeof text, tr("Full (%s): remove a series to save new chapters"), max);
    else snprintf(text, sizeof text, tr("%s of %s%s"), used, max, waiting);
    int width = screen.width - 2 * UI_MARGIN;
    ui_gauge(UI_MARGIN, y, width, cloud.max_bytes > 0 ? (double)cloud.bytes / cloud.max_bytes : 0);
    ui_text_fit(UI_MARGIN, y + UI_GAUGE_HEIGHT + 20, width, text, UI_TEXT_SMALL, 0, BLACK);
}

static void draw_empty(int top) {
    static const char *titles[VIEWS] = {"Your library is empty", "Nothing on device", "Nothing in the cloud"};
    static const char *hints[VIEWS] = {"Tap « Discover » to find a series", "Download chapters from the page of a series",
                                       "Save chapters here from the page of a series"};
    int failed = view == VIEW_CLOUD && cloud.count < 0;
    struct ui_rect r = {UI_MARGIN, top + 200, screen.width - 2 * UI_MARGIN, UI_TEXT_TITLE};
    ui_text_center(r, failed ? tr("Can't reach the cloud") : tr(titles[view]), UI_TEXT_TITLE, 1, BLACK);
    r.y += 100, r.h = UI_TEXT;
    ui_text_center(r, failed ? cloud_error : tr(hints[view]), UI_TEXT, 0, BLACK);
}

static void draw_shelf(void) {
    ui_clear();
    ui_title_bar("", tr("Discover"));
    for (int v = 0; v < VIEWS; v++) ui_option(view_rect(v), tr(view_names[v]), v == view);
    last = view == VIEW_LIBRARY ? library_last() : NULL;
    if (last) draw_continue();
    if (view == VIEW_LIBRARY) shelf_count = library_list(shelf, SHELF_MAX);
    if (view == VIEW_CLOUD) shelf_count = cloud.count > 0 ? cloud.count : 0;
    if (shelf_page >= shelf_pages()) shelf_page = shelf_pages() > 0 ? shelf_pages() - 1 : 0;
    struct grid *g = &shelf_grid;
    memset(g, 0, sizeof *g);
    g->top = last ? CONTINUE_TOP + CONTINUE_H + UI_GAP : UI_BAR_HEIGHT + UI_GAP;
    if (view == VIEW_CLOUD && cloud.count >= 0) {
        draw_cloud_state(g->top);
        g->top += CLOUD_STATE_HEIGHT + UI_GAP;
    }
    for (int i = shelf_page * GRID_PAGE; i < shelf_count && g->count < GRID_PAGE; i++) {
        g->series[g->count] = shelf_series(i);
        g->sources[g->count] = source_find(g->series[g->count]->source);
        g->badges[g->count] = shelf_badge(i);
        g->count++;
    }
    if (shelf_count == 0) {
        draw_empty(g->top);
        return;
    }
    grid_draw(g, COVER_BUDGET_MS);
    ui_pager(shelf_page, shelf_pages(), 0);
}

static void open_from_shelf(struct series *s, int start) {
    const struct source *src = source_find(s->source);
    int cloud_changed = src && series_screen(src, s, start);
    // Des chapitres sont peut-être arrivés ou partis.
    if (view == VIEW_DEVICE || (view == VIEW_CLOUD && cloud_changed)) load_view();
}

// La vue sous le doigt, -1 si aucune.
static int view_hit(int x, int y) {
    for (int v = 0; v < VIEWS; v++) {
        if (ui_inside(view_rect(v), x, y)) return v;
    }
    return -1;
}

void library_screen(void) {
    draw_shelf();
    ui_show_open(); // le premier écran de l'app : avec un flash
    // Les nouveaux chapitres (le serveur les cherche lui-même, toutes les heures) : les badges, après coup.
    if (wifi_enabled() && wifi_connected() && suwayomi_sync_library() > 0) {
        library_save();
        draw_shelf();
        ui_show(full());
    }
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, grid_load_covers(&shelf_grid) ? 0 : -1);
        if (type == UI_TIMEOUT) continue;
        int redraw = 0;
        int turn = ui_pager_turn(&e);
        if (turn && shelf_page + turn >= 0 && shelf_page + turn < shelf_pages()) {
            shelf_page += turn;
            redraw = 1;
        } else if (type == UI_TAP) {
            int hit = ui_title_bar_hit(e.x, e.y), tile = grid_hit(&shelf_grid, e.x, e.y), chosen = view_hit(e.x, e.y);
            if (hit == UI_BACK) return; // vers l'accueil
            if (chosen >= 0) {
                view = chosen, shelf_page = 0;
                load_view();
                redraw = 1;
            } else if (hit == UI_ACTION) {
                browse_screen();
                redraw = 1;
            } else if (last && ui_inside(continue_rect(), e.x, e.y)) {
                open_from_shelf(&last->series, 1);
                redraw = 1;
            } else if (tile >= 0) {
                open_from_shelf(shelf_series(shelf_page * GRID_PAGE + tile), 0);
                redraw = 1;
            }
        }
        if (redraw) {
            draw_shelf();
            ui_show(full());
        }
    }
}

// ---------------------------------------------------------------------------
// Les sources
// ---------------------------------------------------------------------------

static void source_subtitle(const struct source *src, char *out, size_t size) {
    if (src == &source_local) snprintf(out, size, tr("The Mangas folder"));
    else if (src == &source_mangadex) {
        snprintf(out, size, "mangadex.org · chapters in %s", strcmp(settings.language, "en") ? "French" : "English");
    } else {
        char shown[400];
        suwayomi_shown(shown, sizeof shown);
        snprintf(out, size, tr("Your server · %s"), shown);
    }
}

// La ligne 0 : Genres, les suivantes : les sources.
static struct ui_rect browse_row(int i) {
    return (struct ui_rect){UI_MARGIN, UI_BAR_HEIGHT + UI_GAP + i * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN,
                            UI_ROW_HEIGHT};
}

static void draw_browse(void) {
    ui_clear();
    ui_title_bar(tr("Discover"), NULL);
    ui_row(browse_row(0), tr("Genres"), tr("Popular manhwa"));
    for (int i = 0; i < SOURCES; i++) {
        char subtitle[400];
        source_subtitle(sources[i], subtitle, sizeof subtitle);
        ui_row(browse_row(i + 1), tr(sources[i]->name), subtitle);
    }
}

// Où Genres cherche : MangaDex, ou une source du serveur qui a des genres (en haut des genres, ou dans les filtres).
static struct remote_source discover_sources[UI_FILTER_OPTIONS - 1];
static int discover_count;  // celles du serveur
static int discover_source; // 0 : MangaDex, puis celles du serveur

static void load_discover_sources(void) {
    if (discover_count || !wifi_connected()) return;
    ui_message(tr("Loading…"));
    discover_count = suwayomi_genre_sources(discover_sources, UI_FILTER_OPTIONS - 1);
    ui_message_hide();
    if (discover_count < 0) discover_count = 0; // pas de serveur : MangaDex seul
}

static struct ui_rect discover_tab(int i) {
    int width = (screen.width - 2 * UI_MARGIN) / (discover_count + 1);
    return (struct ui_rect){UI_MARGIN + i * width, UI_BAR_HEIGHT + UI_GAP, width, UI_BUTTON_HEIGHT};
}

// Les genres, en deux colonnes ; un toucher ouvre les manhwas de ce genre.
#define GENRE_GAP 24
static struct ui_rect genre_rect(int i) {
    int width = (screen.width - 2 * UI_MARGIN - UI_GAP) / 2;
    int top = UI_BAR_HEIGHT + UI_GAP + UI_BUTTON_HEIGHT + UI_GAP; // sous les sources
    return (struct ui_rect){UI_MARGIN + i % 2 * (width + UI_GAP), top + i / 2 * (UI_BUTTON_HEIGHT + GENRE_GAP), width,
                            UI_BUTTON_HEIGHT};
}

static void draw_discover_tabs(void) {
    ui_option(discover_tab(0), "MangaDex", discover_source == 0);
    for (int i = 0; i < discover_count; i++) ui_option(discover_tab(i + 1), discover_sources[i].name, discover_source == i + 1);
}

static void draw_discover(void) {
    ui_clear();
    ui_title_bar(tr("Genres"), NULL);
    draw_discover_tabs();
    for (int i = 0; i < GENRES; i++) ui_button(genre_rect(i), tr(genres[i].name), UI_PLAIN);
}

static const struct source *discover_use(int i) {
    discover_source = i;
    if (i == 0) return &source_mangadex;
    suwayomi_use(&discover_sources[i - 1]);
    return &source_suwayomi;
}

static void discover_screen(void) {
    load_discover_sources();
    draw_discover();
    ui_show(full());
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return;
        for (int i = 0; i <= discover_count; i++) {
            if (!ui_inside(discover_tab(i), e.x, e.y)) continue;
            discover_source = i;
            draw_discover_tabs();
            ui_show((struct ui_rect){0, UI_BAR_HEIGHT + UI_GAP, screen.width, UI_BUTTON_HEIGHT});
        }
        for (int i = 0; i < GENRES; i++) {
            if (!ui_inside(genre_rect(i), e.x, e.y)) continue;
            mangadex_use(&genres[i]);
            suwayomi_genre(genres[i].tag ? genres[i].name : NULL);
            source_screen(discover_use(discover_source));
            mangadex_use(NULL);
            suwayomi_genre(NULL);
            draw_discover();
            ui_show(full());
            break;
        }
    }
}

void browse_screen(void) {
    draw_browse();
    ui_show(full());
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        int hit = ui_title_bar_hit(e.x, e.y);
        if (hit == UI_BACK) return;
        if (!hit && ui_inside(browse_row(0), e.x, e.y)) {
            discover_screen();
            hit = 1;
        }
        for (int i = 0; i < SOURCES && !hit; i++) {
            if (ui_inside(browse_row(i + 1), e.x, e.y)) {
                if (sources[i] == &source_suwayomi) suwayomi_screen();
                else source_screen(sources[i]);
                hit = 1;
            }
        }
        if (hit) {
            draw_browse();
            ui_show(full());
        }
    }
}

// ---------------------------------------------------------------------------
// Une source : ses listes (Populaires, Nouveautés…), la recherche, les résultats en grille
// ---------------------------------------------------------------------------

static struct {
    const struct source *src;
    int list;            // la liste choisie
    char query[200];     // la recherche (vide : la liste)
    int page, more;
    struct series results[GRID_PAGE];
    int count;           // -1 : erreur
    struct grid grid;
} b;

// Les filtres de la source (l'icône de la barre de titre) : ses listes, dans Genres où chercher, et pour
// MangaDex la langue.
#define FILTERS 3
static int filters(struct ui_filter *groups) {
    int n = 0;
    if (b.src->lists[0]) {
        groups[n] = (struct ui_filter){tr("List"), {tr(b.src->lists[0]), tr(b.src->lists[1])}, b.list};
        n++;
    }
    if (mangadex_using()) { // Genres
        groups[n] = (struct ui_filter){tr("Source"), {"MangaDex"}, discover_source};
        for (int i = 0; i < discover_count; i++) groups[n].options[i + 1] = discover_sources[i].name;
        n++;
    }
    if (b.src == &source_mangadex) {
        groups[n] = (struct ui_filter){"Language", {"French", "English"}, !strcmp(settings.language, "en")};
        n++;
    }
    return n;
}

static void load_results(void) {
    ui_message(tr("Loading…"));
    long start = now_ms();
    b.count = b.src->search(b.list, b.query, b.page, b.results, GRID_PAGE, &b.more);
    printf("%s, page %d : %d résultats (%ld ms)\n", b.src->name, b.page + 1, b.count, now_ms() - start);
    fflush(stdout);
    ui_message_hide();
}

static void draw_source(void) {
    ui_clear();
    struct ui_filter groups[FILTERS];
    char title[260];
    if (b.query[0]) snprintf(title, sizeof title, "« %s »", b.query); // la flèche retour revient aux listes
    else if (mangadex_using()) {
        snprintf(title, sizeof title, "%s · %s", mangadex_using()->name,
                 b.src == &source_suwayomi ? suwayomi_using() : b.src->name);
    } else if (b.src == &source_suwayomi) snprintf(title, sizeof title, "%s", suwayomi_using());
    else snprintf(title, sizeof title, "%s", tr(b.src->name));
    if (filters(groups)) ui_title_bar_filter(title, tr("Search"));
    else ui_title_bar(title, tr("Search"));
    struct grid *g = &b.grid;
    memset(g, 0, sizeof *g);
    g->top = UI_BAR_HEIGHT + UI_GAP;
    if (b.count <= 0) {
        struct ui_rect r = {UI_MARGIN, g->top + 160, screen.width - 2 * UI_MARGIN, 400};
        char text[400];
        if (b.count < 0) snprintf(text, sizeof text, tr("Could not load: %s"), source_error);
        else if (b.src == &source_local) snprintf(text, sizeof text, tr("Nothing here. Put series in the Mangas folder: Mangas/Series/Chapter/ (images) or Mangas/Series/Chapter.cbz"));
        else snprintf(text, sizeof text, tr("No results"));
        ui_text_wrap(r, text, UI_TEXT, 0, 0, BLACK);
        if (b.count < 0) ui_button((struct ui_rect){UI_MARGIN, r.y + r.h + UI_GAP, 400, UI_BUTTON_HEIGHT}, tr("Retry"), UI_PLAIN);
        return;
    }
    for (int i = 0; i < b.count; i++) {
        g->series[i] = &b.results[i];
        g->sources[i] = b.src;
    }
    g->count = b.count;
    grid_draw(g, COVER_BUDGET_MS);
    ui_pager(b.page, 0, b.more);
}

static struct ui_rect retry_rect(void) {
    return (struct ui_rect){UI_MARGIN, b.grid.top + 160 + 400 + UI_GAP, 400, UI_BUTTON_HEIGHT};
}

void source_screen(const struct source *src) {
    memset(&b, 0, sizeof b);
    b.src = src;
    load_results();
    draw_source();
    ui_show(full());
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, b.count > 0 && grid_load_covers(&b.grid) ? 0 : -1);
        if (type == UI_TIMEOUT) continue;
        int reload = 0, redraw = 0;
        int turn = ui_pager_turn(&e);
        if (turn > 0 && b.more) b.page++, reload = 1;
        else if (turn < 0 && b.page > 0) b.page--, reload = 1;
        else if (type == UI_TAP) {
            int hit = ui_title_bar_hit(e.x, e.y), tile = grid_hit(&b.grid, e.x, e.y);
            if (hit == UI_BACK && !b.query[0]) return;
            if (hit == UI_BACK) { // la fin de la recherche : retour aux listes
                b.query[0] = 0, b.page = 0, reload = 1;
            } else if (hit == UI_ACTION) {
                char query[200];
                snprintf(query, sizeof query, "%s", b.query);
                if (ui_keyboard(tr("Search a title"), query, sizeof query) && query[0]) {
                    snprintf(b.query, sizeof b.query, "%s", query);
                    b.page = 0;
                    reload = 1;
                }
            } else if (hit == UI_FILTER) {
                struct ui_filter groups[FILTERS];
                if (mangadex_using()) load_discover_sources();
                int n = filters(groups);
                if (n && ui_filter_menu(groups, n)) {
                    if (b.src->lists[0]) b.list = groups[0].current;
                    if (b.src == &source_mangadex) {
                        snprintf(settings.language, sizeof settings.language, "%s", groups[n - 1].current ? "en" : "fr");
                        library_save();
                    }
                    if (mangadex_using()) b.src = discover_use(groups[1].current);
                    b.query[0] = 0, b.page = 0, reload = 1;
                }
            } else if (b.count < 0 && ui_inside(retry_rect(), e.x, e.y)) {
                reload = 1;
            } else if (tile >= 0) {
                series_screen(b.src, &b.results[tile], 0);
                redraw = 1;
            }
        }
        if (reload) load_results();
        if (reload || redraw) {
            draw_source();
            ui_show(full());
        }
    }
}

// ---------------------------------------------------------------------------
// Suwayomi : les sources du serveur (relues à chaque ouverture : les extensions ajoutées apparaissent),
// et au-dessus, une case pour chercher dans toutes à la fois (global.c)
// ---------------------------------------------------------------------------

#define REMOTE_MAX 200
#define SEARCH_TOP (UI_BAR_HEIGHT + UI_GAP)
#define REMOTE_TOP (SEARCH_TOP + UI_BUTTON_HEIGHT + UI_GAP / 2)
#define REMOTE_ROWS ((1680 - UI_PAGER_HEIGHT - REMOTE_TOP) / UI_ROW_HEIGHT)

static struct remote_source remote[REMOTE_MAX];
static int remote_count, remote_page; // remote_count -1 : le serveur ne répond pas

static int remote_pages(void) {
    return (remote_count + REMOTE_ROWS - 1) / REMOTE_ROWS;
}

// La case de la recherche partout : un cadre arrondi, une loupe, le texte.
static struct ui_rect search_rect(void) {
    return (struct ui_rect){UI_MARGIN, SEARCH_TOP, screen.width - 2 * UI_MARGIN, UI_BUTTON_HEIGHT};
}

static void draw_search(void) {
    struct ui_rect r = search_rect();
    ui_frame_round(r, UI_RADIUS, UI_STROKE, BLACK);
    int cx = r.x + UI_PAD, cy = r.y + r.h / 2 - 4;
    ui_circle(cx, cy, 14, UI_STROKE, BLACK);
    ui_line(cx + 11, cy + 11, cx + 22, cy + 22, UI_STROKE, BLACK);
    ui_text(cx + 48, r.y + (r.h - UI_TEXT) / 2, tr("Search all sources"), UI_TEXT, 0, BLACK);
    ui_pressable(r, UI_RADIUS);
}

static struct ui_rect remote_row(int row) {
    return (struct ui_rect){UI_MARGIN, REMOTE_TOP + row * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

// Sous le message d'erreur.
static struct ui_rect remote_retry(void) {
    return (struct ui_rect){UI_MARGIN, REMOTE_TOP + 360, 400, UI_BUTTON_HEIGHT};
}

static void load_remote(void) {
    ui_message(tr("Loading…"));
    long start = now_ms();
    remote_count = suwayomi_sources(remote, REMOTE_MAX);
    printf("Suwayomi : %d sources (%ld ms)\n", remote_count, now_ms() - start);
    fflush(stdout);
    ui_message_hide();
    if (remote_page >= remote_pages()) remote_page = 0;
}

static void draw_remote(void) {
    ui_clear();
    ui_title_bar("MesMangas", NULL);
    if (remote_count <= 0) {
        char text[400];
        if (remote_count < 0) snprintf(text, sizeof text, "%s", source_error);
        else snprintf(text, sizeof text, tr("No source on the server: add sources to the server"));
        ui_text_wrap((struct ui_rect){UI_MARGIN, REMOTE_TOP + 120, screen.width - 2 * UI_MARGIN, 200}, text, UI_TEXT,
                     0, 0, BLACK);
        ui_button(remote_retry(), tr("Retry"), UI_PLAIN);
        return;
    }
    draw_search();
    for (int row = 0; row < REMOTE_ROWS; row++) {
        int i = remote_page * REMOTE_ROWS + row;
        if (i >= remote_count) break;
        char subtitle[200];
        snprintf(subtitle, sizeof subtitle, "%s%s%s%s", remote[i].language, remote[i].nsfw ? " · 18+" : "",
                 remote[i].broken[0] ? tr(" · Broken: ") : "", remote[i].broken);
        ui_row(remote_row(row), remote[i].name, subtitle);
    }
    ui_pager(remote_page, remote_pages(), 0);
}

void suwayomi_screen(void) {
    remote_page = 0;
    load_remote();
    draw_remote();
    ui_show(full());
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        int reload = 0, redraw = 0;
        int turn = ui_pager_turn(&e);
        if (turn && remote_page + turn >= 0 && remote_page + turn < remote_pages()) {
            remote_page += turn;
            redraw = 1;
        } else if (type == UI_TAP) {
            if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return;
            if (remote_count > 0 && ui_inside(search_rect(), e.x, e.y)) {
                static char query[200];
                if (ui_keyboard(tr("Search all sources"), query, sizeof query) && query[0]) {
                    global_search_screen(remote, remote_count, query);
                }
                redraw = 1;
            }
            if (remote_count <= 0 && ui_inside(remote_retry(), e.x, e.y)) reload = 1;
            for (int row = 0; row < REMOTE_ROWS && remote_count > 0; row++) {
                int i = remote_page * REMOTE_ROWS + row;
                if (i >= remote_count || !ui_inside(remote_row(row), e.x, e.y)) continue;
                suwayomi_use(&remote[i]);
                source_screen(&source_suwayomi);
                redraw = 1;
            }
        }
        if (reload) load_remote();
        if (reload || redraw) {
            draw_remote();
            ui_show(full());
        }
    }
}
