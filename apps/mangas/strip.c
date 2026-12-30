// La bande d'images du lecteur : liste, décodage, analyse des couleurs, préchargement, dessin.

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "strip.h"

#include "draw.h"
#include "image.h"
#include "screen.h"
#include "timing.h"

// Les images décodées gardées autour de l'écran : 96 Mo, ~15 écrans (6,4 Mo chacun),
// une quinzaine de sauts d'avance.
#define MEMORY_MB 128 // mémoire pour les images
#define RESERVE_MB 32 // dont une marge gardée pour l'analyse et l'affichage

// Une ligne est « unie » si tous ses pixels ont presque le même gris (moins de BLANK_RANGE d'écart) :
// le blanc ou le noir entre deux cases.
#define BLANK_RANGE 24

// L'agitation d'une ligne : combien de contours nets elle traverse (du texte, des détails).
// Un contour : deux pixels à EDGE_STEP d'écart dont le gris diffère de plus de EDGE_MIN.
#define EDGE_STEP 2
#define EDGE_MIN 40

// Les sauts par bloc : on coupe là où c'est le plus calme (une séparation entre cases,
// sinon une ligne sans texte ni détail), près d'une cible. Le coût d'une coupe : l'agitation
// des CUT_WINDOW lignes autour, plus DISTANCE_COST par % d'écran d'écart à la cible.
#define CUT_WINDOW 9
#define DISTANCE_COST 3
#define GUTTER_MARGIN 16 // dans une séparation : on garde 16 lignes de blanc au bord de l'écran
#define MAX_SKIP 1680    // une séparation peut être sautée sur au plus un écran de blanc

// ---------------------------------------------------------------------------
// Les images : une longue bande, décodée seulement autour de ce qu'on regarde
// ---------------------------------------------------------------------------

#define MAX_IMAGES 1000
struct image {
    char path[512];
    int known;         // 1 : le fichier est là (sa taille est connue), ou il est raté (broken)
    int width, height; // taille dans le fichier
    int top, shown;    // position et hauteur dans la bande, une fois à la largeur montrée
    int left, wide;    // la colonne de départ et la largeur montrée (l'écran, ou moins : natural)
    uint8_t *rgb;      // pixels décodés (NULL tant qu'on n'en a pas besoin)
    uint8_t *blank;    // l'analyse : 1 si la ligne est unie, gardée même quand les pixels sont oubliés
    uint8_t *busy;     // l'agitation de chaque ligne, de 0 (unie) à 255
    int broken;        // illisible : une place blanche
};
static struct image images[MAX_IMAGES];
static int image_count, total_height, natural;
static long memory_used; // octets pris par les images décodées

// La hauteur supposée d'une image pas encore là : la moyenne de celles qu'on connaît (un écran au départ).
static int guess(void) {
    long sum = 0;
    int n = 0;
    for (int i = 0; i < image_count; i++) {
        if (images[i].known && !images[i].broken) sum += images[i].shown, n++;
    }
    return n ? (int)(sum / n) : screen.height;
}

// Recalcule la place de chaque image dans la bande.
static void place(void) {
    int estimate = guess();
    total_height = 0;
    for (int i = 0; i < image_count; i++) {
        if (!images[i].known) images[i].shown = estimate;
        images[i].top = total_height;
        total_height += images[i].shown;
    }
}

static void job_drop(void);
void strip_close(void) {
    job_drop();
    for (int i = 0; i < image_count; i++) {
        image_free(images[i].rgb);
        free(images[i].blank);
        free(images[i].busy);
    }
    memset(images, 0, sizeof images);
    image_count = total_height = 0;
    memory_used = 0;
}

void strip_open(int count, int is_natural) {
    strip_close();
    natural = is_natural;
    image_count = count < MAX_IMAGES ? count : MAX_IMAGES;
    place();
}

int strip_count(void) {
    return image_count;
}

int strip_set(int i, const char *path) {
    if (i < 0 || i >= image_count || images[i].known) return 0;
    struct image *im = &images[i];
    int before = im->shown;
    im->known = 1;
    if (path) snprintf(im->path, sizeof im->path, "%s", path);
    if (!path || !image_size(im->path, &im->width, &im->height) || im->width <= 0) {
        im->broken = 1;
    } else {
        im->wide = natural && im->width < screen.width ? im->width : screen.width;
        im->left = (screen.width - im->wide) / 2;
        im->shown = (int)((long)im->height * im->wide / im->width);
    }
    place();
    return im->shown - before;
}

int strip_known(int i) {
    return i >= 0 && i < image_count && images[i].known;
}

int strip_top(int i) {
    return i < image_count ? images[i].top : total_height;
}

