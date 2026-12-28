// L'écran d'une série : la couverture, le titre, la description, puis une barre de boutons sous la
// description (▶ « Ep 02 » : lire la suite ; le sens de lecture, vertical ou horizontal, le choix en
// noir ; + ou ✓ : dans la bibliothèque ; la flèche : tout télécharger ; la corbeille : effacer ce qui est téléchargé),
// et la liste des chapitres, page par page : à droite de chacun, son téléchargement (la flèche : le garder
// sur la liseuse ; un nuage : pareil, le serveur l'a déjà ; « 35% » : en cours ; la flèche sur fond noir : il y est,
// un toucher propose de l'effacer).
// Dans la barre de titre : l'ordre de la liste (les filtres : le premier ou le dernier d'abord,
// gardé par série) et « Go to » (un numéro de chapitre au pavé numérique).

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "downloads.h"
#include "draw.h"
#include "fetch.h"
#include "lang.h"
#include "library.h"
#include "reader.h"
#include "screens.h"
#include "timing.h"
#include "ui.h"
#include "wifi.h"

#define TOP (UI_BAR_HEIGHT + UI_GAP)
#define COVER_W 240
#define COVER_H 360
#define ACTIONS_TOP (TOP + COVER_H - UI_BUTTON_HEIGHT) // la barre de boutons, en bas à côté de la couverture
#define ACTIONS_X (UI_MARGIN + COVER_W + UI_GAP)     // le texte et la barre commencent là
#define PLAY_W 216                                   // le bouton ▶ « Ep 02 »
#define CHAPTERS_TOP (TOP + COVER_H + UI_GAP)
#define CHAPTER_ROW UI_ROW_SMALL
#define CHAPTER_ROWS ((1680 - UI_PAGER_HEIGHT - CHAPTERS_TOP) / CHAPTER_ROW)

static const struct source *src;
static struct entry *entry;
static struct chapters chapters;
static int list_page; // la page de la liste des chapitres
static int marked = -1; // le chapitre trouvé par « Go to », montré en noir (-1 : aucun)
static char cover[700];
static int can_delete; // la corbeille est montrée
static int cloud_changed; // depuis cette page

static struct ui_rect cover_rect(void) {
    return (struct ui_rect){UI_MARGIN, TOP, COVER_W, COVER_H};
}

// La barre : ▶ « Ep 02 », les deux sens côte à côte (vertical, horizontal), puis la bibliothèque.
static struct ui_rect play_rect(void) {
    return (struct ui_rect){ACTIONS_X, ACTIONS_TOP, PLAY_W, UI_BUTTON_HEIGHT};
}

static struct ui_rect direction_rect(int d) {
    return (struct ui_rect){ACTIONS_X + PLAY_W + UI_GAP + d * (UI_TOUCH + UI_GAP / 2), ACTIONS_TOP, UI_TOUCH,
                            UI_BUTTON_HEIGHT};
}

static struct ui_rect library_rect(void) {
    struct ui_rect d = direction_rect(DIRECTIONS - 1);
    return (struct ui_rect){d.x + d.w + UI_GAP, ACTIONS_TOP, UI_TOUCH, UI_BUTTON_HEIGHT};
}

static struct ui_rect downloads_rect(void) {
    struct ui_rect l = library_rect();
    return (struct ui_rect){l.x + l.w + UI_GAP, ACTIONS_TOP, UI_TOUCH, UI_BUTTON_HEIGHT};
}

// La corbeille, seulement s'il y a des chapitres téléchargés.
static struct ui_rect delete_rect(void) {
    struct ui_rect d = downloads_rect();
    return (struct ui_rect){d.x + d.w + UI_GAP / 2, ACTIONS_TOP, UI_TOUCH, UI_BUTTON_HEIGHT};
}

// Les séries de la liseuse n'ont rien à télécharger.
static int downloadable(void) {
    return src != &source_local && src != &source_file;
}

// La source a un cloud (MesMangas, avec le wifi).
static int has_cloud(void) {
    return chapters.count > 0 && chapters.items[0].cloud != CLOUD_OFF;
}

