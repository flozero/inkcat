// Le temps de lecture, jour par jour : data/system/stats.json, montré par l'écran Reading de l'accueil.
//   { "2026-12-27": { "manga": 1260, "book": 0, "audio": 600, "chapters": 3 } }   (des secondes)
#pragma once

enum { STATS_MANGA, STATS_BOOK, STATS_AUDIO, STATS_KINDS };

// La lecture commence (ou reprend) : le temps se compte à partir de là.
void stats_start(int kind);
// Un signe de lecture (une page tournée ; le livre audio qui joue) : le temps depuis le signe d'avant compte, sauf
// s'il est trop long (la liseuse posée). Écrit de temps en temps, et à la fin du programme.
void stats_active(void);
// Un chapitre de manga fini.
void stats_chapter(void);
// Écrit ce qui ne l'est pas encore.
void stats_save(void);

struct stats_day {
    int seconds[STATS_KINDS];
    int chapters;
};
// Les count derniers jours, days[count - 1] : aujourd'hui. Rend le nombre de jours de suite où l'on a lu (aujourd'hui
// pas encore : la suite tient toujours).
int stats_read(struct stats_day *days, int count);
int stats_total(const struct stats_day *day); // en secondes
