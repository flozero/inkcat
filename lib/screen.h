// L'écran de la Kobo : la mémoire de /dev/fb0, et les demandes de rafraîchissement (HWTCON).
#pragma once
#include <stdint.h>

// Les modes de rafraîchissement (waveforms) : plus c'est rapide, moins c'est beau.
enum {
    WAVEFORM_INIT = 0,   // efface tout en blanc
    WAVEFORM_DU = 1,     // noir et blanc, rapide (~260 ms)
    WAVEFORM_GC16 = 2,   // 16 gris (~450 ms)
    WAVEFORM_GL16 = 3,   // 16 gris, laisse peu de traces sur du texte
    WAVEFORM_GLR16 = 4,  // REAGL : 16 gris, presque sans traces
    WAVEFORM_A2 = 6,     // noir et blanc, le plus rapide (~120 ms)
    WAVEFORM_GCK16 = 8,  // 16 gris, la nuit (lib/display y met sa forme d'onde : lib/waveform.h)
    WAVEFORM_GCC16 = 10, // couleur (~610 ms)
    WAVEFORM_GLRC16 = 11 // couleur, REAGL
};
#define NO_FLASH 0
#define FLASH 1 // la zone flashe, et ne garde aucune trace

#define BLACK 0xFF000000
#define WHITE 0xFFFFFFFF
// Sur la Kobo, le rouge est l'octet bas : 0xAABBGGRR (voir kobo-ctl info).
#define RGB(r, g, b) (0xFF000000 | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))

struct screen {
    int width, height;   // en pixels
    int pixels_per_line; // peut être plus grand que width : toujours s'en servir pour changer de ligne
    uint32_t *pixels;    // ce qu'on dessine (une copie de l'écran), un pixel = 0xAABBGGRR
};
extern struct screen screen; // rempli par screen_open()

// Ouvre /dev/fb0. On dessine dans screen.pixels, une copie : chaque demande de rafraîchissement
// recopie sa zone dans l'écran. 0 si ok, -1 si erreur (message affiché).
int screen_open(void);

static inline void screen_set(int x, int y, uint32_t color) {
    screen.pixels[y * screen.pixels_per_line + x] = color;
}

// Colorie un rectangle, en mémoire seulement : rien ne bouge encore à l'écran.
void screen_fill(int left, int top, int width, int height, uint32_t color);

// Recopie un rectangle dans l'écran et demande au driver de l'afficher. Rend tout de suite un numéro de ticket.
uint32_t screen_refresh(int left, int top, int width, int height, int waveform, int flash);

// Attend que le rafraîchissement portant ce ticket soit fini.
// Le traitement couleur (CFA) des écrans Kaleido : un réglage dans flags (bits 8 à 14), pas un mode.
// Nickel met G2 (6) sur toutes ses demandes : des couleurs un peu plus vives.
#define CFA_G2 (6 << 8)
#define CFA_SKIP 0x8000 // sans traitement couleur : du gris, à la pleine définition de l'écran
// Le tramage par le driver, après le traitement couleur : avec DU ou A2 (noir ou blanc seulement),
// la couleur reste, tramée. flags |= DITHER, et dither : un des modes ci-dessous (vers 1 bit).
#define DITHER 0x1
#define DITHER_ORDERED 0x301   // un motif régulier
#define DITHER_DIFFUSION 0x302 // l'erreur reportée sur les voisins

// Tous les champs du driver (flags : CFA et tramage, dither : le mode de tramage).
uint32_t screen_refresh_with(int left, int top, int width, int height, int waveform, int update_mode,
                             uint32_t flags, int dither);
void screen_wait(uint32_t ticket);

// L'état de chaque point d'après le driver (0 à 31 : le gris fois deux, 4 bits gardés), celui de sa dernière
// demande, rangé comme l'écran : screen.width * screen.height octets. 0 si ok, -1 sinon.
int screen_states(uint8_t *out);

// L'état d'avant de chaque point, réécrit dans le tampon du driver (la prochaine demande partira de là) : codes est
// rangé comme l'écran, KEEP_CODE laisse le point tel quel. Aucune demande ne doit être en cours. 0 si ok, -1 sinon.
#define KEEP_CODE 255
int screen_write_states(int left, int top, int width, int height, const uint8_t *codes);

// La température de l'écran (°C), qui choisit la zone des formes d'onde ; -100 si inconnue.
int screen_temperature(void);

// Le numéro de la dernière demande (celui que rend screen_refresh_with) : l'écran a-t-il changé depuis ?
uint32_t screen_last_ticket(void);