static struct ui_rect chapter_rect(int row) {
    return (struct ui_rect){UI_MARGIN, CHAPTERS_TOP + row * CHAPTER_ROW, screen.width - 2 * UI_MARGIN, CHAPTER_ROW};
}

// Le téléchargement, au bout à droite de la ligne r.
static struct ui_rect download_rect(struct ui_rect r) {
    return (struct ui_rect){r.x + r.w - UI_TOUCH, r.y, UI_TOUCH, r.h - UI_HAIRLINE};
}

// Le fond noir du chapitre trouvé par « Go to », dans la ligne r.
static struct ui_rect marked_rect(struct ui_rect r) {
    return (struct ui_rect){r.x - UI_GAP / 2, r.y + 6, r.w + UI_GAP, r.h - 12};
}

// Le chapitre à la place k de la liste (et la place du chapitre i : le même calcul), selon l'ordre.
static int at(int k) {
    return entry->newest_first ? chapters.count - 1 - k : k;
}

static int pages_of_list(void) {
    return (chapters.count + CHAPTER_ROWS - 1) / CHAPTER_ROWS;
}

static int chapter_index(const char *id) {
    for (int i = 0; i < chapters.count; i++) {
        if (!strcmp(chapters.items[i].id, id)) return i;
    }
    return -1;
}

// Le numéro dans le nom d'un chapitre : celui après « Ch », « Chapter », « Ep », « Episode »…
// s'il y en a un, sinon le premier nombre. -1 s'il n'y en a pas.
static double number_in_name(const char *name) {
    const char *first = NULL;
    for (const char *c = name; *c; c++) {
        if (!isdigit((unsigned char)*c) || (c > name && (isdigit((unsigned char)c[-1]) || c[-1] == '.'))) continue;
        if (!first) first = c;
        // Le mot juste avant (les espaces et les points sautés).
        const char *end = c;
        while (end > name && (end[-1] == ' ' || end[-1] == '.')) end--;
        const char *word = end;
        while (word > name && isalpha((unsigned char)word[-1])) word--;
        if (end - word >= 2 && (!strncasecmp(word, "ch", 2) || !strncasecmp(word, "ep", 2))) return atof(c);
    }
    return first ? atof(first) : -1;
}

// Le chapitre qui a ce numéro : celui que la source donne, sinon celui du nom, sinon le rang
// (1 : le premier). -1 si aucun.
static int find_chapter(const char *typed) {
    double n = atof(typed);
    for (int i = 0; i < chapters.count; i++) {
        if (chapters.items[i].number >= 0 && fabs(chapters.items[i].number - n) < 0.001) return i;
    }
    for (int i = 0; i < chapters.count; i++) {
        if (fabs(number_in_name(chapters.items[i].name) - n) < 0.001) return i;
    }
    int rank = atoi(typed);
    return rank >= 1 && rank <= chapters.count ? rank - 1 : -1;
}

// « Go to » : le pavé numérique, puis la page de la liste qui a ce chapitre (rows lignes par page).
// Rend la page à montrer, ou -1 si rien n'a changé (annulé, ou aucun chapitre : un court message).
static int go_to(int rows) {
    char typed[8] = "";
    if (!ui_number_pad(tr("Go to chapter"), typed, sizeof typed) || !typed[0]) return -1;
    int i = find_chapter(typed);
    if (i < 0) {
        char text[64];
        snprintf(text, sizeof text, tr("No chapter %s"), typed);
        ui_message(text);
        sleep_ms(1500);
        ui_message_hide();
        return -1;
    }
    marked = i;
    return at(i) / rows;
}

// Le filtre de la liste : son ordre. 1 s'il a changé (gardé pour la série).
static int choose_order(void) {
    struct ui_filter order = {tr("Order"), {tr("Oldest first"), tr("Newest first")}, entry->newest_first};
    if (!ui_filter_menu(&order, 1)) return 0;
    entry->newest_first = order.current;
    library_save();
    return 1;
}

