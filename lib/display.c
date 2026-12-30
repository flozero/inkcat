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
// Les réglages : data/system/settings.json, « colour » (auto, grey, colour)
// ---------------------------------------------------------------------------

const char *const display_colour_names[DISPLAY_COLOURS] = {"Auto", "Black & white", "Colour"};
static const char *const colour_keys[DISPLAY_COLOURS] = {"auto", "grey", "colour"};

static int colour = DISPLAY_AUTO;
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
    colour = find(colour_keys, DISPLAY_COLOURS, cJSON_GetStringValue(cJSON_GetObjectItem(json, "colour")), DISPLAY_AUTO);
    cJSON_Delete(json);
}

int display_colour(void) {
    load();
    return colour;
}

void display_set_colour(int c) {
    if (c < 0 || c >= DISPLAY_COLOURS) return;
    load();
    settings_set_string("colour", colour_keys[c]);
    colour = c;
    read_mtime = settings_mtime();
}

// ---------------------------------------------------------------------------
// Notre GCK16 (lib/waveform.h) : la vidange (drain) y prend les courses de plus. Ses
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
// compris, ne la changent pas), depuis toujours ; 2 octets par point. Pour la ramener vers 0 : on choisit la longueur de
// ses poussées vers les bords (push_to) et la rend au changement de chapitre (repay) ; le second passage en rend aussi (display_settle)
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
static int16_t *charge;
static uint8_t *states, *rails; // l'état du driver ; les codes d'une demande
static uint8_t *before;         // l'état des points avant le dernier changement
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
// Un seul passage (once_sequences). Chaque point est suivi et va droit à sa couleur.
// ---------------------------------------------------------------------------

// Du blanc au blanc, ou du noir au noir, 6 trames ou 12 (tools/ink/export.py) : pour rendre la charge (to_edge).
#define REPAY_SHORT 28
#define REPAY_LONG 29
#define HELD_BLACK 15 // la charge (vers le noir) jusqu'où un noir gardé est tenu, une trame par page (plus loin, l'ancienne image revient)
#define KEPT_BLACK 45 // la même, au second passage

static int clamp(int v, int most) {
    return v > most ? most : v < -most ? -most : v;
}

// Le gris (0 à 15) d'un état du driver.
static int grey_now(int state) {
    return state >= WHITE_PLUS ? 15 : state <= 1 || state == 3 || state == BLACK_PLUS ? 0 : state / 2;
}

// On suit chaque point : la teinte où il est vraiment et une mémoire de ses poussées, mises à jour à chaque demande
// (track_next, appris à la caméra). Un point demandé « gris 7 » peut être à 6 ou à 8 : la poussée suivante part de là où il
// est, son écart ne passe pas à l'écran d'après. Mesuré à l'aveugle sur 45 poussées : 0,63 niveau, sans s'accumuler. Le code
// envoyé est la poussée elle-même (-12 à 12 trames : 1 à 25), toujours droit vers la couleur, sans passer par un bord.
struct track {
    uint8_t tone, memory, grey; // grey : le gris demandé ; un autre à l'écran (un menu, une autre app) : le suivi repart de lui
};
static struct track *tracks;

static int16_t *pushes, *wanted; // rangées comme l'écran, en 1/16 de trame
static int8_t *leans;            // ce que le repos ajoute à la poussée (display_plan : on ne sait pas encore quand la page sera tournée)
static uint8_t *greys;           // le gris d'avant d'un point qui va vers une couleur, FIXED sinon
#define FIXED 255

