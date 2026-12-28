// Crosswind : un duel d'artillerie au tour par tour. Deux canons sur des collines, du vent qui change à chaque
// tour. À son tour, avec son seul bouton : tenir pour faire balayer l'angle, lâcher pour le garder ; tenir pour
// faire monter la puissance, lâcher pour tirer. L'obus suit une parabole, poussé par le vent ; il creuse un
// cratère où il tombe. Toucher l'autre gagne la manche ; le premier à 3 manches gagne.
//
// L'encre : le tour par tour va bien à l'encre. Pendant la visée, seul le coin du canon et ses chiffres
// s'affichent (A2) ; pendant le vol, la zone de l'obus (sa trajectoire reste, en points : on voit son tir) ;
// au début de chaque tour, un flash efface toutes les traces.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "games.h"
#include "lang.h"
#include "timing.h"

#define TOP 150             // la bande du haut : scores, vent, consigne
#define GRAVITY 900.0f      // pixels par seconde²
#define WIND_PUSH 28.0f     // un point de vent : tant de pixels par seconde²
#define SPEED_PER_POWER 15.0f
#define BLAST 56            // le rayon du cratère
#define TANK_HIT 34         // un obus à moins de ça du centre d'un canon le touche
#define BARREL 78
#define ANGLE_SPEED 32.0f   // degrés par seconde, quand le bouton est tenu
#define POWER_SPEED 45.0f   // points par seconde
#define FRAME_MS 50
#define WIN_ROUNDS 3
#define TRAIL_MAX 400

static short ground[LAND_W]; // le haut du sol, colonne par colonne
static int wind;             // -10 à 10 : vers la gauche si négatif
static int wins[2];

struct cannon {
    int x;
    float angle, power; // 0 à 90 degrés (vers l'adversaire), 5 à 100
    int trail_x[TRAIL_MAX], trail_y[TRAIL_MAX], trail_count; // son dernier tir
};
static struct cannon cannons[2];
static int turn;  // à qui de jouer
static int phase; // 0 : l'angle, 1 : la puissance

// Pendant le vol : l'obus (shot_on).
static int shot_on;
static float shot_x, shot_y;

static int ground_at(int x) {
    if (x < 0) x = 0;
    if (x >= LAND_W) x = LAND_W - 1;
    return ground[x];
}

static int cannon_y(int who) {
    return ground_at(cannons[who].x);
}

// Le centre du canon (son dôme).
static void cannon_center(int who, float *x, float *y) {
    *x = cannons[who].x;
    *y = cannon_y(who) - 34;
}

// Le bout du tube.
static void barrel_end(int who, float angle, float length, float *x, float *y) {
    float cx, cy, a = angle * (float)M_PI / 180;
    cannon_center(who, &cx, &cy);
    *x = cx + (who == LEFT ? 1 : -1) * cosf(a) * length;
    *y = cy - sinf(a) * length;
}

// ---------------------------------------------------------------------------
// Le terrain
// ---------------------------------------------------------------------------

static float random_between(float a, float b) {
    return a + (b - a) * (rand() / (float)RAND_MAX);
}

static void make_terrain(void) {
    float f1 = 2 * (float)M_PI / random_between(1400, 2200), p1 = random_between(0, 6.3f);
    float f2 = 2 * (float)M_PI / random_between(480, 720), p2 = random_between(0, 6.3f);
    float f3 = 2 * (float)M_PI / random_between(170, 260), p3 = random_between(0, 6.3f);
    float hill = random_between(120, 260); // la colline du milieu, qui oblige à tirer en cloche
    for (int x = 0; x < LAND_W; x++) {
        float d = (x - LAND_W / 2.0f) / 320;
        float h = 360 + 150 * sinf(x * f1 + p1) + 70 * sinf(x * f2 + p2) + 24 * sinf(x * f3 + p3) + hill * expf(-d * d);
        int top = LAND_H - (int)h;
        if (top < TOP + 320) top = TOP + 320;
        if (top > LAND_H - 70) top = LAND_H - 70;
        ground[x] = (short)top;
    }
    cannons[LEFT].x = (int)random_between(130, 380);
    cannons[RIGHT].x = LAND_W - (int)random_between(130, 380);
    // Un replat sous chaque canon, qui rejoint le sol en pente douce.
    for (int who = 0; who < 2; who++) {
        int c = cannons[who].x, top = ground[c];
        for (int d = -150; d <= 150; d++) {
            int x = c + d;
            if (x < 0 || x >= LAND_W) continue;
            float w = abs(d) <= 64 ? 1 : 1 - (abs(d) - 64) / 86.0f;
            ground[x] = (short)(w * top + (1 - w) * ground[x]);
        }
    }
}