// Où reprendre : le chapitre en cours s'il n'est pas fini, sinon le premier pas lu après le
// dernier lu. *page et *position : où dans ce chapitre. -1 s'il n'y a plus rien à lire.
static int resume(int *page, int *position) {
    *page = 0, *position = 0;
    int current = entry->chapter[0] ? chapter_index(entry->chapter) : -1;
    if (current >= 0 && !library_is_read(entry, entry->chapter)) {
        *page = entry->page, *position = entry->position;
        return current;
    }
    int last_read = -1;
    for (int i = 0; i < chapters.count; i++) {
        if (library_is_read(entry, chapters.items[i].id)) last_read = i;
    }
    if (current > last_read) last_read = current;
    return last_read + 1 < chapters.count ? last_read + 1 : -1;
}

// ---------------------------------------------------------------------------
// Dessin
// ---------------------------------------------------------------------------

// « Ep 2 », « Ch 12 » : le chapitre i en court, d'après son numéro (Ep si le nom parle d'épisode).
static void short_name(int i, char *out, size_t size) {
    const char *name = chapters.items[i].name;
    double n = chapters.items[i].number >= 0 ? chapters.items[i].number : number_in_name(name);
    if (n < 0) n = i + 1;
    const char *kind = strncasecmp(name, "ep", 2) ? "Ch" : "Ep";
    snprintf(out, size, "%s %g", kind, n);
}

// Le sens de lecture : une page et une flèche dessous (horizontal) ou à droite (vertical), dans UI_ICON.
static void direction_icon(int cx, int cy, int direction, uint32_t ink) {
    if (direction == DIRECTION_HORIZONTAL) {
        ui_frame_round((struct ui_rect){cx - 14, cy - 24, 28, 36}, 4, UI_STROKE, ink);
        ui_line(cx - 22, cy + 21, cx + 18, cy + 21, UI_STROKE, ink);
        int head[] = {cx + 24, cy + 21, cx + 14, cy + 14, cx + 14, cy + 28};
        ui_polygon(head, 3, ink);
    } else {
        ui_frame_round((struct ui_rect){cx - 24, cy - 18, 28, 36}, 4, UI_STROKE, ink);
        ui_line(cx + 17, cy - 22, cx + 17, cy + 18, UI_STROKE, ink);
        int head[] = {cx + 17, cy + 24, cx + 10, cy + 14, cx + 24, cy + 14};
        ui_polygon(head, 3, ink);
    }
}

// Ce que montre chaque ligne, pour ne redessiner que ce qui a changé.
static struct shown {
    int download, cloud; // download_value, CLOUD_...
} shown[CHAPTER_ROWS];

// Où en est le téléchargement du chapitre i : l'état (DOWNLOAD_...) * 1000 + les pour cent.
static int download_value(int i) {
    int percent = 0, state = downloads_state(&entry->series, chapters.items[i].id, &percent);
    return state * 1000 + percent;
}

// Les chapitres téléchargés de la série.
static int downloaded(void) {
    int ready = 0;
    for (int i = 0; downloadable() && i < chapters.count; i++) ready += download_value(i) / 1000 == DOWNLOAD_READY;
    return ready;
}

// Sur fond noir : sur la liseuse. Un nuage : dans le cloud (les deux : un nuage sur fond noir).
static void draw_download(int row, int i) {
    struct ui_rect r = download_rect(chapter_rect(row));
    uint32_t ink = i == marked ? WHITE : BLACK, paper = i == marked ? BLACK : WHITE;
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2, state;
    shown[row] = (struct shown){download_value(i), chapters.items[i].cloud};
    state = shown[row].download / 1000;
    ui_fill(ui_inset(r, 10), paper);
    char text[16] = "";
    if (state == DOWNLOAD_WAITING) snprintf(text, sizeof text, "…");
    if (state == DOWNLOAD_RUNNING) snprintf(text, sizeof text, "%d%%", shown[row].download % 1000);
    if (state == DOWNLOAD_FAILED) snprintf(text, sizeof text, tr("Retry"));
    if (text[0]) {
        ui_text_center(r, text, UI_TEXT_SMALL, 1, ink);
        return;
    }
    place_icon(cx, cy, state == DOWNLOAD_READY, shown[row].cloud, ink, paper);
}

