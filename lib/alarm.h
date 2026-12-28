// Ce qui sonne : la minuterie (lib/countdown.h) et les rappels du calendrier (lib/events.h).
//   ui_wait ouvre la fenêtre (alarm_ring), dans toutes les apps ; lib/power réveille la liseuse à l'heure.
#pragma once

// Les millisecondes avant ce qui sonne en premier, au plus un jour (0 : maintenant). -1 : rien.
long alarm_left_ms(void);

// Fait sonner ce qui est à l'heure. Rend 1 si quelque chose a sonné.
int alarm_ring(void);

// La fenêtre : un titre, une ligne, « snooze » à gauche et Stop à droite, jusqu'à un des deux ; la lumière qui clignote
// doucement une minute au plus, des bips dans le casque Bluetooth si rien d'autre ne joue. Rend 1 pour snooze, 0 pour Stop.
int alarm_window(const char *title, const char *text, const char *snooze);
