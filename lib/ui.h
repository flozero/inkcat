// L'apparence commune des apps : noir sur blanc, Noto Sans, beaucoup d'espace.
//
// Tout est dessiné en noir et blanc pur (texte net, sans gris). ui_show affiche une zone avec l'affichage
// lib/display.h, ui_show_fast en DU pour un retour
// immédiat sous le doigt, ui_show_open tout l'écran avec un flash : pour le premier dessin d'une app.
// On dessine en mémoire (rien ne bouge), puis on affiche la zone qui a changé. Une image (une page, une
// couverture) se prépare d'abord pour l'affichage choisi : display_prepare.
//
// Une app type :
//   if (ui_open() < 0) return 1;
//   ui_clear(); ui_title_bar("Météo", NULL); ...; ui_show_open();
//   for (;;) {
//       struct ui_event e;
//       ui_wait(&e, -1);
//       if (e.type == UI_TAP && ui_title_bar_hit(e.x, e.y) == UI_BACK) return 0; // retour à l'accueil
//       ...
//   }
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "screen.h"

// Les mesures communes, en pixels (l'écran : 1264 × 1680, 300 points par pouce : 1 mm ≈ 11,8 pixels).
// Une seule échelle pour toutes les apps : les éléments d'une même sorte ont partout la même taille.
#define UI_MARGIN 64         // les bords de l'écran (5,4 mm) : le texte, les icônes et les listes s'alignent dessus
#define UI_GAP 32            // entre deux éléments, et sous la barre de titre (2,7 mm)
#define UI_PAD 48            // l'intérieur d'une fenêtre, d'un menu ou d'un panneau (4 mm)
#define UI_TOUCH 104         // la zone minimale d'un toucher (8,8 mm), même autour d'une petite icône
#define UI_ICON 48           // une icône de barre (retour, filtres, barre d'état, outils) : 4 mm de côté
#define UI_STROKE 4          // le trait des icônes, des bordures et des séparateurs épais (0,34 mm)
#define UI_HAIRLINE 2        // le trait fin entre deux lignes d'une liste
#define UI_RADIUS 20         // l'arrondi des boutons, des fenêtres et des menus
#define UI_STATUS_HEIGHT UI_TOUCH // la barre d'état, tout en haut
#define UI_TITLE_HEIGHT 112  // la barre de titre, sous la barre d'état
#define UI_BAR_HEIGHT (UI_STATUS_HEIGHT + UI_TITLE_HEIGHT) // les deux : le contenu commence UI_GAP dessous
#define UI_BUTTON_HEIGHT UI_TOUCH // tous les boutons
#define UI_ROW_HEIGHT 136    // une ligne de liste avec titre et sous-titre (11,5 mm)
#define UI_ROW_SMALL UI_TOUCH // une ligne de liste ou de menu d'une seule ligne de texte
#define UI_SLIDER_HEIGHT UI_TOUCH
// Les tailles de texte (hauteur de la ligne) : trois en tout.
#define UI_TEXT_TITLE 48
#define UI_TEXT 40
#define UI_TEXT_SMALL 32

struct ui_rect {
    int x, y, w, h;
};
int ui_inside(struct ui_rect r, int x, int y);
// Le rectangle r rétréci de d pixels de chaque côté.
struct ui_rect ui_inset(struct ui_rect r, int d);
// La plus petite zone qui contient a et b ; une zone vide (w ou h ≤ 0) ne compte pas.
struct ui_rect ui_union(struct ui_rect a, struct ui_rect b);
// 1 si a et b se chevauchent.
int ui_overlap(struct ui_rect a, struct ui_rect b);
// r, coupé aux bords de l'écran.
struct ui_rect ui_clip(struct ui_rect r);

// Ouvre l'écran, le tactile, les boutons et les polices (normale et grasse). 0 si ok, -1 sinon.
int ui_open(void);

// ---------------------------------------------------------------------------
// Affichage : rien ne bouge à l'écran avant ces appels
// ---------------------------------------------------------------------------

