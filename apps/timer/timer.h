// Les deux onglets de Timer. Chacun dessine sous les onglets (en mémoire), et main.c affiche.
#pragma once
#include "ui.h"

#define TAB_RECT ((struct ui_rect){UI_MARGIN, UI_BAR_HEIGHT + UI_GAP, screen.width - 2 * UI_MARGIN, UI_BUTTON_HEIGHT})
#define DIGITS_RECT ((struct ui_rect){UI_MARGIN, 400, screen.width - 2 * UI_MARGIN, 340}) // le temps, en très grand
#define BUTTONS_RECT ((struct ui_rect){UI_MARGIN, 860, screen.width - 2 * UI_MARGIN, UI_BUTTON_HEIGHT})

struct tab {
    const char *name;
    void (*draw)(void);
    // Les millisecondes avant le prochain changement à l'écran (-1 : aucun).
    int (*wait_ms)(void);
    // À chaque tour, geste ou non : met le temps à jour. Rend 1 si tout l'onglet est à redessiner.
    int (*event)(const struct ui_event *e);
};
extern const struct tab countdown_tab, stopwatch_tab;

// La colonne i des count colonnes de la ligne r.
struct ui_rect column(struct ui_rect r, int i, int count);

// « 09:59 », « 1:09:59 ».
void time_text(char *out, size_t size, long long seconds);

// Le temps en très grand : tout (en mémoire), puis seulement les chiffres qui ont changé, affichés tout de suite (DU).
void digits_draw(const char *text);
void digits_update(const char *text);
