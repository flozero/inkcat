// Le moteur : un MP3 décodé ici (minimp3), le son brut envoyé à gst-launch-1.0 par un tube, qui le donne
// au casque ou à l'enceinte Bluetooth (mtkbtmwrpcaudiosink, comme Nickel). Il tourne dans
// son propre fil ; pause = on l'arrête, reprendre = on le relance à la position gardée.
#pragma once

// La durée d'un MP3 en millisecondes (les en-têtes seulement : rapide), -1 s'il ne se lit pas.
long player_duration(const char *path);

// Joue path à partir de position_ms, à la vitesse speed (1 : normale, 1.5 : une fois et demie plus vite).
// 0 si c'est parti.
int player_start(const char *path, long position_ms, double speed);
// Arrête (attend la fin du fil). Rend la position jouée.
long player_stop(void);
// La position jouée (ms), dans le fichier en cours.
long player_position(void);
int player_playing(void);  // 1 : le son part
int player_finished(void); // 1 : la fin du fichier est jouée (le fil s'est arrêté seul)
int player_failed(void);   // 1 : la sortie a lâché (le casque parti, la veille)