static void black_curves(void);
static void rest_table(void);
static void track_reset(void) {
    size_t n = (size_t)screen.width * screen.height;
    if (!tracks) {
        pushes = malloc(n * sizeof *pushes), wanted = malloc(n * sizeof *wanted), greys = malloc(n), leans = malloc(n);
        if (pushes && wanted && greys && leans) tracks = malloc(n * sizeof *tracks);
        black_curves(), rest_table();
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

// Vers le noir : plus le point était clair, plus la poussée est longue. Trop longue, il finit plus noir que les noirs gardés ;
// trop courte, plus pâle : dans les deux cas l'ancienne image se voit. Mesuré à la caméra sur des pages noires, en trames
// depuis le gris 1 et depuis le blanc, en racine entre les deux ; en couleur, un peu plus.
static int in_colours;           // display_set_colours
static int16_t to_black[2][16]; // [en couleur][gris d'avant], en 1/16 de trame

static void black_curves(void) {
    static const double first[2] = {3.5, 5}, last[2] = {10.5, 12};
    for (int k = 0; k < 2; k++) {
        for (int old = 1; old < 16; old++) to_black[k][old] = 16 * (first[k] + (last[k] - first[k]) * sqrt((old - 1) / 14.)) + 0.5;
    }
}

void display_set_colours(int coloured) {
    in_colours = coloured != 0;
}

// Une page restée affichée retient son encre : ce qui part du noir arrive trop foncé dans un gris, ce qui part du blanc trop
// clair, et la bulle d'avant se lit dans la page. Mesuré à la caméra, en centièmes de niveau, sur sept pages, contre les mêmes
// parties d'un écran tout blanc (un flash seul laisse lui aussi la page d'avant) : après 1,1 s, puis après 1,8 s et plus (6 s : pareil).
// Des lettres noires tombées dans un gris moyen, page restée 3 s : un niveau d'écart avant, 0 à 0,2 ensuite. Corrigé deux fois avec ce qui
// restait, sur ces pages et dans le lecteur : ce ne sont plus tout à fait les écarts mesurés.
#define REST_FROM 1100
#define REST_FULL 1800
#define RESTED 256 // une page restée REST_FULL ou plus ; 0 : REST_FROM ou moins
#define NO_REST -1 // le second passage : l'encre vient de bouger
static const double rest_old[6] = {0, 1.7, 4.3, 7.6, 11.3, 15}, rest_new[5] = {1.7, 4, 6.5, 9.1, 12.2}; // les gris mesurés
static const int8_t rest_miss[2][6][5] = {
    {{-32, -60, -62, 0, -24}, {-2, -36, -42, -20, -20}, {55, -8, -12, -36, -6}, {36, 12, 10, -18, -8}, {34, -4, -4, 10, -22}, {5, 18, 5, 30, 20}},
    {{-62, -92, -118, -40, -50}, {-36, -72, -88, -40, -24}, {42, -16, -52, -90, -12}, {40, 18, -18, -22, -4}, {40, 14, 4, 16, -16}, {20, 40, 35, 50, 40}},
};
static int16_t misses[2][16][16]; // [longtemps][gris d'avant][gris voulu], en 1/16 de l'unité de teinte (0,15 niveau)

static int place(const double *known, int count, double v, double *part) {
    int k = 0;
    while (k < count - 2 && v > known[k + 1]) k++;
    *part = (v - known[k]) / (known[k + 1] - known[k]);
    *part = *part < 0 ? 0 : *part > 1 ? 1 : *part;
    return k;
}

static void rest_table(void) {
    for (int old = 0; old < 16; old++) {
        for (int new = 1; new < 15; new++) {
            double a, b;
            int i = place(rest_old, 6, old, &a), j = place(rest_new, 5, new, &b);
            for (int k = 0; k < 2 && old != new; k++) {
                const int8_t(*m)[5] = &rest_miss[k][i];
                double miss = (m[0][j] * (1 - b) + m[0][j + 1] * b) * (1 - a) + (m[1][j] * (1 - b) + m[1][j + 1] * b) * a;
                misses[k][old][new] = lround(miss / 100 / 0.15 * 16);
            }
        }
    }
}

static long shown_at; // l'heure du dernier affichage (pas du second passage)

static int rest_now(void) {
    long ms = now_ms() - shown_at;
    return ms <= REST_FROM ? 0 : ms >= REST_FULL ? RESTED : (ms - REST_FROM) * RESTED / (REST_FULL - REST_FROM);
}

// De combien un point manque son gris après ce repos.
static int miss_of(int old, int new, int rest) {
    return rest < 0 ? 0 : (misses[0][old][new] * (RESTED - rest) + misses[1][old][new] * rest) / RESTED;
}

#define BLACK_LEAN 20 // vers le noir depuis le blanc : une trame de plus par 20 de charge vers le blanc ; une de moins par 20 vers le noir, depuis tout gris
// Vers le blanc : une trame de moins par WHITE_LEAN de charge vers le blanc, au-delà de WHITE_FROM (trois au plus). Une trame de
// moins laisse un blanc 0,4 niveau trop gris, deux 0,9 : à partir de 16 de charge, comme avant, l'ancienne image se voyait dans
// les blancs après une centaine d'écrans. Avec WHITE_GAP et DUE, sur une vraie lecture rejouée (245 écrans en couleur) : 24 % des blancs trop
// gris -> 3 % (calculé) ; les points tachés, filmés après 100 écrans, 3,5 % -> 0,9 % puis 2,5 % (la mesure bouge d'une séance à l'autre).
#define WHITE_LEAN 8
#define WHITE_FROM 60

// La charge se voit aussi dans les couleurs : un point trop poussé vers le noir y arrive trop clair, vers le blanc trop foncé, et on
// relit des pages affichées bien avant. Mesuré à la caméra, la correction allumée ou non au hasard sur 80 écrans : pour 100 trames, 1,7
// niveau dans les gris 3 à 5, 1,1 à 2,7 dans les 6 à 8, 0,5 dans les 9 à 11, presque rien au-dessus ; corrigé, 0 à 0,3 dans les 3 à 8.
// Pas dans les gris 1 et 2 : chaque passage y ajoutait 6 à 9 trames vers le noir, et la charge montait sans fin.
// Rend ce que la charge c ajoute à la teinte d'un point qui va vers le gris new, en 1/16 de l'unité de teinte.
#define TINT_MOST 100
static int charge_tint(int c, int new) {
    int force = new < 3 || new > 11 ? 0 : new <= 8 ? 120 : 40;
    return -clamp(c, TINT_MOST) * force / 64;
}

// La poussée d'un point vers un gris, en 1/16 de trame. Sa charge la penche : sans ça, elle monte d'une page à l'autre, et
// ramène l'ancienne image dans les noirs.
static int push_to(size_t at, int new, int c, int rank, int rest) {
    struct track t = track_now(at);
    const uint8_t *pick = track_pick[t.tone][t.memory][new];
    if (new == 0) {
        int old = grey_now(states[at]);
        return -clamp(to_black[in_colours][old] + clamp(c, 80) * 16 / (c < 0 ? BLACK_LEAN : BLACK_LEAN * 15 / old), 12 * 16);
    }
    if (new == 15) {
        int less = c > WHITE_FROM ? clamp((c - WHITE_FROM) * 16 / WHITE_LEAN, 3 * 16) : 0;
        return 16 * (pick[0] - 12 + (pick[1] - clamp(4 * c, 64) > rank ? 2 : 0)) - less;
    }
    int push = 16 * (pick[0] - 12) + pick[1] / 4, miss = miss_of(grey_now(states[at]), new, rest) + charge_tint(c, new);
    if (!miss) return push;
    // Viser plus loin d'autant : une part du chemin vers le gris d'à côté.
    int side = (miss < 0 && new < 14) || new == 1 ? 1 : -1;
    int next = 16 * (pick[2 * side] - 12) + pick[2 * side + 1] / 4;
    return clamp(push - (next - push) * miss / (16 * (track_tone[new + side] - track_tone[new])), 12 * 16);
}

// Les voisins comptent : un point reçoit une part de la poussée de ses 4 voisins au lieu de la sienne (mesuré, sur 64, par
// gris d'avant). Un blanc qu'on assombrit à côté de blancs immobiles est freiné de 60 % : sur une image en couleur, où trois
// points voisins vont à trois gris, jusqu'à 1,4 niveau de trop. La table vient de carrés unis : sur 12 écrans d'une vraie lecture
// filmée, les voisins comptent deux fois moins (>> 9 : la moitié). pulled : la poussée vraiment reçue, en 1/16 de trame.

static inline int pulled(const int16_t *mine, long left, long right, long up, long down, int grey) {
    int gap = mine[left] + mine[right] + mine[up] + mine[down] - 4 * *mine;
    return *mine + (gap * track_pull[gap > 0][grey] >> 9);
}

// La force vraie de chaque poussée, en 1/16 de trame à 29 °C : ses trames, étirées selon la zone et arrondies (à 25 °C, 5 en font
// 6), fois la vitesse de l'encre, au degré près. On choisit et on suit avec ce qui sera vraiment joué. Les mêmes poussées de 27 à
// 33 °C laissaient le texte de la page d'avant dans les gris : un point parti du noir arrivait un niveau trop clair à chaud.
// Vers le blanc aussi : y garder toutes ses trames à chaud fait monter la charge, et les blancs se tachent plus (filmé, 32 °C : 4,1 % contre 2,1).
static int forces[25];
static int charge_scale = 256; // la charge est comptée en trames jouées : au froid, il en faut plus pour le même effet (sur 256)

static void forces_for(int zone) {
    static int known = -1, known_celsius;
    int celsius = screen_temperature();
    if (zone == known && celsius == known_celsius) return;
    known = zone, known_celsius = celsius;
    double factor = waveform_once_factor(zone), speed = waveform_speed(celsius);
    charge_scale = (int)(256 / factor + 0.5);
    for (int k = 0; k < 25; k++) {
        int frames = (int)(abs(k - 12) * factor + 0.5);
        forces[k] = (k < 12 ? -1 : 1) * (int)(16 * frames * speed + 0.5);
    }
}

// La poussée à envoyer pour cette force : une part des points (rank, de 0 à 15) prend celle au-dessus.
static int push_for(int force, int rank) {
    int k = (force + 12 * 16) >> 4;
    k = k > 23 ? 23 : k < 0 ? 0 : k;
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
    int rest;       // le repos de la page affichée (rest_now)
    uint8_t *brief; // les codes pour une page tournée vite, ou NULL (codes : pour une page restée affichée)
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

// La poussée de chaque point, puis son code dans out, rangé comme l'écran.
#define PULL_PASSES 3
#define KEPT_GAP 10 // un gris gardé, loin de sa teinte (1,5 niveau : ses voisins l'ont poussé) : corrigé

// Le second passage (settle) : la même image, un instant après. Il ne touche que les points encore loin de leur teinte.
#define SECOND_GAP 8 // à cet écart ou plus (1,2 niveau)
#define WHITE_GAP 2  // un blanc trop gris : dès 0,3 niveau, ça se voit sur une grande surface
#define WHITE_FIX 2  // les trames blanches rendues par unité d'écart (12 au plus). Deux en tout, et rien sur les points chargés, laissaient
#define WHITE_CAP 75 // les anciennes pages dans les blancs. Filmé après 200 écrans d'une vraie lecture : 2 à 3 % de points tachés -> 0,5 %
// Un point qui vient d'arriver au noir rend là un tiers de sa charge vers le blanc, à partir de DUE (12 trames au plus).
// En couleur, la première poussée vers le noir est déjà au plus long (to_black) : sans ça, la charge ne redescendait pas
// avant le chapitre d'après, et les blancs, freinés par elle (WHITE_LEAN), gardaient l'ancienne image. Pas un noir gardé : ça
// redessinait les vieilles pages.
#define DUE 12
#define NEAR_PUSH 6  // trames vers son bord pour un noir ou un blanc gardé dont les 4 voisins sont partis à l'autre bord
static int second;

// La poussée d'un point noir ou blanc au second passage, en 1/16 de trame.
static int second_push(const struct half *z, size_t at, int x, int y, const uint8_t *p, int new, int c) {
    int old = grey_now(before[at]), line = screen.pixels_per_line * 4, other = 0, gone = 0;
    const int inside[4] = {x > z->x0, x < z->x1 - 1, y > z->top, y < z->bottom - 1};
    const int step[4] = {-4, 4, -line, line}, next[4] = {-1, 1, -screen.width, screen.width};
    for (int k = 0; k < 4; k++) {
        if (!inside[k]) continue;
        int grey = state_of(p[step[k]]) / 2;
        other += grey != new;
        gone += grey == 15 - new && abs(grey_now(before[at + next[k]]) - grey) > 7;
    }
    // Au milieu du blanc : la charge rendue, sans que ça se voie (au milieu du noir, elle redessinait les vieilles pages).
    if (new == 15 && !other && c <= -8) return 16 * (c <= -24 ? 8 : 4);
    // Un point gardé, à côté de points partis à l'autre bord : ils l'ont tiré avec eux.
    if (old != new || !gone) return 0;
    if (new == 0) return c - NEAR_PUSH >= -KEPT_BLACK ? -4 * NEAR_PUSH * gone : 0;
    return c + NEAR_PUSH <= KEPT_BLACK ? 4 * NEAR_PUSH * gone : 0;
}

static void want_pushes(struct half *z) {
    for (int y = z->y0; y < z->y1 && !z->stopped; y++) {
        z->stopped = display_stopped(z->stop, y - z->y0);
        const uint8_t *p = (const uint8_t *)&screen.pixels[(size_t)y * screen.pixels_per_line + z->x0];
        const uint8_t *rank = display_dither_row(y);
        size_t at = (size_t)y * screen.width + z->x0;
        for (int x = z->x0; x < z->x1; x++, at++, p += 4) {
            int old = grey_now(states[at]), new = state_of(p[0]) / 2, c = charge[at] * charge_scale / 256, push = 0;
            int colour = new > 0 && new < 15 && (old != new || abs(track_now(at).tone + charge_tint(c, new) / 16 - track_tone[new]) >= KEPT_GAP);
            int lean = 0;
            if (second) {
                int gap = abs(track_now(at).tone + charge_tint(c, new) / 16 - track_tone[new]);
                colour = new > 0 && new < 15 && gap >= SECOND_GAP;
                if (colour) push = push_to(at, new, c, rank[x & 7], NO_REST);
                else if (new == 0 || new == 15) push = second_push(z, at, x, y, p, new, c);
                if (new == 0 && grey_now(before[at]) != 0 && c >= DUE) push = -16 * clamp(c / 3, 12);
                else if (!push && new == 0 && gap >= SECOND_GAP && c >= -KEPT_BLACK) push = -16;
                else if (!push && new == 15 && track_tone[15] - track_now(at).tone >= WHITE_GAP && c <= WHITE_CAP) push = 16 * clamp(WHITE_FIX * gap, 12);
            } else if (old != new || colour) {
                push = push_to(at, new, c, rank[x & 7], z->rest);
                if (z->brief && colour) lean = clamp(push - push_to(at, new, c, rank[x & 7], 0), 127);
            }
            // Un noir gardé pâlit tout seul (un demi-niveau à un niveau en 4 s) : à côté des noirs frais, l'ancienne image se
            // voit. Une trame noire à chaque page le tient, tant que sa charge le permet.
            else if (new == 0 && c >= -HELD_BLACK) push = -16;
            // Un blanc gardé s'assombrit (d'un niveau) quand ses voisins bougent : poussé aussi.
            else if (new == 15 && (c <= -6 || (c <= 6 && ((x > z->x0 && moves(at - 1, p - 4)) || (x < z->x1 - 1 && moves(at + 1, p + 4)))))) push = 32;
            pushes[at] = wanted[at] = push;
            greys[at] = colour ? old : FIXED;
            leans[at] = lean;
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
            if (z->brief) z->brief[at] = leans[at] ? push_code(push_for(pushes[at] - leans[at], rank[x & 7] / 4), states[at], state_of(p[0])) : z->codes[at];
        }
    }
}

static int plan_pushes(int x0, int y0, int w, int h, uint8_t *out, int (*stop)(void), int rest, uint8_t *brief) {
    forces_for(waveform_zone());
    struct half zone = {x0, x0 + w, y0, y0 + h, y0, y0 + h, out, stop, 0, NULL, rest, brief};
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
            int push = clamp(pulled(&pushes[at], x > z->x0 ? -1 : 0, x < z->x1 - 1 ? 1 : 0, up, down, t.grey), 12 * 16) + 12 * 16;
            int k = push >> 4 > 23 ? 23 : push >> 4, part = push - 16 * k;
            const uint8_t(*next)[2] = &track_next[t.tone][t.memory][k];
            // Au second passage, 200 ms après, l'encre n'a pas glissé : ce qu'un point sans poussée perd d'une page à l'autre est déjà compté.
            int still = z->rest < 0 ? 16 * (track_next[t.tone][t.memory][12][0] - t.tone) : 0;
            int new = state_of(p[0]) / 2, tone = (next[0][0] * (16 - part) + next[1][0] * part + miss_of(grey_now(states[at]), new, z->rest) - still + 8) >> 4;
            tracks[at] = (struct track){tone < 0 ? 0 : tone >= TRACK_TONES ? TRACK_TONES - 1 : tone,
                                        z->rest < 0 && push == 12 * 16 ? t.memory : (next[0][1] * (16 - part) + next[1][1] * part + 8) >> 4, new};
        }
    }
}

static void track_pushes(int x0, int y0, int w, int h, const uint8_t *codes, int rest) {
    struct half zone = {x0, x0 + w, y0, y0 + h, y0, y0 + h, (uint8_t *)codes, NULL, 0, NULL, rest, NULL};
    in_halves(zone, read_pushes);
    in_halves(zone, follow_pushes);
}

// Un écran préparé d'avance : ses codes (plan_pushes), choisis depuis l'écran affiché. Il ne vaut que si rien n'a été
// affiché depuis (ticket : states_ticket), avec la même zone de température et la même image (sum) ; sinon, il est refait.
struct display_plan {
    uint8_t *rails, *brief; // pour une page restée affichée, et pour une page tournée vite : on choisit à l'appui
    uint32_t sum, ticket;
    int zone;
};

static uint32_t sum_of(void) {
    uint32_t sum = 0;
    for (int y = 0; y < screen.height; y += 7) {
        const uint32_t *row = &screen.pixels[(size_t)y * screen.pixels_per_line];
        for (int x = y % 13; x < screen.width; x += 13) sum = sum * 31 + row[x];
    }
    return sum;
}

struct display_plan *display_plan_new(void) {
    return calloc(1, sizeof(struct display_plan));
}

void display_plan_free(struct display_plan *plan) {
    if (plan) free(plan->rails), free(plan->brief);
    free(plan);
}

int display_plan_ready(const struct display_plan *plan) {
    return plan && plan->ticket && plan->ticket == states_ticket && screen_last_ticket() == states_ticket;
}

int display_plan(struct display_plan *plan, int (*stop)(void)) {
    if (!plan) return -1;
    plan->ticket = 0;
    if (!charge || !states_ticket || screen_last_ticket() != states_ticket) return -1;
    if (!plan->rails) plan->rails = malloc((size_t)screen.width * screen.height);
    if (!plan->brief) plan->brief = malloc((size_t)screen.width * screen.height);
    if (!plan->rails || !plan->brief) return -1;
    plan->zone = waveform_zone();
    if (!tracks) track_reset();
    if (!tracks || plan_pushes(0, 0, screen.width, screen.height, plan->rails, stop, RESTED, plan->brief) < 0) return -1;
    plan->sum = sum_of();
    plan->ticket = states_ticket;
    return 0;
}

// Sans notre forme d'onde : GC16 avec un flash.
static void flash(int x, int y, int w, int h) {
    screen_wait(screen_refresh_with(x, y, w, h, WAVEFORM_GC16, FLASH, CFA_SKIP, 0));
}

// Envoie les codes d'une zone (plan_pushes) et compte leur charge ; rend dès que la demande est partie. moved : les points
// qui bougent ; worst : la plus forte charge parmi eux. -1 : rien n'est affiché.
static int send_codes(int x0, int y0, int w, int h, const uint8_t *codes, int zone, long *moved, int *worst, int rest) {
    if (screen_last_ticket()) screen_wait(screen_last_ticket()); // le driver ne touche plus à son tampon
    if (screen_write_states(x0, y0, w, h, codes) < 0) return -1;
    states_ticket = screen_refresh_with(x0, y0, w, h, WAVEFORM_GCC16, NO_FLASH, CFA_SKIP, 0);
    const int8_t(*net)[32] = waveform_once_nets(zone), *potential = waveform_potential(zone);
    forces_for(zone);
    track_pushes(x0, y0, w, h, codes, rest); // avant que states ne change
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

// Rend dès que la demande est partie. -1 : rien n'est affiché (pas nos séquences).
static int show_once(int x0, int y0, int w, int h, const struct display_plan *plan) {
    long start = now_ms();
    int zone = waveform_zone(), whole = w == screen.width && h == screen.height, rest = rest_now();
    if (!waveform_once()) return -1;
    if (!tracks) track_reset();
    if (!tracks) return -1;
    int planned = plan && whole && plan->ticket && plan->ticket == states_ticket && plan->zone == zone &&
                  plan->sum == sum_of();
    const uint8_t *codes = !planned ? rails : rest >= RESTED / 2 ? plan->rails : plan->brief;
    if (!planned) plan_pushes(x0, y0, w, h, rails, NULL, rest, NULL);
    long chosen = now_ms();
    if (screen_last_ticket()) screen_wait(screen_last_ticket());
    long free_ms = now_ms(), moved;
    int worst;
    if (send_codes(x0, y0, w, h, codes, zone, &moved, &worst, rest) < 0) return -1;
    shown_at = start;
    long sent = now_ms();
    printf("page : choix %ld ms%s, attente %ld ms, envoi %ld ms ; %ld points, charge au plus %d\n",
           chosen - start, planned ? " (préparé d'avance)" : "", free_ms - chosen,
           sent - free_ms, moved, worst);
    fflush(stdout);
    return 0;
}

static void show_best(int x0, int y0, int w, int h, const struct display_plan *plan);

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

// Le second passage d'un écran (display_show_page), attendu.
static int settling;
static uint32_t *settle_pixels; // l'écran (pas une image préparée d'avance)
static int settle_per_line;
static long settle_at; // son heure

// Tout l'écran est remplacé : plus rien à finir.
static void settle_cancel(int w, int h) {
    if (w == screen.width && h == screen.height) settling = 0;
}

void display_show(int x, int y, int w, int h) {
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > screen.width) w = screen.width - x;
    if (y + h > screen.height) h = screen.height - y;
    if (w <= 0 || h <= 0) return;
    settle_cancel(w, h);
    show_best(x, y, w, h, NULL);
}

// Un seul passage. Sans notre forme d'onde (ou sans l'état des points) : GC16 avec un flash pour des gris, DU pour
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
// notre course laisse jusqu'à 0,4 niveau de trace (plus claire où était un gris clair, plus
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

// Les points restés à leur course de plus (28 et 4 : la vidange) remis au blanc et au noir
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

void display_show_screen(int x, int y, int w, int h) {
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > screen.width) w = screen.width - x;
    if (y + h > screen.height) h = screen.height - y;
    if (w <= 0 || h <= 0) return;
    settle_cancel(w, h);
    if (screen_last_ticket()) screen_wait(screen_last_ticket()); // une demande à la fois sur ces points
    int known = states_ticket && screen_last_ticket() == states_ticket;
    known = charge_open() == 0 && (known || screen_states(states) == 0);
    // Beaucoup de gris (une page, une image) : GLR16 les ferait passer par le sombre (mesuré : flash 34-45 sur
    // une page en couleur, contre ~6 pour nos séquences) : display_show, alors.
    if (greyish(x, y, w, h, known)) {
        printf("écran %dx%d : beaucoup de gris, nos séquences\n", w, h);
        fflush(stdout);
        display_show(x, y, w, h);
        return;
    }
    if (known) plus_return(x, y, w, h);
    screen_refresh_with(x, y, w, h, WAVEFORM_GLR16, NO_FLASH, CFA_SKIP, 0);
}

