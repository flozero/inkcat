// Ce qui sert aux jeux en portrait : la croix, l'affichage, « Pass the reader », l'écran de fin.
//
// L'encre : un toucher s'affiche en DU sur sa petite zone (port_press) ; ce qui change pendant la partie, au
// propre sans flash (port_show : l'affichage choisi, Fast ou Best, la couleur comprise). Un flash seulement à
// l'ouverture d'un jeu, à la fin d'une partie, pour « Pass the reader » (il efface toute trace de l'écran
// d'avant : la flotte ou le code de l'autre joueur) ; l'écran d'après vient au propre, sans flash.

#include "display.h"
#include "games.h"
#include "lang.h"

void port_show_flash(void) {
    struct ui_rect r = PORT_SCREEN;
    display_prepare(r.x, r.y, r.w, r.h);
    screen_wait(screen_refresh_with(r.x, r.y, r.w, r.h, WAVEFORM_GC16, FLASH, CFA_SKIP, 0));
    display_forget(); // l'état des points n'est plus celui que lib/display connaît
}

void port_show(struct ui_rect r) {
    r = ui_clip(r);
    if (r.w <= 0 || r.h <= 0) return;
    display_prepare(r.x, r.y, r.w, r.h);
    ui_show(r);
}

void port_press(struct ui_rect r, const char *label) {
    ui_button(r, label, UI_PRESSED);
    ui_show_fast(r);
}

// Attend un toucher sur un des boutons (count), ou la croix (rend -1). Le bouton touché s'enfonce.
static int wait_buttons(const struct ui_rect *buttons, const char *const *labels, int count) {
    ui_flush_input(); // les touchers de la fin de la partie ne comptent pas
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_inside(PORT_CLOSE, e.x, e.y)) return -1;
        for (int i = 0; i < count; i++) {
            if (!ui_inside(buttons[i], e.x, e.y)) continue;
            port_press(buttons[i], labels[i]);
            return i;
        }
    }
}

int pass_screen(const char *title, const char *line) {
    ui_clear();
    close_icon(PORT_CLOSE);
    struct ui_rect text = {UI_MARGIN, 520, screen.width - 2 * UI_MARGIN, 300};
    int h = ui_text_wrap(text, title, 80, 1, 3, BLACK);
    if (line) ui_text_wrap((struct ui_rect){text.x, text.y + h + UI_GAP, text.w, 200}, line, UI_TEXT, 0, 4, BLACK);
    struct ui_rect start = {screen.width / 2 - 260, 1200, 520, 140};
    ui_button(start, tr("Start"), UI_FILLED);
    port_show_flash(); // rien ne reste de l'écran d'avant (la flotte, le mot de l'autre)
    const char *const labels[] = {tr("Start")};
    return wait_buttons(&start, labels, 1) < 0;
}

int end_screen(const char *title, const char *line1, const char *line2, void (*extra)(struct ui_rect area)) {
    ui_clear();
    close_icon(PORT_CLOSE);
    ui_text_center((struct ui_rect){0, 200, screen.width, 112}, title, 96, 1, BLACK);
    int y = 380;
    if (line1) ui_text_center((struct ui_rect){0, y, screen.width, UI_TEXT_TITLE}, line1, UI_TEXT_TITLE, 0, BLACK);
    if (line2) ui_text_center((struct ui_rect){0, y + 80, screen.width, UI_TEXT_TITLE}, line2, UI_TEXT_TITLE, 0, BLACK);
    struct ui_rect buttons[2] = {
        {UI_MARGIN, 1400, (screen.width - 2 * UI_MARGIN - UI_GAP) / 2, 140},
        {screen.width / 2 + UI_GAP / 2, 1400, (screen.width - 2 * UI_MARGIN - UI_GAP) / 2, 140},
    };
    if (extra) extra((struct ui_rect){UI_MARGIN, 560, screen.width - 2 * UI_MARGIN, 780});
    const char *const labels[] = {tr("Play again"), tr("Menu")};
    ui_button(buttons[0], labels[0], UI_FILLED);
    ui_button(buttons[1], labels[1], UI_PLAIN);
    port_show_flash(); // la fin d'une manche : au propre
    return wait_buttons(buttons, labels, 2) != 0;
}
