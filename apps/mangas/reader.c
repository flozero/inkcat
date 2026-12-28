#include "reader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bluetooth.h"
#include "buttons.h"
#include "cpu.h"
#include "display.h"
#include "draw.h"
#include "downloads.h"
#include "fetch.h"
#include "image.h"
#include "lang.h"
#include "power.h"
#include "reader_menu.h"
#include "status.h"
#include "stats.h"
#include "strip.h"
#include "timing.h"
#include "ui.h"
#include "wifi.h"

#define AHEAD 20          // les pages téléchargées d'avance (pas tout le chapitre : des Mo pour rien)
#define AHEAD_KEPT 5      // moins quand le chapitre se télécharge en entier (keep_chapters) : le reste vient de là
#define BEHIND 3          // et derrière
#define NEXT_PAGES 5      // les premières pages du chapitre suivant, téléchargées d'avance
#define DECODED 4         // les pages gardées décodées (mode pages)
#define SAVE_EVERY 5      // la progression est écrite tous les 5 mouvements (et en partant)
#define FRESH_MS (10 * 60 * 1000) // les adresses des pages (MangaDex) restent bonnes ~15 min

static struct {
    const struct source *src;
    struct entry *entry;
    struct chapters *chapters;
    int index;          // le chapitre lu
    struct pages pages; // ses pages
    int next_index;     // le chapitre suivant, si ses pages sont déjà connues (-1 sinon)
    struct pages next;
    long next_time;     // quand elles ont été demandées
    int vertical;       // le sens de la série
    int view;           // l'ajustement (VIEW_FIT_PAGE ou VIEW_FILL_WIDTH), gardé par série
    int strip;          // les pages en bande (strip.h) : vertical, ou horizontal en Fill width
    int paged;          // horizontal en Fill width : la bande, mais une page à la fois (les boutons
                        // descendent dans la page, puis passent à la suivante)
    struct reader_menu menu;
    int page;           // mode pages : la page affichée
    int offset;         // vertical : la ligne de la bande en haut de l'écran
    int moves;          // depuis la dernière écriture de la progression
    int zoom;           // 1 : zoomé (double toucher), de zoom_percent()
    int zx, zy;         // zoomé : le coin haut gauche de la partie montrée, dans l'écran non zoomé
    struct ui_rect content; // la partie de l'écran (non zoomé) couverte par la page
    int stale;          // l'écran montre encore le zoom alors que r.zoom est revenu à 0
    int double_tap;     // ui_double_tap en marche (pas pendant le menu)
    int kept;           // ce chapitre et le suivant sont demandés (keep_chapters)
    long kept_check;    // quand on a regardé où ils en sont
    int wifi_rests;     // tout est là : le wifi est coupé (rest_wifi), ou reste allumé pour une bonne raison
    int repaid;         // l'écran de fin a rendu la charge des points (display_repay)
    int end;            // 1 : l'écran de fin de chapitre est montré (la page reste où elle était)
} r;

// Mode pages : les pages décodées, autour de celle qu'on lit.
// Pour la page d'après et celle d'avant, l'écran est même composé d'avance (frame) : un appui
// n'a plus qu'à le recopier (la mise à l'échelle prend ~200 ms sur la liseuse).
static struct {
    int page; // -1 : place libre
    uint8_t *rgb;
    int width, height;
    uint32_t *frame; // la page à l'écran (screen.width x screen.height), ou NULL
} decoded[DECODED];

// Les écrans d'après, dessinés et préparés d'avance pendant qu'on lit, chacun avec ses poussées
// (lib/display.h) : un appui n'a plus qu'à recopier. En bande : un appui en avant, un en arrière, et deux en
// avant ; en mode pages : la page d'après et celle d'avant. Et l'écran qu'on vient de quitter, pour y revenir.
// Le travail se fait quand rien n'attend, dès que l'écran est parti (l'encre bouge encore), et s'arrête dès qu'un
// geste arrive (gesture) : un appui n'attend jamais la fin d'une préparation.
#define SLOTS 5
static struct {
    uint32_t *pixels;          // screen.width x screen.height
    struct display_plan *plan; // ses poussées, depuis l'écran affiché (display_plan_ready)
    int valid;                 // dessiné et préparé
    int key;                   // la ligne de la bande en haut de l'écran (bande), ou la page (mode pages)
    int coloured;              // préparé en couleur (display_prepared_colour)
    int colour;                // le réglage pour lequel il est préparé (display_colour)
    long used;                 // quand il a servi ou été voulu la dernière fois
} slots[SLOTS];

static void forget_ahead(void) {
    for (int k = 0; k < SLOTS; k++) slots[k].valid = 0;
}

static void free_ahead(void) {
    for (int k = 0; k < SLOTS; k++) {
        free(slots[k].pixels);
        display_plan_free(slots[k].plan);
        slots[k] = (typeof(slots[k])){0};
    }
}

static void forget_slot(int k) {
    image_free(decoded[k].rgb);
    free(decoded[k].frame);
    decoded[k].rgb = NULL;
    decoded[k].frame = NULL;
    decoded[k].page = -1;
}

static void forget_decoded(void) {
    for (int k = 0; k < DECODED; k++) forget_slot(k);
    forget_ahead();
}

// ---------------------------------------------------------------------------
// Les pages à télécharger, et la progression
// ---------------------------------------------------------------------------

static int current_page(void) {
    return r.strip ? strip_image_at(r.offset) : r.page;
}

// Les séries de la liseuse n'ont rien à télécharger.
static int downloadable(void) {
    return r.src != &source_local && r.src != &source_file;
}

// 1 si ce chapitre est en entier sur la liseuse.
static int on_device(int index) {
    int percent;
    return !downloadable() || downloads_state(&r.entry->series, r.chapters->items[index].id, &percent) == DOWNLOAD_READY;
}

// 1 si ce chapitre est en train d'être pris en entier (d'après le dernier downloads_busy).
static int downloading(int index) {
    int percent, state;
    if (!downloadable() || index < 0 || index >= r.chapters->count) return 0;
    state = downloads_state(&r.entry->series, r.chapters->items[index].id, &percent);
    return state == DOWNLOAD_WAITING || state == DOWNLOAD_RUNNING;
}

