#include "display.h"
#include "display_prepare.h"

#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "paths.h"
#include "screen.h"
#include "settings.h"
#include "timing.h"
#include "waveform.h"

// ---------------------------------------------------------------------------
// Les réglages : data/system/settings.json, « display » (fast, best) et « colour » (auto, grey, colour)
// ---------------------------------------------------------------------------

const char *const display_mode_names[DISPLAY_MODES] = {"Fast", "Best"};
const char *const display_colour_names[DISPLAY_COLOURS] = {"Auto", "Black & white", "Colour"};
static const char *const mode_keys[DISPLAY_MODES] = {"fast", "best"}; // une autre valeur (un ancien mode) : Best
static const char *const colour_keys[DISPLAY_COLOURS] = {"auto", "grey", "colour"};

static int mode = DISPLAY_BEST, colour = DISPLAY_AUTO;
static long read_mtime = -1; // la date du fichier lu (-1 : pas encore lu)

static long settings_mtime(void) {
    char path[600];
    struct stat st;
    return stat(settings_path(path, sizeof path), &st) == 0 ? (long)st.st_mtime : 0;
}

// La place de value dans keys ; fallback si elle n'y est pas.
static int find(const char *const *keys, int count, const char *value, int fallback) {
    for (int k = 0; value && k < count; k++) {
        if (!strcmp(keys[k], value)) return k;
    }
    return fallback;
}

// Relit le fichier s'il a changé depuis la dernière lecture (un stat : rien de cher).
static void load(void) {
    long mtime = settings_mtime();
    if (mtime == read_mtime) return;
    read_mtime = mtime;
    cJSON *json = settings_read();
    mode = find(mode_keys, DISPLAY_MODES, cJSON_GetStringValue(cJSON_GetObjectItem(json, "display")), DISPLAY_BEST);
    colour = find(colour_keys, DISPLAY_COLOURS, cJSON_GetStringValue(cJSON_GetObjectItem(json, "colour")), DISPLAY_AUTO);
    cJSON_Delete(json);
}

int display_mode(void) {
    load();
    return mode;
}

int display_colour(void) {
    load();
    return colour;
}

void display_set_mode(int m) {
    if (m < 0 || m >= DISPLAY_MODES) return;
    load();
    settings_set_string("display", mode_keys[m]);
    mode = m;
    read_mtime = settings_mtime();
}

void display_set_colour(int c) {
    if (c < 0 || c >= DISPLAY_COLOURS) return;
    load();
    settings_set_string("colour", colour_keys[c]);
    colour = c;
    read_mtime = settings_mtime();
}

// ---------------------------------------------------------------------------
// Notre GCK16 (lib/waveform.h) : la passe de Fast (display_pass) et la vidange (drain) y prennent les courses de plus. Ses
// séquences vers les gris ne servent plus.
// ---------------------------------------------------------------------------

// Son nom va dans le repère du jeu chargé : le changer quand waveform.c construit autrement (un rechargement).
static const struct quiet_waveform quiet = {
    "deux temps courts, bords plus au repos, trames égales",
    {"", "", "W", "W", "BBBWW", "BWW", "WW", "BBBWWW", "BWWW", "WWW", "BBWWWW", "BWWWW", "WWWW", "WWWWW",
     "WWWWWWW", ""},
    {"", "BBBBBBBB", "BBBBBB", "WBBBBBB", "BBBBB", "WWBBBBB", "BBBB", "WBBBB", "BBB", "WWBBB", "WWWWBBB", "BB",
     "WBB", "B", "B", ""},
    {"", "", "BWW", "WW", "BBBBBWWW", "BWWW", "WWW", "WWW", "BWWWW", "BWWWW", "WWWW", "BWWWWW", "WWWWW",
     "WWWWWW", "WWWWWWW", ""},
};

// ---------------------------------------------------------------------------
// La charge de chaque point, en plus de celle des modes d'origine (waveform.h) : celle de nos transitions,
// moins ce que GC16 aurait pris entre les mêmes gris (les modes d'origine, DU vers le noir ou le blanc
// compris, ne la changent pas), depuis toujours ; 2 octets par point. Pour la ramener vers 0 : Best choisit la longueur de
// ses poussées vers les bords (push_to) et la rend au changement de chapitre (repay) ; Fast la compte dans sa passe
// (CAP_COURSES au plus) ; et la vidange, au démarrage et aux mises en veille (display_rest).
// Une seule pour tout l'écran, partagée par les apps : en mémoire dans /tmp (le même fichier pour toutes),
// gardée dans data/system/charge à la sortie d'une app (avant : data/mangas/charge, repris une fois).
// L'état de chaque point vient du driver (screen_states) : relu, sauf si la dernière demande est la nôtre.
// ---------------------------------------------------------------------------

#define CAP_COURSES 5 // la charge d'un point au plus : cinq courses de DU (65 trames à 28 °C)
#define CHARGE_SHARED "/tmp/kobo-os-charge"
#define CHARGE_MAGIC 0x3148434b // « KCH1 »

struct charge_file {
    uint32_t magic, dirty; // dirty : changée depuis la dernière sauvegarde
    int16_t point[];
};
static struct charge_file *shared;
#define DITHERED 1000 // une image tramée d'avant (display_show_screen) : ~4000 points seuls, un carré de ~60
static int16_t *charge;
static uint8_t *states, *rails; // l'état du driver ; les codes d'une demande de Best
static uint32_t states_ticket;  // la dernière de nos demandes : states est juste si aucune autre n'a suivi

static void charge_path(char *out, size_t size, const char *app) {
    char dir[512];
    snprintf(out, size, "%s/charge", path_data(dir, sizeof dir, app));
}

// La charge gardée (data/system/charge, sinon celle d'avant : data/mangas/charge) ; 0 partout sans elle.
static void charge_read(int16_t *point, size_t n) {
    const char *apps[2] = {"system", "mangas"};
    for (int k = 0; k < 2; k++) {
        char path[600];
        charge_path(path, sizeof path, apps[k]);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        int ok = fread(point, sizeof *point, n, f) == n;
        fclose(f);
        if (ok) return;
    }
    memset(point, 0, n * sizeof *point);
}

static int charge_open(void) {
    if (charge) return 0;
    size_t n = (size_t)screen.width * screen.height, size = sizeof *shared + n * sizeof *charge;
    if (!states) states = malloc(n);
    if (!rails) rails = malloc(n);
    if (!states || !rails) return -1;
    int fd = open(CHARGE_SHARED, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) < 0) {
        if (fd >= 0) close(fd);
        return -1;
    }
    int fresh = st.st_size != (off_t)size;
    if (fresh && ftruncate(fd, size) < 0) {
        close(fd);
        return -1;
    }
    void *m = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (m == MAP_FAILED) return -1;
    shared = m;
    if (fresh || shared->magic != CHARGE_MAGIC) {
        charge_read(shared->point, n);
        shared->dirty = 0;
        shared->magic = CHARGE_MAGIC;
    }
    charge = shared->point;
    atexit(display_save);
    return 0;
}

void display_save(void) {
    if (!shared || !shared->dirty) return;
    char path[600], temporary[610];
    charge_path(path, sizeof path, "system");
    snprintf(temporary, sizeof temporary, "%s.new", path);
    size_t n = (size_t)screen.width * screen.height;
    FILE *f = fopen(temporary, "wb");
    int ok = f && fwrite(charge, sizeof *charge, n, f) == n;
    if (f) ok &= fclose(f) == 0;
    if (ok && rename(temporary, path) == 0) shared->dirty = 0;
}

// L'état du driver pour une valeur de l'écran (il garde 4 bits). Les gris 14 et 2 ont donné leurs états
// aux bords « plus » : blanc et noir (plus_free les y met aussi).
static int state_of(int v) {
    int state = 2 * (v >> 4);
    return state == WHITE_PLUS ? 30 : state == BLACK_PLUS ? 0 : state;
}

