// Snake à deux : deux serpents sur le même terrain. Un appui court : un quart de tour à droite (dans le sens
// des aiguilles d'une montre) ; tenu : un quart de tour à gauche. On perd en touchant un mur, soi-même ou
// l'autre. Le premier à 3 manches gagne.
//
// L'encre : à chaque pas, seules les cases qui changent s'affichent : la tête et la nourriture en A2 (vite, vers
// le noir), la case quittée par la queue en GL16 (vers un vrai blanc, sans trace ni flash : A2 en laisserait
// une). Un pas toutes les STEP_MS, plus lent si l'encre l'est. Un flash au début de chaque manche.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "games.h"
#include "lang.h"
#include "timing.h"

#define CELL 40
#define TOP 88                    // la bande du haut : les manches gagnées, la croix
#define COLS (LAND_W / CELL - 1)  // 41 : une marge de chaque côté, pour voir les murs
#define ROWS ((LAND_H - TOP) / CELL) // 29
#define ORIGIN_X ((LAND_W - COLS * CELL) / 2)
#define ORIGIN_Y (TOP + (LAND_H - TOP - ROWS * CELL) / 2)
#define MAX_LEN (COLS * ROWS)
#define START_LEN 4
#define GROW 3
#define STEP_MS 220
#define HOLD_MS 280 // tenu au moins ça : à gauche
#define WIN_ROUNDS 3

static const int dir_x[4] = {1, 0, -1, 0}, dir_y[4] = {0, 1, 0, -1}; // droite, bas, gauche, haut

struct snake {
    int x[MAX_LEN], y[MAX_LEN]; // de la tête (0) à la queue
    int len, grow, dir;
    int turns[4], turn_count; // les quarts de tour à faire, un par pas (+1 : à droite, -1 : à gauche)
    int hold_done;            // le bouton tenu a déjà donné son quart de tour à gauche
    int dead;
};

static struct snake snakes[2];
static int food_x, food_y;
static int wins[2];
static unsigned char board[COLS][ROWS]; // 0 : libre, 1 : un serpent

static struct ui_rect cell_rect(int x, int y) {
    return (struct ui_rect){ORIGIN_X + x * CELL, ORIGIN_Y + y * CELL, CELL, CELL};
}

// Gauche : plein ; droite : creux. La tête : un point blanc (ou noir) au milieu.
static void draw_cell(int who, int x, int y, int head) {
    struct ui_rect r = ui_inset(cell_rect(x, y), 2);
    ui_fill(cell_rect(x, y), WHITE);
    if (who == LEFT) ui_fill(r, BLACK);
    else ui_frame(r, 9, BLACK);
    if (head) ui_fill(ui_inset(r, 11), who == LEFT ? WHITE : BLACK);
}

static void draw_food(void) {
    struct ui_rect r = cell_rect(food_x, food_y);
    ui_circle(r.x + CELL / 2, r.y + CELL / 2, CELL / 2 - 6, 0, BLACK);
}

static void draw_band(void) {
    ui_fill((struct ui_rect){0, 0, LAND_W, TOP - 8}, WHITE);
    char text[32];
    snprintf(text, sizeof text, tr("Left  %d"), wins[LEFT]);
    ui_text(UI_MARGIN, 24, text, UI_TEXT_TITLE, 1, BLACK);
    ui_fill((struct ui_rect){UI_MARGIN + ui_text_width(text, UI_TEXT_TITLE, 1) + 24, 36, 28, 28}, BLACK);
    snprintf(text, sizeof text, tr("%d  Right"), wins[RIGHT]);
    int w = ui_text_width(text, UI_TEXT_TITLE, 1), x = LAND_W - UI_TOUCH - UI_GAP - w;
    ui_text(x, 24, text, UI_TEXT_TITLE, 1, BLACK);
    ui_frame((struct ui_rect){x - 24 - 28, 36, 28, 28}, 7, BLACK);
    text_mid(LAND_W / 2, 30, tr("Tap: turn right   Hold: turn left"), UI_TEXT, 0, BLACK);
    close_icon(LAND_CLOSE);
}