// ---------------------------------------------------------------------------
// Une page, en deux passages : l'image tout de suite, puis un second passage qui corrige les points restés loin de leur teinte
// et rend de la charge là où ça ne se voit pas. Filmé à 60 images par seconde : aucun flash.
// ---------------------------------------------------------------------------

#define CHARGE_FAR 65 // pour le journal : la charge que peu de points doivent dépasser
#define SETTLE_MS 200 // le second passage part quand l'encre du premier a fini

static void charge_stats(double *mean, int *worst, long *beyond, int far);

void display_show_page(const struct display_plan *plan) {
    size_t n = (size_t)screen.width * screen.height;
    int ready = charge_open() == 0 && (before || (before = malloc(n)));
    if (ready) memcpy(before, states, n);
    show_best(0, 0, screen.width, screen.height, plan);
    settle_pixels = screen.pixels, settle_per_line = screen.pixels_per_line;
    settling = ready;
    settle_at = now_ms() + SETTLE_MS;
}

int display_settling(void) {
    return settling;
}

long display_settle_wait_ms(void) {
    if (!settling) return -1;
    long left = settle_at - now_ms();
    return left > 0 ? left : 0;
}

void display_settle(int (*stop)(void)) {
    if (display_settle_wait_ms() != 0) return;
    if (stop && stop()) { // la page d'après le remplacera, sinon on y revient
        settle_at = now_ms() + 300;
        return;
    }
    settling = 0;
    if (screen_last_ticket()) screen_wait(screen_last_ticket());
    if (!states_ticket || screen_last_ticket() != states_ticket || !tracks || !waveform_once()) return; // l'écran n'est plus le nôtre
    uint32_t *pixels = screen.pixels;
    int per_line = screen.pixels_per_line, worst;
    long moved, far;
    double mean;
    screen.pixels = settle_pixels, screen.pixels_per_line = settle_per_line;
    second = 1;
    plan_pushes(0, 0, screen.width, screen.height, rails, NULL, NO_REST, NULL);
    second = 0;
    send_codes(0, 0, screen.width, screen.height, rails, waveform_zone(), &moved, &worst, NO_REST);
    screen.pixels = pixels, screen.pixels_per_line = per_line;
    charge_stats(&mean, &worst, &far, CHARGE_FAR);
    printf("second passage : %ld points, charge %+.1f, au plus %d, %ld points au-delà de %d, %d °C\n", moved, mean, worst, far, CHARGE_FAR,
           screen_temperature());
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

// L'écran tout blanc ou tout noir, puis rounds passages de trames de plus du même côté, pour les points trop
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
    plan_pushes(0, 0, screen.width, screen.height, rails, NULL, NO_REST, NULL);
    int sent = send_codes(0, 0, screen.width, screen.height, rails, zone, &moved, &worst, NO_REST);
    for (int round = 0; round < rounds && sent == 0; round++) {
        for (size_t at = 0; at < n; at++) {
            int owed = white ? -charge[at] : charge[at];
            rails[at] = owed >= 9 ? REPAY_LONG : owed >= 4 ? REPAY_SHORT : KEEP_CODE;
        }
        sent = send_codes(0, 0, screen.width, screen.height, rails, zone, &moved, &worst, NO_REST);
    }
    screen.pixels = pixels, screen.pixels_per_line = per_line;
    free(plain);
    return sent;
}