// Les gris 14 et 2 deviennent blanc et noir (voir state_of).
static void plus_free(int x0, int y0, int w, int h) {
    for (int y = y0; y < y0 + h; y++) {
        uint8_t *p = (uint8_t *)&screen.pixels[(size_t)y * screen.pixels_per_line + x0];
        for (int x = 0; x < w; x++, p += 4) {
            if (2 * (p[0] >> 4) != state_of(p[0])) p[0] = p[1] = p[2] = state_of(p[0]) ? 255 : 0;
        }
    }
}

// ---------------------------------------------------------------------------
// Best : un seul passage (once_sequences). Chaque point est suivi et va droit à sa couleur.
// ---------------------------------------------------------------------------

// Du blanc au blanc, ou du noir au noir, 6 trames ou 12 (tools/ink/export.py) : pour rendre la charge (to_edge).
#define REPAY_SHORT 28
#define REPAY_LONG 29
#define KEPT_BLACK 45 // la charge (vers le noir) jusqu'où un noir gardé est tenu

static int clamp(int v, int most) {
    return v > most ? most : v < -most ? -most : v;
}

// Le gris (0 à 15) d'un état du driver.
static int grey_now(int state) {
    return state >= WHITE_PLUS ? 15 : state <= 1 || state == 3 || state == BLACK_PLUS ? 0 : state / 2;
}

// Best suit chaque point : la teinte où il est vraiment et une mémoire de ses poussées, mises à jour à chaque demande
// (track_next, appris à la caméra). Un point demandé « gris 7 » peut être à 6 ou à 8 : la poussée suivante part de là où il
// est, son écart ne passe pas à l'écran d'après. Mesuré à l'aveugle sur 45 poussées : 0,63 niveau, sans s'accumuler. Le code
// envoyé est la poussée elle-même (-12 à 12 trames : 1 à 25), toujours droit vers la couleur, sans passer par un bord.
struct track {
    uint8_t tone, memory, grey; // grey : le gris demandé ; un autre à l'écran (un menu, une autre app) : le suivi repart de lui
};
static struct track *tracks;
static int16_t *pushes, *wanted; // rangées comme l'écran, en 1/16 de trame
static uint8_t *greys;           // le gris d'avant d'un point qui va vers une couleur, FIXED sinon
#define FIXED 255

static void track_reset(void) {
    size_t n = (size_t)screen.width * screen.height;
    if (!tracks) {
        pushes = malloc(n * sizeof *pushes), wanted = malloc(n * sizeof *wanted), greys = malloc(n);
        if (pushes && wanted && greys) tracks = malloc(n * sizeof *tracks);
    }
    for (size_t at = 0; tracks && at < n; at++) tracks[at].grey = 255;
}

static struct track track_now(size_t at) {
    struct track t = tracks[at];
    int grey = grey_now(states[at]);
    if (t.grey != grey) t = (struct track){track_tone[grey], TRACK_REST, grey};
    return t;
}

// Le code d'une poussée. Un code égal à l'état voulu, le driver ne le joue pas : le 27 le remplace. Aucune poussée (0) a son
// code aussi (13) : laisser l'état d'avant (KEEP_CODE) en jouerait une autre, sauf si l'état ne change pas.
static int push_code(int push, int state, int target) {
    if (push == 0 && state == target) return KEEP_CODE;
    return push + 13 == target ? 27 : push + 13;
}

static int push_of(int code, int target) {
    if (code == KEEP_CODE || code == target) return 0;
    if (code == REPAY_SHORT || code == REPAY_LONG) return (target ? 1 : -1) * (code == REPAY_LONG ? 12 : 6);
    return code == 27 ? target - 13 : code - 13;
}

// La poussée d'un point vers un gris, en 1/16 de trame. Vers le noir ou le blanc, les deux longueurs arrivent au bord : la
// charge choisit.
static int push_to(size_t at, int new, int c, int rank) {
    struct track t = track_now(at);
    const uint8_t *pick = track_pick[t.tone][t.memory][new];
    if (new == 0) return 16 * (pick[1] - clamp(4 * c, 64) > rank ? -9 : -12);
    if (new == 15) return 16 * (pick[0] - 12 + (pick[1] - clamp(4 * c, 64) > rank ? 2 : 0));
    return 16 * (pick[0] - 12) + pick[1] / 4;
}

// Les voisins comptent : un point reçoit une part de la poussée de ses 4 voisins au lieu de la sienne (mesuré, sur 64, par
// gris d'avant). Un blanc qu'on assombrit à côté de blancs immobiles est freiné de 60 % : sur une image en couleur, où trois
// points voisins vont à trois gris, jusqu'à 1,4 niveau de trop. pulled : la poussée vraiment reçue, en 1/16 de trame.

static inline int pulled(const int16_t *mine, long left, long right, long up, long down, int grey) {
    int gap = mine[left] + mine[right] + mine[up] + mine[down] - 4 * *mine;
    return *mine + (gap * track_pull[gap > 0][grey] >> 8);
}

// La force vraie de chaque poussée, en 1/16 de trame mesurée : 16 fois la poussée entre 27 et 33 °C. Ailleurs les trames,
// étirées, sont arrondies (à 25 °C, une poussée de 5 en vaut 5,4) : on choisit et on suit avec ce qui sera vraiment joué.
static int forces[25], forces_exact = 1;

static void forces_for(int zone) {
    static int known = -1;
    if (zone == known) return;
    known = zone;
    double factor = waveform_once_factor(zone);
    forces_exact = factor == 1;
    for (int k = 0; k < 25; k++) {
        int frames = (int)(abs(k - 12) * factor + 0.5);
        forces[k] = (k < 12 ? -1 : 1) * (int)(16 * frames / factor + 0.5);
    }
}

// La poussée à envoyer pour cette force : une part des points (rank, de 0 à 15) prend celle au-dessus.
static int push_for(int force, int rank) {
    if (forces_exact) return ((force + 12 * 16 + rank) >> 4) - 12;
    int k = (force + 12 * 16) >> 4;
    k = k > 23 ? 23 : k;
    while (k > 0 && forces[k] > force) k--;
    while (k < 23 && forces[k + 1] <= force) k++;
    int gap = forces[k + 1] - forces[k];
    return k + (16 * (force - forces[k]) + rank * gap >= 16 * gap) - 12;
}

// Une zone coupée en deux, une moitié par cœur : le calcul d'une page tient dans le temps d'un appui.
struct half {
    int x0, x1, y0, y1, top, bottom; // les lignes de cette moitié, et celles de la zone
    uint8_t *codes;
    int (*stop)(void); // un geste l'arrête (demandé par une seule moitié : lire l'écran tactile n'est pas prévu pour deux)
    int stopped;
    void (*work)(struct half *);
};

static void *run_half(void *half) {
    ((struct half *)half)->work(half);
    return NULL;
}

// -1 si un geste l'a arrêté : le résultat n'est pas entier.
static int in_halves(struct half zone, void (*work)(struct half *)) {
    struct half first = zone, second = zone;
    pthread_t thread;
    first.work = second.work = work;
    first.y1 = second.y0 = (zone.y0 + zone.y1) / 2;
    second.stop = NULL;
    int apart = pthread_create(&thread, NULL, run_half, &second) == 0;
    work(&first);
    if (apart) pthread_join(thread, NULL);
    else work(&second);
    return first.stopped ? -1 : 0;
}

// Si le point d'à côté (at, sa couleur p) change de gris.
static int moves(size_t at, const uint8_t *p) {
    return grey_now(states[at]) != state_of(p[0]) / 2;
}

// Best : la poussée de chaque point, puis son code dans out, rangé comme l'écran.
#define PULL_PASSES 3
#define KEPT_GAP 10 // un gris gardé, loin de sa teinte (1,5 niveau : ses voisins l'ont poussé) : corrigé