// Dit au téléchargeur quoi chercher : la suite à partir d'ici, puis ce qui est avant, puis le
// début du chapitre suivant.
static void want(void) {
    int count = r.pages.count, next = r.next_index >= 0 ? r.next.count : 0;
    if (next > NEXT_PAGES) next = NEXT_PAGES;
    struct page **list = malloc((count + next + 1) * sizeof *list);
    if (!list) return;
    int n = 0, here = current_page(), ahead = downloading(r.index) ? AHEAD_KEPT : AHEAD;
    if (here >= count) here = count - 1;
    for (int i = here; i < count && i < here + ahead; i++) list[n++] = &r.pages.items[i];
    for (int i = here - 1; i >= 0 && i >= here - BEHIND; i--) list[n++] = &r.pages.items[i];
    // Le chapitre suivant, seulement quand la fin de celui-ci est en vue.
    for (int i = 0; i < next && here + ahead >= count; i++) list[n++] = &r.next.items[i];
    fetch_want(list, n);
    free(list);
}

static void save_progress(int now) {
    struct entry *e = r.entry;
    struct chapter *c = &r.chapters->items[r.index];
    snprintf(e->chapter, sizeof e->chapter, "%s", c->id);
    snprintf(e->chapter_name, sizeof e->chapter_name, "%s", c->name);
    e->page = current_page();
    e->position = 0;
    if (r.strip && e->page < strip_count() && strip_shown(e->page) > 0) {
        e->position = (int)((long)(r.offset - strip_top(e->page)) * 1000 / strip_shown(e->page));
    }
    e->last_read = (long)time(NULL);
    if (now || ++r.moves >= SAVE_EVERY) {
        library_save();
        r.moves = 0;
    }
}

static void mark_read(void) {
    struct chapter *c = &r.chapters->items[r.index];
    if (library_is_read(r.entry, c->id)) return;
    library_set_read(r.entry, c->id, 1);
    library_save();
    stats_chapter();
}

// ---------------------------------------------------------------------------
// Le zoom, autour du double toucher
// ---------------------------------------------------------------------------

// Le double toucher, sauf menu ouvert (on y touche vite deux boutons).
static void double_tap(int on) {
    if (on == r.double_tap) return;
    r.double_tap = on;
    ui_double_tap(on);
}

// Ramène la partie montrée dans la page : sur un axe, la vue (taille view) reste dans
// [from, from + size], ou centrée si la page est plus petite, et toujours dans l'écran.
static int clamp_axis(int v, int view, int from, int size, int total) {
    if (size <= view) v = from + size / 2 - view / 2;
    else if (v < from) v = from;
    else if (v > from + size - view) v = from + size - view;
    if (v < 0) v = 0;
    if (v > total - view) v = total - view;
    return v;
}

// La force du zoom : 150 pour une fois et demie (le réglage, 50 % de plus par défaut).
static int zoom_percent(void) {
    for (int z = 0; z < ZOOMS; z++) {
        if (settings.zoom == zoom_steps[z]) return 100 + settings.zoom;
    }
    return 100 + ZOOM_DEFAULT;
}

static void zoom_clamp(void) {
    int z = zoom_percent();
    r.zx = clamp_axis(r.zx, screen.width * 100 / z, r.content.x, r.content.w, screen.width);
    r.zy = clamp_axis(r.zy, screen.height * 100 / z, r.content.y, r.content.h, screen.height);
}

// Tout l'écran, déjà préparé (display_prepare) : affiché, l'encre finie. Au propre (clean :
// CLEAN) ; à l'ouverture d'un chapitre (BREAK), un flash, qui
// efface tout ; sinon avec le plan d'un écran préparé d'avance (s'il y en a un), sans attendre l'encre : l'écran d'après se
// prépare pendant ce temps.
#define CLEAN 1
#define BREAK 2
static int coloured; // la page dans screen.pixels est préparée en couleur

static const char *colour_name(void) {
    return coloured ? "couleur" : "gris";
}

static void show_screen(int clean, const struct display_plan *plan) {
    display_set_colours(coloured);
    if (clean == BREAK) display_flash();
    else if (clean) display_clean();
    else display_show_page(plan);
    if (clean == CLEAN) display_wait();
    display_set_colours(0);
}

static uint8_t *decode_page(int i, int *width, int *height);

// La place de l'écran key, prêt d'avance pour l'affichage actuel ; -1 s'il ne l'est pas.
static int find_slot(int key) {
    for (int k = 0; k < SLOTS; k++) {
        if (slots[k].valid && slots[k].key == key && slots[k].colour == display_colour())
            return k;
    }
    return -1;
}

// Si l'écran key est prêt d'avance, le recopie à l'écran (en mémoire) et rend son plan (NULL s'il n'en a pas
// de bon : pas encore fait). *reused : 1 si l'écran était prêt.
static const struct display_plan *use_ahead(int key, int *reused) {
    int k = find_slot(key);
    *reused = k >= 0;
    if (k < 0) return NULL;
    for (int y = 0; y < screen.height; y++) {
        memcpy(&screen.pixels[(size_t)y * screen.pixels_per_line], &slots[k].pixels[(size_t)y * screen.width],
               screen.width * 4);
    }
    slots[k].used = now_ms();
    coloured = slots[k].coloured;
    return display_plan_ready(slots[k].plan) ? slots[k].plan : NULL;
}

// Une place pour un écran : libre, sinon celle qui a servi le moins récemment, hors des écrans voulus (keys).
static int free_slot(const int *keys, int count) {
    int best = -1;
    for (int k = 0; k < SLOTS; k++) {
        int wanted = 0;
        for (int t = 0; t < count; t++) wanted |= slots[k].valid && slots[k].key == keys[t];
        if (wanted) continue;
        if (!slots[k].valid) return k;
        if (best < 0 || slots[k].used < slots[best].used) best = k;
    }
    return best;
}

// Après un affichage, l'écran affiché (key, déjà préparé dans screen.pixels) est gardé, pour y revenir.
static void after_show(int key) {
    if (r.zoom || r.paged || find_slot(key) >= 0) return;
    int k = free_slot(&key, 1);
    if (k < 0) return;
    if (!slots[k].pixels) slots[k].pixels = malloc((size_t)screen.width * screen.height * 4);
    if (!slots[k].pixels) return;
    for (int y = 0; y < screen.height; y++) {
        memcpy(&slots[k].pixels[(size_t)y * screen.width], &screen.pixels[(size_t)y * screen.pixels_per_line],
               screen.width * 4);
    }
    slots[k].valid = 1, slots[k].key = key, slots[k].used = now_ms();
    slots[k].colour = display_colour(), slots[k].coloured = coloured;
}
static struct ui_rect fit_rect(int width, int height);

// En Fill width horizontal : la fin (dans la bande) de la page en haut de l'écran.
static int page_end(void) {
    int i = strip_image_at(r.offset);
    return strip_top(i) + strip_shown(i);
}