// Trois façons d'afficher :
//   ui_show       un écran ou un contenu qui change (ouvrir un écran, la page suivante d'une
//                 grille, fermer une fenêtre) : l'affichage choisi (display_show), sans flash ;
//   ui_show_fast  un retour immédiat (un bouton enfoncé, un curseur qui suit le doigt, les touches
//                 du clavier) : DU, ~260 ms, laisse des traces ; une fois le geste fini, réafficher
//                 la zone avec ui_show ;
//   ui_show_open  l'ouverture d'une app, et l'écran qui revient d'une autre app (l'accueil) : tout
//                 l'écran avec un flash, voulu ; le lecteur fermé aussi ;
//   ui_show_clean tout l'écran au propre, sans flash (display_clean).
//                 « Rafraîchir », dans la barre d'état, fait un flash (display_flash).
void ui_show(struct ui_rect r);
void ui_show_fast(struct ui_rect r);
void ui_show_open(void);
void ui_show_clean(void);
void ui_show_wait(void);        // attend que le dernier affichage soit fini
// Garde les pixels d'une zone (une copie, à libérer avec free) pour la remettre plus tard,
// par exemple sous une fenêtre qui s'ouvre puis se ferme. ui_restore ne libère pas la copie.
uint32_t *ui_save(struct ui_rect r);
void ui_restore(struct ui_rect r, const uint32_t *copy);

// ---------------------------------------------------------------------------
// Dessin (en mémoire). Couleurs : BLACK ou WHITE (screen.h).
// ---------------------------------------------------------------------------

void ui_clear(void); // tout en blanc
void ui_fill(struct ui_rect r, uint32_t color);
void ui_frame(struct ui_rect r, int thickness, uint32_t color);           // le contour
void ui_fill_round(struct ui_rect r, int radius, uint32_t color);         // coins arrondis
void ui_frame_round(struct ui_rect r, int radius, int thickness, uint32_t color);
void ui_invert_round(struct ui_rect r, int radius); // le noir en blanc et le blanc en noir
void ui_line(int x0, int y0, int x1, int y1, int thickness, uint32_t color); // bouts arrondis
// Un cercle de centre (cx, cy) : thickness 0 = plein, sinon le contour de cette épaisseur.
void ui_circle(int cx, int cy, int radius, int thickness, uint32_t color);
// Un bout de cercle, de l'angle from à to en degrés (0 = à droite, 90 = en haut, sens inverse des aiguilles).
void ui_arc(int cx, int cy, int radius, int thickness, int from, int to, uint32_t color);
// Un polygone plein : points = x0, y0, x1, y1… (count points).
void ui_polygon(const int *points, int count, uint32_t color);

// ---------------------------------------------------------------------------
// Texte (UTF-8). (x, y) : le coin haut gauche de la ligne, haute de size pixels.
// ---------------------------------------------------------------------------

void ui_text(int x, int y, const char *text, int size, int bold, uint32_t color);
int ui_text_width(const char *text, int size, int bold);
// Centré dans r (les deux sens).
void ui_text_center(struct ui_rect r, const char *text, int size, int bold, uint32_t color);
// Coupé avec « … » s'il dépasse width.
void ui_text_fit(int x, int y, int width, const char *text, int size, int bold, uint32_t color);
// Sur plusieurs lignes dans r (coupées aux espaces et aux retours à la ligne), au plus
// max_lines (0 : autant que r en contient), « … » à la fin si tout ne tient pas.
// Une ligne fait size + size / 3 pixels de haut. Rend la hauteur utilisée.
int ui_text_wrap(struct ui_rect r, const char *text, int size, int bold, int max_lines, uint32_t color);

// ---------------------------------------------------------------------------
// Composants
// ---------------------------------------------------------------------------

// Le doigt posé : ce qu'il touche passe tout de suite en noir (en négatif), et revient quand il se lève. ui_wait s'en
// occupe pour tout ce qui a été déclaré en le dessinant : ui_button, ui_option, ui_row, ui_continue, la barre de
// titre et le pager le font seuls ; une app déclare ce qu'elle dessine elle-même, après l'avoir dessiné.
// Un ui_fill par-dessus, ui_clear ou une fenêtre l'enlèvent ; ui_restore le remet.
//   ui_pressable        r passe en noir, coins arrondis de radius
//   ui_pressable_as     le doigt dans touch, shown passe en noir
//   ui_pressable_row    une ligne de liste (un peu plus large que son texte)
//   ui_pressable_cover  une image : un cadre noir autour, le doigt dans touch
//   ui_pressable_none   plus rien (ui_clear et ui_status_bar_off le font)
void ui_pressable(struct ui_rect r, int radius);
void ui_pressable_as(struct ui_rect touch, struct ui_rect shown, int radius);
void ui_pressable_row(struct ui_rect r);
void ui_pressable_cover(struct ui_rect touch, struct ui_rect cover);
void ui_pressable_none(void);