// Le cratère : le sol au-dessus du bas du cercle s'en va (pas de surplomb).
static void dig(int cx, int cy) {
    for (int x = cx - BLAST; x <= cx + BLAST; x++) {
        if (x < 0 || x >= LAND_W) continue;
        int dx = x - cx, bottom = cy + (int)sqrtf((float)(BLAST * BLAST - dx * dx));
        if (bottom > LAND_H - 20) bottom = LAND_H - 20;
        if (ground[x] < bottom) ground[x] = (short)bottom;
    }
}

// ---------------------------------------------------------------------------
// Le dessin
// ---------------------------------------------------------------------------

static void draw_terrain(int x0, int x1) {
    for (int x = x0; x < x1; x++) {
        int top = ground[x];
        ui_fill((struct ui_rect){x, top, 1, 6}, BLACK); // la crête
        // Dessous : une trame de points, pour qu'il reste léger.
        if (x % 6 == 0) {
            for (int y = top + 14 + (x / 6 % 2) * 6; y < LAND_H; y += 12) {
                screen_set(x, y, BLACK);
                screen_set(x + 1 < LAND_W ? x + 1 : x, y, BLACK);
                screen_set(x, y + 1, BLACK);
                screen_set(x + 1 < LAND_W ? x + 1 : x, y + 1, BLACK);
            }
        }
    }
}

static void draw_cannon(int who) {
    struct cannon *c = &cannons[who];
    float cx, cy, bx, by;
    cannon_center(who, &cx, &cy);
    barrel_end(who, c->angle, BARREL, &bx, &by);
    int base = cannon_y(who);
    struct ui_rect body = {c->x - 50, base - 30, 100, 34};
    ui_line((int)cx, (int)cy, (int)bx, (int)by, 14, BLACK);
    if (who == LEFT) {
        ui_circle((int)cx, (int)cy, 28, 0, BLACK);
        ui_fill_round(body, 12, BLACK);
    } else {
        ui_circle((int)cx, (int)cy, 28, 0, BLACK);
        ui_circle((int)cx, (int)cy, 19, 0, WHITE);
        ui_fill_round(body, 12, BLACK);
        ui_fill_round(ui_inset(body, 9), 6, WHITE);
    }
}

// La ligne de visée du joueur dont c'est le tour : des points, d'autant plus loin que la puissance est grande.
static void draw_aim(void) {
    struct cannon *c = &cannons[turn];
    float length = BARREL + 30 + c->power * 2.6f;
    for (float d = BARREL + 30; d <= length; d += 22) {
        float x, y;
        barrel_end(turn, c->angle, d, &x, &y);
        ui_circle((int)x, (int)y, 6, 0, BLACK);
    }
}

static void draw_trail(int who) {
    struct cannon *c = &cannons[who];
    for (int i = 0; i < c->trail_count; i++) {
        if (who == LEFT) ui_circle(c->trail_x[i], c->trail_y[i], 5, 0, BLACK);
        else ui_circle(c->trail_x[i], c->trail_y[i], 6, 3, BLACK);
    }
}

// La zone des chiffres d'un joueur, dans la bande du haut.
static struct ui_rect info_rect(int who) {
    int w = 460;
    return (struct ui_rect){who == LEFT ? UI_MARGIN : LAND_W - UI_TOUCH - UI_GAP - w, 20, w, 110};
}

static void draw_info(int who) {
    struct ui_rect r = info_rect(who);
    struct cannon *c = &cannons[who];
    char name[32], numbers[48];
    snprintf(name, sizeof name, who == LEFT ? tr("Left  %d") : tr("%d  Right"), wins[who]);
    snprintf(numbers, sizeof numbers, tr("%d°   power %d"), (int)lroundf(c->angle), (int)lroundf(c->power));
    ui_fill(r, WHITE);
    int right = who == RIGHT;
    int nw = ui_text_width(name, UI_TEXT_TITLE, 1), mw = ui_text_width(numbers, UI_TEXT, 0);
    ui_text(right ? r.x + r.w - nw : r.x, r.y, name, UI_TEXT_TITLE, 1, BLACK);
    ui_text(right ? r.x + r.w - mw : r.x, r.y + 64, numbers, UI_TEXT, 0, BLACK);
    if (who == turn) { // un trait sous le joueur dont c'est le tour
        ui_fill((struct ui_rect){right ? r.x + r.w - nw : r.x, r.y + 52, nw, 6}, BLACK);
    }
}