// La bande à l'écran (en mémoire). En Fill width horizontal, du blanc après la fin de la page.
static void draw_strip(void) {
    strip_draw(r.offset);
    int end = page_end() - r.offset;
    if (r.paged && end < screen.height) ui_fill((struct ui_rect){0, end, screen.width, screen.height - end}, WHITE);
}

// Dessine la vue zoomée (en mémoire) : la partie (zx, zy) de l'écran non zoomé, agrandie, reprise
// des images d'origine à leur pleine taille (souvent plus grandes que l'écran), en bilinéaire.
static void draw_zoomed(void) {
    int z = zoom_percent();
    if (r.strip) {
        strip_draw_zoom(r.offset, r.zx, r.zy, z);
        if (r.paged) { // rien de la page suivante
            int end = (page_end() - r.offset - r.zy) * z / 100;
            if (end < screen.height) ui_fill((struct ui_rect){0, end, screen.width, screen.height - end}, WHITE);
        }
        return;
    }
    ui_clear();
    int width, height;
    uint8_t *rgb = decode_page(r.page, &width, &height);
    if (!rgb) return;
    struct ui_rect f = fit_rect(width, height);
    struct ui_rect out = {(f.x - r.zx) * z / 100, (f.y - r.zy) * z / 100, f.w * z / 100, f.h * z / 100};
    draw_image(out, rgb, width, height, DRAW_FIT);
}

// ---------------------------------------------------------------------------
// Vertical : la bande
// ---------------------------------------------------------------------------

static int max_offset(void) {
    int max = strip_height() - screen.height;
    return max > 0 ? max : 0;
}

// Donne à la bande les images arrivées. L'image en haut de l'écran reste en place.
static void integrate(void) {
    for (int i = 0; i < r.pages.count; i++) {
        if (strip_known(i)) continue;
        int state = fetch_state(&r.pages.items[i]);
        if (state != PAGE_READY && state != PAGE_FAILED) continue;
        int anchor = strip_image_at(r.offset);
        int within = r.offset - strip_top(anchor), before = strip_shown(anchor);
        // Un écran d'avance reste bon si l'image arrivée est plus bas que lui, et que rien au-dessus
        // n'est une hauteur supposée (la moyenne change à chaque image arrivée).
        for (int k = 0; k < SLOTS && r.strip; k++) {
            int last = slots[k].valid ? strip_image_at(slots[k].key + screen.height - 1) : -1;
            for (int j = 0; j <= last && j < r.pages.count; j++) {
                if (j == i || !strip_known(j)) slots[k].valid = 0;
            }
        }
        strip_set(i, state == PAGE_READY ? r.pages.items[i].path : NULL);
        if (anchor == i && before > 0) within = (int)((long)within * strip_shown(i) / before);
        r.offset = strip_top(anchor) + within;
    }
}

// 1 si toutes les images du chapitre sont dans la bande.
static int all_known(void) {
    for (int i = 0; i < r.pages.count; i++) {
        if (!strip_known(i)) return 0;
    }
    return 1;
}

// Attend que les images de l'écran, et extra lignes en dessous, soient là (avec « Chargement… »).
static void ensure_vertical(int extra) {
    int message = 0;
    for (;;) {
        integrate();
        // Plus bas que la fin (on recule d'un chapitre : on arrive tout en bas) : ramené au bas.
        // Une page à la fois : le bas de la dernière page (son haut si elle est plus courte que l'écran).
        if (!r.paged && r.offset > max_offset()) r.offset = max_offset();
        if (r.paged && r.offset >= strip_height()) {
            int last = strip_count() - 1;
            r.offset = strip_height() - screen.height > strip_top(last) ? strip_height() - screen.height : strip_top(last);
        }
        int first = strip_image_at(r.offset), last = strip_image_at(r.offset + screen.height + extra - 1);
        int missing = -1;
        for (int i = first; i <= last && i < r.pages.count && missing < 0; i++) {
            if (!strip_known(i)) missing = i;
        }
        if (missing < 0) break;
        if (!message) {
            ui_message(tr("Loading…"));
            message = 1;
            want();
        }
        fetch_wait(&r.pages.items[missing], 1000);
    }
    if (message) ui_message_hide();
}

static void show_vertical(int clean, long pressed_ms, const char *what) {
    ensure_vertical(0);
    long start = now_ms();
    cpu_boost(1); // le dessin et la préparation à 2 GHz, pas à la vitesse du repos
    r.content = (struct ui_rect){0, 0, screen.width, screen.height};
    if (r.paged && page_end() - r.offset < screen.height) r.content.h = page_end() - r.offset;
    int reused = 0;
    const struct display_plan *plan = r.zoom ? NULL : use_ahead(r.offset, &reused);
    if (reused) {}
    else if (r.zoom) draw_zoomed();
    else draw_strip();
    r.stale = 0;
    long drawn = now_ms();
    display_set_phase(r.zoom ? 0 : r.offset); // la trame suit la bande
    if (!reused) display_prepare(0, 0, screen.width, screen.height), coloured = display_prepared_colour();
    long prepared = now_ms();
    show_screen(clean, plan);
    cpu_boost(0);
    printf("%s, page %d, ligne %d (%s%s) : attente %ld ms, dessin %ld ms, préparation %ld ms, affichage %ld ms, "
           "depuis l'appui (à %ld) %ld ms\n", what, strip_image_at(r.offset) + 1, r.offset - strip_top(strip_image_at(r.offset)),
           colour_name(), reused ? plan ? ", d'avance, plan prêt" : ", d'avance" : "", start - pressed_ms,
           drawn - start, prepared - drawn, now_ms() - prepared, pressed_ms, now_ms() - pressed_ms);
    fflush(stdout);
    if (!r.zoom) after_show(r.offset);
    if (r.offset + screen.height >= strip_height() && all_known()) mark_read();
}

// ---------------------------------------------------------------------------
// Pages : une page par écran
// ---------------------------------------------------------------------------

// La page i décodée (gardée pour la suite), NULL si illisible.
static uint8_t *decode_page(int i, int *width, int *height) {
    for (int k = 0; k < DECODED; k++) {
        if (decoded[k].page == i && decoded[k].rgb) {
            *width = decoded[k].width, *height = decoded[k].height;
            return decoded[k].rgb;
        }
    }
    // La place libre, ou celle de la page la plus loin de celle qu'on lit.
    int slot = 0;
    for (int k = 0; k < DECODED; k++) {
        if (decoded[k].page < 0) { slot = k; break; }
        if (abs(decoded[k].page - r.page) > abs(decoded[slot].page - r.page)) slot = k;
    }
    forget_slot(slot);
    decoded[slot].rgb = image_load(r.pages.items[i].path, &decoded[slot].width, &decoded[slot].height);
    decoded[slot].page = decoded[slot].rgb ? i : -1;
    *width = decoded[slot].width, *height = decoded[slot].height;
    return decoded[slot].rgb;
}