static void draw_all(void) {
    land_begin();
    ui_clear();
    draw_band();
    ui_frame((struct ui_rect){ORIGIN_X - 6, ORIGIN_Y - 6, COLS * CELL + 12, ROWS * CELL + 12}, 6, BLACK); // les murs
    for (int who = 0; who < 2; who++) {
        struct snake *s = &snakes[who];
        for (int i = s->len - 1; i >= 0; i--) draw_cell(who, s->x[i], s->y[i], i == 0);
    }
    draw_food();
    land_end();
}

static void place_food(void) {
    do {
        food_x = rand() % COLS;
        food_y = rand() % ROWS;
    } while (board[food_x][food_y]);
}

static void start_round(void) {
    memset(board, 0, sizeof board);
    memset(snakes, 0, sizeof snakes);
    for (int who = 0; who < 2; who++) {
        struct snake *s = &snakes[who];
        s->len = START_LEN;
        // Gauche : en bas à gauche, vers le haut ; droite : l'inverse (en haut à droite, vers le bas).
        s->dir = who == LEFT ? 3 : 1;
        for (int i = 0; i < START_LEN; i++) {
            s->x[i] = who == LEFT ? 6 : COLS - 7;
            s->y[i] = who == LEFT ? ROWS - 6 + i : 5 - i;
            board[s->x[i]][s->y[i]] = 1;
        }
    }
    place_food();
}

static void add_turn(struct snake *s, int turn) {
    if (s->turn_count < 4) s->turns[s->turn_count++] = turn;
}

// Les boutons : un appui court donne son quart de tour au relâché ; tenu HOLD_MS, tout de suite.
static void read_pads(struct pads *p) {
    long now = now_ms();
    for (int who = 0; who < 2; who++) {
        struct snake *s = &snakes[who];
        if (p->presses[who]) s->hold_done = 0;
        if (p->releases[who]) {
            if (!s->hold_done && p->held_for[who] < HOLD_MS) add_turn(s, 1);
            s->hold_done = 0;
        }
        if (p->held[who] && !s->hold_done && now - p->down_ms[who] >= HOLD_MS) {
            add_turn(s, -1);
            s->hold_done = 1;
        }
    }
}

// Un pas des deux serpents ; dessine et affiche ce qui change.
static void step(void) {
    int nx[2], ny[2], ate = 0;
    land_begin();
    struct ui_rect dirty[6], vacated[2];
    int count = 0, vacated_count = 0;
    // D'abord les queues s'en vont (une case libérée peut être prise par une tête au même pas).
    for (int who = 0; who < 2; who++) {
        struct snake *s = &snakes[who];
        if (s->turn_count) {
            s->dir = (s->dir + 4 + s->turns[0]) % 4;
            memmove(s->turns, s->turns + 1, --s->turn_count * sizeof s->turns[0]);
        }
        nx[who] = s->x[0] + dir_x[s->dir];
        ny[who] = s->y[0] + dir_y[s->dir];
        if (s->grow > 0) {
            s->grow--;
            s->len++;
        } else {
            int t = s->len - 1;
            board[s->x[t]][s->y[t]] = 0;
            ui_fill(cell_rect(s->x[t], s->y[t]), WHITE);
            vacated[vacated_count++] = cell_rect(s->x[t], s->y[t]);
        }
    }
    for (int who = 0; who < 2; who++) {
        int x = nx[who], y = ny[who];
        if (x < 0 || y < 0 || x >= COLS || y >= ROWS || board[x][y]) snakes[who].dead = 1;
    }
    if (nx[LEFT] == nx[RIGHT] && ny[LEFT] == ny[RIGHT]) snakes[LEFT].dead = snakes[RIGHT].dead = 1;
    for (int who = 0; who < 2; who++) {
        struct snake *s = &snakes[who];
        memmove(s->x + 1, s->x, (s->len - 1) * sizeof s->x[0]);
        memmove(s->y + 1, s->y, (s->len - 1) * sizeof s->y[0]);
        s->x[0] = nx[who];
        s->y[0] = ny[who];
        if (s->dead) continue; // la tête reste dehors (ou sur l'obstacle) : on ne la dessine pas
        board[s->x[0]][s->y[0]] = 1;
        draw_cell(who, s->x[1], s->y[1], 0);
        draw_cell(who, s->x[0], s->y[0], 1);
        dirty[count++] = ui_union(cell_rect(s->x[1], s->y[1]), cell_rect(s->x[0], s->y[0]));
        if (s->x[0] == food_x && s->y[0] == food_y) {
            s->grow += GROW;
            ate = 1;
        }
    }
    if (ate) {
        place_food();
        draw_food();
        dirty[count++] = cell_rect(food_x, food_y);
    }
    land_end();
    for (int i = 0; i < count; i++) land_push(dirty[i], WAVEFORM_A2);
    for (int i = 0; i < vacated_count; i++) land_push(vacated[i], LAND_CLEAN); // la queue : GL16, sans trace
    land_wait();
}

