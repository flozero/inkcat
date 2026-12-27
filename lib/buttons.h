// Les boutons de page (/dev/input/event0), et le bouton de marche (le même fichier, ou un autre qui a KEY_POWER).
//
// « Swap page buttons » (le centre de contrôle) : avancer et reculer échangés, pour toutes les apps.
// Gardé dans data/system/settings.json ; relu quand le fichier change (une autre app l'a changé).
#pragma once

enum { BUTTON_NONE, BUTTON_FORWARD, BUTTON_BACK };

// Un changement de bouton : appuyé (down 1) ou relâché (down 0), à l'heure time_ms
// (la même horloge que now_ms() : on peut mesurer combien de temps il a été tenu).
struct button {
    int which; // un BUTTON_...
    int down;
    long time_ms;
};

// Ouvre les boutons. 0 si ok, -1 sinon (message affiché ; l'app peut s'en passer).
int buttons_open(void);

// Le prochain changement : 1 et *event rempli, 0 s'il n'y a plus rien à lire (ne bloque pas).
int buttons_read(struct button *event);

// Jette tout ce qui attend d'être lu.
void buttons_flush(void);

// Les boutons échangés (1) ou non (0) ; buttons_set_swapped le garde pour toutes les apps.
int buttons_swapped(void);
void buttons_set_swapped(int on);

// 1 si le bouton de marche a été appuyé brièvement (compté au relâché) depuis le dernier appel : la veille.
int buttons_power(void);
// Attend au plus ms un nouvel appui sur la marche (les autres boutons de ce moment sont perdus). 1 s'il vient :
// c'est un double appui, que bin/rescue traite (retour à l'accueil).
int buttons_power_again(int ms);

// Depuis combien de millisecondes le bouton de marche est tenu (0 : il ne l'est pas) : le menu de marche
// (lib/sleep.h). buttons_power_long_done : le menu est ouvert, le relâché ne sera pas un appui court.
long buttons_power_held_ms(void);
void buttons_power_long_done(void);

// Pendant la veille : lit tout ce qui attend, 1 si une touche (marche ou page) a été enfoncée.
int buttons_pressed(void);

// Pour lib/input : le fichier ouvert, -1 s'il ne l'est pas ; celui du bouton de marche s'il est à part (-1 sinon).
int buttons_fd(void);
int buttons_power_fd(void);