// La place de la page i parmi les décodées, -1 si elle n'y est pas.
static int slot_of(int i) {
    for (int k = 0; k < DECODED; k++) {
        if (decoded[k].page == i && decoded[k].rgb) return k;
    }
    return -1;
}

// Compose d'avance l'écran de la page i (déjà décodée) : blanc, la page au milieu.
static void compose(int i) {
    int k = slot_of(i);
    if (k < 0 || decoded[k].frame) return;
    uint32_t *frame = malloc((size_t)screen.width * screen.height * 4);
    if (!frame) return;
    for (size_t p = 0; p < (size_t)screen.width * screen.height; p++) frame[p] = WHITE;
    draw_image_into(frame, screen.width, (struct ui_rect){0, 0, screen.width, screen.height}, decoded[k].rgb,
                    decoded[k].width, decoded[k].height, DRAW_FIT);
    decoded[k].frame = frame;
}

// Dessine la page r.page à l'écran (en mémoire) : recopiée si elle est déjà composée.
static void draw_page(const uint8_t *rgb, int width, int height) {
    int k = slot_of(r.page);
    if (k >= 0 && decoded[k].frame) {
        for (int y = 0; y < screen.height; y++) {
            memcpy(&screen.pixels[(size_t)y * screen.pixels_per_line], &decoded[k].frame[(size_t)y * screen.width],
                   screen.width * 4);
        }
        return;
    }
    ui_clear();
    if (rgb) draw_image((struct ui_rect){0, 0, screen.width, screen.height}, rgb, width, height, DRAW_FIT);
}

// La partie de l'écran couverte par une page de cette taille (DRAW_FIT, centrée).
static struct ui_rect fit_rect(int width, int height) {
    if (width <= 0 || height <= 0) return (struct ui_rect){0, 0, screen.width, screen.height};
    int w = screen.width, h = (int)((long)height * screen.width / width);
    if (h > screen.height) h = screen.height, w = (int)((long)width * screen.height / height);
    return (struct ui_rect){(screen.width - w) / 2, (screen.height - h) / 2, w, h};
}

// Il manque quelque chose : le wifi en pause revient, et on attend la connexion (15 s au plus).
static void need_wifi(void) {
    if (!wifi_paused()) return;
    wifi_pause(0);
    r.wifi_rests = 0;
    ui_message(tr("Loading…"));
    for (long end = now_ms() + 15000; wifi_offline() && now_ms() < end;) sleep_ms(200);
    ui_message_hide();
}

// Attend que la page soit téléchargée (avec « Chargement… »). 1 si elle est là.
static int wait_page(struct page *p) {
    int state = fetch_state(p);
    if (state == PAGE_READY) return 1;
    need_wifi();
    if (state == PAGE_FAILED) fetch_retry(p);
    want();
    ui_message(tr("Loading…"));
    state = fetch_wait(p, 30000);
    ui_message_hide();
    return state == PAGE_READY;
}

static void show_page(int clean, long pressed_ms) {
    struct page *p = &r.pages.items[r.page];
    int ready = wait_page(p);
    long start = now_ms();
    cpu_boost(1);
    int width = 0, height = 0;
    uint8_t *rgb = ready ? decode_page(r.page, &width, &height) : NULL;
    long decoded_ms = now_ms();
    int reused = 0;
    const struct display_plan *plan = rgb && !r.zoom ? use_ahead(r.page, &reused) : NULL;
    if (reused) {
    } else if (rgb) {
        draw_page(rgb, width, height);
    } else {
        ui_clear();
        ui_text_center((struct ui_rect){0, 0, screen.width, screen.height}, ready ? tr("Unreadable page") : tr("Page not found"),
                       UI_TEXT, 1, BLACK);
    }
    r.content = fit_rect(width, height);
    if (r.zoom && rgb) draw_zoomed();
    r.stale = 0;
    long drawn = now_ms();
    display_set_phase(0);
    if (!reused) display_prepare(0, 0, screen.width, screen.height), coloured = display_prepared_colour();
    long prepared = now_ms();
    show_screen(clean, plan);
    cpu_boost(0);
    printf("page %d/%d (%s%s) : attente %ld ms, décodage %ld ms, dessin %ld ms, préparation %ld ms, affichage %ld ms, "
           "depuis l'appui (à %ld) %ld ms\n",
           r.page + 1, r.pages.count, colour_name(), reused ? plan ? ", d'avance, plan prêt" : ", d'avance" : "",
           start - pressed_ms, decoded_ms - start, drawn - decoded_ms, prepared - drawn, now_ms() - prepared,
           pressed_ms, now_ms() - pressed_ms);
    fflush(stdout);
    if (rgb && !r.zoom) after_show(r.page);
    if (r.page == r.pages.count - 1) mark_read();
}

static void show(int clean, long pressed_ms, const char *what) {
    ui_status_bar_off(); // la page recouvre tout l'écran
    r.end = 0;
    if (r.strip) show_vertical(clean, pressed_ms, what);
    else show_page(clean, pressed_ms);
    save_progress(0);
    want();
}

// ---------------------------------------------------------------------------
// Les chapitres
// ---------------------------------------------------------------------------

// Met les pages du chapitre en place selon le sens et l'ajustement, à la page page, position en
// millièmes de la page (1000 : tout en bas).
static void layout(int page, int position) {
    forget_ahead();
    r.strip = r.vertical || r.view == VIEW_FILL_WIDTH;
    r.paged = r.strip && !r.vertical;
    if (r.strip) {
        // Fit page en vertical : les images plus étroites que l'écran gardent leur taille.
        strip_open(r.pages.count, r.vertical && r.view == VIEW_FIT_PAGE);
        r.offset = 0;
        integrate();
        r.offset = strip_top(page) + (int)((long)strip_shown(page) * position / 1000);
        if (position >= 1000) r.offset = strip_height(); // tout en bas (ramené quand tout est là)
    } else {
        strip_close();
        r.page = page;
    }
}

