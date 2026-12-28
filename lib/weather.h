// La météo pour toutes les apps : l'unité choisie, la mise à jour en fond, le choix de la ville, une ligne
// à dessiner. Les données sont celles de l'app Météo (lib/forecast.h : data/meteo/place.json et forecast.json).
//
// La mise à jour en fond : un processus à part va chercher les prévisions (Open-Meteo : seulement la
// latitude et la longitude de la ville) et les écrit dans forecast.json ; l'app ne l'attend jamais
// (l'accueil), ou au plus quelques secondes (la veille), puis relit le fichier.
#pragma once
#include <stddef.h>
#include <time.h>

#include "forecast.h"
#include "ui.h"

#define WEATHER_STALE (30 * 60) // les données sont vieilles après 30 minutes
#define WEATHER_RETRY (5 * 60)  // une mise à jour ratée : pas de nouvel essai avant 5 minutes

// L'unité : « temperature_unit » dans data/system/settings.json, "C" (au départ) ou "F".
int weather_fahrenheit(void);
void weather_set_fahrenheit(int on);

// « −5° » dans l'unité choisie (celsius : la valeur d'Open-Meteo).
char *weather_degrees(char *out, size_t size, int celsius);

// L'âge des données, si elles ont plus d'une heure : « 2 h ago », « 3 d ago » ; sinon vide.
char *weather_age(char *out, size_t size, time_t updated);

// La ville et les prévisions gardées. Rend 1 si les deux sont là (sinon, ce qui manque est à zéro).
int weather_load(struct place *p, struct forecast *f);

// Lance la mise à jour en fond si les données sont vieilles (ou absentes), le réseau là, et pas d'essai
// raté il y a moins de WEATHER_RETRY. force : même si elles sont fraîches (une autre ville). 1 si lancée.
// Sur le PC (pas une Kobo), le réseau est toujours là ; WEATHER_OFFLINE=1 fait comme s'il n'y en avait pas.
int weather_refresh_start(const struct forecast *f, int force);
// 1 si une mise à jour tourne.
int weather_refreshing(void);
// 1 si une mise à jour a fini depuis le dernier appel (réussie ou pas : les données sont à relire).
// Ne bloque pas.
int weather_refresh_poll(void);
// Attend la mise à jour en cours au plus ms millisecondes ; au-delà, elle est arrêtée. 1 si elle a réussi.
int weather_refresh_wait(int ms);

// Chercher une ville au clavier, puis la choisir dans une liste (tout l'écran). 1 si une ville a été
// choisie (gardée, les anciennes prévisions oubliées), 0 si on est revenu de la liste (l'écran est à
// redessiner), -1 si rien n'a bougé (l'écran est comme avant).
int weather_choose_city(struct place *p);
// La même chose, sans rien garder (le fuseau, dans Settings → Date and time).
int weather_find_city(struct place *p);

// Une ligne, centrée dans r : l'icône, la température, puis « Cloudy · H 5° L −2° · Toronto ».
void weather_draw_line(struct ui_rect r, const struct place *p, const struct forecast *f);