static void draw_wind(void) {
    int cx = LAND_W / 2, y = 30;
    char text[32];
    snprintf(text, sizeof text, wind ? tr("Wind %d") : tr("No wind"), abs(wind));
    text_mid(cx, y, text, UI_TEXT_TITLE, 1, BLACK);
    if (wind) { // une flèche, d'autant plus longue que le vent est fort
        int len = 30 + abs(wind) * 16, dir = wind > 0 ? 1 : -1, ay = y + 76;
        int x0 = cx - dir * len / 2, x1 = cx + dir * len / 2;
        ui_line(x0, ay, x1, ay, 8, BLACK);
        ui_line(x1, ay, x1 - dir * 22, ay - 18, 8, BLACK);
        ui_line(x1, ay, x1 - dir * 22, ay + 18, 8, BLACK);
    }
}

static void draw_hint(void) {
    const char *who = turn == LEFT ? tr("Left") : tr("Right");
    char text[80];
    if (phase == 0) snprintf(text, sizeof text, tr("%s: hold to aim, let go to lock"), who);
    else snprintf(text, sizeof text, tr("%s: hold for power, let go to fire"), who);
    // Sur un fond blanc : les points d'un tir qui passe dessous ne la coupent pas.
    int w = ui_text_width(text, UI_TEXT, 0) + 2 * UI_GAP;
    ui_fill((struct ui_rect){(LAND_W - w) / 2, TOP + 10, w, UI_TEXT + 24}, WHITE);
    text_mid(LAND_W / 2, TOP + 20, text, UI_TEXT, 0, BLACK);
}

static void draw_scene(void) {
    land_begin();
    ui_clear();
    draw_terrain(0, LAND_W);
    draw_trail(LEFT);
    draw_trail(RIGHT);
    draw_cannon(LEFT);
    draw_cannon(RIGHT);
    if (!shot_on) draw_aim();
    else ui_circle((int)shot_x, (int)shot_y, 12, 0, BLACK);
    draw_info(LEFT);
    draw_info(RIGHT);
    draw_wind();
    draw_hint(); // pendant le vol aussi : elle reste au-dessus des points
    close_icon(LAND_CLOSE);
    land_end();
}

// La zone autour du canon qui vise : le tube et la ligne de visée, au plus loin.
static struct ui_rect aim_rect(int who) {
    int x = cannons[who].x, y = cannon_y(who) - 34, reach = BARREL + 30 + 260 + 12;
    return (struct ui_rect){who == LEFT ? x - 60 : x - reach, y - reach, reach + 60, reach + 40};
}

static struct ui_rect hint_rect(void) {
    return (struct ui_rect){0, TOP + 10, LAND_W, UI_TEXT + 30};
}

// ---------------------------------------------------------------------------
// Le jeu
// ---------------------------------------------------------------------------

static void new_wind(void) {
    wind = rand() % 21 - 10;
}

// Le tir du joueur turn. Rend le joueur touché (LEFT, RIGHT), ou -1 (manqué). quit : la croix.
static int fire(struct pads *p, int *quit) {
    struct cannon *c = &cannons[turn];
    float a = c->angle * (float)M_PI / 180, v = c->power * SPEED_PER_POWER;
    float vx = (turn == LEFT ? 1 : -1) * cosf(a) * v, vy = -sinf(a) * v;
    barrel_end(turn, c->angle, BARREL, &shot_x, &shot_y);
    c->trail_count = 0;
    shot_on = 1;
    float since_dot = 0;
    long last = now_ms();
    int hit = -2; // -2 : en vol
    while (hit == -2) {
        struct ui_rect before = {(int)shot_x - 16, (int)shot_y - 16, 32, 32};
        long now = now_ms();
        float dt = (now - last) / 1000.0f;
        last = now;
        for (float t = 0; t < dt && hit == -2; t += 0.004f) {
            vx += wind * WIND_PUSH * 0.004f;
            vy += GRAVITY * 0.004f;
            shot_x += vx * 0.004f;
            shot_y += vy * 0.004f;
            since_dot += 0.004f;
            if (since_dot >= 0.04f && c->trail_count < TRAIL_MAX) {
                since_dot = 0;
                c->trail_x[c->trail_count] = (int)shot_x;
                c->trail_y[c->trail_count++] = (int)shot_y;
            }
            if (shot_x < -40 || shot_x > LAND_W + 40 || shot_y > LAND_H) hit = -1; // sorti de l'écran
            for (int who = 0; who < 2 && hit == -2; who++) {
                float tx, ty;
                cannon_center(who, &tx, &ty);
                if (hypotf(shot_x - tx, shot_y - ty) < TANK_HIT) hit = 2; // sur un canon
            }
            if (hit == -2 && shot_x >= 0 && shot_x < LAND_W && shot_y >= ground[(int)shot_x]) hit = 2; // le sol
        }
        draw_scene();
        struct ui_rect after = {(int)shot_x - 16, (int)shot_y - 16, 32, 32};
        land_push(ui_union(before, after), WAVEFORM_A2);
        land_wait();
        pads_clear(p);
        if (pads_pump(p, last + FRAME_MS)) {
            *quit = 1;
            shot_on = 0;
            return -1;
        }
    }
    shot_on = 0;
    if (hit == -1) return -1;
    // L'explosion : un disque noir, puis le cratère.
    int ix = (int)shot_x, iy = (int)shot_y;
    land_begin();
    ui_circle(ix, iy, BLAST, 0, BLACK);
    land_end();
    land_push((struct ui_rect){ix - BLAST, iy - BLAST, 2 * BLAST + 1, 2 * BLAST + 1}, WAVEFORM_A2);
    land_wait();
    sleep_ms(250);
    int touched = -1;
    for (int who = 0; who < 2; who++) {
        float tx, ty;
        cannon_center(who, &tx, &ty);
        if (hypotf(shot_x - tx, shot_y - ty) < BLAST + 20) touched = touched < 0 || who != turn ? who : touched;
    }
    dig(ix, iy);
    return touched;
}