// Ouvre le chapitre index à la page page (-1 : la dernière, et en vertical tout en bas),
// position en millièmes de la page. 0 si ok ; sinon le chapitre d'avant reste.
static int open_chapter(int index, int page, int position) {
    struct pages pages = {0};
    if (index == r.next_index && now_ms() - r.next_time < FRESH_MS) {
        pages = r.next;
        r.next = (struct pages){0};
    } else {
        if (!on_device(index)) need_wifi();
        ui_message(tr("Loading…"));
        int result = downloads_pages(r.src, &r.entry->series, &r.chapters->items[index], &pages);
        ui_message_hide();
        if (result < 0) {
            pages_free(&pages);
            char text[300];
            snprintf(text, sizeof text, tr("Chapter unavailable: %s"), source_error);
            ui_say(text, 1800);
            return -1;
        }
    }
    pages_free(&r.next);
    r.next_index = -1;
    pages_free(&r.pages);
    forget_decoded();
    r.pages = pages;
    r.index = index;
    r.kept = r.wifi_rests = 0;
    r.end = 0;
    if (r.zoom) r.zoom = 0, r.stale = 1;
    if (page < 0 || page >= pages.count) page = page < 0 ? pages.count - 1 : 0;
    printf("chapitre %s : %d pages\n", r.chapters->items[index].name, pages.count);
    fflush(stdout);
    layout(page, position);
    want();
    save_progress(1);
    return 0;
}

// Le chapitre suivant (+1) ou précédent (-1), au début ou à la fin. 0 si ok.
static int change_chapter(int direction) {
    int index = r.index + direction;
    if (index < 0) {
        ui_say(tr("This is the first chapter"), 1800);
        return -1;
    }
    if (index >= r.chapters->count) {
        ui_say(tr("This is the last chapter"), 1800);
        return -1;
    }
    if (direction > 0) mark_read();
    return open_chapter(index, direction > 0 ? 0 : -1, direction > 0 ? 0 : 1000);
}

// La ligne où un saut (jump) depuis offset arrivera, si on la connaît déjà : les images autour toutes là
// et décodées (la coupe sera la même au moment de l'appui). -1 sinon, ou s'il ne bouge pas.
static int jump_target(int offset, int direction) {
    int h = screen.height;
    if (offset < 0 || !strip_decoded(direction > 0 ? offset : offset - h, offset + 2 * h)) return -1;
    int target = strip_block(offset, direction, BLOCK_MEDIUM);
    if (target < 0) target = 0;
    if (target > max_offset()) target = max_offset();
    return target != offset ? target : -1;
}

// Les écrans d'après, du plus utile au moins utile ; rend leur nombre. Les first premiers sont à un appui
// de l'écran affiché (ils ont un plan) ; les autres, à deux.
static int ahead_keys(int keys[3], int *first) {
    int n = 0;
    if (r.strip) {
        int next = jump_target(r.offset, 1), before = jump_target(r.offset, -1);
        if (next >= 0) keys[n++] = next;
        if (before >= 0) keys[n++] = before;
        *first = n;
        int twice = next >= 0 ? jump_target(next, 1) : -1;
        if (twice >= 0) keys[n++] = twice;
        return n;
    }
    if (r.page + 1 < r.pages.count) keys[n++] = r.page + 1;
    if (r.page > 0) keys[n++] = r.page - 1;
    *first = n;
    return n;
}

// 1 si un geste attend : le travail de fond s'arrête. Pas pour un bouton relâché, qui ne fait rien : il arrive juste
// après l'appui, au moment où l'écran d'après se prépare.
static int gesture(void) {
    if (ui_pressed() || buttons_power_held_ms()) return 1;
    display_settle(NULL); // le second passage d'une page n'attend pas la fin d'une préparation
    return 0;
}

// Dessine et prépare l'écran key dans la place k. 0 si c'est fait ; -1 s'il ne peut pas l'être maintenant
// (les images pas encore décodées), -2 si un geste attend.
static int draw_ahead(int k, int key) {
    if (r.strip ? !strip_decoded(key, key + screen.height) : slot_of(key) < 0) return -1;
    if (!slots[k].pixels) slots[k].pixels = malloc((size_t)screen.width * screen.height * 4);
    if (!slots[k].pixels) return -1;
    slots[k].valid = 0;
    // On dessine dans la place comme si c'était l'écran.
    uint32_t *pixels = screen.pixels;
    int per_line = screen.pixels_per_line;
    screen.pixels = slots[k].pixels;
    screen.pixels_per_line = screen.width;
    if (r.strip) {
        int offset = r.offset;
        r.offset = key;
        draw_strip();
        r.offset = offset;
    } else {
        compose(key);
        int d = slot_of(key);
        if (decoded[d].frame) {
            memcpy(slots[k].pixels, decoded[d].frame, (size_t)screen.width * screen.height * 4);
        } else {
            ui_clear();
            draw_image((struct ui_rect){0, 0, screen.width, screen.height}, decoded[d].rgb, decoded[d].width,
                       decoded[d].height, DRAW_FIT);
        }
    }
    display_set_phase(r.strip ? key : 0);
    int done = display_prepare_until(0, 0, screen.width, screen.height, gesture);
    screen.pixels = pixels;
    screen.pixels_per_line = per_line;
    if (done < 0) return -2;
    slots[k].valid = 1, slots[k].key = key, slots[k].used = now_ms();
    slots[k].colour = display_colour(), slots[k].coloured = display_prepared_colour();
    return 0;
}

// Le plan de la place k, depuis l'écran affiché. 0 si c'est fait (ou inutile), -2 si un geste attend.
static int plan_ahead(int k) {
    if (display_settling() || display_plan_ready(slots[k].plan)) return 0; // le second passage changera l'état des points
    if (!slots[k].plan) slots[k].plan = display_plan_new();
    uint32_t *pixels = screen.pixels;
    int per_line = screen.pixels_per_line;
    screen.pixels = slots[k].pixels;
    screen.pixels_per_line = screen.width;
    display_set_phase(r.strip ? slots[k].key : 0); // la trame de cet écran-là
    display_set_colours(slots[k].coloured);
    int done = display_plan(slots[k].plan, gesture);
    display_set_colours(0);
    screen.pixels = pixels;
    screen.pixels_per_line = per_line;
    return done < 0 && gesture() ? -2 : 0;
}

// Dessine et prépare d'avance, hors de l'écran, ce que montreront les appuis d'après (ahead_keys). Pas en
// Fill width horizontal ni zoomé (un appui y fait autre chose). S'arrête dès qu'un geste attend.
static void prepare_ahead(void) {
    if (r.zoom || r.paged) return;
    int keys[3], first, n = ahead_keys(keys, &first), made = 0;
    long start = now_ms();
    cpu_boost(1);
    for (int t = 0; t < n && !gesture(); t++) {
        int k = find_slot(keys[t]);
        if (k < 0) {
            k = free_slot(keys, n);
            int done = k < 0 ? -1 : draw_ahead(k, keys[t]);
            if (done == -2) break;
            if (done < 0) continue;
            made++;
        }
        slots[k].used = now_ms();
        if (t < first && plan_ahead(k) < 0) break;
    }
    // Les poussées partent de l'état des points après le second passage de cette page.
    while (display_settling() && !gesture()) sleep_ms(3);
    for (int t = 0; t < first && !gesture(); t++) {
        int k = find_slot(keys[t]);
        if (k >= 0 && plan_ahead(k) < 0) break;
    }
    cpu_boost(0);
    if (made) {
        printf("écrans d'après : %d prêts sur %d (%s), %ld ms\n", made, n, colour_name(), now_ms() - start);
        fflush(stdout);
    }
}

