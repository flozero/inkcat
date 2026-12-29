#include "waveform.h"

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "miniz.h"
#include "screen.h"

#define STOCK "/data/init_bin/wf_lut.gz"  // la forme d'onde de l'écran, chargée au démarrage
#define LOADED "/tmp/kobo-os-waveform"    // le nom du jeu chargé, jusqu'au redémarrage
#define DRIVER_MAX (3 << 20) // le tampon du driver pour la forme d'onde (WAVEFORM_SIZE) : il ne vérifie pas

// Le fichier (version 0x72, lue en 0x50) : pour chaque zone de température (13) et chaque mode,
// l'adresse de ses trames (en 0xC0) et leur taille (en 0x8C0), sur 4 octets, poids fort d'abord.
// Une trame : 256 octets, 2 bits par transition (état d'avant * 32 + état voulu, de 0 à 31 : le gris
// fois deux), 0 : rien, 1 : vers le noir, 2 : vers le blanc.
#define VERSION 0x72
#define ZONES 13
#define ADDRESS(zone, mode) (0xC0 + (zone) * 0x40 + 4 * (mode))
#define LENGTH(zone, mode) (0x8C0 + (zone) * 0x40 + 4 * (mode))
#define FRAME 256
#define MAX_FRAMES 64
#define MODE_DU 1
#define MODE_GC16 2
#define MODE_GCK16 8
#define MODE_GCC16 10
#define LIVE "/dev/regal_waveform" // la forme d'onde du driver, en mémoire
#define MEASURED_DU 12.5 // les trames de DU quand les séquences ont été mesurées (29-30 °C)
#define LEARNED_AT 29    // la température où le suivi des points a été appris (°C)
#define THRESHOLDS 0x80  // les températures où commence chaque zone (°C, un octet chacune)

// La charge en plus de chaque transition de notre GCK16 (waveform.h), par zone, [zone][avant][voulu] ; la course
// de DU (ses trames) ; et les seuils des zones.
static int8_t nets[ZONES][32][32];
static uint8_t courses[ZONES], thresholds[ZONES];
static int8_t potentials[ZONES][16]; // la charge des modes d'origine, du noir à chaque gris
static int built;
static int8_t once_nets[ZONES][32][32];
static uint32_t once_at; // la place de ces séquences dans notre fichier, pour la première zone

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3];
}

static void put32(uint8_t *p, uint32_t v) {
    p[0] = v >> 24, p[1] = v >> 16, p[2] = v >> 8, p[3] = v;
}

