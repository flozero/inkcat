// Ce que la barre d'état et l'accueil montrent de la liseuse : l'heure, la batterie, le wifi, l'éclairage.
#pragma once
#include <stddef.h>

// Un jour : « Saturday, December 19 » (full), ou « Saturday ». month : 1 à 12.
void status_day(int year, int month, int day, int full, char *out, size_t size);

// La date et l'heure : « Saturday, December 19 » et « 16:47 » (ou « 4:47 PM », lib/clock.h).
void status_date(char *date, int date_size, char *clock, int clock_size);
// Les millisecondes jusqu'à la prochaine minute (pour mettre l'horloge à jour).
int status_ms_to_next_minute(void);

// La batterie : le niveau (0 à 100, -1 si inconnu), et 1 si le chargeur est branché.
int status_battery(void);
int status_charging(void);

// Le wifi : 0 coupé (ou pas connecté), 1 à 3 la force du signal.
int status_wifi(void);

// L'éclairage : la luminosité (0 à 100, 0 = éteint) et la chaleur (0 froid à light_warmth_max() chaud).
int light_brightness(void);
void light_set_brightness(int value);
int light_warmth(void);
int light_warmth_max(void);
void light_set_warmth(int value);
// Garde la luminosité et la chaleur dans les réglages partagés (lib/settings) : start.sh les remet au démarrage.
void light_save(void);
// La chaleur auto (réglage « auto_warmth », éteint par défaut) : froide le jour, de plus en plus chaude de 18 h
// à 22 h, chaude la nuit, de nouveau froide entre 6 h et 7 h. light_auto_tick : appelé par ui_wait à chaque
// tour, il regarde l'heure au plus une fois par minute (force : tout de suite, quand on l'allume).
int light_auto(void);
void light_set_auto(int on);
void light_auto_tick(int force);
