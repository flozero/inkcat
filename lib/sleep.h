// La veille, pour toutes les apps : un appui sur le bouton de marche, ou rien touché (ni l'écran, ni un
// bouton) pendant 5 minutes. L'écran de veille (le chat, l'heure en grand, la date, la météo, ou une image choisie :
// lib/sleep_image.h) reste affiché, l'heure mise à jour chaque minute (avec le prochain événement, la minuterie et le chrono) ; la liseuse dort entre deux (lib/power.h). Un bouton (marche ou page) réveille :
// l'écran d'avant revient tel quel, sans flash.
//
// ui_wait s'en occupe : une app n'a rien à faire. Une app qui lit le tactile elle-même (les notes) appelle
// sleep_activity à chaque geste, attend au plus sleep_wait_ms, et appelle sleep_check à chaque tour.
//
// Le délai : « sleep_after » dans data/system/settings.json, en secondes (300 au départ, 0 : jamais) ;
// la variable SLEEP_AFTER le remplace (pour essayer : SLEEP_AFTER=10). Pas de veille automatique tant
// qu'une session ssh est ouverte (le bouton de marche, si).
#pragma once
#include "ui.h"

// Un geste de l'utilisateur (le doigt, un bouton) : le compte à rebours repart.
void sleep_activity(void);

// Les millisecondes avant la veille automatique (0 : maintenant, -1 : jamais).
long sleep_wait_ms(void);

// Le bouton de marche a été enfoncé, ou le délai est passé : la veille, jusqu'au réveil. 1 si elle a eu lieu
// (l'écran est revenu comme avant ; les gestes faits pendant la veille sont jetés).
int sleep_check(void);

// Le délai choisi, en secondes (0 : jamais), et le changer (Settings → Sleep).
int sleep_after(void);
void sleep_set_after(int seconds);

// La veille, tout de suite. why : pour le journal (« power button », « idle »).
void sleep_now(const char *why);

// La veille éveillée (comme un téléphone qui joue de la musique) : tant que active() rend 1 (un livre audio
// joue), le bouton de marche ne suspend pas la liseuse et ne coupe rien. La lumière s'éteint, l'écran de veille
// montre l'heure et le widget de l'app (draw, dans r) ; un toucher dedans va à tap (il se redessine après),
// tick est appelé deux fois par seconde (la piste suivante), woke au réveil (l'app redessine son écran, en
// mémoire). Le bouton de marche réveille ; 5 minutes sans son (en pause) : la vraie veille.
// NULL : pas de widget (l'app sort de son lecteur). sleep_set_widget rend celui d'avant.
struct sleep_widget {
    int (*active)(void);
    void (*draw)(struct ui_rect r);
    void (*tap)(int x, int y);
    void (*tick)(void);
    void (*woke)(void);
};
const struct sleep_widget *sleep_set_widget(const struct sleep_widget *w);
// 1 pendant la veille éveillée.
int sleep_awake(void);
