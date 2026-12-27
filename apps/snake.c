// Snake, première version : un serpent qui avance tout seul sur l'écran.
//
// À chaque pas :
//   1. on noircit la case de la nouvelle tête et on blanchit la case de la queue ;
//   2. on rafraîchit ces deux cases seulement, avec flash : elles clignotent,
//      mais ne gardent aucune trace ;
//   3. on attend que l'encre ait fini, puis le pas suivant.
//
// Le rythme ne peut pas aller plus vite que l'encre : environ 450 ms par rafraîchissement
// en GC16 avec flash, donc au mieux ~2 pas par seconde.
// Essaie WAVEFORM_DU et NO_FLASH : deux fois plus rapide, mais avec des traces.
//
// Usage : ./run.sh apps/snake.c

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "screen.h"
#include "timing.h"

#define CELL 40              // taille d'une case, en pixels
#define LENGTH 10            // longueur du serpent, en cases
#define STEP_MS 500          // durée voulue d'un pas
#define WAVEFORM WAVEFORM_GC16
#define UPDATE_FLASH FLASH

// La grille : des cases de CELL pixels, centrée sur l'écran.
static int columns, rows, origin_x, origin_y;

static void draw_cell(int x, int y, uint32_t color) {
    // 2 pixels de marge : on voit les anneaux du serpent.
    screen_fill(origin_x + x * CELL + 2, origin_y + y * CELL + 2, CELL - 4, CELL - 4, color);
}

static uint32_t refresh_cell(int x, int y) {
    return screen_refresh(origin_x + x * CELL, origin_y + y * CELL, CELL, CELL, WAVEFORM, UPDATE_FLASH);
}

// Le serpent : les cases de son corps, de la queue (index 0) à la tête (index LENGTH - 1).
static int body_x[LENGTH], body_y[LENGTH];

static int is_free(int x, int y) {
    if (x < 0 || y < 0 || x >= columns || y >= rows) return 0;
    for (int i = 1; i < LENGTH; i++) { // la queue (index 0) va partir : sa case est libre
        if (body_x[i] == x && body_y[i] == y) return 0;
    }
    return 1;
}

int main(void) {
    if (screen_open() < 0) return 1;

    columns = screen.width / CELL;
    rows = screen.height / CELL;
    origin_x = (screen.width - columns * CELL) / 2;
    origin_y = (screen.height - rows * CELL) / 2;

    // Écran blanc, avec un flash sur tout l'écran pour partir propre.
    screen_fill(0, 0, screen.width, screen.height, WHITE);
    screen_wait(screen_refresh(0, 0, screen.width, screen.height, WAVEFORM_GC16, FLASH));

    // Le serpent démarre au milieu, couché vers la droite.
    for (int i = 0; i < LENGTH; i++) {
        body_x[i] = columns / 2 - LENGTH / 2 + i;
        body_y[i] = rows / 2;
        draw_cell(body_x[i], body_y[i], BLACK);
    }
    screen_wait(screen_refresh(origin_x + body_x[0] * CELL, origin_y + body_y[0] * CELL,
                               LENGTH * CELL, CELL, WAVEFORM, UPDATE_FLASH));

    // Les 4 directions : droite, bas, gauche, haut. Tourner = passer à la voisine.
    int dir_x[4] = {1, 0, -1, 0}, dir_y[4] = {0, 1, 0, -1};
    int direction = 0;
    srand(time(NULL));

    for (int step = 1;; step++) {
        long start = now_ms();

        // Choisir où aller : tout droit, sauf de temps en temps ou si c'est bloqué.
        int left = (direction + 3) % 4, right = (direction + 1) % 4;
        int choices[3] = {direction, left, right};
        if (rand() % 6 == 0) { // une fois sur six, on tourne
            choices[0] = rand() % 2 ? left : right;
            choices[1] = direction;
        }
        int head = LENGTH - 1, next = -1;
        for (int i = 0; i < 3 && next < 0; i++) {
            if (is_free(body_x[head] + dir_x[choices[i]], body_y[head] + dir_y[choices[i]])) next = choices[i];
        }
        if (next < 0) {
            printf("le serpent est coincé après %d pas\n", step);
            return 0;
        }
        direction = next;

        // Effacer la queue, avancer le corps d'une case, dessiner la nouvelle tête.
        int tail_x = body_x[0], tail_y = body_y[0];
        draw_cell(tail_x, tail_y, WHITE);
        for (int i = 0; i < LENGTH - 1; i++) {
            body_x[i] = body_x[i + 1];
            body_y[i] = body_y[i + 1];
        }
        body_x[head] += dir_x[direction];
        body_y[head] += dir_y[direction];
        draw_cell(body_x[head], body_y[head], BLACK);

        // Rafraîchir les deux cases : elles passent en même temps, puis on attend la fin.
        uint32_t tail_ticket = refresh_cell(tail_x, tail_y);
        uint32_t head_ticket = refresh_cell(body_x[head], body_y[head]);
        screen_wait(tail_ticket);
        screen_wait(head_ticket);

        long ink_ms = now_ms() - start;
        if (step % 10 == 0) printf("pas %d : l'encre a pris %ld ms\n", step, ink_ms);
        if (ink_ms < STEP_MS) sleep_ms(STEP_MS - ink_ms);
    }
}
