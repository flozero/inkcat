// Ce qui sert aux jeux de mots en portrait (Hidden Word, Last Leaf) : les cases de lettres, le clavier au toucher,
// le choix du secret, l'écran « passe la liseuse » et le résultat. On dessine directement dans l'écran, en
// portrait (pas la toile en paysage des autres jeux) ; les zones en couleur sont préparées (display_prepare)
// juste après avoir été redessinées en entier, une seule fois.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "screen.h"
#include "ui.h"

// Ce qu'on sait d'une lettre, du moins au plus sûr (le clavier garde le plus sûr).
enum { UNKNOWN, ABSENT, ELSEWHERE, PLACED };
// Deux de plus pour les cases : vide, et une lettre tapée (pas encore validée).
enum { EMPTY = 10, TYPED };

// Des couleurs franches : l'encre couleur (Kaleido) est pâle. En gris, la forme suffit.
#define GREEN RGB(0, 150, 70)
#define ORANGE RGB(255, 95, 0) // poussé vers le rouge : 255,135,0 sortait marron clair sur Kaleido
#define GREY RGB(120, 120, 120)

// Le clavier, en bas : trois rangées.
#define KIT_KB_SIDE 24
#define KIT_KEY_PITCH 128
#define KIT_KEY_GAP 10
#define KIT_KB_TOP (screen.height - KIT_KB_SIDE - 3 * KIT_KEY_PITCH)
#define KIT_KB_RECT ((struct ui_rect){0, KIT_KB_TOP - 8, screen.width, screen.height - KIT_KB_TOP + 8})
// La ligne des messages, au-dessus du clavier. Le jeu dessine entre la barre du haut (KIT_TOP) et elle.
#define KIT_MSG_RECT ((struct ui_rect){0, KIT_KB_TOP - 80, screen.width, 64})
#define KIT_TOP 132

const char *kit_player(int who); // « Player 1 », « Player 2 »
// Le titre du jeu en haut à gauche, la croix à droite.
void kit_header(const char *title);
// Une case : state est EMPTY, TYPED ou ce qu'on sait de la lettre ; size : la taille de la lettre.
// À sa place : verte, pleine, la lettre en blanc ; ailleurs : orange, bordée de noir, un point noir en haut à
// droite ; absente : le contour fin, la lettre en gris ; inconnue ou tapée : le contour épais.
void kit_cell(struct ui_rect r, const char *label, int state, int size);

// Le clavier : QWERTY ; with_edit : effacer et valider aux bouts de la dernière rangée.
// known : ce qu'on sait de chaque lettre (26), NULL : toutes neutres.
enum { KIT_LETTER, KIT_ERASE, KIT_ENTER };
void kit_keyboard(const int *known, int with_edit);
// La touche sous (x, y) : son genre (et *letter), ou -1. Sa zone dans *r si r n'est pas NULL.
int kit_key_at(int x, int y, int with_edit, char *letter, struct ui_rect *r);

void kit_message(const char *text, int bold); // dessiné seulement : ui_show(KIT_MSG_RECT)
// Attend un toucher : 1 si c'est la croix (quitter), 0 sinon (*x, *y remplis).
int kit_wait_tap(int *x, int *y);

// Le choix du secret par setter : phrase 0, un mot de min à max lettres ; phrase 1, des mots séparés d'une
// espace (min lettres au moins, max caractères au plus). Caché (des points), « Show » pour le voir. Un flash au
// début (une nouvelle partie). out : max + 1 octets, en majuscules. 0 : choisi, 1 : quitter.
int kit_choose_secret(const char *title, int setter, int phrase, int min, int max, char *out);
// Les cases d'un texte : en lignes sans couper les mots, pas de pitch (des cases de tile), centrées dans la
// largeur de l'écran (centred 1) ou à gauche (0 : rien ne bouge pendant qu'on tape), la première ligne à top,
// line_pitch entre deux lignes. rects[i] pour chaque caractère (w = 0 pour une espace). Rend le nombre de lignes.
int kit_layout(const char *text, int top, int tile, int pitch, int line_pitch, int centred, struct ui_rect *rects);
// L'écran qui cache le secret : « Pass the reader to … », une ligne, deux lignes d'aide (ou NULL), « Start ».
// 0 : Start, 1 : quitter.
int kit_pass(const char *title, int guesser, const char *line, const char *help1, const char *help2);
// À la place du clavier : le résultat (line), le secret en cases si reveal n'est pas NULL, les mots trouvés par
// chacun, « Play again » et « Menu », avec un flash. 0 : rejouer, 1 : le menu.
int kit_end(const char *line, const char *reveal, const int score[2]);