static void want_pushes(struct half *z) {
    for (int y = z->y0; y < z->y1 && !z->stopped; y++) {
        z->stopped = display_stopped(z->stop, y - z->y0);
        const uint8_t *p = (const uint8_t *)&screen.pixels[(size_t)y * screen.pixels_per_line + z->x0];
        const uint8_t *rank = display_dither_row(y);
        size_t at = (size_t)y * screen.width + z->x0;
        for (int x = z->x0; x < z->x1; x++, at++, p += 4) {
            int old = grey_now(states[at]), new = state_of(p[0]) / 2, c = charge[at], push = 0;
            int colour = new > 0 && new < 15 && (old != new || abs(track_now(at).tone - track_tone[new]) >= KEPT_GAP);
            if (old != new || colour) push = push_to(at, new, c, rank[x & 7]);
            // Un noir gardé pâlit tout seul (un demi-niveau à un niveau en 4 s) : à côté des noirs frais, l'ancienne image se
            // voit. Une trame noire à chaque page le tient, tant que sa charge le permet.
            else if (new == 0 && c >= -KEPT_BLACK) push = -16;
            // Un blanc gardé s'assombrit (d'un niveau) quand ses voisins bougent : poussé aussi.
            else if (new == 15 && (c <= -6 || (c <= 6 && ((x > z->x0 && moves(at - 1, p - 4)) || (x < z->x1 - 1 && moves(at + 1, p + 4)))))) push = 32;
            pushes[at] = wanted[at] = push;
            greys[at] = colour ? old : FIXED;
        }
    }
}

// Ce que les voisins enlèvent ou ajoutent, rendu d'avance : chaque point qui va vers une couleur reçoit ce qu'il voulait.
static void give_back(struct half *z) {
    for (int y = z->y0; y < z->y1 && !z->stopped; y++) {
        z->stopped = display_stopped(z->stop, y - z->y0);
        size_t at = (size_t)y * screen.width + z->x0;
        long up = y > z->top ? -screen.width : 0, down = y < z->bottom - 1 ? screen.width : 0;
        for (int x = z->x0; x < z->x1; x++, at++) {
            if (greys[at] == FIXED) continue;
            int got = pulled(&pushes[at], x > z->x0 ? -1 : 0, x < z->x1 - 1 ? 1 : 0, up, down, greys[at]);
            pushes[at] = clamp(pushes[at] + wanted[at] - got, 12 * 16);
        }
    }
}

static void code_pushes(struct half *z) {
    for (int y = z->y0; y < z->y1; y++) {
        const uint8_t *p = (const uint8_t *)&screen.pixels[(size_t)y * screen.pixels_per_line + z->x0];
        const uint8_t *rank = display_dither_row(y);
        size_t at = (size_t)y * screen.width + z->x0;
        for (int x = z->x0; x < z->x1; x++, at++, p += 4) {
            int push = push_for(pushes[at], rank[x & 7] / 4); // la fraction : une part des points, tramée
            z->codes[at] = push_code(push, states[at], state_of(p[0]));
        }
    }
}

static int plan_pushes(int x0, int y0, int w, int h, uint8_t *out, int (*stop)(void)) {
    forces_for(waveform_zone());
    struct half zone = {x0, x0 + w, y0, y0 + h, y0, y0 + h, out, stop, 0, NULL};
    if (in_halves(zone, want_pushes) < 0) return -1;
    for (int pass = 0; pass < PULL_PASSES; pass++) {
        if (in_halves(zone, give_back) < 0) return -1;
    }
    return in_halves(zone, code_pushes);
}

// Après l'envoi : où chaque point est arrivé, avec ce que ses voisins lui ont fait.
static void read_pushes(struct half *z) {
    for (int y = z->y0; y < z->y1; y++) {
        const uint8_t *p = (const uint8_t *)&screen.pixels[(size_t)y * screen.pixels_per_line + z->x0];
        size_t at = (size_t)y * screen.width + z->x0;
        for (int x = z->x0; x < z->x1; x++, at++, p += 4) pushes[at] = forces[push_of(z->codes[at], state_of(p[0])) + 12];
    }
}

static void follow_pushes(struct half *z) {
    for (int y = z->y0; y < z->y1; y++) {
        const uint8_t *p = (const uint8_t *)&screen.pixels[(size_t)y * screen.pixels_per_line + z->x0];
        size_t at = (size_t)y * screen.width + z->x0;
        long up = y > z->top ? -screen.width : 0, down = y < z->bottom - 1 ? screen.width : 0;
        for (int x = z->x0; x < z->x1; x++, at++, p += 4) {
            struct track t = track_now(at);
            int push = pulled(&pushes[at], x > z->x0 ? -1 : 0, x < z->x1 - 1 ? 1 : 0, up, down, t.grey) + 12 * 16;
            int k = push >> 4 > 23 ? 23 : push >> 4, part = push - 16 * k;
            const uint8_t(*next)[2] = &track_next[t.tone][t.memory][k];
            tracks[at] = (struct track){(next[0][0] * (16 - part) + next[1][0] * part + 8) >> 4,
                                        (next[0][1] * (16 - part) + next[1][1] * part + 8) >> 4, state_of(p[0]) / 2};
        }
    }
}

static void track_pushes(int x0, int y0, int w, int h, const uint8_t *codes) {
    struct half zone = {x0, x0 + w, y0, y0 + h, y0, y0 + h, (uint8_t *)codes, NULL, 0, NULL};
    in_halves(zone, read_pushes);
    in_halves(zone, follow_pushes);
}

// Un écran préparé d'avance : ses codes (plan_pushes), choisis depuis l'écran affiché. Il ne vaut que si rien n'a été
// affiché depuis (ticket : states_ticket), avec la même zone de température et la même image (sum) ; sinon, il est refait.
struct display_plan {
    uint8_t *rails;
    uint32_t sum, ticket;
    int zone;
    double trace, mean; // ce que cet écran laissera voir (forecast)
};

static uint32_t sum_of(void) {
    uint32_t sum = 0;
    for (int y = 0; y < screen.height; y += 7) {
        const uint32_t *row = &screen.pixels[(size_t)y * screen.pixels_per_line];
        for (int x = y % 13; x < screen.width; x += 13) sum = sum * 31 + row[x];
    }
    return sum;
}

// Avant d'afficher un écran (dans screen.pixels), ce qu'on en attend. trace : ce qui restera de l'écran d'avant dans les
// couleurs ; le relief de l'écart (ancien gris - nouveau) dans les couleurs du nouveau, en gris : chaque carré de 8 x 8
// points (un sur quatre, ça suffit) moins la moyenne des 7 x 7 carrés autour. mean : la charge moyenne de l'écran.
#define CELL 16 // un carré de 8 points tous les 16
#define CELLS 128
static void forecast(double *trace, double *mean) {
    static float cells[CELLS][CELLS];
    int rows = screen.height / CELL, columns = screen.width / CELL;
    if (rows > CELLS) rows = CELLS;
    if (columns > CELLS) columns = CELLS;
    long total = 0;
    for (int row = 0; row < rows; row++) {
        for (int column = 0; column < columns; column++) {
            int gap = 0;
            for (int y = row * CELL; y < row * CELL + 8; y++) {
                const uint32_t *pixels = &screen.pixels[(size_t)y * screen.pixels_per_line];
                for (int x = column * CELL; x < column * CELL + 8; x++) {
                    size_t at = (size_t)y * screen.width + x;
                    int new = state_of(pixels[x] & 255) / 2;
                    if (new > 0 && new < 15) gap += grey_now(states[at]) - new;
                    total += charge[at];
                }
            }
            cells[row][column] = gap / 64.f;
        }
    }
    double sum = 0;
    for (int row = 0; row < rows; row++) {
        for (int column = 0; column < columns; column++) {
            float around = 0;
            int count = 0;
            for (int r = row < 3 ? 0 : row - 3; r <= row + 3 && r < rows; r++) {
                for (int c = column < 3 ? 0 : column - 3; c <= column + 3 && c < columns; c++) around += cells[r][c], count++;
            }
            double relief = cells[row][column] - around / count;
            sum += relief * relief;
        }
    }
    *trace = sqrt(sum / (rows * columns));
    *mean = total / (64. * rows * columns);
}

struct display_plan *display_plan_new(void) {
    return calloc(1, sizeof(struct display_plan));
}

void display_plan_free(struct display_plan *plan) {
    if (plan) free(plan->rails);
    free(plan);
}

int display_plan_ready(const struct display_plan *plan) {
    return plan && plan->ticket && plan->ticket == states_ticket && screen_last_ticket() == states_ticket;
}