// Rendre la charge avant un flash. Un chapitre sombre emmène les points vers le noir (mesuré : -57 trames en 58
// pages) et rien d'invisible ne la rend en lisant. Ici, l'écran va au blanc, puis les points qui en doivent prennent des
// trames blanches de plus (ils y sont déjà : ça ne se voit pas). ~1 s en tout ; rien si la charge moyenne est petite. Filmé
// après un chapitre sombre : la trace qui reste après le flash, 0,52 niveau sans, 0,22 avec.
#define REPAY_MEAN 20   // la charge moyenne, d'un côté ou de l'autre, à partir de laquelle on la rend
#define REPAY_ROUNDS 4
static void repay(void) {
    if (charge_open() < 0 || !waveform_once()) return;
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
    if (charge_open() < 0 || !waveform_once() || !tracks) return 1;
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
        if (send_codes(0, 0, screen.width, screen.height, rails, waveform_zone(), &moved, &worst, NO_REST) < 0) break;
    }
    charge_stats(&after, &worst, &far, 0);
    printf("charge rendue sur l'écran affiché : %+.1f -> %+.1f, %d passages, %ld ms%s\n", before, after, round, now_ms() - start,
           stopped ? ", arrêtée par un geste" : "");
    fflush(stdout);
    return !stopped;
}

void display_flash(void) {
    long start = now_ms();
    settle_cancel(screen.width, screen.height);
    display_wait(); // par-dessus des points encore en mouvement, le driver ajoute une passe à lui, qu'on ne compte pas
    repay();
    screen_refresh_with(0, 0, screen.width, screen.height, WAVEFORM_GC16, FLASH, CFA_SKIP, 0);
    if (tracks) track_reset();
    printf("flash : GC16, tout l'écran, après %ld ms d'attente\n", now_ms() - start);
    fflush(stdout);
}

void display_wait(void) {
    if (screen_last_ticket()) screen_wait(screen_last_ticket());
}

void display_forget(void) {
    states_ticket = 0;
}
