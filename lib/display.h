// L'affichage de tous les écrans (les menus, les mangas, les livres, les fichiers, l'accueil…) : les 16 gris de l'écran, sans
// trame, en un seul passage, avec nos séquences (lib/waveform.h). Chaque point est suivi et poussé droit à sa couleur.
// Sans flash, presque sans traces. Une page du lecteur a un second passage, qui corrige (display_show_page).
// La couleur (le centre de contrôle, lib/panels.h ; gardée dans data/system/settings.json) : Auto (chaque image, selon sa part de pixels colorés), Black & white (toujours en gris, à la
// pleine définition de l'écran : 300 ppp) ou Colour (toujours). Devant chaque point de l'écran, un filtre rouge,
// vert ou bleu : en couleur, on écrit dans chaque point la valeur de sa composante.
// L'encre du stylo garde son propre affichage (lib/pen_ink.h).
#pragma once

enum { DISPLAY_AUTO, DISPLAY_GREY, DISPLAY_COLOUR, DISPLAY_COLOURS };
extern const char *const display_colour_names[DISPLAY_COLOURS]; // « Auto », « Black & white », « Colour »

// Le réglage, relu si le fichier a changé (une autre app a pu le changer). Auto au départ.
int display_colour(void);
void display_set_colour(int colour);

// Prépare pour l'écran une image déjà dessinée dans screen.pixels (une page, une couverture), une seule fois (elle ne
// serait pas reprise à l'identique). Ce qui est en noir et blanc pur (le texte, les cadres) ne change pas.
void display_prepare(int x, int y, int width, int height);

// Pareil, pour un écran préparé d'avance : s'arrête dès que stop() rend 1 (un geste attend). 0 si c'est fait,
// -1 si arrêté (l'image est alors à redessiner).
int display_prepare_until(int x, int y, int width, int height, int (*stop)(void));

// 1 si la dernière image préparée l'a été en couleur.
int display_prepared_colour(void);

// La trame (la fraction d'une poussée, donnée à une part des points) suit le contenu, décalé de rows lignes (une bande qu'on
// fait défiler : sa position). Ainsi un point de l'écran n'a pas toujours le même seuil. 0 : fixe. Avant display_plan.
void display_set_phase(int rows);

// 1 : l'écran qu'on va montrer (ou dont on fait le plan) est préparé en couleur. Le noir y prend une poussée plus longue :
// trois points voisins y viennent de trois gris. Avant display_plan et display_show_page. 0 au départ.
void display_set_colours(int coloured);

// Les poussées d'un écran qu'on montrera plus tard (le lecteur, les écrans d'après), choisies
// d'avance depuis l'écran et la charge de maintenant ; un plan par écran. display_plan le fait pour tout
// screen.pixels (déjà préparé) : 0 si c'est fait, -1 sinon (un état inconnu, ou stop() a rendu 1 ;
// stop peut être NULL). Un affichage, et le plan ne vaut plus : à refaire.
struct display_plan;
struct display_plan *display_plan_new(void);
void display_plan_free(struct display_plan *plan);
int display_plan(struct display_plan *plan, int (*stop)(void));
// 1 si ce plan part bien de l'écran affiché maintenant (rien n'a été affiché depuis).
int display_plan_ready(const struct display_plan *plan);

// Affiche cette zone de l'écran. Rend tout de suite ; l'affichage suivant attend lui-même l'encre du
// précédent : on peut préparer la suite pendant qu'elle bouge.
void display_show(int x, int y, int width, int height);

// Une page (tout l'écran), avec ce plan s'il vaut encore pour cette image. Rend tout de suite ; puis un second passage, sans
// flash, corrige ce qui en reste à corriger : ui_wait l'appelle à son heure. Un travail de fond l'appelle aussi
// (screen.pixels peut alors être une autre image), et fait les plans des écrans d'après seulement ensuite.
void display_show_page(const struct display_plan *plan);
// 1 s'il est encore attendu ; le temps avant lui (ms ; 0 : maintenant, -1 : aucun) ; le faire, s'il est l'heure (stop : un
// geste attend, il est remis à plus tard ; peut être NULL).
int display_settling(void);
long display_settle_wait_ms(void);
void display_settle(int (*stop)(void));

// Un écran qui en remplace un autre (lib/ui le choisit pour une grande zone) : sans flash, et presque sans la
// trace de l'écran d'avant (GLR16, voir display.c). Avec beaucoup de gris, avant ou après (une page, une image) :
// comme display_show. Rend tout de suite.
void display_show_screen(int x, int y, int width, int height);

// Tout l'écran au propre (l'ouverture d'une app, le retour d'une autre) : display_show_screen.
void display_clean(void);

// Le réveil : tout l'écran, sans trace de l'écran de veille, resté longtemps. Deux flashs.
void display_refresh(void);

// La mise en veille : la vidange de la charge (display.c) si elle la demande, l'écran au noir puis au blanc, enfin
// l'image ; sinon un flash. stop (ui_pressed) : un geste l'arrête entre deux tours, l'image vient tout de suite.
void display_rest(int (*stop)(void));

// Le démarrage (l'accueil) : la vidange (display.c), toujours : le flash passe par le noir, où les points
// chargés vers le blanc prennent leurs courses noires en plus, invisibles ; s'il y en a de chargés vers le noir,
// par le blanc, où ils prennent leurs courses blanches ; puis l'image, deux fois. 1,2 à ~4 s.
void display_boot(void);

// Tout l'écran avec un flash (GC16, ~450 ms), qui efface toutes les traces : une app qui s'ouvre, le retour à
// l'accueil, un nouveau chapitre, « Rafraîchir ». Il ne change pas la charge (lib/waveform.h) ;
// après des pages sombres, il la rend d'abord (repay, display.c : ~1 s de plus).
void display_flash(void);

// Rend la charge des points blancs et noirs de l'écran affiché, par des trames de plus du côté où ils sont déjà : rien
// ne se voit. Pour un écran presque blanc qui reste un moment (la fin d'un chapitre) : le flash d'après n'a plus à la rendre
// (~1,2 s). stop l'arrête entre deux passages (~0,2 s). Rend 1 si c'est fini, 0 si stop l'a arrêté.
int display_repay(int (*stop)(void));

// Attend la fin du dernier affichage.
void display_wait(void);

// Un autre processus a dessiné (l'accueil, au retour d'une app) : l'état des points sera relu.
void display_forget(void);

// Garde la charge des points (data/system/charge). Fait aussi à la sortie de l'app.
void display_save(void);
