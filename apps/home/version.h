// La version de kobo-os et ses mises à jour, dans Settings : une ligne (la version, « Up to date », « Ready to
// install »…) et sa fenêtre : ce qui change, Check now ou Install, et le retour à la version d'avant.
// Le travail est fait à part par bin/update (apps/update), et l'installation par boot.sh au démarrage.
#pragma once
#include <stddef.h>

#include "ui.h"

// La valeur de la ligne de Settings.
void version_text(char *out, size_t size);
// La fenêtre ; l'écran dessous est remis. Installer ou revenir en arrière quitte l'accueil : la liseuse redémarre.
enum {
    VERSION_SETTINGS, // depuis Settings : Go back to… (s'il y a une version d'avant), Check now ou Install
    VERSION_OFFER,    // depuis l'accueil (update_row.h) : Later, Install
};
void version_window(int kind);

// Une fois l'accueil à l'écran : start.sh sait qu'une version tout juste installée marche. Et si boot.sh a dû
// remettre la version d'avant, on le dit.
void version_started(void);
// À chaque tour de l'accueil : lance une recherche par heure, en fond, quand le wifi est là (dans la minute s'il revient)
// (sauf une version dev, ou "update_check": false dans data/system/settings.json).
void version_tick(void);
