// La barre de boutons de la page d'un livre (Books) ou d'un livre audio (Audiobooks) : ▶ (lire, écouter),
// « Save to the cloud », la corbeille.
#pragma once

enum { MEDIA_BAR_NOTHING, MEDIA_BAR_PLAY, MEDIA_BAR_CLOUD, MEDIA_BAR_DELETE };

// En haut à y, sur toute la largeur, haute de UI_BUTTON_HEIGHT. play : le texte à côté de ▶.
void media_bar(int y, const char *play);
// Le bouton touché en (x, y) dans la barre posée à top.
int media_bar_hit(int top, int x, int y);
