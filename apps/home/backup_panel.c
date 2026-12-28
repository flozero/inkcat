#include "backup_panel.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#include "backup.h"
#include "buttons.h"
#include "lang.h"
#include "paths.h"
#include "storage.h"
#include "ui.h"

#define LIST_MAX 200
#define LIST_TOP (UI_BAR_HEIGHT + UI_GAP)
#define ROWS ((screen.height - UI_PAGER_HEIGHT - LIST_TOP) / UI_ROW_HEIGHT)

static int same_day(struct tm a, struct tm b) {
    return a.tm_yday == b.tm_yday && a.tm_year == b.tm_year;
}

static char *date_text(time_t date, char *out, size_t size) {
    time_t now = time(NULL), before = now - 86400;
    struct tm then = *localtime(&date), today = *localtime(&now), yesterday = *localtime(&before);
    const char *format = same_day(then, today)            ? tr("Today %H:%M")
                         : same_day(then, yesterday)      ? tr("Yesterday %H:%M")
                         : then.tm_year == today.tm_year ? "%b %-d, %H:%M"
                                                          : "%b %-d %Y, %H:%M";
    strftime(out, size, format, &then);
    return out;
}

char *backup_panel_last(char *out, size_t size) {
    time_t last = backup_last();
    if (last) return date_text(last, out, size);
    snprintf(out, size, tr("Never"));
    return out;
}

// ---------------------------------------------------------------------------
// Restore… : la liste
// ---------------------------------------------------------------------------

static struct ui_rect row_rect(int i) {
    return (struct ui_rect){UI_MARGIN, LIST_TOP + i * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

static void draw_list(const struct backup *list, int count, int page) {
    ui_clear();
    ui_title_bar(tr("Restore"), NULL);
    for (int i = page * ROWS; i < count && i < (page + 1) * ROWS; i++) {
        char date[40], weight[32], detail[128];
        storage_text((long long)list[i].size, weight, sizeof weight);
        snprintf(detail, sizeof detail, "%s%s · %s", list[i].name, list[i].mine ? tr(" (this eReader)") : "", weight);
        ui_row(row_rect(i % ROWS), date_text(list[i].created, date, sizeof date), detail);
    }
    ui_pager(page, (count + ROWS - 1) / ROWS, 0);
    ui_show((struct ui_rect){0, 0, screen.width, screen.height});
}

static void restore(const struct backup *b) {
    char date[40], question[128];
    snprintf(question, sizeof question, tr("Restore %s, %s?"), b->name, date_text(b->created, date, sizeof date));
    if (!ui_confirm(question, tr("Restore"), tr("Cancel"))) return;
    ui_message(tr("Restoring…"));
    int result = backup_restore(b);
    ui_message_hide();
    if (result < 0) {
        ui_say(backup_error(), 3000);
        return;
    }
    ui_say(tr("Restored"), 1500);
    fflush(stdout);
    char home[600];
    execl(path_join(home, sizeof home, "bin", "home"), "home", (char *)NULL); // il repart avec les réglages remis
    exit(0);
}

static void list_screen(const struct backup *list, int count) {
    int page = 0;
    draw_list(list, count, page);
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1), turn = ui_pager_turn(&e);
        if (type == UI_HOME) {
            ui_go_home(); // les écrans dessous se ferment aussi
            return;
        }
        if (turn && page + turn >= 0 && (page + turn) * ROWS < count) {
            page += turn;
            draw_list(list, count, page);
        }
        if (turn || type != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return;
        for (int i = page * ROWS; i < count && i < (page + 1) * ROWS; i++) {
            if (ui_inside(row_rect(i % ROWS), e.x, e.y)) restore(&list[i]);
        }
    }
}

// 1 si la liste a pris l'écran, 0 si seulement un message.
static int choose_backup(void) {
    static struct backup list[LIST_MAX];
    ui_message(tr("Connecting…"));
    int count = backup_list(list, LIST_MAX);
    ui_message_hide();
    if (count <= 0) {
        ui_say(count < 0 ? backup_error() : tr("No backup yet"), 2000);
        return 0;
    }
    list_screen(list, count);
    return 1;
}

// ---------------------------------------------------------------------------
// La fenêtre
// ---------------------------------------------------------------------------

struct panel {
    struct ui_rect box, area, name, now, restore;
};

static struct panel layout(void) {
    struct panel p;
    int height = UI_PAD + UI_TEXT_TITLE + 8 + UI_TEXT_SMALL + UI_GAP / 2 + UI_ROW_SMALL + UI_GAP + UI_BUTTON_HEIGHT + UI_PAD;
    p.box = (struct ui_rect){UI_MODAL_SIDE, (screen.height - height) / 2, UI_MODAL_WIDTH, height};
    p.area = (struct ui_rect){p.box.x, p.box.y, p.box.w + UI_SHADOW, p.box.h + UI_SHADOW};
    int x = p.box.x + UI_PAD, w = p.box.w - 2 * UI_PAD, half = (w - UI_GAP) / 2;
    int buttons = p.box.y + p.box.h - UI_PAD - UI_BUTTON_HEIGHT;
    p.name = (struct ui_rect){x, buttons - UI_GAP - UI_ROW_SMALL, w, UI_ROW_SMALL};
    p.restore = (struct ui_rect){x, buttons, half, UI_BUTTON_HEIGHT};
    p.now = (struct ui_rect){x + half + UI_GAP, buttons, half, UI_BUTTON_HEIGHT};
    return p;
}

static void draw_panel(const struct panel *p) {
    char last[40], subtitle[64], name[BACKUP_NAME];
    snprintf(subtitle, sizeof subtitle, tr("Last: %s"), backup_panel_last(last, sizeof last));
    ui_modal(p->box);
    ui_modal_header(p->box, tr("Backup"), subtitle, 0);
    ui_row(p->name, backup_name(name, sizeof name), NULL);
    ui_button(p->restore, tr("Restore…"), UI_PLAIN);
    ui_button(p->now, tr("Back up now"), UI_FILLED);
}

static void rename_reader(void) {
    char name[BACKUP_NAME];
    backup_name(name, sizeof name);
    if (ui_keyboard(tr("Name of this eReader"), name, sizeof name) && name[0]) backup_set_name(name);
}

static void back_up(void) {
    ui_message(tr("Backing up…"));
    int result = backup_now();
    ui_message_hide();
    ui_say(result < 0 ? backup_error() : result ? tr("Backed up") : tr("Already up to date"), 2000);
}

void backup_panel(void (*redraw)(void)) {
    struct panel p = layout();
    draw_panel(&p);
    ui_show(p.area);
    int shown = 1, full = 0; // la fenêtre est encore là ; tout l'écran a changé
    while (shown) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_HOME) ui_go_home(); // Settings se ferme aussi
        if (type == UI_HOME || (type == UI_BUTTON && e.down)) break;
        if (type != UI_TAP) continue;
        if (!ui_inside(p.box, e.x, e.y)) shown = 0; // à côté : fermer
        else if (ui_inside(p.restore, e.x, e.y)) full = choose_backup(), shown = !full;
        else if (ui_inside(p.name, e.x, e.y)) rename_reader();
        else if (ui_inside(p.now, e.x, e.y)) back_up();
        else continue;
        if (!shown) break;
        draw_panel(&p);
        ui_show(p.area);
    }
    redraw();
    ui_show(full ? (struct ui_rect){0, 0, screen.width, screen.height} : p.area);
}