// La barre d'état, tout en haut de chaque écran (lib/status_bar.h) : l'heure (clock 1), le centre de
// contrôle, le wifi, rafraîchir, la batterie. Dessinée par ui_title_bar ; seule : ui_status_bar
// (l'accueil, sans l'heure ; les lecteurs, quand leur menu s'ouvre). Tant qu'elle est là, ui_wait
// s'occupe de ses touchers (les fenêtres s'ouvrent dessous). ui_clear l'enlève ; un écran qui
// la recouvre sans ui_clear (une page de lecteur) appelle ui_status_bar_off.
void ui_status_bar(int clock);
void ui_status_bar_off(void);
// La maison de la barre d'état : revenir à l'accueil. Dans une app : exit(UI_EXIT_HOME) (atexit garde ce
// qu'il faut : la progression, la charge des points) ; dans l'accueil : ui_wait rend UI_HOME.
// ui_app_ended : après une app lancée (status de waitpid) ; si elle est sortie ainsi, on la suit.
#define UI_EXIT_HOME 42
void ui_go_home(void);
void ui_app_ended(int status);
struct ui_rect ui_status_rect(void); // sa zone : 0, 0, la largeur, UI_STATUS_HEIGHT

// La barre de titre, sous la barre d'état : une flèche retour à gauche, le titre, une action à droite (ou NULL).
// ui_title_bar_hit : UI_BACK, UI_ACTION ou 0 pour un toucher en (x, y).
// ui_title_bar_filter : la même, avec l'icône des filtres (un entonnoir) à gauche de l'action ;
// ui_title_bar_hit rend alors UI_FILTER dessus (ouvrir ui_filter_menu).
enum { UI_BACK = 1, UI_ACTION = 2, UI_FILTER = 3 };
void ui_title_bar(const char *title, const char *action);
void ui_title_bar_filter(const char *title, const char *action);
int ui_title_bar_hit(int x, int y);
// L'icône des filtres seule (l'entonnoir, UI_ICON de côté), centrée en (cx, cy) : pour une barre d'outils.
void ui_filter_icon(int cx, int cy, uint32_t ink);
#define UI_BAR_RECT ((struct ui_rect){0, 0, screen.width, UI_BAR_HEIGHT}) // les deux barres
#define UI_BACK_WIDTH (UI_MARGIN + UI_ICON) // la zone de la flèche retour ; le titre commence là
// La flèche retour seule (‹, UI_ICON de haut), centrée en (cx, cy) : pour une barre d'outils.
void ui_back_icon(int cx, int cy, uint32_t ink);
// Une coche (✓, UI_ICON de large), centrée en (cx, cy) : le choix actuel d'un menu ou d'une liste.
void ui_check(int cx, int cy, uint32_t ink);

// Les fenêtres : toutes comme celles de la barre d'état (centre de contrôle, wifi) : blanches, bordées
// de noir, arrondies, une ombre noire de UI_SHADOW, UI_PAD à l'intérieur, un titre en gras en haut.
// ui_modal : l'ombre en bas à droite (une fenêtre sous la barre ou au milieu de l'écran) ;
// ui_modal_bottom : en haut à droite (une fenêtre posée en bas : clavier, pavé, menu du lecteur).
// Les deux dessinent le fond (en mémoire) et rendent la zone touchée (r et son ombre), à garder et afficher.
#define UI_SHADOW 10
#define UI_MODAL_SIDE 32 // l'écart entre une fenêtre et les bords de l'écran
#define UI_MODAL_WIDTH (screen.width - 2 * UI_MODAL_SIDE - UI_SHADOW) // une fenêtre de toute la largeur
struct ui_rect ui_modal(struct ui_rect r);
struct ui_rect ui_modal_bottom(struct ui_rect r);
// Une fenêtre de toute la largeur, haute de height, posée en bas de l'écran (son ombre comprise).
struct ui_rect ui_modal_bottom_rect(int height);
// Le titre de la fenêtre r (UI_TEXT_TITLE, gras) et un sous-titre (ou NULL) dessous, en haut à
// UI_PAD des bords ; right : la place à garder à droite (un « Cancel »). Rend le bas de l'en-tête.
int ui_modal_header(struct ui_rect r, const char *title, const char *subtitle, int right);

// Les styles d'un bouton.
enum {
    UI_PLAIN,    // blanc, bordé de noir
    UI_FILLED,   // noir, texte blanc (l'action principale, ou un bouton choisi)
    UI_PRESSED,  // comme UI_FILLED, sans réagir au doigt : ce qui vient d'être touché
    UI_DISABLED, // bordure en pointillés : pas encore disponible
};
void ui_button(struct ui_rect r, const char *label, int style);
// Le bouton principal d'une page (UI_FILLED) : ▶ et label.
void ui_play_button(struct ui_rect r, const char *label);

