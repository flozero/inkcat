// Le doigt sur ce qui se touche, côté bibliothèque (ui.c et ui_input.c) : ce que les apps utilisent est dans ui.h
// (ui_pressable). Les zones sont celles de l'écran dessiné ; une fenêtre (ui_modal) cache celles d'avant elle, et
// ui_save / ui_restore les gardent et les remettent avec les pixels.
#pragma once
#include <stddef.h>

#include "ui.h"

// Avant de dessiner dans r : ce qui s'y touchait n'y est plus ; un élément enfoncé là reprend son air normal.
void ui_press_forget(struct ui_rect r);
// Une fenêtre s'ouvre sur area : seul ce qui est dessiné après se touche.
void ui_press_modal(struct ui_rect area);
// Les zones, dans une copie d'écran (ui_save) : ui_press_size octets.
size_t ui_press_size(void);
void ui_press_save(void *copy);
void ui_press_restore(const void *copy);

// Un geste rendu par ui_wait : le doigt posé enfonce, levé (ou parti, ou resté) relâche en mémoire. L'écran suit avec
// ce que l'app affiche alors, sinon au prochain ui_wait (ui_press_flush) : un seul affichage quand un écran s'ouvre.
void ui_press_event(const struct ui_event *e);
void ui_press_release(void);
int ui_press_held(void);
void ui_press_flush(void);
// r vient d'être affiché.
void ui_press_shown(struct ui_rect r);
