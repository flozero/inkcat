// Le banc d'essai de l'encre, côté liseuse : il obéit à des lignes sur son entrée (tools/ink/ink.py, par ssh).
// Nos séquences vont droit dans la mémoire du driver (/dev/regal_waveform), à la place de GCK16, sans son
// « reload » ; et l'état d'avant de chaque point se change dans son tampon de travail (/dev/regal_wb).
// En mémoire seulement : l'adresse d'origine de GCK16 est remise à la fin, un redémarrage remet tout.
//
//   info                    largeur, hauteur, température
//   wave N                  puis N * 256 octets : N trames (lib/waveform.c), prises après 0,7 s sans mise à jour
//   fill X Y W H V          un rectangle du gris V (0 à 255), en mémoire
//   image                   puis largeur * hauteur octets : toute l'image, en mémoire
//   code X Y W H C          l'état d'avant (0 à 31) de ces points, dans le tampon du driver
//   codes                   puis largeur * hauteur octets : pareil, point par point (255 : inchangé)
//   update X Y W H MODE F   affiche la zone et attend la fin ; répond les millisecondes
//   states                  répond largeur * hauteur octets : les états d'après le driver
//   quit
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include "screen.h"

#define SIZE (3 << 20)    // le tampon de la forme d'onde du driver
#define OURS (2800 << 10) // nos trames : après celles de kobo-os
#define FRAME 256
#define MAX_FRAMES 128
#define ZONES 13
#define LIGHT "/sys/class/backlight/lm3630a_led/brightness"
#define ENTRY(base, zone) ((base) + (zone) * 0x40 + 4 * WAVEFORM_GCK16)
#define ADDRESSES 0xC0
#define LENGTHS 0x8C0

static volatile uint8_t *waveform;
static uint8_t address[ZONES][4], length[ZONES][4];
static int old_light = -1;
static uint16_t *work;
static uint8_t *plane;

static void put(int at, uint32_t v) {
    for (int i = 0; i < 4; i++) waveform[at + i] = v >> (24 - 8 * i);
}

static uint32_t get(int at) {
    return (uint32_t)waveform[at] << 24 | waveform[at + 1] << 16 | waveform[at + 2] << 8 | waveform[at + 3];
}

// La lumière de l'écran, plus basse pendant les essais (la caméra sature), puis remise.
static int light(int level) {
    int old = -1;
    FILE *f = fopen(LIGHT, "r+");
    if (!f) return -1;
    if (fscanf(f, "%d", &old) != 1) old = -1;
    rewind(f);
    if (level >= 0) fprintf(f, "%d\n", level);
    fclose(f);
    return old;
}

static void restore(void) {
    light(old_light);
    for (int zone = 0; zone < ZONES; zone++) {
        for (int i = 0; i < 4; i++) {
            waveform[ENTRY(ADDRESSES, zone) + i] = address[zone][i];
            waveform[ENTRY(LENGTHS, zone) + i] = length[zone][i];
        }
    }
}

static void stop(int signal) {
    restore();
    _exit(128 + signal);
}

// Le tampon de travail : l'écran couché (voir screen_states). Bits 11 à 15 : l'état du point.
static void set_code(int x, int y, int code) {
    uint16_t *p = &work[(size_t)x * screen.height + screen.height - 1 - y];
    *p = (*p & 0x07FF) | code << 11;
}

// Le driver ne vide que le cache du processeur où il tourne : on pousse nos écritures hors du nôtre.
static void flush(void) {
    static volatile uint8_t junk[1 << 20];
    for (size_t i = 0; i < sizeof junk; i += 32) junk[i]++;
}

static int inside(int x, int y, int w, int h) {
    return x >= 0 && y >= 0 && w > 0 && h > 0 && x + w <= screen.width && y + h <= screen.height;
}

static long now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