int display_plan(struct display_plan *plan, int (*stop)(void)) {
    if (!plan) return -1;
    plan->ticket = 0;
    if (display_mode() == DISPLAY_FAST || !charge || !states_ticket || screen_last_ticket() != states_ticket) return -1;
    if (!plan->rails) plan->rails = malloc((size_t)screen.width * screen.height);
    if (!plan->rails) return -1;
    plan->zone = waveform_zone();
    if (!tracks) track_reset();
    if (!tracks || plan_pushes(0, 0, screen.width, screen.height, plan->rails, stop) < 0) return -1;
    forecast(&plan->trace, &plan->mean);
    plan->sum = sum_of();
    plan->ticket = states_ticket;
    return 0;
}

// Sans notre forme d'onde : GC16 avec un flash.
static void flash(int x, int y, int w, int h) {
    screen_wait(screen_refresh_with(x, y, w, h, WAVEFORM_GC16, FLASH, CFA_SKIP, 0));
}

// Le bord où est un point : le noir (avec ou sans la course de plus, ou au repos), 1 ; le blanc, 2. Un gris : 0.
static int rail_side(int state) {
    return state <= BLACK_PLUS ? 1 : state >= WHITE_PLUS ? 2 : 0;
}

// Envoie les codes d'une zone (plan_pushes) et compte leur charge ; rend dès que la demande est partie. moved : les points
// qui bougent ; worst : la plus forte charge parmi eux. -1 : rien n'est affiché.
static int send_codes(int x0, int y0, int w, int h, const uint8_t *codes, int zone, long *moved, int *worst) {
    if (screen_last_ticket()) screen_wait(screen_last_ticket()); // le driver ne touche plus à son tampon
    if (screen_write_states(x0, y0, w, h, codes) < 0) return -1;
    states_ticket = screen_refresh_with(x0, y0, w, h, WAVEFORM_GCC16, NO_FLASH, CFA_SKIP, 0);
    const int8_t(*net)[32] = waveform_once_nets(zone), *potential = waveform_potential(zone);
    forces_for(zone);
    track_pushes(x0, y0, w, h, codes); // avant que states ne change
    *moved = 0, *worst = 0;
    for (int y = y0; y < y0 + h; y++) {
        const uint8_t *p = (const uint8_t *)&screen.pixels[(size_t)y * screen.pixels_per_line + x0];
        size_t at = (size_t)y * screen.width + x0;
        for (int x = 0; x < w; x++, at++, p += 4) {
            int target = state_of(p[0]);
            if (codes[at] != KEEP_CODE && codes[at] != target) {
                charge[at] += net[codes[at]][target] - potential[target / 2] + potential[grey_now(states[at])];
                ++*moved;
                if (abs(charge[at]) > *worst) *worst = abs(charge[at]);
            }
            states[at] = target;
        }
    }
    shared->dirty = 1;
    return 0;
}

// Best : rend dès que la demande est partie. -1 : rien n'est affiché (pas nos séquences).
static int show_once(int x0, int y0, int w, int h, const struct display_plan *plan) {
    long start = now_ms();
    int zone = waveform_zone(), whole = w == screen.width && h == screen.height;
    if (!waveform_once()) return -1;
    if (!tracks) track_reset();
    if (!tracks) return -1;
    int planned = plan && whole && plan->ticket && plan->ticket == states_ticket && plan->zone == zone &&
                  plan->sum == sum_of();
    const uint8_t *codes = planned ? plan->rails : rails;
    if (!planned) plan_pushes(x0, y0, w, h, rails, NULL);
    long chosen = now_ms();
    if (screen_last_ticket()) screen_wait(screen_last_ticket());
    long free_ms = now_ms(), moved;
    int worst;
    if (send_codes(x0, y0, w, h, codes, zone, &moved, &worst) < 0) return -1;
    long sent = now_ms();
    printf("Best : choix %ld ms%s, attente %ld ms, envoi %ld ms ; %ld points, charge au plus %d\n",
           chosen - start, planned ? " (préparé d'avance)" : "", free_ms - chosen,
           sent - free_ms, moved, worst);
    fflush(stdout);
    return 0;
}

static void show_best(int x0, int y0, int w, int h, const struct display_plan *plan);
static void fast_show(int x0, int y0, int w, int h);

// 1 si la zone a autre chose que du noir et du blanc purs.
static int has_greys(int x0, int y0, int w, int h) {
    for (int y = y0; y < y0 + h; y++) {
        const uint32_t *row = &screen.pixels[(size_t)y * screen.pixels_per_line + x0];
        for (int x = 0; x < w; x++) {
            uint32_t c = row[x] | 0xFF000000;
            if (c != 0xFF000000 && c != 0xFFFFFFFF) return 1;
        }
    }
    return 0;
}

void display_show(int x, int y, int w, int h) {
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > screen.width) w = screen.width - x;
    if (y + h > screen.height) h = screen.height - y;
    if (w <= 0 || h <= 0) return;
    if (display_mode() == DISPLAY_FAST) fast_show(x, y, w, h);
    else show_best(x, y, w, h, NULL);
}

void display_show_planned(const struct display_plan *plan) {
    if (display_mode() == DISPLAY_FAST) display_show(0, 0, screen.width, screen.height);
    else show_best(0, 0, screen.width, screen.height, plan);
}

// Best, en un seul passage. Sans notre forme d'onde (ou sans l'état des points) : GC16 avec un flash pour des gris, DU pour
// du noir et blanc.
static void show_best(int x0, int y0, int w, int h, const struct display_plan *plan) {
    int known = states_ticket && screen_last_ticket() == states_ticket;
    if (!known && screen_last_ticket()) screen_wait(screen_last_ticket()); // l'état d'une demande finie
    if (charge_open() == 0 && waveform_load(&quiet) == 0 && (known || screen_states(states) == 0)) {
        plus_free(x0, y0, w, h); // une image préparée n'en a pas : sa somme (display_plan) ne change pas
        if (show_once(x0, y0, w, h, plan) == 0) return;
    }
    if (has_greys(x0, y0, w, h)) flash(x0, y0, w, h);
    else screen_refresh_with(x0, y0, w, h, WAVEFORM_DU, NO_FLASH, CFA_SKIP, 0);
}

// ---------------------------------------------------------------------------
// Un écran qui en remplace un autre (lib/ui : une grande zone) : GLR16, le mode d'origine « REAGL ». Mesuré à
// la caméra, un écran blanc après des carrés gris, des traits et un damier fins (à côté d'un blanc resté blanc) :
// notre course (Best et Fast) laisse jusqu'à 0,4 niveau de trace (plus claire où était un gris clair, plus
// sombre sur les traits fins), GL16 0,3, GLR16 0,06 à 0,19. GLR16 est aussi l'équilibre des modes d'origine (il
// ne change pas la charge), là où notre course de plus pour tous les blancs (0,15) la fait monter à chaque
// écran : bloquée à trois courses, des points ne la prennent plus et se voient à côté des autres (essayé : le
// chat de l'écran de veille revenait, plus sombre). Sur six navigations de l'accueil (Lecture, la bibliothèque,
// Fichiers, et retour), la trace passe de 0,05-0,16 niveau à 0,04-0,08 (le bruit de la caméra : 0,04) ; ce qui
// reste, surtout sous une image en couleur. GLR16 dure ~530 ms ; le noir et le blanc
// n'y bougent qu'après 9 trames.
// ---------------------------------------------------------------------------

// La valeur qui garde un point à son état (un état impair, des modes d'origine : le bord, ou le gris d'à côté).
static int value_of(int state) {
    if (!(state & 1)) return state / 2 * 17;
    return state >= 29 ? 255 : state <= 3 ? 0 : (state - 1) / 2 * 17;
}

