#include "screen.h"

#include <fcntl.h>
#include <pthread.h>
#include <linux/fb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

// Ce que le driver HWTCON attend (même disposition en mémoire que dans le noyau de la Kobo).
struct hwtcon_update_data {
    uint32_t top, left, width, height; // la zone
    uint32_t waveform_mode;            // un WAVEFORM_...
    uint32_t update_mode;              // NO_FLASH ou FLASH
    uint32_t update_marker;            // le numéro de ticket
    uint32_t flags;
    int32_t dither_mode;
};
struct hwtcon_update_marker_data {
    uint32_t update_marker; // le ticket à attendre
    uint32_t collision_test;
};
#define HWTCON_SEND_UPDATE 0x4024462e

#define HWTCON_WAIT_FOR_UPDATE_COMPLETE 0xc008462f
#define HWTCON_GET_WORK_BUFFER 0xc0044634
#define HWTCON_GET_TEMPERATURE 0x80044638

struct screen screen;
static int fb_fd = -1;
static uint32_t *fb_pixels; // la mémoire de /dev/fb0 : lente à relire, on n'y fait qu'écrire
static uint32_t last_ticket;

int screen_open(void) {
    fb_fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fb_fd < 0) {
        perror("open /dev/fb0");
        return -1;
    }
    struct fb_var_screeninfo variable_info = {};
    struct fb_fix_screeninfo fix_info = {};
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &variable_info) < 0 || ioctl(fb_fd, FBIOGET_FSCREENINFO, &fix_info) < 0) {
        perror("FBIOGET_SCREENINFO");
        return -1;
    }
    if (variable_info.bits_per_pixel != 32) {
        fprintf(stderr, "écran en %u bits par pixel, attendu 32\n", variable_info.bits_per_pixel);
        return -1;
    }
    fb_pixels = mmap(NULL, fix_info.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fb_pixels == MAP_FAILED) {
        perror("mmap /dev/fb0");
        return -1;
    }
    screen.width = variable_info.xres;
    screen.height = variable_info.yres;
    screen.pixels_per_line = fix_info.line_length / 4;
    // On dessine dans une copie en mémoire normale, rapide à relire (mélanger, préparer) ;
    // chaque demande y recopie d'abord sa zone. Relire /dev/fb0 sur la Kobo est très lent.
    size_t size = (size_t)fix_info.line_length * screen.height;
    screen.pixels = malloc(size);
    if (!screen.pixels) {
        perror("malloc");
        return -1;
    }
    memcpy(screen.pixels, fb_pixels, size);
    return 0;
}

void screen_fill(int left, int top, int width, int height, uint32_t color) {
    for (int y = top; y < top + height; y++) {
        for (int x = left; x < left + width; x++) {
            screen_set(x, y, color);
        }
    }
}

uint32_t screen_refresh(int left, int top, int width, int height, int waveform, int flash) {
    return screen_refresh_with(left, top, width, height, waveform, flash, CFA_G2, 0);
}

uint32_t screen_refresh_with(int left, int top, int width, int height, int waveform, int update_mode,
                             uint32_t flags, int dither) {
    for (int y = top; y < top + height && y < screen.height; y++) {
        size_t start = (size_t)y * screen.pixels_per_line + left;
        memcpy(&fb_pixels[start], &screen.pixels[start], (size_t)width * 4);
    }
    struct hwtcon_update_data update = {
        .top = top, .left = left, .width = width, .height = height,
        .waveform_mode = waveform,
        .update_mode = update_mode,
        .update_marker = ++last_ticket,
        .flags = flags,
        .dither_mode = dither,
    };
    if (ioctl(fb_fd, HWTCON_SEND_UPDATE, &update) < 0) {
        perror("HWTCON_SEND_UPDATE");
    }
    return update.update_marker;
}

uint32_t screen_last_ticket(void) {
    return last_ticket;
}

void screen_wait(uint32_t ticket) {
    struct hwtcon_update_marker_data done = { .update_marker = ticket };
    if (ioctl(fb_fd, HWTCON_WAIT_FOR_UPDATE_COMPLETE, &done) < 0) {
        perror("HWTCON_WAIT_FOR_UPDATE_COMPLETE");
    }
}

// Le tampon de travail du driver : 16 bits par point, l'écran couché (screen.height de large, une ligne par x).
// Bits 11 à 15 : l'état voulu par la dernière demande ; 6 à 10 : celui d'avant ; 0 à 5 : la demande en cours.
int screen_states(uint8_t *out) {
    size_t n = (size_t)screen.width * screen.height;
    static uint16_t *work;
    if (!work) work = malloc(n * 2 + 65536); // le driver copie tout son tampon : de la marge
    if (!work || ioctl(fb_fd, HWTCON_GET_WORK_BUFFER, work) < 0) {
        perror("HWTCON_GET_WORK_BUFFER");
        return -1;
    }
    for (int x = 0; x < screen.width; x++) {
        const uint16_t *column = &work[(size_t)x * screen.height];
        for (int y = 0; y < screen.height; y++) out[(size_t)(screen.height - 1 - y) * screen.width + x] = column[y] >> 11;
    }
    return 0;
}

#define OTHER_BYTES (256 * 1024)
struct columns {
    uint16_t *live;
    const uint8_t *codes;
    int from, to, top, height;
    uint8_t *other; // à écrire pour vider le cache (la pile d'un fil est trop petite)
};

static void *write_columns(void *arg) {
    const struct columns *c = arg;
    for (int x = c->from; x < c->to; x++) {
        uint16_t *column = &c->live[(size_t)x * screen.height];
        const uint8_t *code = &c->codes[(size_t)c->top * screen.width + x];
        for (int y = c->top; y < c->top + c->height; y++, code += screen.width) {
            uint16_t *p = &column[screen.height - 1 - y];
            if (*code != KEEP_CODE) *p = (*p & 0x07FF) | *code << 11;
        }
    }
    // Avant de lire son tampon, le driver ne vide que le cache du processeur où il tourne (et celui, commun, de
    // niveau 2) : on pousse nos écritures hors du nôtre (32 Ko), en écrivant ailleurs. Chaque cœur le sien.
    volatile uint8_t *other = c->other;
    for (size_t i = 0; i < OTHER_BYTES; i += 32) other[i]++;
    return NULL;
}

int screen_write_states(int left, int top, int width, int height, const uint8_t *codes) {
    static uint16_t *live;
    if (!live) {
        int fd = open("/dev/regal_wb", O_RDWR | O_CLOEXEC);
        void *m = fd < 0 ? MAP_FAILED
                         : mmap(NULL, (size_t)screen.width * screen.height * 2, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (fd >= 0) close(fd);
        if (m == MAP_FAILED) return -1;
        live = m;
    }
    // Chaque cœur la moitié des colonnes.
    static uint8_t other[2][OTHER_BYTES];
    struct columns first = {live, codes, left, left + width / 2, top, height, other[0]}, second = {live, codes, left + width / 2, left + width, top, height, other[1]};
    pthread_t thread;
    int apart = pthread_create(&thread, NULL, write_columns, &second) == 0;
    write_columns(&first);
    if (apart) pthread_join(thread, NULL);
    else write_columns(&second);
    return 0;
}

int screen_temperature(void) {
    int32_t celsius;
    return ioctl(fb_fd, HWTCON_GET_TEMPERATURE, &celsius) < 0 ? -100 : celsius;
}