// Le doigt sur une ligne, ou sur son icône à droite.
static void chapter_pressable(int row, int i) {
    struct ui_rect r = chapter_rect(row), icon = download_rect(r);
    if (i == marked) ui_pressable_as(r, marked_rect(r), UI_RADIUS);
    else ui_pressable_row(r);
    if (downloadable()) ui_pressable_as(icon, ui_inset(icon, 6), UI_RADIUS);
}

static void draw_actions(void) {
    struct ui_rect p = play_rect(), l = library_rect();
    ui_fill((struct ui_rect){p.x, p.y, screen.width - p.x, p.h}, WHITE);
    // ▶ « Ep 02 » : là où reprendre (le premier chapitre si rien n'est lu).
    int page, position, next = resume(&page, &position);
    if (next < 0) {
        ui_button(p, chapters.count ? tr("All read") : tr("No chapter"), UI_DISABLED);
    } else {
        char label[32];
        short_name(next, label, sizeof label);
        ui_play_button(p, label);
    }
    // Les deux sens (le choix en noir), puis + (ajouter) ou ✓ (dans la bibliothèque : retirer).
    for (int k = 0; k < DIRECTIONS; k++) {
        struct ui_rect d = direction_rect(k);
        int chosen = k == entry->series.direction;
        ui_button(d, "", chosen ? UI_FILLED : UI_PLAIN);
        direction_icon(d.x + d.w / 2, d.y + d.h / 2, k, chosen ? WHITE : BLACK);
    }
    ui_button(l, "", entry->in_library ? UI_FILLED : UI_PLAIN);
    int cx = l.x + l.w / 2, cy = l.y + l.h / 2;
    if (entry->in_library) {
        ui_check(cx, cy, WHITE);
    } else {
        ui_line(cx - 16, cy, cx + 16, cy, UI_STROKE, BLACK);
        ui_line(cx, cy - 16, cx, cy + 16, UI_STROKE, BLACK);
    }
    if (downloadable() && chapters.count) {
        struct ui_rect d = downloads_rect();
        ui_button(d, "", UI_PLAIN);
        download_icon(d.x + d.w / 2, d.y + d.h / 2, BLACK);
    }
    can_delete = downloaded() > 0;
    if (can_delete) {
        struct ui_rect d = delete_rect();
        ui_button(d, "", UI_PLAIN);
        delete_icon(d.x + d.w / 2, d.y + d.h / 2, BLACK);
    }
}

// Le chapitre i dans la ligne r : pas encore lu en gras, lu en maigre avec « Read » à droite,
// celui en cours avec « Reading ».
// Celui trouvé par « Go to » : en blanc sur noir.
static void draw_chapter_row(int row, int i) {
    struct ui_rect r = chapter_rect(row);
    int read = library_is_read(entry, chapters.items[i].id);
    int current = !read && !strcmp(entry->chapter, chapters.items[i].id);
    const char *mark = read ? tr("chapter|Read") : current ? tr("chapter|Reading") : "";
    uint32_t ink = i == marked ? WHITE : BLACK;
    if (i == marked) {
        ui_fill_round(marked_rect(r), UI_RADIUS, BLACK);
    }
    int right = r.x + r.w - (downloadable() ? UI_TOUCH + UI_GAP / 2 : 0);
    int mark_width = mark[0] ? ui_text_width(mark, UI_TEXT_SMALL, current) + UI_GAP : 0;
    ui_text_fit(r.x, r.y + (r.h - UI_TEXT) / 2, right - r.x - mark_width, chapters.items[i].name, UI_TEXT, !read, ink);
    if (mark[0]) {
        ui_text(right - mark_width + UI_GAP, r.y + (r.h - UI_TEXT_SMALL) / 2, mark, UI_TEXT_SMALL, current, ink);
    }
    if (downloadable()) draw_download(row, i);
    if (i != marked) ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
    chapter_pressable(row, i);
}