int strip_shown(int i) {
    return i < image_count ? images[i].shown : 0;
}

int strip_height(void) {
    return total_height;
}

// Pour chaque ligne de l'image : est-elle unie, et combien est-elle agitée. NULL tous les deux si la mémoire manque.
static void analyze(const uint8_t *rgb, int width, int height, uint8_t **blank, uint8_t **busy) {
    *blank = malloc(height);
    *busy = malloc(height);
    if (!*blank || !*busy) {
        free(*blank);
        free(*busy);
        *blank = *busy = NULL;
        return;
    }
    for (int y = 0; y < height; y++) {
        const uint8_t *row = &rgb[(long)y * width * 3], *p = row;
        int darkest = 255, lightest = 0;
        for (int x = 0; x < width; x++, p += 3) {
            int high = p[0] > p[1] ? p[0] : p[1];
            if (p[2] > high) high = p[2];
            if (high < darkest) darkest = high;
            if (high > lightest) lightest = high;
        }
        (*blank)[y] = lightest - darkest < BLANK_RANGE;

        int edges = 0;
        for (int x = EDGE_STEP; x < width; x += EDGE_STEP) {
            const uint8_t *a = &row[(x - EDGE_STEP) * 3], *b = &row[x * 3];
            int ga = (a[0] + 2 * a[1] + a[2]) / 4, gb = (b[0] + 2 * b[1] + b[2]) / 4;
            if (abs(ga - gb) > EDGE_MIN) edges++;
        }
        // 255 dès qu'un pixel sur 16 est un contour : une ligne de texte y arrive.
        int score = edges * 255 * 16 * EDGE_STEP / width;
        (*busy)[y] = score > 255 ? 255 : score;
    }
}

static long bytes(const struct image *im) {
    return (long)im->width * im->height * 3;
}

// Le décodage d'avance, à part : une grosse image prend jusqu'à 3 secondes, et ni un appui ni le second passage de l'écran
// (display_settle, qui efface la page d'avant) ne peuvent l'attendre. Une image à la fois.
#define JOB_NICE 10 // l'affichage d'abord
#define JOB_POLL_MS 4
enum { JOB_RUNS, JOB_DONE, JOB_DROPPED };
struct job {
    char path[512];
    int image, analyzed, width, height;
    uint8_t *rgb, *blank, *busy;
    atomic_int state; // le dernier des deux à y passer (le fil ou job_drop) libère tout
};
static struct job *job; // NULL : aucun

static void job_free(struct job *j) {
    image_free(j->rgb);
    free(j->blank);
    free(j->busy);
    free(j);
}

static void *job_run(void *arg) {
    struct job *j = arg;
    setpriority(PRIO_PROCESS, syscall(SYS_gettid), JOB_NICE);
    j->rgb = image_load(j->path, &j->width, &j->height);
    if (j->rgb && !j->analyzed) analyze(j->rgb, j->width, j->height, &j->blank, &j->busy);
    if (atomic_exchange(&j->state, JOB_DONE) == JOB_DROPPED) job_free(j);
    return NULL;
}

// Décode l'image i à part. 0 si c'est parti.
static int job_start(int i) {
    struct job *j = calloc(1, sizeof *j);
    if (!j) return -1;
    memcpy(j->path, images[i].path, sizeof j->path);
    j->image = i, j->analyzed = images[i].blank != NULL;
    pthread_t thread;
    if (pthread_create(&thread, NULL, job_run, j) != 0) {
        free(j);
        return -1;
    }
    pthread_detach(thread);
    job = j;
    return 0;
}

// Range l'image décodée à part, si elle est finie.
static void job_collect(void) {
    if (!job || atomic_load(&job->state) != JOB_DONE) return;
    struct image *im = &images[job->image];
    if (!im->rgb) {
        im->broken = job->rgb == NULL;
        if (job->rgb) {
            im->rgb = job->rgb, im->width = job->width, im->height = job->height;
            memory_used += bytes(im);
            job->rgb = NULL;
        }
    }
    if (!im->blank) {
        im->blank = job->blank, im->busy = job->busy;
        job->blank = job->busy = NULL;
    }
    job_free(job);
    job = NULL;
}

// Attend l'image i si elle se décode à part : on en a besoin maintenant.
static void job_wait(int i) {
    while (job && job->image == i) {
        job_collect();
        if (job) sleep_ms(JOB_POLL_MS);
    }
}

// La bande se ferme : le décodage en cours ne sert plus.
static void job_drop(void) {
    if (job && atomic_exchange(&job->state, JOB_DROPPED) == JOB_DONE) job_free(job);
    job = NULL;
}

