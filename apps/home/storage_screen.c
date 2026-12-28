#include "storage_screen.h"

#include <stdio.h>
#include <string.h>

#include "buttons.h"
#include "lang.h"
#include "paths.h"
#include "storage.h"
#include "ui.h"

static const char *memory(void) {
    return !strncmp(path_root(), "/mnt/onboard/", 13) ? "/mnt/onboard" : path_root();
}

void storage_screen_text(char *out, size_t size) {
    long long total = 0, free = 0;
    char text[32];
    out[0] = 0;
    if (storage_space(memory(), &total, &free) < 0) return;
    storage_text(free, text, sizeof text);
    snprintf(out, size, tr("%s free"), text);
}

// La mémoire : une barre (la part prise en noir), « 601 MB used · 26.4 GB free », puis ce que prennent les
// dossiers de lecture, et le reste (le système : .kobo, kobo-os et ses données).
static void draw(void) {
    const char *root = memory();
    long long total = 0, free = 0;
    if (storage_space(root, &total, &free) < 0 || total <= 0) return;
    long long used = total - free;
    int x = UI_MARGIN, w = screen.width - 2 * UI_MARGIN;
    int y = UI_BAR_HEIGHT + 2 * UI_GAP;
    ui_gauge(x, y, w, (double)used / total);
    y += UI_GAUGE_HEIGHT + 20;
    char a[32], b[32], text[96];
    storage_text(used, a, sizeof a);
    storage_text(free, b, sizeof b);
    snprintf(text, sizeof text, tr("%s used · %s free"), a, b);
    ui_text(x, y, text, UI_TEXT_SMALL, 0, BLACK);
    y += UI_TEXT_SMALL + 30;
    static const char *folders[] = {"Books", "Mangas", "Audiobooks"};
    long long counted = 0;
    for (int i = 0; i <= 3; i++, y += UI_ROW_SMALL) {
        long long size;
        if (i < 3) {
            char path[600];
            snprintf(path, sizeof path, "%s/%s", root, folders[i]);
            size = storage_folder_size(path);
            counted += size;
        } else {
            size = used > counted ? used - counted : 0;
        }
        struct ui_rect r = {x, y, w, UI_ROW_SMALL};
        int middle = r.y + (r.h - UI_TEXT) / 2;
        ui_text(r.x, middle, i < 3 ? tr(folders[i]) : tr("System and other"), UI_TEXT, 0, BLACK);
        storage_text(size, a, sizeof a);
        ui_text(r.x + r.w - ui_text_width(a, UI_TEXT, 1), middle, a, UI_TEXT, 1, BLACK);
        ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
    }
}

int storage_screen(void) {
    ui_clear();
    ui_title_bar(tr("Storage"), NULL);
    draw();
    ui_show((struct ui_rect){0, 0, screen.width, screen.height});
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_HOME) return 1;
        if (type == UI_BUTTON && e.down && e.button == BUTTON_BACK) return 0;
        if (type == UI_TAP && ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0;
    }
}