// Le décodage s'arrête un moment une fois là les images des écrans d'après (prepare_ahead), ou dès qu'un
// geste attend.
static int around_decoded(void) {
    return gesture() || strip_decoded(r.offset - 2 * screen.height, r.offset + 3 * screen.height);
}

// Ce chapitre et le suivant, gardés en entier sur la liseuse (downloads.h) : la lecture n'attend plus Internet.
static void keep_chapters(void) {
    int count = r.index + 1 < r.chapters->count ? 2 : 1, missing = 0;
    for (int k = 0; k < count; k++) missing += !on_device(r.index + k);
    r.kept = 1;
    if (!missing) return;
    wifi_pause(0);
    downloads_save_list(&r.entry->series, r.chapters);
    downloads_add(&r.entry->series, &r.chapters->items[r.index], count);
    want();
}

// Tout est là : le wifi se coupe jusqu'au chapitre d'après (mesuré : 229 mA allumé, 128 coupé). Pas branchée, ni avec une
// session ssh, ni avec le Bluetooth (la même puce).
static void rest_wifi(void) {
    for (int i = 0; i < r.pages.count; i++) {
        if (fetch_state(&r.pages.items[i]) != PAGE_READY) return;
    }
    r.wifi_rests = 1;
    if (!status_charging() && !bt_enabled() && !power_ssh_active()) wifi_pause(1);
}

// Où en sont les deux chapitres, une fois par seconde jusqu'à ce qu'ils soient là. 1 s'il faut y revenir.
static int follow_kept(void) {
    if (!downloadable() || r.wifi_rests) return 0;
    if (!r.kept) keep_chapters();
    if (now_ms() - r.kept_check < 1000) return 1;
    r.kept_check = now_ms();
    int busy = downloads_busy();
    downloads_adopt(&r.entry->series, &r.chapters->items[r.index], &r.pages);
    if (!busy) rest_wifi();
    return !r.wifi_rests;
}

// Pendant qu'on ne touche à rien : les images arrivées, le décodage de la suite, les pages du
// chapitre suivant. S'arrête dès qu'un geste attend.
static void idle(void) {
    // L'écran de fin est presque tout blanc : la charge des points s'y rend sans se voir, le chapitre suivant n'attend pas.
    if (r.end && !r.repaid) r.repaid = display_repay(gesture);
    if (gesture()) return;
    if (r.strip) {
        integrate();
        strip_prefetch(r.offset, around_decoded);
        prepare_ahead();
        strip_prefetch(r.offset, gesture);
    } else {
        const int around[] = {1, -1, 2};
        for (int k = 0; k < 3 && !gesture(); k++) {
            if (k == 2) prepare_ahead(); // la suivante et celle d'avant, décodées : leurs écrans
            int i = r.page + around[k], width, height;
            if (i < 0 || i >= r.pages.count || fetch_state(&r.pages.items[i]) != PAGE_READY) continue;
            decode_page(i, &width, &height);
            if (k < 2 && !gesture()) compose(i);
        }
    }
    // Le chapitre suivant : ses pages, une fois celles du chapitre en cours toutes là.
    if (r.next_index < 0 && r.index + 1 < r.chapters->count && !fetch_busy() && !downloading(r.index + 1) &&
        !gesture()) {
        if (downloads_pages(r.src, &r.entry->series, &r.chapters->items[r.index + 1], &r.next) == 0) {
            r.next_index = r.index + 1;
            r.next_time = now_ms();
            want();
        } else {
            pages_free(&r.next);
            r.next_index = -2; // raté : on réessaiera en changeant de chapitre
        }
    }
}

// ---------------------------------------------------------------------------
// La fin du chapitre : un écran avant de passer au suivant
// ---------------------------------------------------------------------------

// Une ligne centrée, coupée avec « … » si elle est trop large.
static void text_centered(int y, const char *text, int size, int bold) {
    int max = screen.width - 2 * UI_MARGIN, width = ui_text_width(text, size, bold);
    if (width > max) width = max;
    ui_text_fit((screen.width - width) / 2, y, max, text, size, bold, BLACK);
}

// Le bouton de page, en petit : un carré arrondi avec une flèche (1 : avancer, -1 : reculer).
static void button_icon(int x, int y, int direction) {
    const int size = 64, middle = y + size / 2, tip = x + size / 2 + direction * 12;
    ui_frame_round((struct ui_rect){x, y, size, size}, 14, 4, BLACK);
    ui_line(tip - direction * 18, middle - 16, tip, middle, 5, BLACK);
    ui_line(tip, middle, tip - direction * 18, middle + 16, 5, BLACK);
}

// « Read again », sous les indications.
static struct ui_rect again_rect(void) {
    return (struct ui_rect){(screen.width - 480) / 2, 1180, 480, UI_BUTTON_HEIGHT};
}

// Dessine l'écran de fin (en mémoire) : le chapitre fini, le suivant, et ce que font les boutons.
static void draw_end(void) {
    const int big = 80, hint_gap = 110;
    int has_next = r.index + 1 < r.chapters->count;
    char text[300];
    ui_fill((struct ui_rect){0, 0, screen.width, screen.height}, WHITE);
    snprintf(text, sizeof text, tr("End of %s"), r.chapters->items[r.index].name);
    text_centered(560, text, big, 1);
    if (has_next) snprintf(text, sizeof text, tr("Next: %s"), r.chapters->items[r.index + 1].name);
    else snprintf(text, sizeof text, tr("No next chapter yet"));
    text_centered(560 + big + 48, text, UI_TEXT, 0);
    // Les indications, en colonne centrée : l'icône du bouton, puis ce qu'il fait.
    const char *hints[2] = {tr("Forward: next chapter"), tr("Back: return to the chapter")};
    int first = has_next ? 0 : 1, width = 0;
    for (int k = first; k < 2; k++) {
        int w = ui_text_width(hints[k], UI_TEXT, 0);
        if (w > width) width = w;
    }
    int x = (screen.width - 64 - 32 - width) / 2, y = 900;
    for (int k = first; k < 2; k++, y += hint_gap) {
        button_icon(x, y, k == 0 ? 1 : -1);
        ui_text(x + 64 + 32, y + (64 - UI_TEXT) / 2, hints[k], UI_TEXT, 0, BLACK);
    }
    ui_button(again_rect(), tr("Read again"), UI_PLAIN);
}