// Les points restés à leur course de plus (28 et 4 : la passe de Fast, la vidange) remis au blanc et au noir
// en A2, qui n'y fait rien (ses trames n'ont rien de 28 à 30 ni de 4 à 0, ni depuis 29, 31, 1 et 3) : GLR16 les
// prendrait pour des gris, ferait clignoter ces blancs et pâlir ces noirs (8 trames vers le blanc).
static void plus_return(int x0, int y0, int w, int h) {
    int top = -1, bottom = -1;
    for (int y = y0; y < y0 + h; y++) {
        const uint8_t *s = &states[(size_t)y * screen.width + x0];
        for (int x = 0; x < w; x++) {
            if (s[x] == WHITE_PLUS || s[x] == BLACK_PLUS) {
                if (top < 0) top = y;
                bottom = y;
                break;
            }
        }
    }
    static uint32_t *image; // chaque point à son état, ceux de la course de plus au bord
    if (top < 0 || (!image && !(image = malloc((size_t)screen.width * screen.height * 4)))) return;
    // A2 ne les bouge pas, comme notre forme d'onde : la charge de ce retour est la sienne.
    const int8_t(*net)[32] = waveform_load(&quiet) == 0 ? waveform_nets(waveform_zone()) : NULL;
    for (int y = top; y <= bottom; y++) {
        for (size_t at = (size_t)y * screen.width + x0; at < (size_t)y * screen.width + x0 + w; at++) {
            int state = states[at] == WHITE_PLUS ? 30 : states[at] == BLACK_PLUS ? 0 : states[at], v = value_of(state);
            image[at] = RGB(v, v, v);
            if (net) charge[at] += net[states[at]][2 * (v >> 4)];
            states[at] = 2 * (v >> 4);
        }
    }
    if (net) shared->dirty = 1;
    uint32_t *pixels = screen.pixels;
    int per_line = screen.pixels_per_line;
    screen.pixels = image, screen.pixels_per_line = screen.width;
    states_ticket = screen_refresh_with(x0, top, w, bottom + 1 - top, WAVEFORM_A2, NO_FLASH, CFA_SKIP, 0);
    screen.pixels = pixels, screen.pixels_per_line = per_line;
    screen_wait(states_ticket);
}

// 1 si plus d'un point sur dix de la zone est gris (ni noir ni blanc), avant (l'état des points, s'il est connu)
// ou après (l'image) : un point sur 16 compté.
static int greyish(int x0, int y0, int w, int h, int known) {
    long greys = 0, all = 0;
    for (int y = y0; y < y0 + h; y += 4) {
        const uint8_t *p = (const uint8_t *)&screen.pixels[(size_t)y * screen.pixels_per_line + x0];
        const uint8_t *s = &states[(size_t)y * screen.width + x0];
        for (int x = 0; x < w; x += 4, all++) {
            int now = known ? s[x] : 30, v = p[4 * x];
            greys += (now > BLACK_PLUS && now < WHITE_PLUS) || (v != 0 && v != 255);
        }
    }
    return greys * 10 > all;
}

// Les points de l'écran d'avant (l'état des points), noirs ou blancs, entourés de l'autre (leurs 4 voisins) :
// une image tramée (Fast) en a beaucoup ; un texte, des traits, des aplats, presque aucun. Un point sur 4 compté.
static long dithered(int x0, int y0, int w, int h) {
    long alone = 0;
    for (int y = y0 + 1; y < y0 + h - 1; y += 2) {
        const uint8_t *s = &states[(size_t)y * screen.width];
        for (int x = x0 + 1; x < x0 + w - 1; x += 2) {
            int side = rail_side(s[x]), other = 3 - side;
            alone += side && rail_side(s[x - 1]) == other && rail_side(s[x + 1]) == other &&
                     rail_side(s[x - screen.width]) == other && rail_side(s[x + screen.width]) == other;
        }
    }
    return alone;
}

void display_show_screen(int x, int y, int w, int h) {
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > screen.width) w = screen.width - x;
    if (y + h > screen.height) h = screen.height - y;
    if (w <= 0 || h <= 0) return;
    if (screen_last_ticket()) screen_wait(screen_last_ticket()); // une demande à la fois sur ces points
    int known = states_ticket && screen_last_ticket() == states_ticket;
    known = charge_open() == 0 && (known || screen_states(states) == 0);
    // Beaucoup de gris (une page, une image) : GLR16 les ferait passer par le sombre (mesuré : flash 34-45 sur
    // une page en couleur, contre ~6 pour Best) ; le mode choisi, alors.
    if (greyish(x, y, w, h, known)) {
        printf("écran %dx%d : beaucoup de gris, l'affichage choisi\n", w, h);
        fflush(stdout);
        display_show(x, y, w, h);
        return;
    }
    if (known) plus_return(x, y, w, h);
    // Fast : DU, deux fois plus vite, sauf après une image tramée (mesuré, la bibliothèque et ses couvertures :
    // une trace de 0,15 niveau avec DU, 0,05 avec GLR16 ; sans image, la même trace).
    if (display_mode() == DISPLAY_FAST && known) {
        long alone = dithered(x, y, w, h);
        printf("écran %dx%d, Fast : %ld points seuls avant, %s\n", w, h, alone, alone < DITHERED ? "DU" : "GLR16");
        fflush(stdout);
        if (alone < DITHERED) {
            fast_show(x, y, w, h);
            return;
        }
    }
    screen_refresh_with(x, y, w, h, WAVEFORM_GLR16, NO_FLASH, CFA_SKIP, 0);
}

// ---------------------------------------------------------------------------
// Fast : la passe. DU laisse la trace de l'écran d'avant là où il était tramé (mesuré, de vraies pages d'OG :
// 0,18 à 0,21 niveau ; des carrés tramés, jusqu'à 0,4) : les points d'une trame partis vers le blanc restent
// un peu gris, et les blancs entre eux aussi. Une seconde après le changement, sans geste, la course de plus
// (invisible : vers le bord où le point est déjà) pour une part des points arrivés au blanc ou au noir,
// d'autant plus grande que leurs voisins (4) étaient de l'autre couleur ; et pour une part des « trous » (un
// blanc entre des noirs denses partis, ou l'inverse). Les parts sont celles mesurées à la caméra sur des carrés
// tramés, des traits, un damier et des aplats, puis à 70 % sur de vraies pages : la trace passe de 0,21 à 0,09.
// Puis retour au bord par A2 (sans bouger les points ; DU, lui, ferait clignoter un point « plus »). Comptée :
// au-delà de CAP_COURSES courses de DU, un point ne la prend pas (simulé sur 206 écrans d'OG, à trois : ~1 sur
// 4 à la longue).
// ---------------------------------------------------------------------------

#define PASS_MS 1000                                          // la passe, après une seconde sans geste
static const uint8_t pass_share[5] = {45, 34, 25, 15, 11}; // sur 64, selon les voisins de l'autre couleur
#define PASS_HOLE 22                                          // sur 64, un trou
static uint8_t *before;                                       // l'état des points avant le dernier changement
static int pass_x, pass_y, pass_w, pass_h;
static long pass_ms; // l'heure de la passe (0 : aucune)
static uint32_t pass_ticket; // la demande du changement : la passe n'a lieu que si aucune autre n'a suivi

// Fast : DU. L'état des points avant et après est gardé pour la passe.
static void fast_show(int x0, int y0, int w, int h) {
    int known = states_ticket && screen_last_ticket() == states_ticket;
    if (!known && charge_open() == 0) {
        if (screen_last_ticket()) screen_wait(screen_last_ticket()); // l'état d'une demande finie
        known = screen_states(states) == 0;
    }
    if (known && !before) before = malloc((size_t)screen.width * screen.height);
    if (!known || !before) {
        screen_refresh_with(x0, y0, w, h, WAVEFORM_DU, NO_FLASH, CFA_SKIP, 0);
        return;
    }
    plus_return(x0, y0, w, h); // DU ferait clignoter un point « plus » qui reste blanc
    uint32_t ticket = screen_refresh_with(x0, y0, w, h, WAVEFORM_DU, NO_FLASH, CFA_SKIP, 0);
    for (int y = y0; y < y0 + h; y++) { // DU prend l'état de chaque point, même d'un gris qu'il ne bouge pas
        const uint8_t *p = (const uint8_t *)&screen.pixels[(size_t)y * screen.pixels_per_line + x0];
        size_t at = (size_t)y * screen.width + x0;
        memcpy(&before[at], &states[at], w);
        for (int x = 0; x < w; x++, p += 4) states[at + x] = 2 * (p[0] >> 4);
    }
    states_ticket = pass_ticket = ticket;
    pass_x = x0, pass_y = y0, pass_w = w, pass_h = h;
    pass_ms = now_ms() + PASS_MS;
}

