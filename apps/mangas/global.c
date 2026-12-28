// La recherche partout : un titre cherché dans toutes les sources du serveur Suwayomi, comme
// /sources/all/search de son site. Un groupe par source (son nom, puis ses premières séries en
// une rangée de couvertures), 3 groupes par page ; les boutons de page font défiler, un toucher
// ouvre la série.
//
// Les sources répondent une par une, dans un fil à part : chaque groupe s'affiche dès que sa
// réponse arrive (les requêtes passent de toute façon une à une : fetch.c). Une source qui
// échoue montre « Failed » et n'arrête pas les autres.

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "grid.h"
#include "lang.h"
#include "screens.h"
#include "timing.h"
#include "ui.h"

#define GROUP_MAX GRID_COLUMNS // les séries montrées par source : une rangée
#define GROUPS 3               // les groupes par page
#define TOP (UI_BAR_HEIGHT + UI_GAP)
#define HEADER (UI_TEXT + 16)  // le nom de la source, au-dessus de ses couvertures

enum { WAITING, DONE, FAILED };

struct group {
    char id[32], name[128];
    struct series results[GROUP_MAX];
    int count;
    int state;  // WAITING, DONE ou FAILED : écrit par le fil, lu avec __atomic_load_n
    int drawn;  // l'état déjà dessiné (+1), 0 : rien
    struct grid grid;
};

// La recherche en cours. Le fil peut finir sa dernière requête après la sortie de l'écran :
// la recherche suivante l'attend avant de tout libérer.
static struct {
    pthread_t thread;
    int running, cancel;
    char query[200];
    struct group *groups; // malloc
    int count;
} job;

static void *work(void *arg) {
    (void)arg;
    for (int i = 0; i < job.count && !__atomic_load_n(&job.cancel, __ATOMIC_ACQUIRE); i++) {
        struct group *g = &job.groups[i];
        int n = suwayomi_search_source(g->id, job.query, g->results, GROUP_MAX);
        g->count = n < 0 ? 0 : n;
        __atomic_store_n(&g->state, n < 0 ? FAILED : DONE, __ATOMIC_RELEASE);
    }
    return NULL;
}

static void stop(void) {
    if (!job.running) return;
    __atomic_store_n(&job.cancel, 1, __ATOMIC_RELEASE);
    pthread_join(job.thread, NULL);
    job.running = 0;
}

// Lance la recherche dans les sources données (celles que suwayomi_searchable permet). 0 si ok.
static int start(const struct remote_source *sources, int count, const char *query) {
    stop();
    free(job.groups);
    job.groups = calloc(count ? count : 1, sizeof *job.groups);
    job.count = 0;
    if (!job.groups) return -1;
    for (int i = 0; i < count; i++) {
        if (!suwayomi_searchable(sources[i].id)) continue;
        struct group *g = &job.groups[job.count++];
        snprintf(g->id, sizeof g->id, "%s", sources[i].id);
        snprintf(g->name, sizeof g->name, "%s", sources[i].name);
    }
    snprintf(job.query, sizeof job.query, "%s", query);
    job.cancel = 0;
    job.running = pthread_create(&job.thread, NULL, work, NULL) == 0;
    return job.running ? 0 : -1;
}

// ---------------------------------------------------------------------------
// L'écran
// ---------------------------------------------------------------------------

static int page;

static int pages(void) {
    return (job.count + GROUPS - 1) / GROUPS;
}

static struct ui_rect group_rect(int slot) {
    int height = (screen.height - UI_PAGER_HEIGHT - TOP) / GROUPS;
    return (struct ui_rect){0, TOP + slot * height, screen.width, height};
}

// Le groupe à la place slot de la page, NULL s'il n'y en a pas.
static struct group *at(int slot) {
    int i = page * GROUPS + slot;
    return slot < GROUPS && i < job.count ? &job.groups[i] : NULL;
}