// La forme d'onde d'origine, décompressée : l'en-tête gzip sauté, puis le deflate (miniz).
static uint8_t *read_stock(size_t *size) {
    FILE *f = fopen(STOCK, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *gz = n > 18 ? malloc(n) : NULL;
    if (gz && fread(gz, 1, n, f) != (size_t)n) n = 0;
    fclose(f);
    if (!gz || n <= 18 || gz[0] != 0x1f || gz[1] != 0x8b || gz[2] != 8) {
        free(gz);
        return NULL;
    }
    long at = 10, flags = gz[3];
    if (flags & 4) at += 2 + (gz[at] | gz[at + 1] << 8); // des données en plus
    if (flags & 8) while (at < n && gz[at++]) {}         // le nom du fichier
    if (flags & 16) while (at < n && gz[at++]) {}        // un commentaire
    if (flags & 2) at += 2;                              // la somme de l'en-tête
    uint8_t *data = at < n ? tinfl_decompress_mem_to_heap(gz + at, n - at, size, 0) : NULL;
    free(gz);
    return data;
}

// Un état du driver (0 à 31) : son gris (0 à 15). 1 et 3 comptent comme le noir, 29 et 31 comme le
// blanc (comme dans les modes d'origine).
static int grey_of(int state) {
    return state >= 29 ? 15 : state == 1 || state == 3 ? 0 : state / 2;
}

// La séquence, à la température de cette zone : chaque suite de la même lettre allongée de factor
// (au moins une trame). Rend sa longueur.
static int scale(const char *s, double factor, char *out) {
    int n = 0;
    for (int i = 0; s && s[i];) {
        int j = i;
        while (s[j] == s[i]) j++;
        int run = (int)((j - i) * factor + 0.5);
        for (int k = 0; k < (run < 1 ? 1 : run) && n < MAX_FRAMES - 1; k++) out[n++] = s[i];
        i = j;
    }
    out[n] = 0;
    return n;
}

// La charge que prennent les modes d'origine pour aller du noir à chaque gris : celle de GC16 (la même par
// n'importe quel chemin : GC16, GCC16, GLRC16, et DU vers le noir ou le blanc). Dans potential, par zone.
static int stock_potential(const uint8_t *data, size_t size, int zone, int potential[16]) {
    uint32_t at = get32(&data[ADDRESS(zone, MODE_GC16)]), frames = get32(&data[LENGTH(zone, MODE_GC16)]) / FRAME;
    if (at + (size_t)frames * FRAME > size) return -1;
    for (int grey = 0; grey < 16; grey++) {
        int k = 2 * grey; // du noir (état 0) à ce gris
        potential[grey] = 0;
        for (uint32_t f = 0; f < frames; f++) {
            int c = data[at + f * FRAME + k / 4] >> (k % 4 * 2) & 3;
            potential[grey] += c == 2 ? 1 : c == 1 ? -1 : 0;
        }
    }
    return 0;
}

// La partie visible d'une séquence commence au premier pas vers l'autre bord : avant, des poussées vers le
// bord où le point est déjà (invisibles).
static int visible_from(const char *s, int side) {
    const char *away = strchr(s, side ? 'B' : 'W');
    return away ? (int)(away - s) : (int)strlen(s);
}

// Place une séquence du 2e temps dans out ('.' : rien), qui finit à la trame frames - 1 : sa partie
// visible est étalée sur window trames (des trames vides entre). Ainsi, pour un même gris, les points partis
// du noir montent au même rythme que ceux partis du blanc descendent, et la zone garde sa luminosité.
static void place(const char *s, int side, int window, int frames, char *out) {
    int n = strlen(s), first = visible_from(s, side), visible = n - first;
    memset(out, '.', frames);
    out[frames] = 0;
    int start = frames - 1 - window;
    memcpy(&out[start - first], s, first);
    for (int i = 0; i < visible; i++) out[start + (2 * i + 1) * window / (2 * visible)] = s[first + i];
}

// Les trames de GCK16 pour cette zone, à l'adresse lut. Rend leur nombre.
// 1er temps (tramé) : de chaque état au noir ou au blanc, droit (WHITE_PLUS, BLACK_PLUS : une course même
// pour un point déjà à ce bord). 2e temps : du noir ou du blanc au gris voulu, avec les séquences de w. Les
// deux ne se gênent pas : le 1er ne va qu'au noir ou au blanc, le 2e ne part que de là. Chacun peut donc
// changer en une demande les points qui le peuvent (display.c), et une demande n'a que les trames du 2e.
static int build_zone(const struct quiet_waveform *w, int du_frames, uint8_t *lut, int8_t net[32][32]) {
    // [gris voulu][0 : depuis le noir, 1 : depuis le blanc, 2 : depuis un noir resté noir]
    char scaled[16][3][MAX_FRAMES], placed[16][3][MAX_FRAMES];
    int window[16], frames = du_frames;
    for (int grey = 0; grey < 16; grey++) {
        window[grey] = 0;
        for (int side = 0; side < 3; side++) {
            const char *sides[3] = {w->from_black[grey], w->from_white[grey], w->from_rested[grey]};
            const char *s = grey == 0 || grey == 15 ? "" : sides[side];
            int n = scale(s, du_frames / MEASURED_DU, scaled[grey][side]);
            int visible = n - visible_from(scaled[grey][side], side == 1);
            window[grey] = visible > window[grey] ? visible : window[grey];
        }
        for (int side = 0; side < 3; side++) {
            int first = visible_from(scaled[grey][side], side == 1);
            frames = first + window[grey] > frames ? first + window[grey] : frames;
        }
    }
    frames++; // une trame vide à la fin
    for (int grey = 0; grey < 16; grey++) {
        for (int side = 0; side < 3; side++) place(scaled[grey][side], side == 1, window[grey], frames, placed[grey][side]);
    }
    // La course du 1er temps finit avec la demande, une trame avant la fin, comme le 2e temps : chaque point
    // attend donc, entre le bord et son gris, autant que pendant les mesures (mesuré : une attente plus
    // longue assombrit les gris d'un niveau).
    memset(lut, 0, (size_t)frames * FRAME);
    for (int before = 0; before < 32; before++) {
        int from = before == WHITE_PLUS ? 15 : before == BLACK_PLUS ? 0 : grey_of(before);
        for (int after = 0; after < 32; after++) {
            int plus = after == WHITE_PLUS || after == BLACK_PLUS, k = before * 32 + after;
            int to = after == WHITE_PLUS ? 15 : after == BLACK_PLUS ? 0 : grey_of(after);
            if (before == after) continue; // le driver saute un point dont l'état ne change pas
            for (int f = 0; f < frames; f++) {
                int c = 0;
                if (to == 0 || to == 15) { // 1er temps : droit au noir ou au blanc, tous finissent ensemble
                    // Toute la course de DU, d'où qu'on parte : chaque point arrive aussi « profond » au bord
                    // (un gris clair poussé juste assez au noir répondrait plus vite au 2e temps). DU, lui,
                    // fait d'abord descendre vers le noir un gris qui va au blanc : la page clignoterait.
                    // WHITE_PLUS et BLACK_PLUS : la course, même pour un point déjà à ce bord (invisible).
                    int end = frames - 1, n = to != from || plus ? du_frames : 0;
                    int pushed = f >= end - n && f < end;
                    c = pushed ? (to == 15 ? 2 : 1) : 0;
                } else if (from == 0 || from == 15 || before == RESTED_BLACK) { // 2e temps
                    char step = placed[to][before == RESTED_BLACK ? 2 : from == 15][f];
                    c = step == 'W' ? 2 : step == 'B' ? 1 : 0;
                } // d'un gris à un gris : n'arrive pas
                lut[f * FRAME + k / 4] |= c << (k % 4 * 2);
                net[before][after] += c == 2 ? 1 : c == 1 ? -1 : 0;
            }
        }
    }
    return frames;
}

// De combien étirer les séquences d'un seul passage dans une zone. Là où elles ont été mesurées (DU de 12 ou 13 trames :
// 27 à 33 °C), exactement 1 : une trame de plus ou de moins décale une couleur d'un niveau, et la page d'avant se voit.
static double once_factor(int du_frames) {
    return du_frames == 12 || du_frames == 13 ? 1 : du_frames / MEASURED_DU;
}

// Une séquence d'un seul passage, à la température de cette zone : sa longueur et ses trames étirées de factor, chacune
// arrondie au plus près, étalées sur la longueur. (Étirée lettre par lettre, deux poussées voisines donnaient le même nombre
// de trames : 1 2 4 5 5 7 9 9 11 11 13 14 à 25 °C, au lieu de 1 2 3 4 6 7 8 9 10 11 12 13.) Rend sa longueur.
static int stretch(const char *s, double factor, char *out) {
    if (factor == 1) return (int)strlen(strcpy(out, s));
    int pushes = 0;
    char way = '.';
    for (const char *c = s; *c; c++) {
        if (*c != '.') pushes++, way = *c;
    }
    int n = (int)(strlen(s) * factor + 0.5), scaled = (int)(pushes * factor + 0.5);
    memset(out, '.', n);
    for (int k = 0; k < scaled; k++) out[(2 * k + 1) * n / (2 * scaled)] = way;
    out[n] = 0;
    return n;
}

// Les trames d'un seul passage pour cette zone (waveform.h), à l'adresse lut : toutes finissent ensemble, une
// trame avant la fin. Rend leur nombre.
static int build_once(int du_frames, uint8_t *lut, int8_t net[32][32]) {
    char scaled[MAX_FRAMES];
    int frames = 0;
    for (int k = 0; k < 16 * 2 * 16; k++) {
        int n = stretch(once_sequences[k / 32][k / 16 % 2][k % 16], once_factor(du_frames), scaled);
        frames = n > frames ? n : frames;
    }
    frames++;
    for (int k = 0; k < 16 * 2 * 16; k++) {
        int before = k / 16, after = k % 16 * 2, at = before * 32 + after;
        int n = stretch(once_sequences[k / 32][k / 16 % 2][k % 16], once_factor(du_frames), scaled);
        for (int i = 0; i < n; i++) {
            int c = scaled[i] == 'W' ? 2 : scaled[i] == 'B' ? 1 : 0;
            lut[(frames - 1 - n + i) * FRAME + at / 4] |= c << (at % 4 * 2);
            net[before][after] += c == 2 ? 1 : c == 1 ? -1 : 0;
        }
    }
    return frames;
}

// La forme d'onde du driver, en mémoire (la même disposition que le fichier) ; NULL si elle n'est pas la bonne.
static uint8_t *live_waveform(void) {
    static uint8_t *live;
    if (live) return live;
    int fd = open(LIVE, O_RDWR | O_CLOEXEC);
    void *m = fd < 0 ? MAP_FAILED : mmap(NULL, DRIVER_MAX, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (fd >= 0) close(fd);
    if (m == MAP_FAILED) return NULL;
    if (((uint8_t *)m)[0x50] != VERSION) {
        munmap(m, DRIVER_MAX);
        return NULL;
    }
    return live = m;
}

// Le driver relit sa table d'adresses quand l'écran se rallume, 0,5 s après la dernière mise à jour. Avant, il
// utiliserait encore les anciennes.
#define TABLE_US (750 * 1000)

// Notre forme d'onde, construite en mémoire (et ses charges) : rend sa taille, 0 si impossible.
static size_t build(const struct quiet_waveform *w, uint8_t **out) {
    size_t size;
    uint8_t *stock = read_stock(&size);
    if (!stock || size < 0x1000 || stock[0x50] != VERSION) { // une autre forme d'onde : on n'y touche pas
        fprintf(stderr, "forme d'onde : %s illisible ou d'une autre version\n", STOCK);
        mz_free(stock);
        return 0;
    }
    size_t end = (size + FRAME - 1) / FRAME * FRAME; // nos trames, à la suite
    uint8_t *data = calloc(end + (size_t)2 * ZONES * MAX_FRAMES * FRAME, 1);
    if (!data) {
        mz_free(stock);
        return 0;
    }
    memcpy(data, stock, size);
    mz_free(stock);
    memcpy(thresholds, &data[THRESHOLDS], ZONES);
    memset(nets, 0, sizeof nets);
    memset(once_nets, 0, sizeof once_nets);
    for (int zone = 0; zone < ZONES; zone++) {
        int du_frames = get32(&data[LENGTH(zone, MODE_DU)]) / FRAME - 1; // sa dernière trame est vide
        int potential[16];
        if (stock_potential(data, size, zone, potential) < 0) {
            free(data);
            return 0;
        }
        int frames = build_zone(w, du_frames, &data[end], nets[zone]);
        for (int before = 0; before < 32; before++) { // la charge en plus de celle des modes d'origine
            for (int after = 0; after < 32; after++) nets[zone][before][after] -= potential[grey_of(after)] - potential[grey_of(before)];
        }
        courses[zone] = du_frames;
        for (int grey = 0; grey < 16; grey++) potentials[zone][grey] = potential[grey];
        put32(&data[ADDRESS(zone, MODE_GCK16)], end);
        put32(&data[LENGTH(zone, MODE_GCK16)], frames * FRAME);
        end += (size_t)frames * FRAME;
        frames = build_once(du_frames, &data[end], once_nets[zone]);
        if (zone == 0) once_at = end;
        put32(&data[ADDRESS(zone, MODE_GCC16)], end);
        put32(&data[LENGTH(zone, MODE_GCC16)], frames * FRAME);
        end += (size_t)frames * FRAME;
    }
    *out = data;
    return end;
}

int waveform_load(const struct quiet_waveform *w) {
    // Le nom du jeu et une somme de ses séquences : un jeu changé (une nouvelle version de l'app) se recharge.
    char wanted[96], loaded[96] = "";
    unsigned sum = 0;
    for (int grey = 0; grey < 16; grey++) {
        for (const char *c = w->from_black[grey]; *c; c++) sum = sum * 31 + *c;
        for (const char *c = w->from_white[grey]; *c; c++) sum = sum * 31 + *c;
        for (const char *c = w->from_rested[grey]; *c; c++) sum = sum * 31 + *c;
        sum = sum * 31 + '|';
    }
    for (int k = 0; k < 512; k++) {
        for (const char *c = once_sequences[k / 32][k / 16 % 2][k % 16]; *c; c++) sum = sum * 31 + *c;
        sum = sum * 31 + '|';
    }
    snprintf(wanted, sizeof wanted, "%s %08x", w->name, sum);
    FILE *f = fopen(LOADED, "r");
    if (f) {
        if (!fgets(loaded, sizeof loaded, f)) loaded[0] = 0;
        fclose(f);
    }
    // Les charges (waveform_nets) viennent de la construction : une fois par processus, même déjà chargée.
    uint8_t *data = NULL;
    size_t end = 0;
    int same = strcmp(loaded, wanted) == 0;
    if (!built || !same) {
        end = build(w, &data);
        if (!end) return -1;
        built = 1;
    }
    if (same) {
        free(data);
        return 0;
    }
    uint8_t *live = live_waveform();
    if (end > DRIVER_MAX || !live) {
        fprintf(stderr, "forme d'onde : impossible de l'écrire dans le driver (%zu octets)\n", end);
        free(data);
        return -1;
    }
    // Droit dans sa mémoire, sans sa commande « reload » (qui perd de la mémoire à chaque fois : vu le 19 décembre,
    // la liseuse a planté). Rien ne doit être en cours d'affichage : un seul processus dessine à la fois (l'accueil
    // attend l'app qu'il a lancée) ; sa dernière demande finie, il n'y a plus rien. Nos trames, puis leurs adresses.
    screen_wait(screen_last_ticket());
    usleep(TABLE_US);
    size_t ours = get32(&data[ADDRESS(0, MODE_GCK16)]);
    memcpy(&live[ours], &data[ours], end - ours);
    for (int zone = 0; zone < ZONES; zone++) {
        const int modes[2] = {MODE_GCK16, MODE_GCC16};
        for (int k = 0; k < 2; k++) {
            memcpy(&live[ADDRESS(zone, modes[k])], &data[ADDRESS(zone, modes[k])], 4);
            memcpy(&live[LENGTH(zone, modes[k])], &data[LENGTH(zone, modes[k])], 4);
        }
    }
    free(data);
    usleep(TABLE_US);
    if ((f = fopen(LOADED, "w"))) {
        fputs(wanted, f);
        fclose(f);
    }
    printf("forme d'onde « %s » chargée\n", wanted);
    return 0;
}

int waveform_once(void) {
    uint8_t *live = built ? live_waveform() : NULL;
    return live && get32(&live[ADDRESS(0, MODE_GCC16)]) == once_at;
}

const int8_t (*waveform_once_nets(int zone))[32] {
    return (const int8_t(*)[32])once_nets[zone];
}

double waveform_once_factor(int zone) {
    return courses[zone] ? once_factor(courses[zone]) : 1; // pas encore construite : comme mesurée
}

// Les trames de DU au milieu de chaque zone suivent la vitesse de l'encre : entre deux milieux, une ligne droite. Plus froid que
// la première (ou inconnue : waveform_zone rend elle aussi la première), ou plus chaud que la dernière : les leurs.
static double du_at(int celsius) {
    double before = 0;
    for (int zone = 0; zone < ZONES; zone++) {
        double middle = ((zone ? thresholds[zone - 1] : 0) + thresholds[zone]) / 2.;
        if (celsius <= middle) {
            if (!zone) return courses[0];
            return courses[zone - 1] + (courses[zone] - courses[zone - 1]) * (celsius - before) / (middle - before);
        }
        before = middle;
    }
    return courses[ZONES - 1];
}

double waveform_speed(int celsius) {
    return courses[0] ? du_at(LEARNED_AT) / du_at(celsius) : 1; // pas encore construite
}

const int8_t *waveform_potential(int zone) {
    return potentials[zone];
}

int waveform_zone(void) {
    int celsius = screen_temperature();
    for (int zone = 0; zone < ZONES; zone++) {
        if (celsius < thresholds[zone]) return zone;
    }
    return 9; // comme le driver, au-delà du dernier seuil
}

const int8_t (*waveform_nets(int zone))[32] {
    return (const int8_t(*)[32])nets[zone];
}

int waveform_course(int zone) {
    return courses[zone];
}
