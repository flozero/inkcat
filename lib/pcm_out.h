// Du son brut (s16le) vers le casque ou l'enceinte Bluetooth : gst-launch-1.0, son entrée branchée sur
// un tube, comme Nickel (mtkbtmwrpcaudiosink). Ouvrir prend environ une seconde : un flux reste ouvert
// tant qu'il y a à jouer.
#pragma once
#include <sys/types.h>

struct pcm_out {
    pid_t pid;
    int fd; // l'écriture (-1 : fermé)
};

// Ouvre le flux. 0 si ok.
int pcm_open(struct pcm_out *out, int hz, int channels);
// Écrit tout. 0 si ok, -1 si la sortie a lâché.
int pcm_write(struct pcm_out *out, const void *data, size_t size);
// Ferme : drain 1 laisse finir ce qui est écrit, 0 coupe tout de suite.
void pcm_close(struct pcm_out *out, int drain);
