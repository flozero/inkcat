// Les données de la météo : la ville choisie et les prévisions d'Open-Meteo (sans clé).
//
// Gardées dans data/meteo/ : place.json (la ville) et forecast.json (la dernière réponse telle
// quelle ; l'heure du fichier dit quand elle est arrivée). Sans réseau, on montre celle-là.
#pragma once
#include <time.h>

struct place {
    char name[96];    // « Toronto »
    char region[160]; // « Ontario, Canada »
    double latitude, longitude;
    char timezone[64]; // « America/Toronto » ; rempli par place_search seulement
};

#define HOURS_MAX 48
#define DAYS_MAX 7

struct hour {
    char time[17]; // « 2026-12-19T18:00 », à l'heure de la ville
    int temperature, code, day; // day : 1 de jour, 0 de nuit
};

struct day {
    char date[11]; // « 2026-12-19 »
    int low, high, code, rain; // rain : la chance de pluie, en %
};

struct forecast {
    time_t updated; // quand les données sont arrivées (0 : aucune)
    int utc_offset; // le décalage de la ville, en secondes
    // Maintenant (au moment de updated).
    int temperature, feels_like, code, wind, rain, day;
    struct hour hours[HOURS_MAX]; // à partir de l'heure de updated
    int hour_count;
    struct day days[DAYS_MAX];    // à partir du jour de updated
    int day_count;
};

// La ville gardée : 1 si elle existe, 0 sinon.
int place_load(struct place *p);
void place_save(const struct place *p);
// La ville par défaut : le fuseau de la liseuse (lib/clock.h : « Toronto »).
// 1 si trouvée (et gardée), 0 sinon, -1 sans réseau.
int place_default(struct place *p);

// Cherche les villes qui s'appellent name (au plus max). Rend leur nombre, -1 si erreur réseau.
int place_search(const char *name, struct place *results, int max);

// Les dernières prévisions gardées : 1 si elles existent.
int forecast_load(struct forecast *f);
// Les prévisions de la ville, depuis Internet ; gardées si elles arrivent. 1 si ok, 0 sinon.
int forecast_fetch(const struct place *p, struct forecast *f);
// Oublie les prévisions gardées (une autre ville).
void forecast_forget(void);

// La première heure (et le premier jour) pas encore passés, à l'heure de la ville.
int forecast_first_hour(const struct forecast *f);
int forecast_first_day(const struct forecast *f);
