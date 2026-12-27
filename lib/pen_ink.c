#include "pen_ink.h"

#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "screen.h"

#define RING 8

static struct ui_rect pending;  // ce qui attend d'être affiché
static int inflight;            // les affichages envoyés, pas encore finis
static int wake[2] = {-1, -1};  // le fil écrit un octet par affichage fini

static uint32_t ring[RING];
static int ring_head, ring_count;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready = PTHREAD_COND_INITIALIZER;

// Le fil : attend la fin de chaque affichage envoyé, dans l'ordre.
static void *waiter(void *unused) {
    (void)unused;
    for (;;) {
        pthread_mutex_lock(&lock);
        while (ring_count == 0) pthread_cond_wait(&ready, &lock);
        uint32_t ticket = ring[ring_head];
        pthread_mutex_unlock(&lock);
        screen_wait(ticket);
        pthread_mutex_lock(&lock);
        ring_head = (ring_head + 1) % RING;
        ring_count--;
        pthread_mutex_unlock(&lock);
        char byte = 1;
        if (write(wake[1], &byte, 1) < 0) perror("ink");
    }
    return NULL;
}

void pen_ink_open(void) {
    if (wake[0] >= 0) return;
    if (pipe(wake) < 0) perror("pipe");
    fcntl(wake[0], F_SETFL, O_NONBLOCK);
    pthread_t thread;
    pthread_create(&thread, NULL, waiter, NULL);
    pthread_detach(thread);
}

int pen_ink_fd(void) {
    return wake[0];
}

void pen_ink_done(void) {
    char bytes[16];
    ssize_t n;
    while ((n = read(wake[0], bytes, sizeof bytes)) > 0) inflight -= n;
    if (inflight < 0) inflight = 0;
}

void pen_ink_add(struct ui_rect r) {
    if (r.w <= 0 || r.h <= 0) return;
    pending = ui_union(pending, r);
}

void pen_ink_flush(void) {
    if (pending.w <= 0 || inflight >= 1) return;
    struct ui_rect r = ui_clip(pending);
    pending = (struct ui_rect){0, 0, 0, 0};
    if (r.w <= 0 || r.h <= 0) return;
    uint32_t ticket = screen_refresh(r.x, r.y, r.w, r.h, WAVEFORM_A2, NO_FLASH);
    inflight++;
    pthread_mutex_lock(&lock);
    ring[(ring_head + ring_count) % RING] = ticket;
    ring_count++;
    pthread_cond_signal(&ready);
    pthread_mutex_unlock(&lock);
}

int pen_ink_busy(void) {
    return inflight > 0 || pending.w > 0;
}
