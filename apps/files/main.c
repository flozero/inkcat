// Files : les fichiers de la liseuse et des drives (WebDAV, Google Drive).
//   Les emplacements : « eReader » (la mémoire de la liseuse), « USB key » (branchée : lib/usb.h), chaque drive,
//   « From phone » (envoyer par le wifi : receive.c), « Add drive ».
//   Un dossier : les dossiers puis les fichiers, en pages ; toucher ouvre (un livre dans Books, un
//   .cbz ou un dossier d'images dans Manga), un appui long donne les actions (Add to library,
//   Rename, Delete ; sur un drive : Download, Add to library).
//   Un drive : appui long pour Edit ou Remove.
//
// Les données : data/files/ (drives.json, settings.json : l'ordre ; cache/ : le dernier fichier
// ouvert depuis un drive). Sur le PC, « eReader » est build/onboard (voir files.h).
//
// Usage : ./run.sh apps/files (l'émulateur), ou la tuile « Files » de l'accueil.

#include <stdio.h>
#include <string.h>

#include "files.h"
#include "lang.h"
#include "storage.h"
#include "ui.h"
#include "usb.h"

#define LIST_TOP (UI_BAR_HEIGHT + UI_GAP)
#define ROWS ((1680 - UI_PAGER_HEIGHT - LIST_TOP) / UI_ROW_HEIGHT)

static int page;

// Les lignes : 0 « eReader », « USB key » s'il y en a une (key), les drives, puis « Add drive ».
static int key;

static int row_count(void) {
    return drive_count + 3 + key;
}

// La ligne i, sans la clé : 0 « eReader », 1…drive_count les drives, puis « From phone » et « Add drive » ;
// -1 : la clé.
static int item(int i) {
    if (!key || i == 0) return i;
    return i == 1 ? -1 : i - 1;
}

static int pages(void) {
    return (row_count() + ROWS - 1) / ROWS;
}

static struct ui_rect row_rect(int row) {
    return (struct ui_rect){UI_MARGIN, LIST_TOP + row * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

static struct ui_rect full(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

static void draw(void) {
    key = usb_key_mounted();
    ui_clear();
    ui_title_bar(tr("Files"), NULL);
    if (page >= pages()) page = pages() - 1;
    for (int row = 0; row < ROWS; row++) {
        int i = page * ROWS + row;
        if (i >= row_count()) break;
        if (item(i) < 0) {
            ui_row(row_rect(row), tr("USB key"), tr("Plugged in"));
            continue;
        }
        i = item(i);
        if (i == 0) {
            char space[96] = "Books, Mangas, Audiobooks", a[32], b[32];
            long long total, free;
            if (storage_space(ereader_root(), &total, &free) == 0) {
                storage_text(free, a, sizeof a);
                storage_text(total, b, sizeof b);
                snprintf(space, sizeof space, tr("%s free of %s"), a, b);
            }
            ui_row(row_rect(row), tr("On device"), space);
        }
        else if (i <= drive_count) ui_row(row_rect(row), drives[i - 1].name, drives[i - 1].token[0] ? tr("The files you chose") : drives[i - 1].url);
        else if (i == drive_count + 1) ui_row(row_rect(row), tr("From phone"), tr("Send and organize files over Wi-Fi"));
        else ui_row(row_rect(row), tr("Add drive"), google_available() ? tr("Google Drive, Nextcloud, a NAS…") : tr("WebDAV: Nextcloud, a NAS, rclone…"));
    }
    ui_pager(page, pages(), 0);
}

static int row_at(int x, int y) {
    for (int row = 0; row < ROWS; row++) {
        if (page * ROWS + row < row_count() && ui_inside(row_rect(row), x, y)) return row;
    }
    return -1;
}

static void open_google(void) {
    struct drive d = *google_drive();
    folder_screen(&d, "", d.name);
}

// « Add drive » : Google Drive (un seul), ou une adresse WebDAV.
static void add_drive(void) {
    if (google_available() && !google_drive()) {
        struct ui_filter menu = {tr("Add drive"), {"Google Drive", "WebDAV"}, -1};
        if (!ui_filter_menu(&menu, 1)) return;
        if (menu.current == 0) {
            if (google_screen()) open_google();
            return;
        }
    }
    drive_form(NULL);
}

static void open_row(int i) {
    i = item(i);
    if (i < 0) {
        folder_screen(NULL, USB_KEY_DIR, tr("USB key"));
    } else if (i == 0) {
        folder_screen(NULL, ereader_root(), tr("On device"));
    } else if (i <= drive_count) {
        char url[600];
        dav_root(&drives[i - 1], url, sizeof url);
        struct drive d = drives[i - 1]; // une copie : la liste peut changer pendant ce temps
        folder_screen(&d, url, d.name);
    } else if (i == drive_count + 1) {
        receive_screen();
    } else {
        add_drive();
    }
}

// Appui long sur un drive : Edit (Google Drive : choisir d'autres fichiers) ou Remove.
static void drive_menu(int i) {
    struct drive *d = &drives[i - 1];
    struct ui_filter menu = {d->name, {d->token[0] ? tr("Choose files") : tr("Edit"), tr("Remove")}, -1};
    if (!ui_filter_menu(&menu, 1)) return;
    if (menu.current == 0) {
        if (!d->token[0]) drive_form(d);
        else if (google_screen()) open_google();
        return;
    }
    char question[200];
    snprintf(question, sizeof question, tr("Remove %s?"), d->name);
    if (!ui_confirm(question, tr("Remove"), tr("Cancel"))) return;
    memmove(d, d + 1, (drive_count - i) * sizeof *d);
    drive_count--;
    drives_save();
}

int main(void) {
    if (ui_open() < 0) return 1;
    drives_load();
    draw();
    ui_show_open(); // le premier écran de l'app : avec un flash
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        int turn = ui_pager_turn(&e);
        int redraw = 0;
        if (turn) {
            if (page + turn >= 0 && page + turn < pages()) {
                page += turn;
                redraw = 1;
            }
        } else if (type == UI_LONG_PRESS && row_at(e.x, e.y) >= 0) {
            int i = item(page * ROWS + row_at(e.x, e.y));
            if (i >= 1 && i <= drive_count) {
                drive_menu(i);
                redraw = 1;
            }
        } else if (type == UI_TAP) {
            int row = row_at(e.x, e.y);
            if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0; // vers l'accueil
            if (row >= 0) {
                open_row(page * ROWS + row);
                redraw = 1;
            }
        }
        if (redraw) {
            draw();
            ui_show(full());
        }
    }
}
