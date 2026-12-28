// Drawing (le programme et ses données gardent le nom notes) : des carnets dessinés au doigt ou au stylet.
//   La liste : les carnets en grille (la vignette de la première page, le nom, la date),
//   « New » en crée un (le nom au clavier), un appui long : renommer ou supprimer.
//   Un carnet : la page sous une barre d'outils (canvas.c).
//
// Les données : data/notes/<carnet>/ (notebook.h). L'export PNG : /mnt/onboard/Notes/.
//
// Usage : ./run.sh apps/notes (l'émulateur), ou la tuile « Drawing » de l'accueil.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "canvas.h"
#include "lang.h"
#include "notebook.h"
#include "ui.h"

#define COLUMNS 4
#define ROWS 3
#define PER_PAGE (COLUMNS * ROWS)
#define GRID_TOP (UI_BAR_HEIGHT + UI_GAP)

static struct notebook *books;
static int book_count, grid_page;

static struct ui_rect full(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

static int grid_pages(void) {
    return book_count > 0 ? (book_count + PER_PAGE - 1) / PER_PAGE : 1;
}

// La vignette du carnet i de la page (de 0 à PER_PAGE - 1), et la tuile entière (avec le nom et la date).
static struct ui_rect thumb_rect(int i) {
    // Les colonnes réparties sur la largeur : la première sur la marge gauche, la dernière sur la droite.
    int row_height = (screen.height - UI_PAGER_HEIGHT - GRID_TOP) / ROWS;
    int x = UI_MARGIN + (i % COLUMNS) * (screen.width - 2 * UI_MARGIN - THUMB_WIDTH) / (COLUMNS - 1);
    return (struct ui_rect){x, GRID_TOP + (i / COLUMNS) * row_height, THUMB_WIDTH, THUMB_HEIGHT};
}

static struct ui_rect tile_rect(int i) {
    struct ui_rect t = thumb_rect(i);
    return (struct ui_rect){t.x - 12, t.y - 12, t.w + 24, t.h + 12 + 16 + UI_TEXT_SMALL + 8 + UI_TEXT_SMALL};
}

// « Dec 19 » (ou « Dec 19, 2025 » une autre année).
static void format_date(time_t when, char *out, size_t size) {
    time_t now = time(NULL);
    struct tm then = *localtime(&when), today = *localtime(&now);
    char month[8];
    strftime(month, sizeof month, "%b", &then);
    if (then.tm_year == today.tm_year) snprintf(out, size, tr("%s %d"), tr(month), then.tm_mday);
    else snprintf(out, size, tr("%s %d, %d"), tr(month), then.tm_mday, 1900 + then.tm_year);
    // %e met un espace devant les jours à un chiffre : « Dec  9 » → « Dec 9 ».
    char *double_space = strstr(out, "  ");
    if (double_space) memmove(double_space, double_space + 1, strlen(double_space));
}

static void draw_thumb(struct ui_rect r, const struct notebook *n) {
    ui_fill(r, WHITE);
    uint8_t *gray = notebook_load_thumb(n);
    for (int y = 0; gray && y < r.h; y++) {
        for (int x = 0; x < r.w; x++) {
            if (gray[y * THUMB_WIDTH + x] < 128) screen_set(r.x + x, r.y + y, BLACK);
        }
    }
    free(gray);
    ui_frame(ui_inset(r, -2), 2, BLACK); // le bord de la page
}

static void draw_tile(int i) {
    const struct notebook *n = &books[grid_page * PER_PAGE + i];
    struct ui_rect t = thumb_rect(i);
    ui_fill(tile_rect(i), WHITE);
    draw_thumb(t, n);
    char date[32];
    format_date(n->modified, date, sizeof date);
    int y = t.y + t.h + 16;
    ui_text_fit(t.x, y, t.w, n->name, UI_TEXT_SMALL, 1, BLACK);
    ui_text_fit(t.x, y + UI_TEXT_SMALL + 8, t.w, date, UI_TEXT_SMALL, 0, BLACK);
    ui_pressable_cover(tile_rect(i), t);
}

static int tiles_on_page(void) {
    int left = book_count - grid_page * PER_PAGE;
    return left < PER_PAGE ? left : PER_PAGE;
}

static int tile_at(int x, int y) {
    for (int i = 0; i < tiles_on_page(); i++) {
        if (ui_inside(tile_rect(i), x, y)) return i;
    }
    return -1;
}

static void draw_list(void) {
    ui_clear();
    ui_title_bar(tr("Drawing"), tr("New"));
    if (book_count == 0) {
        ui_text_center((struct ui_rect){0, GRID_TOP, screen.width, 300}, tr("No drawings yet. Tap New."), UI_TEXT, 0, BLACK);
    }
    for (int i = 0; i < tiles_on_page(); i++) draw_tile(i);
    ui_pager(grid_page, grid_pages(), 0);
}

static void reload(void) {
    free(books);
    book_count = notebook_list(&books);
    if (grid_page >= grid_pages()) grid_page = grid_pages() - 1;
}

// « Drawing Dec 19 »
static void default_name(char *out, size_t size) {
    char date[32];
    format_date(time(NULL), date, sizeof date);
    snprintf(out, size, tr("Drawing %s"), date);
}

static void open_book(struct notebook *n) {
    struct notebook book = *n; // la liste est relue au retour
    canvas_open(&book);
    reload();
    draw_list();
    ui_show(full());
}

static void create_book(void) {
    char name[128];
    default_name(name, sizeof name);
    if (!ui_keyboard(tr("Name"), name, sizeof name)) return;
    if (!name[0]) default_name(name, sizeof name);
    struct notebook n;
    if (notebook_create(&n, name) < 0) {
        ui_message(tr("Could not create the notebook"));
        return;
    }
    grid_page = 0; // le nouveau carnet est le premier
    open_book(&n);
}

// L'appui long : renommer ou supprimer.
static void book_menu(int i) {
    struct notebook *n = &books[grid_page * PER_PAGE + i];
    struct ui_filter group = {n->name, {tr("Rename"), tr("Delete")}, -1};
    if (!ui_filter_menu(&group, 1)) return;
    if (group.current == 0) {
        char name[128];
        snprintf(name, sizeof name, "%s", n->name);
        if (!ui_keyboard(tr("Name"), name, sizeof name) || !name[0]) return;
        snprintf(n->name, sizeof n->name, "%s", name);
        notebook_touch(n);
    } else {
        char question[200];
        snprintf(question, sizeof question, tr("Delete %s?"), n->name);
        if (!ui_confirm(question, tr("Delete"), tr("Cancel"))) return;
        notebook_delete(n);
    }
    reload();
    draw_list();
    ui_show(full());
}

int main(void) {
    if (ui_open() < 0) return 1;
    reload();
    draw_list();
    ui_show_open();

    for (;;) {
        struct ui_event e;
        ui_wait(&e, -1);
        int turn = ui_pager_turn(&e);
        if (turn) {
            int next = grid_page + turn;
            if (next >= 0 && next < grid_pages()) {
                grid_page = next;
                draw_list();
                ui_show(full());
            }
            continue;
        }
        int i = tile_at(e.x, e.y);
        if (e.type == UI_LONG_PRESS && i >= 0) book_menu(i);
        if (e.type != UI_TAP) continue;
        if (i >= 0) {
            open_book(&books[grid_page * PER_PAGE + i]);
            continue;
        }
        int hit = ui_title_bar_hit(e.x, e.y);
        if (hit == UI_BACK) return 0;
        if (hit == UI_ACTION) create_book();
    }
}
