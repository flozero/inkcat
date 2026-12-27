// Le lecteur : une page par écran, les boutons de page la tournent, un appui long ouvre le menu
// (lib/reader_menu), un double toucher zoome. Surligner, les notes, la table des matières.
#pragma once
#include "store.h"

// Les tailles de texte (en points) et les interlignes, pour le menu.
#define TEXT_SIZES 7
#define SPACINGS 3
#define SIZE_DEFAULT 3
#define SPACING_DEFAULT 1

// Le texte du bouton de retour du menu (« Book », la page du livre, si NULL) : « Files » quand l'app Files a ouvert le livre.
extern const char *reader_back_label;

// Lit le livre (déjà ouvert : doc_open). Revient quand on le quitte.
void reader_run(struct book *b);