long display_pass_wait_ms(void) {
    if (!pass_ms) return -1;
    long left = pass_ms - now_ms();
    return left > 0 ? left : 0;
}

// Les voisins (4) du point at, dans l'état d'avant, du côté side (rail_side).
static int sides_around(size_t at, int x, int y, int side) {
    return (x > 0 && rail_side(before[at - 1]) == side) + (x + 1 < screen.width && rail_side(before[at + 1]) == side) +
           (y > 0 && rail_side(before[at - screen.width]) == side) +
           (y + 1 < screen.height && rail_side(before[at + screen.width]) == side);
}

// Un point parti du côté side vers l'autre, entouré (avant) d'au moins 2 du même côté : du noir (ou du blanc) dense.
static int dense_left(size_t at, int x, int y, int side) {
    return rail_side(before[at]) == side && rail_side(states[at]) == 3 - side && sides_around(at, x, y, side) >= 2;
}

static int hashed(int x, int y) {
    return (int)(((uint32_t)x * 0x9E3779B1u ^ (uint32_t)y * 0x85EBCA77u) * 0xC2B2AE35u >> 26);
}

// La part (sur 64) d'un point au bord side (rail_side : 1 noir, 2 blanc) de charge c, penchée par sa charge : sa
// course de plus la pousse vers ce bord. Plus souvent si elle la ramène vers 0, moins si elle l'en éloigne (de 0
// à deux courses : jusqu'à PASS_LEAN % de plus ou de moins). Sans ça, simulé sur un chapitre de webtoon en
// Fast : la charge des points s'étale jusqu'à la limite (écart 43 trames), et ~27 % des points choisis
// à la fin refusent la passe (leur trace reste).
#define PASS_LEAN 80
#define PASS_LEAN_HOLE 64 // un trou : toujours, à charge nulle
static int leaning(int share, int c, int side, int course) {
    int away = side == 2 ? c : -c, far = abs(c) < 2 * course ? abs(c) : 2 * course;
    int lean = PASS_LEAN * far / (2 * course);
    share = share * (100 + (away > 0 ? -lean : lean)) / 100;
    return share > 64 ? 64 : share;
}

void display_pass(int (*stop)(void)) {
    if (!pass_ms) return;
    pass_ms = 0;
    if (display_mode() != DISPLAY_FAST || screen_last_ticket() != pass_ticket || states_ticket != pass_ticket) return;
    long start = now_ms();
    if (waveform_load(&quiet) < 0) return;
    static uint8_t *chosen; // 1 : le point prend la course de plus
    static uint32_t *image; // chaque point à son état, ceux de la passe à leur course de plus
    size_t n = (size_t)screen.width * screen.height;
    if ((!chosen && !(chosen = malloc(n))) || (!image && !(image = malloc(n * 4)))) return;
    int zone = waveform_zone(), course = waveform_course(zone), limit = CAP_COURSES * course;
    const int8_t(*net)[32] = waveform_nets(zone);
    int x0 = pass_x, y0 = pass_y, w = pass_w, h = pass_h, top = -1, bottom = -1;
    long whites = 0, blacks = 0, refused = 0;
    // Le choix (un geste l'arrête : rien n'est encore changé), seulement pour un point au noir ou au blanc.
    for (int y = y0; y < y0 + h; y++) {
        for (int x = x0; x < x0 + w; x++) {
            size_t at = (size_t)y * screen.width + x;
            int was = rail_side(before[at]), now = states[at] == 30 ? 2 : states[at] == 0 ? 1 : 0, take = 0;
            if (was && now && was != now) {
                take = hashed(x, y) < leaning(pass_share[sides_around(at, x, y, was)], charge[at], now, course);
            } else if (was && now && hashed(x, y) < PASS_HOLE) { // un trou : d'abord le hasard, le moins cher
                int other = 3 - now, dense = (x > 0 && dense_left(at - 1, x - 1, y, other)) +
                                             (x + 1 < screen.width && dense_left(at + 1, x + 1, y, other)) +
                                             (y > 0 && dense_left(at - screen.width, x, y - 1, other)) +
                                             (y + 1 < screen.height && dense_left(at + screen.width, x, y + 1, other));
                take = dense >= 3 && hashed(y, x) < leaning(PASS_LEAN_HOLE, charge[at], now, course);
            }
            chosen[at] = take;
        }
        if (display_stopped(stop, y - y0)) return;
    }
    for (int y = y0; y < y0 + h; y++) {
        for (size_t at = (size_t)y * screen.width + x0; at < (size_t)y * screen.width + x0 + w; at++) {
            int state = states[at];
            image[at] = RGB(state / 2 * 17, state / 2 * 17, state / 2 * 17);
            if (!chosen[at]) continue;
            int plus = state == 30 ? WHITE_PLUS : BLACK_PLUS;
            if (abs(charge[at] + net[state][plus] + net[plus][state]) > limit) {
                refused++;
                continue;
            }
            image[at] = RGB(plus / 2 * 17, plus / 2 * 17, plus / 2 * 17);
            charge[at] += net[state][plus];
            states[at] = plus;
            state == 30 ? whites++ : blacks++;
            if (top < 0) top = y;
            bottom = y;
        }
    }
    if (top < 0) return;
    long ink = now_ms();
    uint32_t *pixels = screen.pixels;
    int per_line = screen.pixels_per_line;
    screen.pixels = image, screen.pixels_per_line = screen.width;
    states_ticket = screen_refresh_with(x0, top, w, bottom + 1 - top, WAVEFORM_GCK16, NO_FLASH, CFA_SKIP, 0);
    screen.pixels = pixels, screen.pixels_per_line = per_line;
    shared->dirty = 1;
    screen_wait(states_ticket);
    plus_return(x0, top, w, bottom + 1 - top);
    printf("passe Fast : %ld blancs, %ld noirs (%ld refusés : la charge), choix %ld ms, encre %ld ms\n", whites, blacks,
           refused, ink - start, now_ms() - ink);
    fflush(stdout);
}

void display_clean(void) {
    display_show_screen(0, 0, screen.width, screen.height);
}

// Le démarrage et le réveil : 1, avec un flash (sans traces) ; 0, sans flash (GLR16, une trace légère reste).
#define REFRESH_FLASH 1

// ---------------------------------------------------------------------------
// La vidange : la charge ne revient vers 0 que par des courses de plus au bord où le point est déjà (au noir
// pour une charge vers le blanc, au blanc pour une charge vers le noir) ; un flash, équilibré, n'y change rien.
// Tout l'écran au noir (GC16), où chaque point chargé vers le blanc prend ses courses noires (BLACK_PLUS, puis
// retour par A2, qui ne le bouge pas) ; puis, s'il y en a de chargés vers le noir, tout au blanc, où ils prennent
// leurs courses blanches (WHITE_PLUS) ; enfin l'image, deux fois (GC16). Chaque point au plus près de 0 (jamais
// plus loin qu'avant ; CAP_COURSES au plus), en autant de tours qu'il en faut à tous sauf un point sur DRAIN_TAIL.
// Au démarrage, toujours ; à la mise en veille (display_rest, quand personne ne regarde), seulement si plus d'un
// point sur DRAIN_SHARE est au-delà de DRAIN_FROM courses, ou si la charge moyenne dépasse une demi-course. Pas
// ailleurs : la charge ne se voit pas après un flash (mesuré à la caméra, après 90 pages : moins de 0,2 niveau pour
// 100 trames), et la vidange, elle, se voit. Un geste l'arrête entre deux tours : l'image tout de suite. Mesuré : un
// tour ~370 ms, le noir ~440 ms, le blanc ~300 ms, l'image ~740 ms ; cinq tours de chaque côté : 5,1 s.
// ---------------------------------------------------------------------------

