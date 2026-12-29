// Nos propres transitions, chargées dans le driver (lib/display.h) : celles des images (once_sequences, à la place de GCC16) et
// celles des courses de plus (à la place de GCK16), pour la vidange.
//
// GCK16 vient d'un ancien affichage en deux temps ; ses séquences vers les gris ne servent plus :
// GC16 et GCC16 font passer chaque point par le noir et le blanc (le flash) : c'est ce qui rend leurs
// gris justes, et l'écran équilibré électriquement. Sans flash, on fait en deux temps, tous deux avec
// notre forme d'onde, à la place du mode GCK16 (celui de la nuit, que rien n'utilise ici) :
//   1. la page tramée (comme Rapide) : chaque point va droit au noir ou au blanc (DU, lui, ferait
//      d'abord descendre vers le noir un gris qui va au blanc : la page clignoterait) ;
//   2. du noir ou du blanc, chaque point descend ou monte à son gris, en quelques trames, avec nos
//      séquences (mesurées à la caméra). Chaque point va toujours dans le même sens, et ceux partis du
//      noir montent au même rythme que ceux partis du blanc descendent : chaque zone de la page garde
//      sa luminosité (mesuré : pas plus de mouvement qu'un changement DU de Rapide).
// La forme d'onde vient de celle de l'écran (/data/init_bin), seuls GCK16 et GCC16 changent. Elle est écrite dans
// la mémoire du driver (/dev/regal_waveform) : en mémoire seulement, un redémarrage remet l'originale.
//
// L'équilibre électrique : les modes d'origine reviennent, pour chaque gris, à la même charge (trames vers
// le blanc moins vers le noir), quel que soit le chemin (GC16, GCC16, GLRC16, et DU vers le noir ou le blanc).
// Pas nous : le 1er temps pousse toute la course de DU jusqu'au bord, et un gris qui repart toujours par le
// noir prend ~-10 trames à chaque page (mesuré à la caméra : sans cette poussée, un point ne revient pas au
// même noir, ses gris glissent). display.c compte donc, pour chaque point, la charge qu'il a en plus de
// celle des modes d'origine (eux ne la changent pas), et choisit comment aller au bord pour la garder bornée.
#pragma once

#include <stdint.h>

// Un jeu de séquences, pour chaque gris (0 à 15) : depuis le noir, depuis le blanc. 'W' : une trame
// vers le blanc, 'B' : une trame vers le noir ; d'abord des poussées vers le bord où le point est déjà
// (invisibles, pour régler finement), puis des pas dans un seul sens. Mesurées à 29-30 °C (DU : 12-13
// trames) ; aux autres températures, chaque suite de la même lettre est allongée comme DU.
// from_rested : depuis un noir resté noir depuis la page d'avant (au repos : poussé vers un gris, il
// retombe vers le noir dans les 2 s qui suivent, il lui faut plus de trames). Le 1er temps le laisse noir,
// sous un état à part (celui du gris 1) : display.c le choisit.
struct quiet_waveform {
    const char *name;
    const char *from_black[16], *from_white[16], *from_rested[16];
};

// L'état du driver d'un noir resté noir, entre les deux temps.
#define RESTED_BLACK 2

// Le blanc et le noir, avec une course de DU vers ce bord même pour un point qui y est déjà (rien ne se voit) :
// pour lui rendre la charge prise par l'autre bord (display.c). Pour un point qui y va, le blanc et le noir. Ce
// sont les états des gris 14 et 2 : ces gris-là s'affichent donc blanc et noir (mesuré : en GC16, on ne les
// distingue pas non plus).
#define WHITE_PLUS 28
#define BLACK_PLUS 4

// Un seul passage. Le driver ne garde que 32 états d'avant : on écrit dans son tampon, pour chaque point, un code à
// la place (2 * la ligne + le côté) : sa poussée, de 1 à 25 (-12 à 12 trames ; voir push_code, lib/display.c).
extern const char *const once_sequences[16][2][16]; // [ligne][côté][gris voulu] ; lib/waveform_once.c, par tools/ink/export.py

// Le suivi de chaque point (lib/waveform_track.c, écrit par tools/ink/track.py ; voir lib/display.c).
#define TRACK_TONES 120
#define TRACK_MEMORIES 24
#define TRACK_REST 10 // la mémoire d'un point posé par GC16
extern const uint8_t track_tone[16]; // la teinte de chaque gris
extern const uint8_t track_pull[2][16]; // l'influence des voisins : [vers le noir, vers le blanc][gris d'avant], sur 64
extern const uint8_t track_next[TRACK_TONES][TRACK_MEMORIES][25][2]; // [teinte][mémoire][poussée + 12] -> teinte, mémoire
extern const uint8_t track_pick[TRACK_TONES][TRACK_MEMORIES][16][2]; // [teinte][mémoire][gris voulu] -> poussée + 12, part (sur 64) d'une de plus

// 1 si le driver a bien ces séquences à la place de GCC16 (waveform_load les y met ; rien d'autre ici ne s'en sert).
int waveform_once(void);

// Les trames vers le blanc moins vers le noir de ces séquences : [code][voulu]. La charge en plus : moins ce que
// les modes d'origine prennent entre les deux gris, waveform_potential(zone)[voulu] - [avant].
const int8_t (*waveform_once_nets(int zone))[32];
const int8_t *waveform_potential(int zone);
// De combien ces séquences sont étirées dans cette zone : 1 là où elles ont été mesurées (27 à 33 °C).
double waveform_once_factor(int zone);
// La vitesse de l'encre à cette température : 1 là où le suivi des points a été appris (29 °C), environ 4 % de plus par degré.
double waveform_speed(int celsius);

// Met ce jeu dans le driver (rien à faire si c'est déjà lui). Aucune mise à jour de l'écran ne doit être
// en cours. ~1,5 s, une fois par démarrage. 0 si c'est bon.
int waveform_load(const struct quiet_waveform *w);

// La zone de température de l'écran maintenant (0 à 12) : celle que le driver va prendre.
int waveform_zone(void);

// La charge en plus de chaque transition de notre forme d'onde dans cette zone : ses trames vers le blanc moins
// vers le noir, moins ce que les modes d'origine prennent entre les deux mêmes gris. [avant][voulu] (états du
// driver, 0 à 31). Après waveform_load.
const int8_t (*waveform_nets(int zone))[32];

// La course de DU dans cette zone (ses trames, de 12 au chaud à 52 au froid). Après waveform_load.
int waveform_course(int zone);
