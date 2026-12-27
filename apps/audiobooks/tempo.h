// La vitesse de lecture sans changer la hauteur de la voix (comme SoundTouch) : le son est coupé en
// morceaux de 40 ms ; pour aller plus vite on en saute une part, et chaque morceau est collé au précédent
// là où les deux ondes se ressemblent le plus (pas de clic), avec un fondu de 8 ms.
#pragma once

struct tempo {
    int channels, seq, overlap, seek; // en trames (une trame : un échantillon par canal)
    double speed, skip;               // skip : l'avance dans l'entrée à chaque morceau (avec sa partie fractionnaire)
    short *in;                        // l'entrée en attente
    int in_frames, in_cap;
    short *mid; // la fin du morceau précédent, à fondre avec le suivant
    int have_mid;
    short *out;
    int out_cap;
};

// 0 si c'est prêt.
int tempo_init(struct tempo *t, int hz, int channels, double speed);
// Donne frames trames ; rend le nombre de trames prêtes dans *out (valable jusqu'au prochain appel).
int tempo_process(struct tempo *t, const short *in, int frames, const short **out);
void tempo_free(struct tempo *t);