// Le serpent mort : une grande croix sur sa tête.
static void show_crash(void) {
    land_begin();
    for (int who = 0; who < 2; who++) {
        struct snake *s = &snakes[who];
        if (!s->dead) continue;
        struct ui_rect r = cell_rect(s->x[1], s->y[1]);
        ui_fill(ui_inset(r, -CELL), WHITE);
        ui_line(r.x - 20, r.y - 20, r.x + r.w + 20, r.y + r.h + 20, 10, BLACK);
        ui_line(r.x - 20, r.y + r.h + 20, r.x + r.w + 20, r.y - 20, 10, BLACK);
    }
    land_end();
    for (int who = 0; who < 2; who++)
        if (snakes[who].dead) land_push(ui_inset(cell_rect(snakes[who].x[1], snakes[who].y[1]), -CELL), WAVEFORM_DU);
    land_wait();
    sleep_ms(1500);
}

// Une manche. 0 : finie, 1 : la croix.
static int play_round(struct pads *p) {
    start_round();
    draw_all();
    land_show_all(LAND_FLASH);
    long next = now_ms() + 800; // le temps de voir où l'on est
    int steps = 0;
    long ink_ms = 0; // le temps des pas : dessin et encre
    for (;;) {
        pads_clear(p);
        if (pads_pump(p, next)) return 1;
        read_pads(p);
        if (now_ms() < next) continue;
        long ink = now_ms();
        step();
        steps++, ink_ms += now_ms() - ink;
        if (snakes[LEFT].dead || snakes[RIGHT].dead) break;
        long now = now_ms();
        next += STEP_MS;
        if (next < now) next = now; // l'encre a pris plus longtemps : on ne rattrape pas
    }
    printf("snake : %d pas, l'encre %ld ms par pas\n", steps, ink_ms / (steps ? steps : 1));
    fflush(stdout);
    show_crash();
    if (!snakes[LEFT].dead) wins[LEFT]++;
    if (!snakes[RIGHT].dead) wins[RIGHT]++;
    return 0;
}

int snake2_play(void) {
    if (ready_screen(tr("Snake"), tr("Tap your button: turn right. Hold it: turn left."),
                     tr("Don't hit a wall, yourself or the other snake. First to 3 rounds.")))
        return 0;
    struct pads p;
    pads_reset(&p);
    wins[LEFT] = wins[RIGHT] = 0;
    for (;;) {
        if (play_round(&p)) return 0;
        char title[64], line[64];
        int left_dead = snakes[LEFT].dead, right_dead = snakes[RIGHT].dead;
        snprintf(line, sizeof line, tr("Left %d - %d Right"), wins[LEFT], wins[RIGHT]);
        if (wins[LEFT] == WIN_ROUNDS || wins[RIGHT] == WIN_ROUNDS) {
            snprintf(title, sizeof title, tr("%s wins the match"), wins[LEFT] == WIN_ROUNDS ? tr("Left") : tr("Right"));
            if (ready_screen(title, line, tr("Rematch? Both press your button."))) return 0;
            wins[LEFT] = wins[RIGHT] = 0;
        } else {
            snprintf(title, sizeof title, "%s", left_dead && right_dead ? tr("snake|Draw")
                                                : left_dead           ? tr("Right takes the round")
                                                                      : tr("Left takes the round"));
            if (ready_screen(title, line, tr("Next round: both press your button."))) return 0;
        }
        pads_reset(&p);
    }
}
