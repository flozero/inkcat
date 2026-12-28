// Timer : une minuterie et un chronomètre, chacun son onglet. Les deux continuent quand on quitte l'app et pendant la
// veille : leur état est dans des fichiers (lib/countdown.h, lib/stopwatch.h), l'app ne fait que le montrer. À la fin
// de la minuterie, « Time's up » s'ouvre dans n'importe quelle app (ui_wait).
//
// Usage : la tuile « Timer » de l'accueil, ou l'heure de la barre d'état, puis « Timer ».

#include <stdio.h>
#include <string.h>

#include "countdown.h"
#include "lang.h"
#include "stopwatch.h"
#include "timer.h"

static const struct tab *const tabs[] = {&countdown_tab, &stopwatch_tab};
#define TABS 2
static int tab;

struct ui_rect column(struct ui_rect r, int i, int count) {
    int width = (r.w - (count - 1) * UI_GAP) / count;
    return (struct ui_rect){r.x + i * (width + UI_GAP), r.y, width, r.h};
}

// ---------------------------------------------------------------------------
// Le temps en très grand
// ---------------------------------------------------------------------------

static char drawn[16]; // ce qui est à l'écran

void time_text(char *out, size_t size, long long seconds) {
    int hours = (int)(seconds / 3600), minutes = (int)(seconds / 60 % 60), rest = (int)(seconds % 60);
    if (hours) snprintf(out, size, "%d:%02d:%02d", hours, minutes, rest);
    else snprintf(out, size, "%02d:%02d", minutes, rest);
}

// Un chiffre a toujours la même largeur : les autres ne bougent pas quand il change.
static int char_width(char c, int size) {
    return ui_text_width(c == ':' ? ":" : "0", size, 1);
}

// Dessine text à partir du premier caractère qui n'est plus celui de before. Rend la zone changée (w 0 : aucune).
static struct ui_rect draw_from(const char *text, const char *before) {
    struct ui_rect r = DIGITS_RECT, changed = {0, 0, 0, 0};
    int size = strlen(text) <= 5 ? 520 : strlen(text) <= 7 ? 420 : 360, width = 0;
    for (const char *c = text; *c; c++) width += char_width(*c, size);
    int x = r.x + (r.w - width) / 2;
    for (int i = 0; text[i]; i++) {
        struct ui_rect cell = {x, r.y, char_width(text[i], size), r.h};
        x += cell.w;
        if (!changed.w && text[i] == before[i]) continue;
        ui_fill(cell, WHITE);
        ui_text_center(cell, (char[]){text[i], 0}, size, 1, BLACK);
        changed = ui_union(changed, cell);
    }
    snprintf(drawn, sizeof drawn, "%s", text);
    return changed;
}

void digits_draw(const char *text) {
    ui_fill(DIGITS_RECT, WHITE);
    draw_from(text, "");
}

void digits_update(const char *text) {
    if (strlen(text) != strlen(drawn)) { // une heure de plus ou de moins : la taille change
        digits_draw(text);
        ui_show(DIGITS_RECT);
        return;
    }
    char before[sizeof drawn];
    memcpy(before, drawn, sizeof before);
    struct ui_rect changed = draw_from(text, before);
    if (changed.w) ui_show_fast(changed);
}

// ---------------------------------------------------------------------------

static void draw(void) {
    ui_clear();
    ui_title_bar(tr("Timer"), NULL);
    for (int i = 0; i < TABS; i++) ui_option(column(TAB_RECT, i, TABS), tr(tabs[i]->name), i == tab);
    tabs[tab]->draw();
}

int main(void) {
    if (ui_open() < 0) return 1;
    struct stopwatch s;
    stopwatch_read(&s);
    struct countdown c = countdown_read();
    tab = s.start && !c.end && !c.left; // le chronomètre d'abord, s'il est seul en marche
    draw();
    ui_show_open();
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, tabs[tab]->wait_ms()), before = tab;
        if (type == UI_TAP && ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0;
        for (int i = 0; type == UI_TAP && i < TABS; i++) {
            if (ui_inside(column(TAB_RECT, i, TABS), e.x, e.y)) tab = i;
        }
        if (tab == before && !tabs[tab]->event(&e)) continue;
        draw(); // au propre : sans les traces des chiffres
        ui_show((struct ui_rect){0, 0, screen.width, screen.height});
    }
}
