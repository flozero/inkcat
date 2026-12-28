// L'écran d'un dossier, sur la liseuse ou sur un drive : les dossiers d'abord, puis les fichiers,
// le nom et dessous le genre et la taille, en pages. L'ordre (Name, Date, Size) dans les filtres,
// gardé dans data/files/settings.json. Toucher : ouvrir ; appui long : les actions.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "files.h"
#include "lang.h"
#include "paths.h"
#include "ui.h"
#include "json_file.h"

#define LIST_TOP (UI_BAR_HEIGHT + UI_GAP)
#define ROWS ((1680 - UI_PAGER_HEIGHT - LIST_TOP) / UI_ROW_HEIGHT)

static int sort = -1; // SORT_..., lu une fois

static char *settings_file(char *out, size_t size) {
    char dir[400];
    snprintf(out, size, "%s/settings.json", path_data(dir, sizeof dir, "files"));
    return out;
}

static void sort_load(void) {
    sort = SORT_NAME;
    char path[500];
    cJSON *root = json_read(settings_file(path, sizeof path));
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(root, "sort");
    if (cJSON_IsNumber(value) && value->valueint >= SORT_NAME && value->valueint <= SORT_SIZE) sort = value->valueint;
    cJSON_Delete(root);
}

static void sort_save(void) {
    char path[500];
    FILE *f = fopen(settings_file(path, sizeof path), "wb");
    if (!f) return;
    fprintf(f, "{ \"sort\": %d }\n", sort);
    fclose(f);
}

// ---------------------------------------------------------------------------
// L'écran
// ---------------------------------------------------------------------------

struct folder {
    const struct drive *drive; // NULL : la liseuse
    char where[1024];          // le chemin, ou l'adresse sur le drive
    char title[256];
    struct items items;
    int page;
    int failed; // la liste n'a pas pu être lue (dav_error dit pourquoi)
};