static void draw_chapters(void) {
    ui_fill((struct ui_rect){0, CHAPTERS_TOP, screen.width, screen.height - CHAPTERS_TOP}, WHITE);
    if (chapters.count == 0) {
        char text[300];
        snprintf(text, sizeof text, tr("No chapter: %s"), source_error);
        ui_text_wrap(ui_inset(chapter_rect(0), 0), text, UI_TEXT_SMALL, 0, 2, BLACK);
        return;
    }
    for (int row = 0; row < CHAPTER_ROWS; row++) {
        int k = list_page * CHAPTER_ROWS + row;
        if (k >= chapters.count) break;
        draw_chapter_row(row, at(k));
    }
    ui_pager(list_page, pages_of_list(), 0);
}

static void draw_all(void) {
    ui_clear();
    if (chapters.count > 1) ui_title_bar_filter(tr(src->name), tr("Go to"));
    else ui_title_bar(tr(src->name), NULL);
    draw_cover(cover_rect(), cover[0] ? cover : NULL, entry->series.title);
    int x = ACTIONS_X, width = screen.width - UI_MARGIN - x;
    int used = ui_text_wrap((struct ui_rect){x, TOP, width, 2 * (UI_TEXT_TITLE + UI_TEXT_TITLE / 3)},
                            entry->series.title, UI_TEXT_TITLE, 1, 2, BLACK);
    int y = TOP + used + UI_GAP / 2;
    ui_text_wrap((struct ui_rect){x, y, width, ACTIONS_TOP - UI_GAP - y}, entry->series.description, UI_TEXT_SMALL, 0, 0,
                 BLACK);
    draw_actions();
    draw_chapters();
}

// ---------------------------------------------------------------------------
// L'écran
// ---------------------------------------------------------------------------

static void show_actions(void) {
    draw_actions();
    ui_show((struct ui_rect){0, ACTIONS_TOP, screen.width, UI_BUTTON_HEIGHT});
}

// Les téléchargements ont avancé : les lignes à l'écran qui ont changé, et la corbeille.
static void refresh_downloads(void) {
    if (!downloadable()) return;
    downloads_busy(); // relit où ils en sont
    for (int row = 0; row < CHAPTER_ROWS; row++) {
        int k = list_page * CHAPTER_ROWS + row;
        if (k >= chapters.count) break;
        if (download_value(at(k)) == shown[row].download && chapters.items[at(k)].cloud == shown[row].cloud) continue;
        draw_download(row, at(k));
        struct ui_rect zone = ui_inset(download_rect(chapter_rect(row)), 10);
        if (shown[row].download / 1000 == DOWNLOAD_RUNNING) ui_show_fast(zone);
        else ui_show(zone);
        if ((shown[row].download / 1000 == DOWNLOAD_READY || can_delete) && can_delete != (downloaded() > 0)) show_actions();
    }
}

// La corbeille : tous les chapitres téléchargés de la série, après une question.
static void delete_all(void) {
    char question[80];
    int ready = downloaded();
    snprintf(question, sizeof question, tr_count(ready, "Delete %d downloaded chapter?", "Delete %d downloaded chapters?"), ready);
    if (!ui_confirm(question, tr("Delete"), tr("Keep"))) return;
    ui_message(tr("Deleting…"));
    for (int i = 0; i < chapters.count; i++) {
        if (download_value(i) / 1000 == DOWNLOAD_READY) downloads_remove(&entry->series, &chapters.items[i], 1);
    }
    ui_message_hide();
    refresh_downloads();
}

// Télécharge count chapitres sur la liseuse, à partir du chapitre first.
static void download(int first, int count) {
    downloads_save_list(&entry->series, &chapters);
    downloads_add(&entry->series, chapters.items + first, count);
    if (wifi_offline()) ui_say(tr("Waiting for wifi"), 1200);
}

// Le cloud de count chapitres, à partir de first : ceux dans l'état from passent à to (suwayomi_cloud_change).
static void change_cloud(int first, int count, int from, int to) {
    ui_message(to == CLOUD_WAITING ? tr("Saving to the cloud…") : tr("Removing from the cloud…"));
    int result = suwayomi_cloud_change(&entry->series, chapters.items + first, count, from, to);
    ui_message_hide();
    cloud_changed |= result >= 0;
    if (result < 0) ui_say(source_error, 1800);
    else if (result > 0 && to == CLOUD_WAITING) ui_say(tr("The cloud is full: remove a series first"), 1800);
}

