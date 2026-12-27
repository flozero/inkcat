#define _GNU_SOURCE // F_SETPIPE_SZ
#include "player.h"

#define MINIMP3_IMPLEMENTATION
#include "minimp3/minimp3.h"

#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "pcm_out.h"
#include "tempo.h"
#include "timing.h"

#define LATENCY_MS 400 // le son met ce temps à sortir de gst-launch : la position jouée est en retard d'autant

static struct {
    pthread_t thread;
    int started;
    volatile int stop, playing, finished, failed;
    char path[600];
    long start_ms;    // la position de départ
    double speed;     // 1 : normale
    volatile long first_write_ms; // now_ms() de la première écriture (0 : pas encore)
    volatile long written_ms;     // le son du livre écrit, depuis start_ms (à la vitesse 2, 1 s jouée = 2 s du livre)
} p;

// Le fichier, en mémoire (mmap). Rend l'adresse, NULL si erreur.
static const uint8_t *map(const char *path, size_t *size) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat(fd, &st) < 0 || st.st_size == 0) {
        close(fd);
        return NULL;
    }
    void *data = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (data == MAP_FAILED) return NULL;
    *size = (size_t)st.st_size;
    return data;
}

long player_duration(const char *path) {
    size_t size;
    const uint8_t *data = map(path, &size);
    if (!data) return -1;
    mp3dec_t dec;
    mp3dec_init(&dec);
    mp3dec_frame_info_t info;
    size_t at = 0;
    double ms = 0;
    while (at < size) {
        int samples = mp3dec_decode_frame(&dec, data + at, (int)(size - at), NULL, &info); // NULL : l'en-tête seul
        if (!info.frame_bytes) break;
        at += (size_t)info.frame_bytes;
        if (samples && info.hz) ms += samples * 1000.0 / info.hz;
    }
    munmap((void *)data, size);
    return (long)ms;
}

static void *run(void *unused) {
    (void)unused;
    size_t size;
    const uint8_t *data = map(p.path, &size);
    if (!data) {
        p.failed = 1;
        return NULL;
    }
    mp3dec_t dec;
    mp3dec_init(&dec);
    mp3dec_frame_info_t info;
    static short pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    size_t at = 0;
    double skipped = 0;
    // Jusqu'à la position de départ : les en-têtes seulement.
    while (at < size && skipped < p.start_ms) {
        int samples = mp3dec_decode_frame(&dec, data + at, (int)(size - at), NULL, &info);
        if (!info.frame_bytes) break;
        at += (size_t)info.frame_bytes;
        if (samples && info.hz) skipped += samples * 1000.0 / info.hz;
    }
    int hz = 0, channels = 0, open = 0;
    struct pcm_out out = {-1, -1};
    struct tempo tempo;
    int stretch = 0; // 1 : tempo prêt
    long samples_out = 0;
    while (!p.stop && at < size) {
        int samples = mp3dec_decode_frame(&dec, data + at, (int)(size - at), pcm, &info);
        if (!info.frame_bytes) break;
        at += (size_t)info.frame_bytes;
        if (!samples) continue;
        if (!open) { // le premier son : on connaît le débit et les canaux
            hz = info.hz, channels = info.channels;
            if (pcm_open(&out, hz, channels) < 0) break;
            open = 1;
            if (p.speed != 1 && tempo_init(&tempo, hz, channels, p.speed) == 0) stretch = 1;
        }
        if (info.hz != hz || info.channels != channels) continue; // une trame étrange : sautée
        const short *sound = pcm;
        if (stretch) samples = tempo_process(&tempo, pcm, samples, &sound);
        if (samples && pcm_write(&out, sound, (size_t)samples * channels * sizeof(short)) < 0) {
            p.failed = 1;
            break;
        }
        if (!samples) continue;
        if (!p.first_write_ms) p.first_write_ms = now_ms();
        samples_out += samples;
        p.written_ms = (long)(samples_out * 1000.0 * (stretch ? p.speed : 1) / hz);
        p.playing = 1;
    }
    int ended = !p.stop && !p.failed && at >= size;
    if (stretch) tempo_free(&tempo);
    if (open) pcm_close(&out, ended); // la fin du fichier : gst-launch finit de jouer ce qu'il a
    munmap((void *)data, size);
    p.playing = 0;
    if (ended) p.finished = 1;
    return NULL;
}

int player_start(const char *path, long position_ms, double speed) {
    if (p.started) player_stop();
    p.speed = speed >= 0.5 && speed <= 3 ? speed : 1;
    snprintf(p.path, sizeof p.path, "%s", path);
    p.start_ms = position_ms > 0 ? position_ms : 0;
    p.stop = p.playing = p.finished = p.failed = 0;
    p.first_write_ms = 0, p.written_ms = 0;
    if (pthread_create(&p.thread, NULL, run, NULL) != 0) return -1;
    p.started = 1;
    return 0;
}

long player_position(void) {
    if (!p.first_write_ms) return p.start_ms;
    long played = (long)((now_ms() - p.first_write_ms - LATENCY_MS) * p.speed);
    if (p.finished || played > p.written_ms) played = p.written_ms;
    return p.start_ms + (played > 0 ? played : 0);
}

long player_stop(void) {
    long position = player_position();
    if (!p.started) return position;
    p.stop = 1;
    pthread_join(p.thread, NULL);
    p.started = 0;
    p.start_ms = position;
    p.first_write_ms = 0, p.written_ms = 0;
    p.finished = p.failed = 0; // lus par l'appelant avant l'arrêt : on repart propre
    return position;
}

int player_playing(void) {
    return p.started && !p.stop && !p.failed && !p.finished;
}

int player_finished(void) {
    return p.finished;
}

int player_failed(void) {
    return p.failed;
}