static struct ui_rect full(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

static struct ui_rect row_rect(int row) {
    return (struct ui_rect){UI_MARGIN, LIST_TOP + row * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

static struct ui_rect retry_rect(void) {
    return (struct ui_rect){UI_MARGIN, LIST_TOP + 360, screen.width - 2 * UI_MARGIN, UI_BUTTON_HEIGHT};
}

static int pages(const struct folder *f) {
    return f->items.count > 0 ? (f->items.count + ROWS - 1) / ROWS : 1;
}

static void path_of(const struct folder *f, const struct item *it, char *out, size_t size) {
    if (snprintf(out, size, "%s/%s", f->where, it->name) >= (int)size) out[0] = 0;
}

static void load(struct folder *f) {
    items_free(&f->items);
    f->failed = 0;
    if (f->drive) {
        ui_message(tr("Loading…"));
        f->failed = dav_list(f->drive, f->where, &f->items) < 0;
        ui_message_hide();
        struct item *choose = !f->failed && f->drive->token[0] ? items_add(&f->items) : NULL;
        if (choose) {
            choose->kind = KIND_CHOOSE;
            snprintf(choose->name, sizeof choose->name, "%s", tr("Choose files"));
        }
    } else if (list_local(f->where, &f->items) < 0) {
        snprintf(dav_error, sizeof dav_error, tr("Can't read this folder"));
        f->failed = 1;
    }
    items_sort(&f->items, sort);
    if (f->page >= pages(f)) f->page = pages(f) - 1;
}

// Google Drive n'est plus connecté (l'accès a été retiré, ou n'a pas servi depuis longtemps).
static int lost(const struct folder *f) {
    return f->failed && f->drive && f->drive->token[0] && google_lost;
}

static void draw(struct folder *f) {
    ui_clear();
    ui_title_bar_filter(f->title, NULL);
    if (f->failed) {
        struct ui_rect r = {UI_MARGIN, LIST_TOP + 120, screen.width - 2 * UI_MARGIN, 200};
        ui_text_wrap(r, dav_error, UI_TEXT, 1, 3, BLACK);
        ui_button(retry_rect(), lost(f) ? tr("Connect again") : tr("Retry"), UI_PLAIN);
        return;
    }
    if (f->items.count == 0) {
        ui_text_center((struct ui_rect){0, LIST_TOP + 200, screen.width, UI_TEXT_TITLE}, tr("Empty folder"), UI_TEXT_TITLE,
                       1, BLACK);
        return;
    }
    for (int row = 0; row < ROWS; row++) {
        int i = f->page * ROWS + row;
        if (i >= f->items.count) break;
        char subtitle[100];
        item_subtitle(&f->items.list[i], subtitle, sizeof subtitle);
        ui_row(row_rect(row), f->items.list[i].name, subtitle);
    }
    ui_pager(f->page, pages(f), 0);
}

static int row_at(const struct folder *f, int x, int y) {
    for (int row = 0; row < ROWS; row++) {
        if (f->page * ROWS + row < f->items.count && ui_inside(row_rect(row), x, y)) return row;
    }
    return -1;
}

// Entre dans un dossier (l'écran d'après), puis revient ici.
static void enter(struct folder *f, const struct item *it) {
    char where[1024];
    if (f->drive) snprintf(where, sizeof where, "%s", it->url);
    else path_of(f, it, where, sizeof where);
    folder_screen(f->drive, where, it->name);
    load(f); // il a pu changer (renommé, supprimé, ajouté ; sur un drive, par d'autres)
}

// Google Drive : choisir d'autres fichiers (ou se reconnecter), puis relire la liste.
static void choose_files(struct folder *f) {
    if (!google_screen()) return;
    f->drive = google_drive(); // son nouvel accès
    load(f);
}

// Ouvre ce qui a été touché. Rend ACTION_... (ce que l'écran doit faire ensuite).
static int open_item(struct folder *f, const struct item *it) {
    if (it->kind == KIND_CHOOSE) {
        choose_files(f);
        return ACTION_RELOAD;
    }
    if (it->folder && it->kind == KIND_FOLDER) {
        enter(f, it);
        return ACTION_RELOAD;
    }
    if (f->drive) return open_remote(f->drive, it) ? ACTION_CLEAN : ACTION_NONE;
    char path[1400];
    path_of(f, it, path, sizeof path);
    return open_local(it, path) ? ACTION_CLEAN : ACTION_NONE;
}

void folder_screen(const struct drive *d, const char *where, const char *title) {
    if (sort < 0) sort_load();
    struct folder *f = calloc(1, sizeof *f);
    if (!f) return;
    f->drive = d;
    snprintf(f->where, sizeof f->where, "%s", where);
    snprintf(f->title, sizeof f->title, "%s", title);
    // Le titre tout de suite, la liste quand elle est là (un drive peut prendre un moment).
    ui_clear();
    ui_title_bar_filter(f->title, NULL);
    if (d) ui_show(full());
    load(f);
    draw(f);
    ui_show(full());

    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        int next = ACTION_NONE;
        int turn = ui_pager_turn(&e);
        if (turn) {
            if (f->page + turn >= 0 && f->page + turn < pages(f)) {
                f->page += turn;
                draw(f);
                ui_show(full());
            }
            continue;
        }
        int row = row_at(f, e.x, e.y);
        if (type == UI_LONG_PRESS && row >= 0) {
            struct item it = f->items.list[f->page * ROWS + row];
            if (it.kind == KIND_CHOOSE) {
                next = open_item(f, &it);
            } else if (f->drive) {
                next = remote_actions(f->drive, &it, f->title);
            } else {
                char path[1400];
                path_of(f, &it, path, sizeof path);
                next = local_actions(&it, path);
            }
            if (next == ACTION_ENTER) enter(f, &it), next = ACTION_RELOAD;
        } else if (type == UI_TAP) {
            int hit = ui_title_bar_hit(e.x, e.y);
            if (hit == UI_BACK) break;
            if (hit == UI_FILTER) {
                struct ui_filter menu = {tr("Sort"), {tr("Name"), tr("Date"), tr("Size"), NULL}, sort};
                if (ui_filter_menu(&menu, 1)) {
                    sort = menu.current;
                    sort_save();
                    items_sort(&f->items, sort);
                    f->page = 0;
                    next = ACTION_RELOAD;
                }
            } else if (f->failed && ui_inside(retry_rect(), e.x, e.y)) {
                if (lost(f)) choose_files(f);
                else load(f);
                next = ACTION_RELOAD;
            } else if (row >= 0) {
                struct item it = f->items.list[f->page * ROWS + row];
                next = open_item(f, &it);
            }
        } else {
            continue;
        }
        if (next == ACTION_NONE) continue;
        if (next == ACTION_RELOAD && !f->drive) load(f);
        if (next == ACTION_CLEAN && !f->drive) load(f);
        draw(f);
        if (next == ACTION_CLEAN) ui_show_open(); // le retour d'une autre app : avec un flash
        else ui_show(full());
    }
    items_free(&f->items);
    free(f);
}
