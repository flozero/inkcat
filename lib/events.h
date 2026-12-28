// Les événements du calendrier (l'app Calendar) : data/calendar/events.json. L'accueil et l'écran de veille montrent le
// prochain ; lib/alarm fait sonner leur rappel, même liseuse en veille.
#pragma once
#include <stddef.h>

#define EVENTS_MAX 300
#define EVENT_ALL_DAY (-1)
#define EVENT_NO_REMINDER (-1)
#define EVENT_MORNING (9 * 60) // le rappel d'un événement de toute la journée : à 9 h

struct event {
    char title[100];
    int year, month, day; // month : 1 à 12
    int minutes;          // l'heure, en minutes depuis minuit, ou EVENT_ALL_DAY
    int remind;           // le rappel, en minutes avant, ou EVENT_NO_REMINDER
    long long ring;       // quand il doit sonner (secondes depuis 1970) ; 0 : jamais, ou déjà fait
};

// Les événements, du premier au dernier, relus si le fichier a changé. Le tableau est commun : une copie pour en garder un.
int events_read(const struct event **list);
// Ajoute event (index -1), ou remplace celui d'index ; son rappel est remis. events_remove l'enlève. 0 si ok, -1 sinon.
int events_put(int index, const struct event *event);
int events_remove(int index);
// Le fuseau a changé : les rappels sonnent à la même heure, dans le nouveau.
void events_zone_changed(void);

// Le prochain, d'ici days jours (1 : aujourd'hui). Un événement à une heure est passé une heure après. NULL si aucun.
const struct event *events_next(int days);
// « Today, 14:30 », « Tomorrow », « Friday, 09:00 » (dans la semaine), sinon « Friday, January 15 ».
void event_when(const struct event *event, char *out, size_t size);
// L'heure : « 14:30 », ou « All day ».
void event_time(const struct event *event, char *out, size_t size);

// Pour lib/alarm : les millisecondes avant le prochain rappel, au plus un jour (0 : maintenant, -1 : aucun), et sa fenêtre.
long events_left_ms(void);
int events_ring(void);
