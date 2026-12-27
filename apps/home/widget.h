// La météo de l'accueil, en haut, sur deux lignes : l'icône, la température, le temps en mots, puis le max
// et le min du jour, et la ville (et l'âge des données si elles ont plus d'une heure). Les données de l'app
// Météo (lib/weather.h), mises à jour en fond quand elles sont vieilles : l'accueil ne les attend jamais.
// La toucher ouvre une petite fenêtre : la ville, °C / °F, « Open Weather ».
#pragma once
#include "ui.h"

#define WIDGET_HEIGHT 112

struct ui_rect widget_rect(void);

// Relit les données gardées et lance la mise à jour si elles sont vieilles.
void widget_load(void);
// Dessine la météo (en mémoire).
void widget_draw(void);

// À chaque tour de l'accueil : une mise à jour finie (dessinée et affichée), ou l'âge qui change.
// Rend le délai conseillé avant le prochain tour (ms), au plus max.
int widget_tick(int max);

// La fenêtre (un toucher sur la météo). Rend 1 si « Open Weather » est choisi (l'appelant lance l'app),
// 0 sinon ; l'écran est remis (ou redessiné) par la fenêtre.
int widget_panel(void (*redraw)(void));