static void draw_group(int slot) {
    struct group *g = at(slot);
    struct ui_rect r = group_rect(slot);
    ui_fill(r, WHITE);
    if (!g) return;
    int state = __atomic_load_n(&g->state, __ATOMIC_ACQUIRE);
    g->drawn = state + 1;
    ui_text_fit(UI_MARGIN, r.y, screen.width - 2 * UI_MARGIN, g->name, UI_TEXT, 1, BLACK);
    memset(&g->grid, 0, sizeof g->grid);
    const char *line = state == WAITING ? tr("Searching…") : state == FAILED ? tr("Failed") : g->count == 0 ? tr("No results") : NULL;
    if (line) {
        ui_text(UI_MARGIN, r.y + HEADER, line, UI_TEXT_SMALL, 0, BLACK);
        return;
    }
    g->grid.top = r.y + HEADER;
    g->grid.bottom = r.y + r.h;
    g->grid.rows = 1;
    for (int i = 0; i < g->count; i++) {
        g->grid.series[i] = &g->results[i];
        g->grid.sources[i] = &source_suwayomi;
    }
    g->grid.count = g->count;
    grid_draw(&g->grid, 300);
}

static void draw(void) {
    ui_clear();
    char title[260];
    snprintf(title, sizeof title, "« %s »", job.query);
    ui_title_bar(title, NULL);
    if (job.count == 0) {
        ui_text_wrap((struct ui_rect){UI_MARGIN, TOP + 120, screen.width - 2 * UI_MARGIN, 200}, tr("No source to search"),
                     UI_TEXT, 0, 0, BLACK);
        return;
    }
    for (int slot = 0; slot < GROUPS; slot++) draw_group(slot);
    ui_pager(page, pages(), 0);
}

// Les groupes de la page dont la réponse vient d'arriver : redessinés et affichés.
// Rend 1 s'il en reste à attendre sur cette page ou plus loin.
static int refresh(void) {
    int waiting = 0;
    for (int slot = 0; slot < GROUPS; slot++) {
        struct group *g = at(slot);
        if (!g) break;
        int state = __atomic_load_n(&g->state, __ATOMIC_ACQUIRE);
        if (g->drawn != state + 1) {
            draw_group(slot);
            ui_show(group_rect(slot));
        }
    }
    for (int i = 0; i < job.count; i++) waiting |= __atomic_load_n(&job.groups[i].state, __ATOMIC_ACQUIRE) == WAITING;
    return waiting;
}

// Les couvertures qui manquent sur la page. 1 s'il en reste (un geste attend).
static int load_covers(void) {
    for (int slot = 0; slot < GROUPS; slot++) {
        struct group *g = at(slot);
        if (g && g->grid.count && grid_load_covers(&g->grid)) return 1;
    }
    return 0;
}

// La tuile sous le doigt : son groupe dans *slot, -1 si aucune.
static int hit(int x, int y, int *slot) {
    for (*slot = 0; *slot < GROUPS; (*slot)++) {
        struct group *g = at(*slot);
        int tile = g && g->grid.count ? grid_hit(&g->grid, x, y) : -1;
        if (tile >= 0) return tile;
    }
    return -1;
}

void global_search_screen(const struct remote_source *sources, int count, const char *query) {
    page = 0;
    if (start(sources, count, query) < 0) {
        ui_message(tr("Out of memory"));
        sleep_ms(1500);
        ui_message_hide();
        return;
    }
    draw();
    ui_show((struct ui_rect){0, 0, screen.width, screen.height});
    for (;;) {
        int waiting = refresh(), covers = load_covers();
        struct ui_event e;
        int type = ui_wait(&e, covers ? 0 : waiting ? 200 : -1);
        if (type == UI_TIMEOUT) continue;
        int redraw = 0, turn = ui_pager_turn(&e);
        if (turn && page + turn >= 0 && page + turn < pages()) {
            page += turn;
            redraw = 1;
        } else if (type == UI_TAP) {
            if (ui_title_bar_hit(e.x, e.y) == UI_BACK) {
                __atomic_store_n(&job.cancel, 1, __ATOMIC_RELEASE); // le fil s'arrête après sa requête
                return;
            }
            int slot, tile = hit(e.x, e.y, &slot);
            if (tile >= 0) {
                series_screen(&source_suwayomi, &at(slot)->results[tile], 0);
                redraw = 1;
            }
        }
        if (redraw) {
            draw();
            ui_show((struct ui_rect){0, 0, screen.width, screen.height});
        }
    }
}