// Le téléchargement du chapitre i touché, sans cloud : le demander, l'annuler, ou l'effacer (après une question).
static void toggle_download(int i) {
    int state = download_value(i) / 1000;
    if (state == DOWNLOAD_NONE || state == DOWNLOAD_FAILED) download(i, 1);
    else if (state != DOWNLOAD_READY || ui_confirm(tr("Delete this download?"), tr("Delete"), tr("Keep")))
        downloads_remove(&entry->series, &chapters.items[i], 1);
}

// Avec le cloud : où le garder, sur la liseuse ou dans le cloud.
static void place_menu(int i) {
    int state = download_value(i) / 1000, cloud = chapters.items[i].cloud;
    struct ui_filter menu = {.title = chapters.items[i].name, .current = -1};
    menu.options[0] = state == DOWNLOAD_READY ? tr("Delete from device") :
                      state == DOWNLOAD_WAITING || state == DOWNLOAD_RUNNING ? tr("Stop the download") : tr("Download on device");
    menu.options[1] = cloud == CLOUD_SAVED ? tr("Remove from the cloud") :
                      cloud == CLOUD_WAITING ? tr("Stop saving to the cloud") : tr("Save to the cloud");
    if (!ui_filter_menu(&menu, 1)) return;
    if (menu.current == 1) {
        if (cloud == CLOUD_SAVED && !ui_confirm(tr("Remove it from the cloud, for everyone?"), tr("Remove"), tr("Keep"))) return;
        change_cloud(i, 1, cloud, cloud == CLOUD_NO ? CLOUD_WAITING : CLOUD_NO);
    } else if (state == DOWNLOAD_NONE || state == DOWNLOAD_FAILED) {
        download(i, 1);
    } else {
        downloads_remove(&entry->series, &chapters.items[i], 1);
    }
}

static void tap_download(int i) {
    if (has_cloud()) place_menu(i);
    else toggle_download(i);
    refresh_downloads();
}

// Un groupe du menu de la barre : la liseuse, ou le cloud.
enum { PLACE_DEVICE, PLACE_CLOUD, PLACES };
enum { ADD_NEXT, ADD_ALL, STOP, REMOVE_ALL };
struct place {
    char next[60], all[40], remove[40];
    int actions[4]; // ce que fait chaque option (ADD_NEXT…)
};

static void fill_place(int place, int from, struct place *p, struct ui_filter *menu) {
    int missing = 0, ahead = 0, waiting = 0, saved = 0, n = 0; // ahead : ceux qui manquent à partir de from
    for (int i = 0; i < chapters.count; i++) {
        int state = download_value(i) / 1000, cloud = chapters.items[i].cloud;
        int here = place == PLACE_DEVICE ? state == DOWNLOAD_READY : cloud == CLOUD_SAVED;
        int asked = place == PLACE_DEVICE ? state == DOWNLOAD_WAITING || state == DOWNLOAD_RUNNING : cloud == CLOUD_WAITING;
        waiting += asked, saved += here;
        if (!here && !asked) missing++, ahead += from >= 0 && i >= from;
    }
    char name[32] = "";
    if (from >= 0) short_name(from, name, sizeof name);
    snprintf(p->next, sizeof p->next, tr("From %s to the end (%d)"), name, ahead);
    snprintf(p->all, sizeof p->all, tr("All chapters (%d)"), missing);
    *menu = (struct ui_filter){.title = place == PLACE_DEVICE ? tr("Download on device") : tr("Save to the cloud"), .current = -1};
    if (ahead && ahead < missing) p->actions[n] = ADD_NEXT, menu->options[n++] = p->next;
    if (missing) p->actions[n] = ADD_ALL, menu->options[n++] = p->all;
    if (waiting) p->actions[n] = STOP, menu->options[n++] = tr("Stop");
    // Sur la liseuse, c'est la corbeille.
    snprintf(p->remove, sizeof p->remove, tr("Remove from the cloud (%d)"), saved);
    if (place == PLACE_CLOUD && saved) p->actions[n] = REMOVE_ALL, menu->options[n++] = p->remove;
}

