#define _GNU_SOURCE // F_SETPIPE_SZ
#include "pcm_out.h"

#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

int pcm_open(struct pcm_out *out, int hz, int channels) {
    out->pid = -1, out->fd = -1;
    signal(SIGPIPE, SIG_IGN);
    int fds[2];
    if (pipe(fds) < 0) return -1;
    fcntl(fds[1], F_SETPIPE_SZ, 16384); // peu d'avance : la pause et l'affichage suivent le son
    pid_t pid = fork();
    if (pid == 0) {
        dup2(fds[0], 0);
        close(fds[0]);
        close(fds[1]);
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0) dup2(null, 1), dup2(null, 2);
        setenv("LD_LIBRARY_PATH", "/usr/local/Kobo", 1);
        char rate[32], count[32];
        snprintf(rate, sizeof rate, "sample-rate=%d", hz);
        snprintf(count, sizeof count, "num-channels=%d", channels);
        execlp("gst-launch-1.0", "gst-launch-1.0", "-q", "fdsrc", "fd=0", "!", "rawaudioparse", "use-sink-caps=false",
               "format=pcm", "pcm-format=s16le", rate, count, "!", "audioconvert", "!", "audioresample", "!",
               "mtkbtmwrpcaudiosink", (char *)NULL);
        _exit(127);
    }
    close(fds[0]);
    if (pid < 0) {
        close(fds[1]);
        return -1;
    }
    out->pid = pid, out->fd = fds[1];
    return 0;
}

int pcm_write(struct pcm_out *out, const void *data, size_t size) {
    const uint8_t *c = data;
    while (size > 0) {
        ssize_t n = write(out->fd, c, size);
        if (n <= 0) return -1;
        c += n, size -= (size_t)n;
    }
    return 0;
}

void pcm_close(struct pcm_out *out, int drain) {
    if (out->fd >= 0) close(out->fd); // gst-launch finit ce qu'il a, puis s'arrête
    if (out->pid > 0) {
        if (!drain) kill(out->pid, SIGTERM);
        waitpid(out->pid, NULL, 0);
    }
    out->pid = -1, out->fd = -1;
}
