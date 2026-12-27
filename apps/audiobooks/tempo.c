#include "tempo.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define SEQ_MS 40
#define OVERLAP_MS 8
#define SEEK_MS 15

int tempo_init(struct tempo *t, int hz, int channels, double speed) {
    memset(t, 0, sizeof *t);
    t->channels = channels;
    t->speed = speed;
    t->seq = hz * SEQ_MS / 1000;
    t->overlap = hz * OVERLAP_MS / 1000;
    t->seek = hz * SEEK_MS / 1000;
    int need = t->seq + t->seek;
    int skip = (int)ceil(speed * (t->seq - t->overlap)) + 1;
    if (skip > need) need = skip;
    t->in_cap = need + 4 * 1152; // une trame MP3 au plus : 1152 échantillons
    t->out_cap = t->in_cap;
    t->in = malloc((size_t)t->in_cap * channels * sizeof(short));
    t->out = malloc((size_t)t->out_cap * channels * sizeof(short));
    t->mid = malloc((size_t)t->overlap * channels * sizeof(short));
    if (!t->in || !t->out || !t->mid) {
        tempo_free(t);
        return -1;
    }
    return 0;
}

void tempo_free(struct tempo *t) {
    free(t->in), free(t->out), free(t->mid);
    t->in = t->out = t->mid = NULL;
}

// La somme des canaux d'une trame : l'onde, pour comparer.
static int mono(const short *frame, int channels) {
    int sum = 0;
    for (int c = 0; c < channels; c++) sum += frame[c];
    return sum / channels;
}

// Où, dans les seek premières trames de l'entrée, le morceau ressemble le plus à la fin du précédent.
// Un point sur deux d'abord, puis le voisin du meilleur.
static int best_offset(const struct tempo *t) {
    int ch = t->channels, best = 0;
    double best_score = -1e300;
    for (int pass = 0; pass < 2; pass++) {
        int from = pass ? best - 1 : 0, to = pass ? best + 1 : t->seek - 1; // 2e passe : best - 1 et best + 1
        if (from < 0) from = 1;
        for (int offset = from; offset <= to && offset < t->seek; offset += 2) {
            int64_t corr = 0, norm = 1;
            for (int i = 0; i < t->overlap; i += 2) {
                int a = mono(t->mid + i * ch, ch), b = mono(t->in + (offset + i) * ch, ch);
                corr += (int64_t)a * b;
                norm += (int64_t)b * b;
            }
            double score = (double)corr / sqrt((double)norm);
            if (score > best_score) best_score = score, best = offset;
        }
    }
    return best;
}

int tempo_process(struct tempo *t, const short *in, int frames, const short **out) {
    int ch = t->channels, made = 0;
    if (frames > t->in_cap - t->in_frames) frames = t->in_cap - t->in_frames; // ne devrait pas arriver
    memcpy(t->in + t->in_frames * ch, in, (size_t)frames * ch * sizeof(short));
    t->in_frames += frames;
    int body = t->seq - 2 * t->overlap; // copié tel quel, entre les deux fondus
    for (;;) {
        int skip = (int)(t->skip + t->speed * (t->seq - t->overlap));
        int need = t->seq + t->seek > skip ? t->seq + t->seek : skip;
        if (t->in_frames < need || made + t->seq > t->out_cap) break;
        int offset = 0;
        if (t->have_mid) {
            offset = best_offset(t);
            for (int i = 0; i < t->overlap; i++) {
                for (int c = 0; c < ch; c++) {
                    int a = t->mid[i * ch + c], b = t->in[(offset + i) * ch + c];
                    t->out[(made + i) * ch + c] = (short)((a * (t->overlap - i) + b * i) / t->overlap);
                }
            }
        } else {
            memcpy(t->out + made * ch, t->in, (size_t)t->overlap * ch * sizeof(short));
        }
        made += t->overlap;
        memcpy(t->out + made * ch, t->in + (offset + t->overlap) * ch, (size_t)body * ch * sizeof(short));
        made += body;
        memcpy(t->mid, t->in + (offset + t->seq - t->overlap) * ch, (size_t)t->overlap * ch * sizeof(short));
        t->have_mid = 1;
        // L'avance : speed fois ce qui est sorti (seq - overlap), la partie fractionnaire gardée.
        t->skip += t->speed * (t->seq - t->overlap);
        int whole = (int)t->skip;
        t->skip -= whole;
        t->in_frames -= whole;
        memmove(t->in, t->in + whole * ch, (size_t)t->in_frames * ch * sizeof(short));
    }
    *out = t->out;
    return made;
}