static void stop_downloads(void) {
    for (int i = 0; i < chapters.count; i++) {
        int state = download_value(i) / 1000;
        if (state == DOWNLOAD_WAITING || state == DOWNLOAD_RUNNING) downloads_remove(&entry->series, &chapters.items[i], 1);
    }
}

// Le bouton de la barre : les chapitres depuis celui où on en est, ou tous ; sur la liseuse, ou dans le cloud.
static void downloads_menu(void) {
    int page, position, from = resume(&page, &position), count = 0;
    struct place places[PLACES];
    struct ui_filter menus[PLACES];
    int place_of[PLACES];
    for (int place = 0; place < (has_cloud() ? PLACES : 1); place++) {
        fill_place(place, from, &places[place], &menus[count]);
        if (menus[count].options[0]) place_of[count++] = place;
    }
    if (count == 0) {
        ui_say(tr("All downloaded"), 1200);
        return;
    }
    if (!ui_filter_menu(menus, count)) return;
    int m = menus[0].current >= 0 ? 0 : 1, place = place_of[m], action = places[place].actions[menus[m].current];
    int first = action == ADD_NEXT ? from : 0, left = chapters.count - first;
    if (place == PLACE_CLOUD) {
        if (action == REMOVE_ALL && !ui_confirm(tr("Remove this series from the cloud, for everyone?"), tr("Remove"), tr("Keep"))) return;
        if (action == REMOVE_ALL) change_cloud(0, left, CLOUD_SAVED, CLOUD_NO);
        else if (action == STOP) change_cloud(0, left, CLOUD_WAITING, CLOUD_NO);
        else change_cloud(first, left, CLOUD_NO, CLOUD_WAITING);
    } else if (action == STOP) {
        stop_downloads();
    } else {
        download(first, left);
    }
    refresh_downloads();
}

// Lit, puis revient à la série.
static void read_chapter(int index, int page, int position) {
    reader_run(src, entry, &chapters, index, page, position);
    // Le chapitre lu en dernier : sa page dans la liste.
    int current = chapter_index(entry->chapter);
    if (current >= 0) list_page = at(current) / CHAPTER_ROWS;
    draw_all();
    ui_show_open(); // le lecteur laisse des traces : un flash
}

// « Continue » depuis l'accueil : le chapitre où on en est est sur la liseuse, et ce n'est pas le dernier de la liste
// gardée. Il s'ouvre tout de suite, sans rien demander au serveur. 1 si c'est fait.
static int continue_offline(struct series *s) {
    int page, position, percent, next;
    entry = library_get(s);
    if (!entry || downloads_load_list(&entry->series, &chapters) < 0) return 0;
    downloads_busy(); // relit où ils en sont
    next = resume(&page, &position);
    if (next < 0 || next + 1 >= chapters.count ||
        downloads_state(&entry->series, chapters.items[next].id, &percent) != DOWNLOAD_READY) return 0;
    reader_run(src, entry, &chapters, next, page, position);
    chapters_free(&chapters);
    return 1;
}