// Une manche. Rend 0 (finie), 1 (la croix). starter : qui commence.
static int play_round(struct pads *p, int starter, int *winner) {
    make_terrain();
    for (int who = 0; who < 2; who++) {
        cannons[who].angle = 45;
        cannons[who].power = 55;
        cannons[who].trail_count = 0;
    }
    turn = starter;
    for (;;) {
        new_wind();
        phase = 0;
        draw_scene();
        land_show_all(LAND_FLASH); // chaque tour au propre : plus aucune trace
        pads_reset(p);
        ui_flush_input();
        float dir = 1;
        long last = now_ms();
        for (;;) { // la visée : l'angle, puis la puissance
            pads_clear(p);
            if (pads_pump(p, last + FRAME_MS)) return 1;
            long now = now_ms();
            float dt = (now - last) / 1000.0f;
            last = now;
            struct cannon *c = &cannons[turn];
            int was_held = p->held[turn] || p->releases[turn];
            if (p->presses[turn]) dir = (phase == 0 ? c->angle >= 90 : c->power >= 100) ? -1 : 1;
            if (was_held) { // le bouton tenu : la valeur balaie, et repart dans l'autre sens au bout
                float *value = phase == 0 ? &c->angle : &c->power;
                float lo = phase == 0 ? 0 : 5, hi = phase == 0 ? 90 : 100;
                *value += dir * (phase == 0 ? ANGLE_SPEED : POWER_SPEED) * dt;
                if (*value > hi) *value = 2 * hi - *value, dir = -1;
                if (*value < lo) *value = 2 * lo - *value, dir = 1;
            }
            int released = p->releases[turn] && !p->held[turn];
            if (released && phase == 0) phase = 1;
            else if (released) break;
            if (!was_held && !released) continue;
            draw_scene();
            land_push(aim_rect(turn), WAVEFORM_A2);
            land_push(info_rect(turn), WAVEFORM_A2);
            land_push(hint_rect(), WAVEFORM_A2);
            land_wait();
        }
        int quit = 0;
        int touched = fire(p, &quit);
        if (quit) return 1;
        draw_scene();
        land_show_all(WAVEFORM_DU);
        if (touched >= 0) {
            *winner = 1 - touched;
            wins[*winner]++;
            land_begin();
            text_mid(LAND_W / 2, TOP + 120, tr("Hit!"), 140, 1, BLACK);
            land_end();
            land_push((struct ui_rect){LAND_W / 2 - 300, TOP + 110, 600, 180}, WAVEFORM_DU);
            land_wait();
            sleep_ms(1500);
            return 0;
        }
        sleep_ms(500); // le temps de voir où il est tombé
        turn = 1 - turn;
    }
}

int crosswind_play(void) {
    if (ready_screen(tr("Crosswind"), tr("Your turn: hold to sweep the angle, let go to lock it."),
                     tr("Then hold to build power, let go to fire. Mind the wind!")))
        return 0;
    struct pads p;
    pads_reset(&p);
    wins[LEFT] = wins[RIGHT] = 0;
    int starter = rand() % 2;
    for (;;) {
        int winner = LEFT;
        if (play_round(&p, starter, &winner)) return 0;
        starter = 1 - starter;
        char title[64], line[64];
        snprintf(line, sizeof line, tr("Left %d - %d Right"), wins[LEFT], wins[RIGHT]);
        if (wins[winner] == WIN_ROUNDS) {
            snprintf(title, sizeof title, tr("%s wins the duel"), winner == LEFT ? tr("Left") : tr("Right"));
            if (ready_screen(title, line, tr("Rematch? Both press your button."))) return 0;
            wins[LEFT] = wins[RIGHT] = 0;
        } else {
            snprintf(title, sizeof title, tr("%s takes the round"), winner == LEFT ? tr("Left") : tr("Right"));
            if (ready_screen(title, line, tr("Next round: both press your button."))) return 0;
        }
    }
}