static int decode(struct image *im) {
    job_wait(im - images);
    if (!im->rgb && im->known && !im->broken) {
        im->rgb = image_load(im->path, &im->width, &im->height);
        im->broken = im->rgb == NULL;
        if (im->rgb) {
            memory_used += bytes(im);
            if (!im->blank) analyze(im->rgb, im->width, im->height, &im->blank, &im->busy);
        }
    }
    return im->rgb != NULL;
}

static void forget(struct image *im) {
    if (!im->rgb) return;
    image_free(im->rgb);
    im->rgb = NULL;
    memory_used -= bytes(im);
}

int strip_decoded(int from, int to) {
    job_collect();
    for (int i = strip_image_at(from > 0 ? from : 0); i < image_count && images[i].top < to; i++) {
        if (!images[i].known || (!images[i].rgb && !images[i].broken)) return 0;
    }
    return 1;
}

// L'image qui contient la ligne strip_y de la bande (image_count si c'est après la fin).
int strip_image_at(int strip_y) {
    int i = 0;
    while (i < image_count && strip_y >= images[i].top + images[i].shown) i++;
    return i;
}

// La ligne de l'image d'origine qui correspond à la ligne strip_y de la bande.
static int source_row(const struct image *im, int strip_y) {
    return (int)((long)(strip_y - im->top) * im->height / im->shown);
}

// Dessine la bande à partir de sa ligne offset, sur tout l'écran (en mémoire seulement).
void strip_draw(int offset) {
    // Pour chaque colonne de l'écran, le pixel le plus proche dans une ligne de l'image d'origine
    // (agrandie ou réduite à la largeur de l'écran) : calculé une fois par largeur d'image.
    static int *columns, columns_for = -1, columns_wide = -1;
    if (!columns) columns = malloc(screen.width * sizeof *columns);
    if (!columns) return;
    int i = strip_image_at(offset);
    for (int y = 0; y < screen.height; y++) {
        int strip_y = offset + y;
        while (i < image_count && strip_y >= images[i].top + images[i].shown) i++;
        if (i == image_count || !decode(&images[i])) { // après la dernière image : blanc
            screen_fill(0, y, screen.width, 1, WHITE);
            continue;
        }
        struct image *im = &images[i];
        if (columns_for != im->width || columns_wide != im->wide) {
            for (int x = 0; x < im->wide; x++) columns[x] = (x * im->width / im->wide) * 3;
            columns_for = im->width, columns_wide = im->wide;
        }
        const uint8_t *source = &im->rgb[(long)source_row(im, strip_y) * im->width * 3];
        uint32_t *row = &screen.pixels[y * screen.pixels_per_line];
        if (im->wide < screen.width) { // les marges
            screen_fill(0, y, screen.width, 1, WHITE);
            row += im->left;
        }
        for (int x = 0; x < im->wide; x++) {
            const uint8_t *p = &source[columns[x]];
            row[x] = RGB(p[0], p[1], p[2]);
        }
    }
}

void strip_draw_zoom(int offset, int x, int y, int percent) {
    screen_fill(0, 0, screen.width, screen.height, WHITE);
    int view_h = screen.height * 100 / percent; // la hauteur de bande montrée
    int from = offset + y, to = from + view_h;
    for (int i = strip_image_at(from); i < image_count && images[i].top < to; i++) {
        struct image *im = &images[i];
        if (!decode(im)) continue;
        struct ui_rect r = {(im->left - x) * percent / 100, (int)((long)(im->top - from) * percent / 100),
                            im->wide * percent / 100, (int)((long)im->shown * percent / 100)};
        draw_image(r, im->rgb, im->width, im->height, DRAW_FIT);
    }
}

// ---------------------------------------------------------------------------
// Le préchargement : le plus possible de l'épisode, autour de l'écran
// ---------------------------------------------------------------------------

// La distance de l'image k à l'écran, en lignes de la bande (0 si elle est visible).
// Celles au-dessus comptent double : on lit vers le bas, on garde surtout ce qui vient.
static long distance(int k, int offset) {
    long top = images[k].top, bottom = top + images[k].shown;
    if (top >= offset + screen.height) return top - (offset + screen.height);
    if (bottom <= offset) return 2 * (offset - bottom);
    return 0;
}

// L'image pas encore décodée la plus proche de l'écran (-1 s'il n'y en a plus).
static int nearest_missing(int offset) {
    int nearest = -1;
    for (int k = 0; k < image_count; k++) {
        if (images[k].rgb || images[k].broken || !images[k].known) continue;
        if (nearest < 0 || distance(k, offset) < distance(nearest, offset)) nearest = k;
    }
    return nearest;
}