// Une ligne de liste : titre (gras), sous-titre (ou NULL), un trait en bas et une flèche à droite.
void ui_row(struct ui_rect r, const char *title, const char *subtitle);
// La flèche › au bout à droite de r : cette ligne ouvre quelque chose.
void ui_chevron(struct ui_rect r);

// « Continue » en haut d'une bibliothèque : une petite couverture à gauche (à dessiner par l'appelant
// dans la zone rendue, en 2:3), « Continue reading », le titre en gras, une ligne de détail (le chapitre,
// la progression), une flèche › à droite, un trait fin dessous. r : UI_CONTINUE_HEIGHT de haut.
#define UI_CONTINUE_HEIGHT 160
struct ui_rect ui_continue(struct ui_rect r, const char *title, const char *detail);

// Un curseur horizontal, de 0 à max. r : sa zone (UI_SLIDER_HEIGHT de haut conseillé).
// ui_slider_value : la valeur sous le doigt en x (pour suivre le doigt qui glisse).
void ui_slider(struct ui_rect r, int value, int max);
int ui_slider_value(struct ui_rect r, int max, int x);

// Une jauge (la place prise) : une barre arrondie, remplie en noir à hauteur de part (de 0 à 1).
#define UI_GAUGE_HEIGHT 28
void ui_gauge(int x, int y, int w, double part);

// Un interrupteur (on : 1 ou 0), dessiné au bout à droite de r et centré en hauteur.
void ui_toggle(struct ui_rect r, int on);

// Une option d'une ligne de choix (« Auto », « Colour ») : son texte en gras, sur fond noir arrondi si c'est le
// choix actuel ; en plus petit s'il ne tient pas. text NULL : le fond seul (l'appelant dessine dessus).
void ui_option(struct ui_rect r, const char *text, int chosen);

// La couleur du texte ou d'une icône sur un bouton de ce style : noir, ou blanc sur UI_FILLED / UI_PRESSED.
uint32_t ui_ink(int style);

// Les filtres, les mêmes dans toutes les apps : l'icône de la barre de titre ouvre ce menu, sous
// la barre à droite, avec des groupes d'options (« List » : Popular, Latest…), le choix actuel coché.
// Toucher une option la choisit (groups[g].current) et ferme le menu : rend 1 si un choix a changé,
// 0 sinon (un toucher à côté ferme aussi). L'écran dessous est remis comme avant.
#define UI_FILTER_OPTIONS 8
struct ui_filter {
    const char *title;                          // le nom du groupe
    const char *options[UI_FILTER_OPTIONS];     // les options (NULL après la dernière)
    int current;                                // l'option choisie
};
int ui_filter_menu(struct ui_filter *groups, int count);

// Le clavier, QWERTY ou AZERTY selon la langue (ui_keyboard.c), en bas de l'écran, avec la question prompt et le texte à modifier.
// text : le texte de départ, remplacé par ce qui est tapé (size octets au plus).
// 1 si validé (OK), 0 si annulé. L'écran sous le clavier est remis comme avant.
int ui_keyboard(const char *prompt, char *text, size_t size);

// Le pavé numérique, en bas de l'écran (grandes touches : 0 à 9, effacer, Go ; Cancel en haut),
// avec la question prompt et le nombre à modifier (text, size octets au plus, des chiffres).
// 1 si validé (Go), 0 si annulé. L'écran dessous est remis comme avant.
int ui_number_pad(const char *prompt, char *text, size_t size);

// Un court message en bas de l'écran (« Chargement… »), affiché tout de suite.
// ui_message_hide le retire (l'écran dessous est remis comme avant).
void ui_message(const char *text);
void ui_message_hide(void);
// Le message, montré ms millisecondes puis retiré.
void ui_say(const char *text, int ms);

// Une question avec deux réponses, au milieu de l'écran : 1 pour yes, 0 pour no (ou un toucher à côté).
int ui_confirm(const char *question, const char *yes, const char *no);
// Pareil, avec une explication (text, sur plusieurs lignes) sous la question.
int ui_confirm_text(const char *question, const char *text, const char *yes, const char *no);

// ---------------------------------------------------------------------------
// Le doigt et les boutons : des gestes (ui_input.c)
// ---------------------------------------------------------------------------