#define DRAIN_SHARE 20 // la mise en veille vide la charge si plus d'un point sur 20 est au-delà de DRAIN_FROM courses,
#define DRAIN_FROM 4   // ou si la charge moyenne dépasse une demi-course (DRAIN_MEAN, en 8es de course) ;
#define DRAIN_MEAN 4
#define DRAIN_SIDE 100 // le côté qui a plus d'un point sur 100 à une course ou plus de 0 (vers le blanc, vers le noir)…
#define DRAIN_TAIL 200 // … chaque point ramené au plus près de 0, en autant de tours qu'il en faut à tous sauf un sur 200

// La charge moyenne, la plus forte (en valeur absolue) et les points au-delà de far, pour le journal.
static void charge_stats(double *mean, int *worst, long *beyond, int far) {
    size_t n = (size_t)screen.width * screen.height;
    long sum = 0;
    *worst = 0, *beyond = 0;
    for (size_t at = 0; at < n; at++) {
        sum += charge[at];
        if (abs(charge[at]) > *worst) *worst = abs(charge[at]);
        *beyond += abs(charge[at]) > far;
    }
    *mean = (double)sum / n;
}

// Un côté de la vidange : tout l'écran au noir (side 1) ou au blanc (-1), en GC16 ; puis ses courses, tour par
// tour : au tour r, les points qui en prennent au moins r (courses, de ce signe) vont à la course de plus
// (invisible : ils sont déjà au bord), puis y reviennent (plus_return, compté). image : la place de l'écran.
// Rend les tours faits : moins que rounds si stop a rendu 1 (vu avant chaque tour).
static int drain_side(uint32_t *image, const int8_t *courses, int side, int rounds, const int8_t (*net)[32],
                      int (*stop)(void)) {
    size_t n = (size_t)screen.width * screen.height;
    int rail = side > 0 ? 0 : 30, plus = side > 0 ? BLACK_PLUS : WHITE_PLUS, v = rail / 2 * 17, p = plus / 2 * 17;
    for (size_t at = 0; at < n; at++) image[at] = RGB(v, v, v);
    states_ticket = screen_refresh_with(0, 0, screen.width, screen.height, WAVEFORM_GC16, FLASH, CFA_SKIP, 0);
    screen_wait(states_ticket);
    memset(states, rail, n);
    for (int r = 1; r <= rounds; r++) {
        if (stop && stop()) return r - 1;
        int top = -1, bottom = -1;
        for (int y = 0; y < screen.height; y++) {
            for (size_t at = (size_t)y * screen.width; at < (size_t)(y + 1) * screen.width; at++) {
                int takes = courses[at] * side >= r;
                image[at] = takes ? RGB(p, p, p) : RGB(v, v, v);
                if (!takes) continue;
                charge[at] += net[rail][plus];
                states[at] = plus;
                if (top < 0) top = y;
                bottom = y;
            }
        }
        shared->dirty = 1;
        states_ticket = screen_refresh_with(0, top, screen.width, bottom + 1 - top, WAVEFORM_GCK16, NO_FLASH, CFA_SKIP, 0);
        screen_wait(states_ticket);
        plus_return(0, top, screen.width, bottom + 1 - top); // au bord, compté
    }
    return rounds;
}

// La vidange, puis l'image : 1. always : au démarrage (par le noir, même sans charge) ; sinon seulement si la
// charge le demande (rien n'est affiché : 0). stop : un geste qui l'arrête (NULL : aucun). why : pour le journal
// (le démarrage, la veille), qui dit aussi quand elle n'a pas lieu.
static int drain(const char *why, int always, int (*stop)(void)) {
    size_t n = (size_t)screen.width * screen.height;
    if (screen_last_ticket()) screen_wait(screen_last_ticket());
    if (charge_open() < 0 || waveform_load(&quiet) < 0) {
        if (always) display_flash();
        return always;
    }
    int zone = waveform_zone(), course = waveform_course(zone), worst_before, worst_after;
    double mean_before, mean_after;
    long far_before, far_after;
    charge_stats(&mean_before, &worst_before, &far_before, DRAIN_FROM * course);
    if (!always && far_before * DRAIN_SHARE <= (long)n && fabs(mean_before) * 8 <= DRAIN_MEAN * course) {
        printf("vidange (%s) : pas besoin, charge moyenne %+.1f, %.1f %% des points au-delà de %d courses\n", why,
               mean_before, 100.0 * far_before / n, DRAIN_FROM);
        fflush(stdout);
        return 0;
    }
    long start = now_ms();
    uint32_t *image = malloc(n * 4); // le noir ou le blanc, puis chaque tour de courses
    int8_t *courses = malloc(n);     // les courses de chaque point : vers le noir (> 0) ou le blanc (< 0)
    if (!image || !courses) {
        free(image), free(courses);
        display_flash();
        return 1;
    }
    const int8_t(*net)[32] = waveform_nets(zone);
    // Une course : l'aller et le retour (au noir < 0, au blanc > 0).
    int down = net[0][BLACK_PLUS] + net[BLACK_PLUS][0], up = net[30][WHITE_PLUS] + net[WHITE_PLUS][30];
    // Les courses de chaque point, jusqu'au plus près de 0 (jamais plus loin qu'avant ; CAP_COURSES au plus).
    long ahead[2] = {0, 0};                         // à une course ou plus de 0 : vers le blanc, vers le noir
    long need[2][CAP_COURSES + 1];                  // les points de chaque côté qui prennent k courses
    memset(need, 0, sizeof need);
    for (size_t at = 0; at < n; at++) {
        int c = charge[at], one = c > 0 ? down : up, k = 0;
        while (k < CAP_COURSES && abs(c + (k + 1) * one) < abs(c + k * one)) k++;
        courses[at] = c > 0 ? k : -k;
        need[c < 0][k]++;
        ahead[c < 0] += abs(c) >= course;
    }
    // Chaque côté : seulement s'il a assez de points loin de 0 ; ses tours, ceux de tous ses points sauf un sur
    // DRAIN_TAIL (les quelques points les plus chargés n'en prennent pas plus : ~370 ms par tour).
    int side_on[2], rounds[2];
    for (int k = 0; k < 2; k++) {
        side_on[k] = always || ahead[k] * DRAIN_SIDE > (long)n;
        long beyond = 0;
        rounds[k] = 0;
        for (int r = CAP_COURSES; r >= 1 && !rounds[k]; r--) {
            beyond += need[k][r];
            if (beyond * DRAIN_TAIL > (long)n || (always && beyond)) rounds[k] = r;
        }
        if (!side_on[k]) rounds[k] = 0;
    }
    int blacks = rounds[0], whites = rounds[1];
    long points = 0;
    for (size_t at = 0; at < n; at++) {
        int side = courses[at] < 0, k = abs(courses[at]);
        if (k > rounds[side]) k = rounds[side];
        courses[at] = side ? -k : k;
        points += k > 0;
    }
    uint32_t *pixels = screen.pixels;
    int per_line = screen.pixels_per_line;
    screen.pixels = image, screen.pixels_per_line = screen.width;
    int black_done = drain_side(image, courses, 1, blacks, net, stop), white_done = 0, stopped = black_done < blacks;
    long dark = now_ms();
    if (whites && !stopped) white_done = drain_side(image, courses, -1, whites, net, stop);
    stopped = stopped || white_done < whites;
    long light = now_ms();
    screen.pixels = pixels, screen.pixels_per_line = per_line;
    charge_stats(&mean_after, &worst_after, &far_after, DRAIN_FROM * course);
    // L'image, deux fois : après le noir et les courses, un seul flash laisse une trace de l'écran d'avant et
    // des points qui les ont prises (mesuré à la caméra : 0,14 niveau, contre 0,06 pour le flash seul ; ~0,05
    // par course) ; le second les efface (0,06). La charge gardée pendant l'encre (au prochain démarrage, elle
    // doit être celle de l'écran).
    display_flash();
    display_save();
    display_wait();
    if (!stopped) display_flash(); // arrêtée : l'image une fois
    display_wait();
    free(image), free(courses);
    printf("vidange (%s%s) : %ld ms en tout ; noir %ld ms (%d tours sur %d), blanc %ld ms (%d sur %d), %ld points, "
           "l'image %ld ms ; charge moyenne %+.1f -> %+.1f, au plus %d -> %d, au-delà de %d courses %ld -> %ld points "
           "(vers le blanc %ld, vers le noir %ld)\n",
           why, stopped ? ", arrêtée par un geste" : "", now_ms() - start, dark - start, black_done, blacks,
           light - dark, white_done, whites, points, now_ms() - light, mean_before, mean_after, worst_before,
           worst_after, DRAIN_FROM, far_before, far_after, ahead[0], ahead[1]);
    fflush(stdout);
    return 1;
}