// Fait de la place pour l'image k, en oubliant les images décodées les plus lointaines,
// mais seulement si elles sont plus loin que k. Rend 1 si la place est faite.
static int make_room(int k, int offset) {
    long budget = (long)(MEMORY_MB - RESERVE_MB) * 1024 * 1024;
    while (memory_used + bytes(&images[k]) > budget) {
        int farthest = -1;
        for (int j = 0; j < image_count; j++) {
            if (!images[j].rgb) continue;
            if (farthest < 0 || distance(j, offset) > distance(farthest, offset)) farthest = j;
        }
        if (farthest < 0 || distance(farthest, offset) <= distance(k, offset)) return 0;
        forget(&images[farthest]);
    }
    return 1;
}

// Précharge le plus possible de l'épisode autour de l'écran, la plus proche image d'abord,
// une à la fois et à part (job), et seulement tant que le doigt et les boutons ne bougent pas : eux passent d'abord.
// Chaque image est analysée au passage (voir analyze).
void strip_prefetch(int offset, int (*interrupted)(void)) {
    static int last_count = -1;
    while (!interrupted()) {
        job_collect();
        if (job) {
            sleep_ms(JOB_POLL_MS);
            continue;
        }
        int k = nearest_missing(offset);
        if (k < 0 || !make_room(k, offset)) break; // tout est chargé, ou la mémoire est pleine
        if (job_start(k) < 0) decode(&images[k]);
    }

    int count = 0;
    for (int k = 0; k < image_count; k++) count += images[k].rgb != NULL;
    if (count != last_count) {
        printf("%d images sur %d en mémoire (%ld Mo)\n", count, image_count, memory_used / (1024 * 1024));
        last_count = count;
    }
}

// 1 si la ligne strip_y est unie (0 si l'image n'est pas encore analysée).
static int blank(int strip_y) {
    int i = strip_image_at(strip_y);
    if (strip_y < 0 || i == image_count) return 1; // hors de la bande : blanc
    if (!images[i].blank) return 0;
    return images[i].blank[source_row(&images[i], strip_y)];
}

// L'agitation de la ligne strip_y (255 si l'image n'est pas encore analysée : on évite d'y couper).
static int busy(int strip_y) {
    int i = strip_image_at(strip_y);
    if (strip_y < 0 || i == image_count) return 0; // hors de la bande : blanc
    if (!images[i].busy) return 255;
    return images[i].busy[source_row(&images[i], strip_y)];
}

// La ligne la plus calme entre low et high, près de target.
static int calmest(int low, int high, int target) {
    int best = target, best_cost = -1;
    for (int y = low; y <= high; y++) {
        int cost = 0;
        for (int k = y - CUT_WINDOW / 2; k <= y + CUT_WINDOW / 2; k++) cost += busy(k);
        cost += DISTANCE_COST * abs(y - target) * 100 / screen.height;
        if (best_cost < 0 || cost < best_cost) {
            best = y;
            best_cost = cost;
        }
    }
    return best;
}

int strip_block(int offset, int direction, int size) {
    int h = screen.height;
    // La coupe se cherche dans ces lignes : une image qui s'y décode est attendue, sinon on couperait n'importe où.
    if (job && images[job->image].top < offset + 2 * h && images[job->image].top + images[job->image].shown > offset - h) job_wait(job->image);
    // On avance de 35 à 85 % de l'écran (cible 60 %) pour un saut moyen,
    // de 60 à 100 % (cible 100 %) pour un grand : rien de ce qu'on n'a pas vu n'est sauté.
    int low = h * (size == BLOCK_BIG ? 60 : 35) / 100;
    int high = h * (size == BLOCK_BIG ? 100 : 85) / 100;
    int target = h * (size == BLOCK_BIG ? 100 : 60) / 100;

    if (direction > 0) {
        // La coupe devient le haut de l'écran.
        int cut = calmest(offset + low, offset + high, offset + target);
        if (blank(cut)) { // une séparation : on va jusqu'à la case suivante, le blanc en moins
            int end = cut;
            while (blank(end + 1) && end + 1 < cut + MAX_SKIP) end++;
            if (end - GUTTER_MARGIN > cut) cut = end - GUTTER_MARGIN;
        }
        return cut;
    }
    // En reculant, la coupe devient le bas de l'écran.
    int cut = calmest(offset + h - high, offset + h - low, offset + h - target);
    if (blank(cut)) {
        int start = cut;
        while (blank(start - 1) && start - 1 > cut - MAX_SKIP) start--;
        if (start + GUTTER_MARGIN < cut) cut = start + GUTTER_MARGIN;
    }
    return cut - h;
}
