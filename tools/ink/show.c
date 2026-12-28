// De vraies pages par le vrai affichage (lib/display), pour la caméra (tools/ink/reading.py, par ssh).
//   page K            puis largeur * hauteur * 3 octets : une page (RGB), gardée
//   show K M C PHASE  la page K préparée et affichée (M : 0 un passage, 1 deux comme le lecteur), la couleur C ; répond les millisecondes
//                     de l'affichage (sans la préparation) et de la fin de l'encre
//   flash             la même image par GC16, avec un flash (la référence) ; répond ok
//   charge            la moyenne, l'écart, le maximum, et la part (en millièmes) au-delà de quatre courses
//   drain             la vidange de la mise en veille ; répond ok
//   quit              les réglages d'avant reviennent
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "display.h"
#include "screen.h"
#include "timing.h"

#define PAGES 16
static uint8_t *pages[PAGES];
static int old_colour;
static FILE *answers; // stdout est le journal de lib/display

static void restore(void) {
    display_set_colour(old_colour);
}

static void stop(int s) {
    exit(128 + s);
}

int main(void) {
    answers = fdopen(dup(1), "w");
    dup2(2, 1);
    if (!answers || screen_open() < 0) return 1;
    size_t n = (size_t)screen.width * screen.height;
    old_colour = display_colour();
    atexit(restore);
    signal(SIGTERM, stop), signal(SIGHUP, stop), signal(SIGINT, stop), signal(SIGPIPE, stop);
    fprintf(answers, "ready\n");
    fflush(answers);
    struct display_plan *plan = display_plan_new();
    char line[128];
    while (fgets(line, sizeof line, stdin)) {
        int k, mode, colour, phase;
        if (sscanf(line, "page %d", &k) == 1) {
            if (k < 0 || k >= PAGES || (!pages[k] && !(pages[k] = malloc(n * 3))) || fread(pages[k], 3, n, stdin) != n) break;
            fprintf(answers, "ok\n");
        } else if (sscanf(line, "show %d %d %d %d", &k, &mode, &colour, &phase) == 4) {
            if (k < 0 || k >= PAGES || !pages[k]) break;
            if (colour != display_colour()) display_set_colour(colour);
            display_set_phase(phase);
            for (int y = 0; y < screen.height; y++) {
                const uint8_t *p = &pages[k][(size_t)y * screen.width * 3];
                for (int x = 0; x < screen.width; x++, p += 3) screen_set(x, y, RGB(p[0], p[1], p[2]));
            }
            display_prepare(0, 0, screen.width, screen.height);
            display_set_colours(display_prepared_colour());
            display_plan(plan, NULL); // comme en lisant : la page d'après est prête avant l'appui
            fprintf(answers, "go\n");
            fflush(answers);
            long start = now_ms();
            display_show_page(plan);
            long shown = now_ms();
            display_wait();
            long inked = now_ms();
            while (mode && display_settling()) sleep_ms(3), display_settle(NULL);
            display_wait();
            fprintf(answers, "%ld %ld\n", shown - start, inked - start);
        } else if (strncmp(line, "flash", 5) == 0) {
            display_flash();
            display_wait();
            fprintf(answers, "ok\n");
        } else if (strncmp(line, "drain", 5) == 0) {
            display_rest(NULL);
            fprintf(answers, "ok\n");
        } else if (strncmp(line, "charge", 6) == 0) {
            int fd = open("/tmp/kobo-os-charge", O_RDONLY | O_CLOEXEC);
            const char *m = mmap(NULL, 8 + n * 2, PROT_READ, MAP_SHARED, fd, 0);
            close(fd);
            if (m == MAP_FAILED) break;
            const int16_t *c = (const int16_t *)(m + 8);
            double sum = 0, squares = 0;
            int worst = 0;
            long far = 0;
            for (size_t i = 0; i < n; i++) {
                sum += c[i], squares += (double)c[i] * c[i];
                if (abs(c[i]) > worst) worst = abs(c[i]);
                far += abs(c[i]) > 52;
            }
            munmap((void *)m, 8 + n * 2);
            fprintf(answers, "%.1f %.1f %d %ld\n", sum / n, sqrt(squares / n - sum / n * sum / n), worst, far * 1000 / (long)n);
        } else {
            break;
        }
        fflush(answers);
    }
    return 0;
}