void display_boot(void) {
    if (REFRESH_FLASH) drain("démarrage", 1, NULL);
    else display_show_screen(0, 0, screen.width, screen.height);
}

void display_rest(int (*stop)(void)) {
    if (!REFRESH_FLASH) display_show_screen(0, 0, screen.width, screen.height);
    else if (!drain("veille", 0, stop)) display_flash();
}

void display_refresh(void) {
    if (!REFRESH_FLASH) display_show_screen(0, 0, screen.width, screen.height);
    else { // un seul flash laissait les couleurs de l'écran de veille, resté longtemps
        display_flash();
        display_flash();
    }
}

// L'écran tout blanc ou tout noir (Best), puis rounds passages de trames de plus du même côté, pour les points trop
// chargés de l'autre (ils y sont déjà : ça ne se voit pas). -1 : rien n'est fait.
static int to_edge(int white, int zone, int rounds) {
    size_t n = (size_t)screen.width * screen.height;
    long moved;
    int worst;
    uint32_t *plain = malloc(n * 4), *pixels = screen.pixels;
    if (!tracks) track_reset();
    if (!plain || !tracks) {
        free(plain);
        return -1;
    }
    memset(plain, white ? 255 : 0, n * 4);
    int per_line = screen.pixels_per_line;
    screen.pixels = plain, screen.pixels_per_line = screen.width;
    plan_pushes(0, 0, screen.width, screen.height, rails, NULL);
    int sent = send_codes(0, 0, screen.width, screen.height, rails, zone, &moved, &worst);
    for (int round = 0; round < rounds && sent == 0; round++) {
        for (size_t at = 0; at < n; at++) {
            int owed = white ? -charge[at] : charge[at];
            rails[at] = owed >= 9 ? REPAY_LONG : owed >= 4 ? REPAY_SHORT : KEEP_CODE;
        }
        sent = send_codes(0, 0, screen.width, screen.height, rails, zone, &moved, &worst);
    }
    screen.pixels = pixels, screen.pixels_per_line = per_line;
    free(plain);
    return sent;
}

// Rendre la charge avant un flash (Best). Un chapitre sombre emmène les points vers le noir (mesuré : -57 trames en 58
// pages) et rien d'invisible ne la rend en lisant. Ici, l'écran va au blanc, puis les points qui en doivent prennent des
// trames blanches de plus (ils y sont déjà : ça ne se voit pas). ~1 s en tout ; rien si la charge moyenne est petite. Filmé
// après un chapitre sombre : la trace qui reste après le flash, 0,52 niveau sans, 0,22 avec.
#define REPAY_MEAN 20   // la charge moyenne, d'un côté ou de l'autre, à partir de laquelle on la rend
#define REPAY_ROUNDS 4
static void repay(void) {
    if (display_mode() != DISPLAY_BEST || charge_open() < 0 || !waveform_once()) return;
    double before, after;
    int worst;
    long far, start = now_ms();
    charge_stats(&before, &worst, &far, 0);
    if (fabs(before) < REPAY_MEAN || screen_states(states) < 0) return;
    to_edge(before < 0, waveform_zone(), REPAY_ROUNDS);
    screen_wait(states_ticket);
    charge_stats(&after, &worst, &far, 0);
    printf("charge rendue avant le flash : %+.1f -> %+.1f, au plus %d, en %ld ms\n", before, after, worst, now_ms() - start);
}

// La même chose sans rien changer à l'écran affiché : seuls ses points blancs et noirs, chacun de son côté.
#define REPAY_QUIET 8
int display_repay(int (*stop)(void)) {
    if (display_mode() != DISPLAY_BEST || charge_open() < 0 || !waveform_once() || !tracks) return 1;
    if (!states_ticket || screen_last_ticket() != states_ticket) return 1; // l'écran n'est plus le nôtre
    double before, after;
    int worst, round = 0, stopped = 0;
    long far, moved = 1, start = now_ms();
    charge_stats(&before, &worst, &far, 0);
    size_t n = (size_t)screen.width * screen.height;
    for (; round < REPAY_QUIET; round++) {
        if ((stopped = stop())) break;
        long owing = 0;
        for (size_t at = 0; at < n; at++) {
            int grey = grey_now(states[at]), owed = grey == 15 ? -charge[at] : grey == 0 ? charge[at] : 0;
            rails[at] = owed >= 9 ? REPAY_LONG : owed >= 4 ? REPAY_SHORT : KEEP_CODE;
            owing += owed >= 9;
        }
        if (owing * DRAIN_SIDE < (long)n) break; // presque plus rien à rendre
        if (send_codes(0, 0, screen.width, screen.height, rails, waveform_zone(), &moved, &worst) < 0) break;
    }
    charge_stats(&after, &worst, &far, 0);
    printf("charge rendue sur l'écran affiché : %+.1f -> %+.1f, %d passages, %ld ms%s\n", before, after, round, now_ms() - start,
           stopped ? ", arrêtée par un geste" : "");
    fflush(stdout);
    return !stopped;
}

// Un refresh au lieu de l'écran d'après, quand il le faut (Best) : la charge moyenne est descendue trop loin vers le noir
// (un long chapitre sombre). Pas pour une trace, même forte : en lisant, le flash gêne plus qu'elle.
#define WORN_CHARGE 40
#define FLASH_GAP 6 // au moins autant de pages entre deux refresh
static int pages_since_flash;

int display_needs_flash(const struct display_plan *plan) {
    if (display_mode() != DISPLAY_BEST || charge_open() < 0 || !states_ticket || screen_last_ticket() != states_ticket) return 0;
    double trace, mean;
    if (display_plan_ready(plan)) trace = plan->trace, mean = plan->mean;
    else forecast(&trace, &mean);
    pages_since_flash++;
    int now = mean <= -WORN_CHARGE && pages_since_flash > FLASH_GAP;
    printf("prévu : trace %.2f, charge %+.1f, %d pages depuis le refresh%s\n", trace, mean, pages_since_flash,
           now ? " : refresh (charge)" : "");
    return now;
}

void display_flash(void) {
    long start = now_ms();
    pages_since_flash = 0;
    display_wait(); // par-dessus des points encore en mouvement, le driver ajoute une passe à lui, qu'on ne compte pas
    repay();
    screen_refresh_with(0, 0, screen.width, screen.height, WAVEFORM_GC16, FLASH, CFA_SKIP, 0);
    if (tracks) track_reset();
    printf("flash : GC16, tout l'écran, après %ld ms d'attente\n", now_ms() - start);
    fflush(stdout);
}

// Le refresh en cours de lecture : tout l'écran s'éclaircit jusqu'au blanc, puis l'écran d'après en part. Pas de noir, à la
// différence de display_flash. Les points sombres d'avant reçoivent des trames blanches de plus : leur trace part.
#define FADE_ROUNDS 1
void display_fade(void) {
    long start = now_ms();
    double mean;
    int worst;
    long far;
    if (display_mode() != DISPLAY_BEST || charge_open() < 0 || !waveform_once()) {
        display_flash();
        return;
    }
    charge_stats(&mean, &worst, &far, 0);
    if (to_edge(1, waveform_zone(), mean > -REPAY_MEAN ? FADE_ROUNDS : REPAY_ROUNDS) < 0) {
        display_flash();
        return;
    }
    pages_since_flash = 0;
    display_show(0, 0, screen.width, screen.height);
    printf("refresh doux, charge %+.1f avant, %ld ms\n", mean, now_ms() - start);
    fflush(stdout);
}

void display_wait(void) {
    if (screen_last_ticket()) screen_wait(screen_last_ticket());
}

void display_forget(void) {
    states_ticket = 0;
}
