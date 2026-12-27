// Le lecteur : vertical (webtoon, manhwa) ou horizontal (une page par écran).
//
// Seuls les boutons de page tournent les pages ; l'écran tactile sert au reste.
// Vertical : les images du chapitre bout à bout, à la largeur de l'écran. Un bouton de page avance (ou
// recule) d'un bloc (~60 % de l'écran), dès l'appui ; on coupe aux endroits calmes (voir strip.h).
// Horizontal : une page par écran, entière (Fit page). Le bouton avant : la suivante, arrière : la
// précédente. En Fill width, la page prend toute la largeur : les boutons la parcourent d'abord
// écran par écran (coupé là où c'est calme), puis passent à la page d'à côté.
// Vertical en Fit page : les images plus étroites que l'écran gardent leur taille, centrées.
// L'ajustement se choisit dans le menu et se garde par série.
// Dans les deux : un appui long ouvre le menu (lib/reader_menu.h) ; un double toucher zoome autour du doigt
// (50 % par défaut, réglable dans le menu), repris des images d'origine, pour lire les bulles ; un
// glissé déplace alors la vue, un bouton de page dézoome et tourne, un autre double toucher dézoome.
// Chaque écran s'affiche sans flash, avec l'affichage choisi dans le centre de contrôle (lib/display.h :
// Fast ou Best).
// Au bout d'un chapitre, on passe au suivant ; la progression est enregistrée, les chapitres
// finis sont marqués lus. Les pages qui viennent (et le début du chapitre suivant) sont
// téléchargées et décodées pendant qu'on lit.
#pragma once
#include "library.h"
#include "source.h"

// Lit la série e de la source src, au chapitre index de chapters, à partir de la page page
// (-1 : la dernière) et, en vertical, de position (en millièmes de la hauteur de cette page).
// Rend quand on revient à la série (le bouton « Series » du menu) : l'écran est à redessiner.
// Le texte du bouton de retour du menu (« Series » si NULL) : « Files » quand l'app Files a ouvert le chapitre.
extern const char *reader_back_label;

void reader_run(const struct source *src, struct entry *e, struct chapters *chapters, int index, int page,
                int position);