int series_screen(const struct source *source, struct series *s, int start) {
    src = source, cloud_changed = 0;
    chapters_free(&chapters);
    if (start && reader_back_label && continue_offline(s)) return 0;
    ui_message(tr("Loading…"));
    struct series details = *s;
    src->details(&details); // sans elle, on fait avec ce qu'on sait
    entry = library_get(&details);
    if (!entry) return 0;
    chapters_free(&chapters);
    if (src->chapters(&entry->series, &chapters) == 0) {
        if (entry->total != chapters.count || entry->seen != chapters.count) {
            entry->total = entry->seen = chapters.count; // plus rien de nouveau ici
            library_save();
        }
        if (downloads_has_list(&entry->series)) downloads_save_list(&entry->series, &chapters); // les nouveaux aussi
    } else {
        downloads_load_list(&entry->series, &chapters); // sans wifi : la liste gardée
    }
    downloads_busy();
    cover[0] = 0;
    if (src->cover(&entry->series, cover, sizeof cover) < 0) cover[0] = 0;
    ui_message_hide();
    int page, position, next = resume(&page, &position);
    list_page = next >= 0 ? at(next) / CHAPTER_ROWS : 0;
    marked = -1;
    if (start && next >= 0 && reader_back_label) { // depuis l'accueil : le lecteur y revient
        reader_run(src, entry, &chapters, next, page, position);
        chapters_free(&chapters);
        return 0;
    }
    reader_back_label = NULL;
    if (start && next >= 0) {
        read_chapter(next, page, position);
    } else {
        draw_all();
        ui_show((struct ui_rect){0, 0, screen.width, screen.height});
    }

    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, downloadable() && downloads_busy() ? 2000 : -1);
        refresh_downloads();
        // Previous, Next, les boutons de page : la page d'à côté.
        int turn = ui_pager_turn(&e);
        if (turn) {
            int to = list_page + turn;
            if (to >= 0 && to < pages_of_list()) {
                list_page = to;
                draw_chapters();
                ui_show((struct ui_rect){0, CHAPTERS_TOP, screen.width, screen.height - CHAPTERS_TOP});
            }
            continue;
        }
        if (type != UI_TAP) continue;
        int hit = ui_title_bar_hit(e.x, e.y);
        if (hit == UI_BACK) break;
        if ((hit == UI_FILTER || hit == UI_ACTION) && chapters.count > 1) {
            int to = hit == UI_FILTER ? (choose_order() ? 0 : -1) : go_to(CHAPTER_ROWS);
            if (to >= 0) {
                list_page = to;
                draw_chapters();
                ui_show((struct ui_rect){0, CHAPTERS_TOP, screen.width, screen.height - CHAPTERS_TOP});
            }
            continue;
        }
        struct ui_rect bar = {0, ACTIONS_TOP, screen.width, UI_BUTTON_HEIGHT};
        int tapped = -1; // le sens touché (la zone va jusqu'au milieu de l'écart)
        for (int k = 0; k < DIRECTIONS; k++) {
            if (ui_inside(ui_inset(direction_rect(k), -UI_GAP / 4), e.x, e.y)) tapped = k;
        }
        if (tapped >= 0) {
            if (tapped == entry->series.direction) continue;
            entry->series.direction = tapped;
            entry->direction_chosen = 1;
            library_save();
            draw_actions();
            ui_show(bar);
            ui_say(entry->series.direction == DIRECTION_VERTICAL ? tr("Vertical reading") : tr("Horizontal reading"), 1200);
        } else if (ui_inside(ui_inset(play_rect(), -UI_GAP / 2), e.x, e.y) && (next = resume(&page, &position)) >= 0) {
            read_chapter(next, page, position);
        } else if (ui_inside(ui_inset(library_rect(), -UI_GAP / 2), e.x, e.y)) {
            entry->in_library = !entry->in_library;
            library_save();
            draw_actions();
            ui_show(bar);
            ui_say(entry->in_library ? tr("Added to library") : tr("Removed from library"), 1200);
        } else if (downloadable() && chapters.count && ui_inside(ui_inset(downloads_rect(), -UI_GAP / 2), e.x, e.y)) {
            downloads_menu();
        } else if (can_delete && ui_inside(ui_inset(delete_rect(), -UI_GAP / 4), e.x, e.y)) {
            delete_all();
        } else if (e.y >= CHAPTERS_TOP && e.y < screen.height - UI_PAGER_HEIGHT) {
            int row = (e.y - CHAPTERS_TOP) / CHAPTER_ROW, k = list_page * CHAPTER_ROWS + row;
            if (row < CHAPTER_ROWS && k < chapters.count) {
                int i = at(k);
                if (downloadable() && ui_inside(download_rect(chapter_rect(row)), e.x, e.y)) {
                    tap_download(i);
                    continue;
                }
                // Le chapitre en cours reprend où on en était ; un autre, au début.
                int same = !strcmp(entry->chapter, chapters.items[i].id) && !library_is_read(entry, entry->chapter);
                read_chapter(i, same ? entry->page : 0, same ? entry->position : 0);
            }
        }
    }
    chapters_free(&chapters);
    return cloud_changed;
}
