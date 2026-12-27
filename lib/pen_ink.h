// L'encre tout de suite, au stylet ou au doigt (Drawing, les livres, Doodle Duo) : chaque morceau de trait
// dessiné en mémoire est affiché aussitôt, juste son petit rectangle, en A2 (noir et blanc, le plus rapide).
// Un seul affichage à la fois : les morceaux suivants s'additionnent, envoyés dès que l'écran a fini (un fil
// attend la fin de chaque affichage et prévient par pen_ink_fd). Envoyer sans attendre ferait attendre le
// driver : les rectangles d'un trait se chevauchent, et deux affichages qui se chevauchent passent l'un après
// l'autre.
#pragma once
#include "ui.h"

void pen_ink_open(void); // une fois (sans effet ensuite)
// Un fichier à surveiller (poll) : lisible quand un affichage est fini ; appeler pen_ink_done.
int pen_ink_fd(void);
void pen_ink_done(void);
// Une zone de l'écran à afficher.
void pen_ink_add(struct ui_rect r);
// Envoie la zone en attente, si l'écran est libre.
void pen_ink_flush(void);
// 1 tant qu'un affichage est en cours ou en attente.
int pen_ink_busy(void);
