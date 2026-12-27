// Le chronomètre (l'app Timer) : comme la minuterie (lib/countdown.h), il continue sans l'app et pendant la veille.
// Son état, dans data/timer/stopwatch.json : l'heure de départ, pas un compteur.
#pragma once

#define STOPWATCH_LAPS 99

struct stopwatch {
    long long start;  // en marche : l'heure de départ (clock_ms), sinon 0
    long long before; // le temps d'avant ce départ, en ms
    int count;
    long long laps[STOPWATCH_LAPS]; // le temps à chaque tour, en ms, depuis le début
};

// L'état du fichier. Absent ou abîmé : à zéro.
void stopwatch_read(struct stopwatch *s);
void stopwatch_write(const struct stopwatch *s);

// Le temps écoulé, en ms.
long long stopwatch_ms(const struct stopwatch *s);