// Montre l'écran de fin, comme une page qui tourne (du noir et blanc : rien à préparer). Le chapitre est lu.
static void show_end(long pressed_ms) {
    long start = now_ms();
    ui_status_bar_off();
    r.end = 1;
    r.repaid = 0;
    if (r.zoom) r.zoom = 0;
    r.stale = 0;
    draw_end();
    coloured = 0;
    show_screen(0, NULL);
    mark_read();
    save_progress(1);
    printf("fin du chapitre : %ld ms, depuis l'appui %ld ms\n", now_ms() - start, now_ms() - pressed_ms);
    fflush(stdout);
}

// « Read again » : le même chapitre depuis le début, de nouveau pas lu (« Continue » y revient).
static void read_again(long pressed_ms) {
    library_set_read(r.entry, r.chapters->items[r.index].id, 0);
    layout(0, 0);
    want();
    show(BREAK, pressed_ms, "relire");
    save_progress(1);
}

// ---------------------------------------------------------------------------
// Les mouvements
// ---------------------------------------------------------------------------

static void jump(int direction, long pressed_ms) {
    ensure_vertical(screen.height); // la coupe se cherche jusqu'à un écran plus bas
    int target = strip_block(r.offset, direction, BLOCK_MEDIUM);
    if (target < 0) target = 0;
    if (target > max_offset()) target = max_offset();
    if (target == r.offset) {
        if (direction > 0 && !all_known()) return; // la fin n'est pas encore là
        if (direction > 0) show_end(pressed_ms);
        else if (change_chapter(direction) == 0) show(BREAK, pressed_ms, "chapitre");
        return;
    }
    r.offset = target;
    show(0, pressed_ms, "saut d'un bloc");
}

static void turn(int direction, long pressed_ms) {
    int page = r.page + direction;
    if (page < 0 || page >= r.pages.count) {
        if (direction > 0) show_end(pressed_ms);
        else if (change_chapter(direction) == 0) show(BREAK, pressed_ms, "chapitre");
        return;
    }
    r.page = page;
    show(0, pressed_ms, "page");
}

// Attend que l'image i de la bande soit là (sa hauteur connue).
static void ensure_known(int i) {
    if (i < 0 || i >= r.pages.count || strip_known(i)) return;
    ui_message(tr("Loading…"));
    want();
    while (!strip_known(i)) {
        fetch_wait(&r.pages.items[i], 1000);
        integrate();
    }
    ui_message_hide();
}

// Fill width horizontal : un écran plus bas dans la page (coupé là où c'est calme, comme en
// vertical), ou la page d'à côté une fois au bout. En reculant : le bas de la page d'avant.
static void step(int direction, long pressed_ms) {
    ensure_vertical(0);
    int i = strip_image_at(r.offset), top = strip_top(i), end = page_end(), h = screen.height;
    int target;
    if (direction > 0 && r.offset + h < end) {
        ensure_vertical(h);
        target = strip_block(r.offset, 1, BLOCK_BIG);
        if (target > end - h) target = end - h;
        if (target <= r.offset) target = r.offset + h < end - h ? r.offset + h : end - h;
    } else if (direction < 0 && r.offset > top) {
        target = strip_block(r.offset, -1, BLOCK_BIG);
        if (target < top) target = top;
        if (target >= r.offset) target = r.offset - h > top ? r.offset - h : top;
    } else if (direction > 0 && i + 1 < r.pages.count) {
        target = end; // le haut de la page suivante
    } else if (direction < 0 && i > 0) {
        ensure_known(i - 1);
        top = strip_top(i); // la page d'avant connue, celle-ci a pu bouger
        target = top - h > strip_top(i - 1) ? top - h : strip_top(i - 1);
    } else {
        if (direction > 0) show_end(pressed_ms);
        else if (change_chapter(direction) == 0) show(BREAK, pressed_ms, "chapitre");
        return;
    }
    r.offset = target;
    show(0, pressed_ms, "page");
}

static void move(int direction, long pressed_ms) {
    stats_active();
    if (r.end) { // l'écran de fin : vers le chapitre suivant (s'il y en a un), ou retour à la page
        if (direction < 0) show(0, pressed_ms, "retour au chapitre");
        else if (r.index + 1 < r.chapters->count && change_chapter(1) == 0) show(BREAK, pressed_ms, "chapitre");
        return;
    }
    if (r.zoom) r.zoom = 0, r.stale = 1; // un bouton dézoome, puis tourne comme d'habitude
    if (r.vertical) jump(direction, pressed_ms);
    else if (r.paged) step(direction, pressed_ms);
    else turn(direction, pressed_ms);
    if (r.stale) show(0, pressed_ms, "dézoom"); // rien n'a bougé (la fin pas encore là) : l'écran dézoomé
}

const char *reader_back_label;

static void open_menu(void) {
    char info[160];
    int page = current_page() + 1;
    if (page > r.pages.count) page = r.pages.count;
    snprintf(info, sizeof info, tr("%.60s · page %d of %d"), r.entry->series.title, page, r.pages.count);
    struct reader_menu *m = &r.menu;
    *m = (struct reader_menu){.title = r.chapters->items[r.index].name, .info = info, .zoom = zoom_percent() - 100,
                              .view = r.view, .previous = r.index > 0, .next = r.index + 1 < r.chapters->count};
    if (reader_back_label) { // les boutons des mangas, avec un autre retour
        m->items[0] = (struct reader_menu_item){tr("Previous chapter"), READER_MENU_PREVIOUS};
        m->items[1] = (struct reader_menu_item){tr("Next chapter"), READER_MENU_NEXT};
        m->items[2] = (struct reader_menu_item){reader_back_label, READER_MENU_BACK};
    }
    struct ui_rect area = reader_menu_draw(m);
    ui_status_bar(1); // en haut, le temps du menu : la lumière, le wifi… sans quitter le chapitre
    ui_show(ui_status_rect());
    ui_show(area);
    ui_show_wait();
}

// Redessine l'écran sous le menu (sans l'afficher) : le menu et la barre d'état se ferment.
static void redraw(void) {
    ui_status_bar_off();
    if (r.end) {
        draw_end();
        return;
    }
    if (r.zoom) {
        draw_zoomed();
    } else if (r.strip) {
        draw_strip();
    } else {
        int width, height;
        uint8_t *rgb = decode_page(r.page, &width, &height);
        draw_page(rgb, width, height);
    }
    r.stale = 0;
    display_set_phase(r.strip && !r.zoom ? r.offset : 0);
    display_prepare(0, 0, screen.width, screen.height);
    coloured = display_prepared_colour();
}