int main(void) {
    if (screen_open() < 0) return 1;
    size_t points = (size_t)screen.width * screen.height;
    int wf = open("/dev/regal_waveform", O_RDWR | O_CLOEXEC), wb = open("/dev/regal_wb", O_RDWR | O_CLOEXEC);
    waveform = mmap(NULL, SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, wf, 0);
    work = mmap(NULL, points * 2, PROT_READ | PROT_WRITE, MAP_SHARED, wb, 0);
    plane = malloc(points);
    if (waveform == MAP_FAILED || work == MAP_FAILED || !plane) {
        perror("regal");
        return 1;
    }
    if (waveform[0x50] != 0x72) {
        printf("error waveform version %x\n", waveform[0x50]);
        return 1;
    }
    for (int zone = 0; zone < ZONES; zone++) {
        for (int mode = 0; mode < 16; mode++) {
            uint32_t end = get(ADDRESSES + zone * 0x40 + 4 * mode) + get(LENGTHS + zone * 0x40 + 4 * mode);
            if (end > OURS) {
                printf("error zone %d mode %d ends at %u\n", zone, mode, end);
                return 1;
            }
        }
        for (int i = 0; i < 4; i++) {
            address[zone][i] = waveform[ENTRY(ADDRESSES, zone) + i];
            length[zone][i] = waveform[ENTRY(LENGTHS, zone) + i];
        }
    }
    old_light = light(-1);
    light(35);
    signal(SIGTERM, stop);
    signal(SIGHUP, stop);
    signal(SIGINT, stop);
    signal(SIGPIPE, stop);
    printf("ready\n");
    fflush(stdout);
    char line[128];
    while (fgets(line, sizeof line, stdin)) {
        int x, y, w, h, v, f;
        if (strncmp(line, "info", 4) == 0) {
            printf("%d %d %d\n", screen.width, screen.height, screen_temperature());
        } else if (sscanf(line, "wave %d", &v) == 1) {
            static uint8_t frames[MAX_FRAMES * FRAME];
            if (v < 1 || v > MAX_FRAMES || fread(frames, FRAME, v, stdin) != (size_t)v) break;
            for (int i = 0; i < v * FRAME; i++) waveform[OURS + i] = frames[i];
            for (int zone = 0; zone < ZONES; zone++) {
                put(ENTRY(ADDRESSES, zone), OURS);
                put(ENTRY(LENGTHS, zone), v * FRAME);
            }
            usleep(750 * 1000); // le driver relit ses adresses quand l'écran se rallume, 0,5 s après
            printf("ok\n");
        } else if (sscanf(line, "fill %d %d %d %d %d", &x, &y, &w, &h, &v) == 5) {
            if (inside(x, y, w, h)) screen_fill(x, y, w, h, RGB(v, v, v));
            continue; // sans réponse : on en envoie des centaines
        } else if (strncmp(line, "image", 5) == 0) {
            if (fread(plane, 1, points, stdin) != points) break;
            for (int j = 0; j < screen.height; j++) {
                for (int i = 0; i < screen.width; i++) {
                    int g = plane[(size_t)j * screen.width + i];
                    screen_set(i, j, RGB(g, g, g));
                }
            }
            printf("ok\n");
        } else if (sscanf(line, "code %d %d %d %d %d", &x, &y, &w, &h, &v) == 5) {
            if (inside(x, y, w, h) && v >= 0 && v < 32) {
                for (int j = y; j < y + h; j++) {
                    for (int i = x; i < x + w; i++) set_code(i, j, v);
                }
            }
            continue;
        } else if (strncmp(line, "codes", 5) == 0) {
            if (fread(plane, 1, points, stdin) != points) break;
            for (int i = 0; i < screen.width; i++) {
                for (int j = 0; j < screen.height; j++) {
                    int c = plane[(size_t)j * screen.width + i];
                    if (c < 32) set_code(i, j, c);
                }
            }
            printf("ok\n");
        } else if (sscanf(line, "update %d %d %d %d %d %d", &x, &y, &w, &h, &v, &f) == 6) {
            flush();
            long start = now_ms();
            if (inside(x, y, w, h)) screen_wait(screen_refresh_with(x, y, w, h, v, f, CFA_SKIP, 0));
            printf("%ld\n", now_ms() - start);
        } else if (strncmp(line, "states", 6) == 0) {
            if (screen_states(plane) < 0) memset(plane, 255, points);
            fwrite(plane, 1, points, stdout);
        } else {
            break;
        }
        fflush(stdout);
    }
    restore();
    return 0;
}