enum {
    UI_TIMEOUT,    // rien pendant timeout_ms
    UI_DOWN,       // le doigt se pose en (x, y)
    UI_MOVE,       // il glisse, maintenant en (x, y)
    UI_TAP,        // il se lève, après un toucher court sans bouger
    UI_LONG_PRESS, // il est resté posé sans bouger (UI_LONG_PRESS_MS) ; le lever donnera UI_UP
    UI_SWIPE,      // il se lève après avoir glissé d'au moins UI_SWIPE_DISTANCE : direction
    UI_UP,         // il se lève, sans être un des trois cas au-dessus
    UI_BUTTON,     // un bouton de page : button (BUTTON_FORWARD ou BUTTON_BACK), down (1 ou 0)
    UI_DOUBLE_TAP, // un deuxième toucher court au même endroit, juste après un UI_TAP (voir ui_double_tap)
    UI_PEN,        // ce que le crochet du stylet demande (ui_pen_hook) : button, la valeur qu'il a rendue
    UI_HOME,       // dans l'accueil : la maison de la barre d'état, revenir à son premier écran
};
enum { UI_SWIPE_LEFT, UI_SWIPE_RIGHT, UI_SWIPE_UP, UI_SWIPE_DOWN };
#define UI_LONG_PRESS_MS 600
#define UI_SWIPE_DISTANCE 120
#define UI_TAP_SLOP 40 // un doigt qui bouge moins que ça est immobile
#define UI_DOUBLE_TAP_MS 250   // le deuxième toucher se pose au plus tard 250 ms après le lever du premier
#define UI_DOUBLE_TAP_SLOP 100 // et à moins de 100 pixels

struct ui_event {
    int type;             // UI_...
    int x, y;             // où est le doigt
    int start_x, start_y; // où il s'est posé
    int direction;        // UI_SWIPE : UI_SWIPE_...
    int button, down;     // UI_BUTTON
    long time_ms;         // quand (now_ms(), lib/timing.h)
};

// Le double toucher (1 : oui, 0 : non, au départ). Le premier toucher arrive tout de suite en UI_TAP
// (sans attente), le deuxième en UI_DOUBLE_TAP au lieu d'un UI_TAP. Pour un écran où un toucher seul
// ne fait rien (le lecteur : zoomer) ; à couper dans un menu ou un clavier, où l'on touche vite.
void ui_double_tap(int on);

// Le crochet du stylet (NULL : aucun, au départ) : appelé avec chaque état lu du tactile (lib/touch.h), stylet
// ou doigt, avant d'en faire des gestes. Il rend 0 : l'état fait des gestes comme d'habitude ; 1 : il s'en
// occupe (pas de geste) ; plus de 1 : il s'en occupe, et ui_wait rend un UI_PEN avec cette valeur dans button.
// Pour une app qui lit le bouton du stylet ou écrit à l'encre (le lecteur de livres).
struct finger;
void ui_pen_hook(int (*hook)(const struct finger *f));

// Attend le prochain geste, au plus timeout_ms (-1 : sans limite). Rend e->type.
int ui_wait(struct ui_event *e, int timeout_ms);

// 1 si un geste ou un bouton attend d'être lu (sans attendre) : pour arrêter un travail de fond.
int ui_pending(void);

// 1 si un bouton de page vient d'être appuyé ou un doigt posé (lus, gardés pour ui_wait) : pour arrêter un long
// travail de l'écran (la vidange). Pas un lever, ni le bouton de marche.
int ui_pressed(void);

// Jette les touchers et appuis en attente (par exemple, faits pendant qu'une autre app tournait).
void ui_flush_input(void);

// ---------------------------------------------------------------------------
// Les pages d'une liste ou d'une grille, les mêmes dans toutes les apps
// ---------------------------------------------------------------------------

// En bas de l'écran : « Previous » à gauche, « 2 / 5 » au milieu, « Next » à droite (chacun
// seulement s'il y a une page avant ou après) ; rien s'il n'y a qu'une page. Le contenu s'arrête
// au-dessus de UI_PAGER_HEIGHT. pages 0 : le nombre est inconnu (« Page 3 », more : une suivante).
#define UI_PAGER_HEIGHT (UI_GAP + UI_BUTTON_HEIGHT + UI_GAP)
struct ui_rect ui_pager_rect(void);
void ui_pager(int page, int pages, int more);
// Ce geste tourne-t-il la page ? +1 (la suivante), -1 (la précédente), 0 (non) : Previous et Next
// (ceux du dernier ui_pager) et les boutons de page. Seuls les boutons tournent les pages : un geste
// sur l'écran (glissé, toucher) ne le fait jamais, dans aucune app.
// À l'appelant de vérifier que la page existe.
int ui_pager_turn(const struct ui_event *e);