// Le zoom a changé (entrer, sortir, se déplacer) : tout l'écran, comme une page.
static void show_zoom(long pressed_ms, const char *what) {
    long start = now_ms();
    cpu_boost(1);
    redraw();
    long prepared = now_ms();
    cpu_boost(0);
    show_screen(0, NULL);
    printf("%s (%s) : dessin et préparation %ld ms, affichage %ld ms, depuis le geste %ld ms\n", what,
           colour_name(), prepared - start, now_ms() - prepared, now_ms() - pressed_ms);
    fflush(stdout);
}

// Le menu se ferme : la page revient, préparée pour l'affichage choisi (il a pu changer, dans le centre de
// contrôle) ; tout l'écran, mais seuls les points qui changent bougent.
static void close_menu(void) {
    redraw();
    show_screen(0, NULL);
}

void reader_run(const struct source *src, struct entry *e, struct chapters *chapters, int index, int page,
                int position) {
    memset(&r, 0, sizeof r);
    ui_status_bar_off(); // la page prend tout l'écran ; la barre d'état revient avec le menu
    r.src = src;
    r.entry = e;
    r.chapters = chapters;
    r.next_index = -1;
    r.vertical = e->series.direction == DIRECTION_VERTICAL;
    // L'ajustement de la série, sinon : Fill width en vertical, Fit page en horizontal.
    r.view = e->view > 0 && e->view <= VIEWS ? e->view - 1 : r.vertical ? VIEW_FILL_WIDTH : VIEW_FIT_PAGE;
    for (int k = 0; k < DECODED; k++) decoded[k].page = -1;
    if (open_chapter(index, page, position) < 0) return;
    double_tap(1);
    show(BREAK, now_ms(), "ouverture");
    stats_start(STATS_MANGA);

    int menu = 0;
    int finger = 0; // un doigt posé : pas de travail de fond, l'appui long doit arriver à l'heure
    for (;;) {
        // 1. Préparer la suite tant que rien ne bouge, et revenir voir les téléchargements de temps en temps.
        double_tap(!menu);
        int timeout = -1;
        if (!finger) {
            idle();
            if (follow_kept()) timeout = 1000;
            if (fetch_busy() || (r.strip && !all_known())) timeout = 300;
        }
        struct ui_event ev;
        int type = ui_wait(&ev, timeout);
        if (type == UI_TIMEOUT) continue;
        if (type == UI_DOWN) finger = 1;
        else if (type != UI_MOVE) finger = 0;

        // 2. Les boutons : la page tourne dès l'appui (au relâché, on attendait le doigt : 0,2 s de plus, et on
        //    appuyait deux fois). Le menu ouvert : il se ferme.
        if (type == UI_BUTTON) {
            if (!ev.down) continue;
            if (menu) {
                menu = 0;
                close_menu();
            } else {
                move(ev.button == BUTTON_FORWARD ? 1 : -1, ev.time_ms);
            }
            continue;
        }

        // 3. Le menu ouvert : un toucher dedans choisit, dehors le ferme.
        if (menu) {
            if (type != UI_TAP && type != UI_SWIPE) continue;
            int action = type == UI_TAP ? reader_menu_tap(&r.menu, ev.x, ev.y) : READER_MENU_CLOSE;
            int zoom = r.menu.zoom;
            if (action == READER_MENU_NOTHING) continue;
            if (action == READER_MENU_BACK) break; // « Series » : la page de la série
            menu = 0;
            if (action == READER_MENU_CLOSE) close_menu();
            if (action == READER_MENU_VIEW && r.menu.view != r.view) {
                // Le même endroit, autrement ajusté ; gardé pour la série.
                save_progress(1);
                r.view = r.menu.view;
                r.entry->view = r.view + 1;
                library_save();
                r.zoom = 0;
                layout(r.entry->page, r.entry->position);
                show(CLEAN, ev.time_ms, view_names[r.view]);
            } else if (action == READER_MENU_VIEW) {
                close_menu();
            }
            if (action == READER_MENU_ZOOM) {
                // Zoomé : la vue garde son centre, à la nouvelle force.
                int before = zoom_percent();
                int cx = r.zx + screen.width * 50 / before, cy = r.zy + screen.height * 50 / before;
                settings.zoom = zoom;
                library_save();
                if (r.zoom) {
                    r.zx = cx - screen.width * 50 / zoom_percent(), r.zy = cy - screen.height * 50 / zoom_percent();
                    zoom_clamp();
                    show_zoom(ev.time_ms, "zoom");
                } else {
                    close_menu();
                }
            }
            if (action == READER_MENU_PREVIOUS || action == READER_MENU_NEXT) {
                if (change_chapter(action == READER_MENU_NEXT ? 1 : -1) == 0) show(BREAK, ev.time_ms, "chapitre");
                else close_menu();
            }
            continue;
        }

        // 4. Le doigt : jamais tourner la page (seuls les boutons le font). Un appui long : le
        //    menu (il finit par UI_UP, pas UI_TAP). Un double toucher : zoomer deux fois autour du
        //    doigt, ou revenir. Zoomé, un glissé déplace la vue (la page suit le doigt).
        if (type == UI_LONG_PRESS) {
            open_menu();
            menu = 1;
        } else if (r.end && type == UI_TAP && ui_inside(again_rect(), ev.x, ev.y)) {
            read_again(ev.time_ms);
        } else if (type == UI_DOUBLE_TAP && !r.end) { // rien à zoomer sur l'écran de fin
            r.zoom = !r.zoom;
            r.zx = ev.x - screen.width * 50 / zoom_percent(), r.zy = ev.y - screen.height * 50 / zoom_percent();
            zoom_clamp();
            show_zoom(ev.time_ms, r.zoom ? "zoom" : "dézoom");
        } else if (r.zoom && (type == UI_SWIPE || type == UI_UP)) {
            int dx = ev.x - ev.start_x, dy = ev.y - ev.start_y;
            if (abs(dx) + abs(dy) < UI_TAP_SLOP) continue;
            int zx = r.zx, zy = r.zy;
            r.zx -= dx * 100 / zoom_percent(), r.zy -= dy * 100 / zoom_percent();
            zoom_clamp();
            if (r.zx != zx || r.zy != zy) show_zoom(ev.time_ms, "déplacement");
        }
    }

    double_tap(0);
    wifi_pause(0);
    stats_active();
    stats_save();
    save_progress(1);
    display_save();
    fetch_want(NULL, 0);
    pages_free(&r.next);
    pages_free(&r.pages);
    forget_decoded();
    free_ahead();
    strip_close();
}
