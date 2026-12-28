// Doodle Duo : l'un dessine, l'autre devine à voix haute, en vrai, la liseuse en portrait. Celui qui dessine voit
// seul le mot (une liste à nous, en anglais ou en français), le dessine au stylet (ou au doigt) ; « Got it » quand
// l'autre a trouvé (un point), « Skip » pour passer. Le compte à rebours (60, 90 ou 120 s) s'arrête pendant qu'un
// mot est montré. Puis « Pass the reader » : l'autre dessine. Celui qui a fait deviner le plus de mots gagne.
//
// L'encre : comme dans les livres (lib/pen_ink.h) : chaque morceau de trait en A2 sur son petit rectangle, un seul
// affichage à la fois. Le trait est lu directement au tactile (le crochet du stylet, ui_pen_hook) : pas de
// geste, pas d'attente. Le temps s'affiche en DU chaque seconde ; « Erase all » et un nouveau mot, au propre
// sans flash (vu à la caméra : ni le mot caché ni l'encre effacée ne laissent de trace).
//
// Les réglages (la langue, la durée) : data/games/doodle.

#include <math.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "doodle.h"
#include "games.h"
#include "lang.h"
#include "pen_ink.h"
#include "paths.h"
#include "sleep.h"
#include "timing.h"
#include "touch.h"

#define TOP 136    // la bande du haut : le temps, qui dessine, la croix
#define BOTTOM 168 // la bande du bas : les boutons

enum { ENGLISH, FRENCH };
static int language = ENGLISH, seconds = 60; // la langue des mots : au départ, celle de l'interface
static const int durations[3] = {60, 90, 120};

// La partie.
static int drawer;          // qui dessine (0 : Player 1)
static int found[2], skipped[2];
static int *order, order_count, order_next; // les mots, mélangés, sans répétition pendant une partie
static const char *word;
static long deadline;       // pendant le dessin : quand le temps finit
static long remaining;      // le temps qui reste, à l'arrêt
static int running;         // le temps passe
static int shown_secs = -1; // la seconde affichée
static int drawing;         // un trait sur la page est permis

static struct ui_rect canvas(void) {
    return (struct ui_rect){0, TOP, screen.width, screen.height - TOP - BOTTOM};
}

static struct ui_rect timer_rect(void) {
    return (struct ui_rect){UI_MARGIN, 16, 240, TOP - 32};
}

static struct ui_rect status_rect(void) {
    return (struct ui_rect){UI_MARGIN + 260, 16, screen.width - 2 * UI_MARGIN - 260 - UI_TOUCH, TOP - 32};
}

enum { ERASE, PEEK, SKIP, GOT, BUTTONS };
static const char *const button_labels[BUTTONS] = {"Erase all", "Peek", "Skip", "Got it"};

static struct ui_rect button_rect(int i) {
    int w = (screen.width - 2 * UI_MARGIN - 3 * UI_GAP) / 4;
    return (struct ui_rect){UI_MARGIN + i * (w + UI_GAP), screen.height - BOTTOM + 32, w, BOTTOM - 64};
}

// ---------------------------------------------------------------------------
// Les réglages
// ---------------------------------------------------------------------------

static char *settings_path(char *out, size_t size) {
    char dir[512];
    snprintf(out, size, "%s/doodle", path_data(dir, sizeof dir, "games"));
    return out;
}

static void load_settings(void) {
    char path[600], lang[8] = "";
    int secs = 0;
    FILE *f = fopen(settings_path(path, sizeof path), "r");
    if (!f) {
        language = lang_french() ? FRENCH : ENGLISH;
        return;
    }
    if (fscanf(f, "%7s %d", lang, &secs) == 2) {
        language = !strcmp(lang, "fr") ? FRENCH : ENGLISH;
        for (int i = 0; i < 3; i++)
            if (secs == durations[i]) seconds = secs;
    }
    fclose(f);
}

static void save_settings(void) {
    char path[600];
    FILE *f = fopen(settings_path(path, sizeof path), "w");
    if (!f) return;
    fprintf(f, "%s %d\n", language == FRENCH ? "fr" : "en", seconds);
    fclose(f);
}

// ---------------------------------------------------------------------------
// Les mots
// ---------------------------------------------------------------------------

static void shuffle_words(void) {
    order_count = language == FRENCH ? doodle_french_count : doodle_english_count;
    free(order);
    order = malloc(order_count * sizeof *order);
    for (int i = 0; i < order_count; i++) order[i] = i;
    for (int i = order_count - 1; i > 0; i--) {
        int j = rand() % (i + 1), t = order[i];
        order[i] = order[j], order[j] = t;
    }
    order_next = 0;
}

static void next_word(void) {
    if (order_next == order_count) shuffle_words(); // tous vus : on repart
    int i = order[order_next++];
    word = language == FRENCH ? doodle_french[i] : doodle_english[i];
}

// ---------------------------------------------------------------------------
// Le haut de l'écran : le temps et qui dessine
// ---------------------------------------------------------------------------

static long time_left(void) {
    if (!running) return remaining;
    long left = deadline - now_ms();
    return left > 0 ? left : 0;
}

static void draw_timer(void) {
    struct ui_rect r = timer_rect();
    int secs = (int)((time_left() + 999) / 1000);
    char text[16];
    snprintf(text, sizeof text, "%d:%02d", secs / 60, secs % 60);
    ui_fill(r, WHITE);
    if (secs <= 10 && running) { // les dix dernières secondes : en blanc sur noir
        ui_fill_round(r, UI_RADIUS, BLACK);
        ui_text_center(r, text, 72, 1, WHITE);
    } else {
        ui_text_center(r, text, 72, 1, BLACK);
    }
    shown_secs = secs;
}

static void draw_status(const char *text) {
    struct ui_rect r = status_rect();
    ui_fill(r, WHITE);
    char line[96];
    if (!text) {
        snprintf(line, sizeof line, tr("Player %d draws  ·  %d found"), drawer + 1, found[drawer]);
        text = line;
    }
    ui_text_fit(r.x, r.y + (r.h - UI_TEXT_TITLE) / 2, r.w, text, UI_TEXT_TITLE, 1, BLACK);
}

// Chaque seconde : le temps en DU, sa petite zone seulement.
static void tick(void) {
    if (!running) return;
    int secs = (int)((time_left() + 999) / 1000);
    if (secs == shown_secs) return;
    draw_timer();
    ui_show_fast(timer_rect());
}

// ---------------------------------------------------------------------------
// Le trait
// ---------------------------------------------------------------------------

static int pen_width(const struct finger *f) {
    return f->pen ? 4 + (int)lroundf(f->pressure * 8) : 8;
}

// Le point (x, y) gardé dans la page, à w du bord.
static void keep_inside(int *x, int *y, int w) {
    struct ui_rect c = ui_inset(canvas(), w + 2);
    if (*x < c.x) *x = c.x;
    if (*y < c.y) *y = c.y;
    if (*x > c.x + c.w) *x = c.x + c.w;
    if (*y > c.y + c.h) *y = c.y + c.h;
}

// Un trait, du toucher first au lever : dessiné et affiché morceau par morceau.
static void stroke(const struct finger *first) {
    pen_ink_open();
    int w = pen_width(first), lx = first->x, ly = first->y;
    keep_inside(&lx, &ly, w);
    ui_line(lx, ly, lx, ly, w, BLACK);
    pen_ink_add((struct ui_rect){lx - w, ly - w, 2 * w + 1, 2 * w + 1});
    pen_ink_flush();
    int pen = first->pen, down = 1;
    long start = now_ms();
    while (down) {
        struct pollfd fds[2] = {{touch_fd(), POLLIN, 0}, {pen_ink_fd(), POLLIN, 0}};
        if (poll(fds, 2, 200) == 0 && now_ms() - start > 60000) break; // jamais bloqué
        if (fds[1].revents & POLLIN) pen_ink_done();
        struct finger f;
        while (down && touch_read(&f)) {
            sleep_activity();
            if (!f.down) {
                down = 0;
                break;
            }
            if (f.pen != pen) continue; // la paume pendant le stylet
            int x = f.x, y = f.y;
            w = pen_width(&f);
            keep_inside(&x, &y, w);
            if (abs(x - lx) + abs(y - ly) < 3) continue;
            ui_line(lx, ly, x, y, w, BLACK);
            int x0 = (x < lx ? x : lx) - w, y0 = (y < ly ? y : ly) - w;
            pen_ink_add((struct ui_rect){x0, y0, abs(x - lx) + 2 * w + 1, abs(y - ly) + 2 * w + 1});
            lx = x, ly = y;
        }
        pen_ink_flush();
        tick();
    }
    while (pen_ink_busy()) { // l'encre finie avant la suite
        struct pollfd fd = {pen_ink_fd(), POLLIN, 0};
        poll(&fd, 1, 100);
        pen_ink_done();
        pen_ink_flush();
    }
}

// Le crochet du stylet : un toucher qui commence dans la page fait un trait (sans geste) ; la paume sur la page
// est ignorée (les boutons marchent toujours, au doigt comme au stylet).
static int stroke_hook(const struct finger *f) {
    static int was_down;
    int start = f->down && !was_down;
    was_down = f->down;
    int inside = ui_inside(ui_inset(canvas(), 4), f->x, f->y);
    if (f->palm && inside) return 1;
    if (!drawing || !start || !inside || f->palm) return 0;
    stroke(f);
    was_down = 0; // le trait a lu le lever
    return 1;
}

// ---------------------------------------------------------------------------
// Les écrans
// ---------------------------------------------------------------------------

static void draw_frame(void) {
    ui_clear();
    close_icon(PORT_CLOSE);
    draw_timer();
    draw_status(NULL);
    ui_fill((struct ui_rect){0, TOP - UI_STROKE, screen.width, UI_STROKE}, BLACK);
    ui_fill((struct ui_rect){0, screen.height - BOTTOM, screen.width, UI_STROKE}, BLACK);
    for (int i = 0; i < BUTTONS; i++) ui_button(button_rect(i), tr(button_labels[i]), i == GOT ? UI_FILLED : UI_PLAIN);
}

static void clear_canvas(void) {
    struct ui_rect c = canvas();
    ui_fill((struct ui_rect){c.x, c.y, c.w, c.h - UI_STROKE}, WHITE);
}

// Le mot, au milieu de la page : celui qui dessine le lit, « Draw » le cache et lance le temps.
static struct ui_rect draw_button(void) {
    struct ui_rect c = canvas();
    return (struct ui_rect){screen.width / 2 - 240, c.y + c.h - 320, 480, 140};
}

static void draw_word_panel(const char *heading) {
    struct ui_rect c = canvas();
    clear_canvas();
    ui_text_center((struct ui_rect){0, c.y + 220, screen.width, UI_TEXT_TITLE}, heading, UI_TEXT_TITLE, 0, BLACK);
    int size = 140;
    while (size > 56 && ui_text_width(word, size, 1) > screen.width - 2 * UI_MARGIN) size -= 8;
    ui_text_center((struct ui_rect){0, c.y + 420, screen.width, size}, word, size, 1, BLACK);
    ui_text_center((struct ui_rect){0, c.y + 700, screen.width, UI_TEXT}, tr("Only the drawer looks. Guess out loud!"),
                   UI_TEXT, 0, BLACK);
    ui_button(draw_button(), tr("Draw"), UI_FILLED);
}

// Le temps arrêté ; le mot montré jusqu'à « Draw » (whole : tout l'écran, après « Pass the reader » ;
// sinon la page ; sans flash). « Draw » efface le mot au propre, sans flash (vu à la caméra, en Fast et en
// Best : aucune trace pour celui qui devine).
// 0 : on dessine, 1 : la croix.
static int reveal(const char *heading, int whole) {
    remaining = time_left();
    running = 0, drawing = 0;
    draw_word_panel(heading);
    draw_status(NULL);
    if (whole) {
        port_show(PORT_SCREEN); // après « Pass the reader », qui a flashé
    } else {
        port_show(canvas());
        port_show(status_rect());
    }
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_inside(PORT_CLOSE, e.x, e.y)) return 1;
        if (ui_inside(draw_button(), e.x, e.y)) break;
    }
    port_press(draw_button(), tr("Draw"));
    clear_canvas();
    port_show(canvas());
    deadline = now_ms() + remaining;
    running = 1, drawing = 1;
    ui_flush_input();
    return 0;
}

// Un tour : celui qui dessine fait deviner le plus de mots possible. 0 : le temps est fini, 1 : la croix.
static int play_turn(void) {
    remaining = seconds * 1000L;
    running = 0;
    next_word();
    draw_frame();
    if (reveal(tr("Your word"), 1)) return 1;
    long peek_until = 0;
    for (;;) {
        long left = time_left();
        if (left <= 0) break;
        long wait = left % 1000 + 1;
        if (peek_until && peek_until - now_ms() < wait) wait = peek_until - now_ms();
        struct ui_event e;
        int type = ui_wait(&e, wait > 0 ? (int)wait : 0);
        tick();
        if (peek_until && now_ms() >= peek_until) {
            peek_until = 0;
            draw_status(NULL);
            port_show(status_rect());
        }
        if (type != UI_TAP) continue;
        if (ui_inside(PORT_CLOSE, e.x, e.y)) return 1;
        int hit = -1;
        for (int i = 0; i < BUTTONS; i++)
            if (ui_inside(button_rect(i), e.x, e.y)) hit = i;
        if (hit < 0) continue;
        port_press(button_rect(hit), tr(button_labels[hit]));
        if (hit == ERASE) {
            clear_canvas();
            port_show(canvas());
        } else if (hit == PEEK) {
            char line[96];
            snprintf(line, sizeof line, tr("Word: %s"), word);
            draw_status(line);
            port_show(status_rect());
            peek_until = now_ms() + 1500;
        } else {
            if (hit == GOT) found[drawer]++;
            else skipped[drawer]++;
            peek_until = 0;
            next_word();
            if (reveal(hit == GOT ? tr("Well done! Next word") : tr("Skipped. Next word"), 0)) return 1;
        }
        ui_button(button_rect(hit), tr(button_labels[hit]), hit == GOT ? UI_FILLED : UI_PLAIN);
        port_show(button_rect(hit));
    }
    // Le temps est fini : le dernier mot, un instant.
    running = 0, drawing = 0, remaining = 0;
    draw_timer();
    ui_show_fast(timer_rect());
    struct ui_rect c = canvas();
    struct ui_rect box = {UI_MARGIN, c.y + c.h / 2 - 160, screen.width - 2 * UI_MARGIN, 320};
    ui_fill_round(box, UI_RADIUS, BLACK);
    ui_text_center((struct ui_rect){box.x, box.y + 50, box.w, 96}, tr("Time's up!"), 96, 1, WHITE);
    char line[96];
    snprintf(line, sizeof line, tr("The word was: %s"), word);
    ui_text_center((struct ui_rect){box.x, box.y + 200, box.w, UI_TEXT_TITLE}, line, UI_TEXT_TITLE, 0, WHITE);
    port_show(box);
    ui_show_wait();
    sleep_ms(2000);
    ui_flush_input();
    return 0;
}

// ---------------------------------------------------------------------------
// Le choix de la durée et de la langue
// ---------------------------------------------------------------------------

static struct ui_rect time_option(int i) {
    int w = (screen.width - 2 * UI_MARGIN - 2 * UI_GAP) / 3;
    return (struct ui_rect){UI_MARGIN + i * (w + UI_GAP), 700, w, UI_BUTTON_HEIGHT};
}

static struct ui_rect language_option(int i) {
    int w = (screen.width - 2 * UI_MARGIN - UI_GAP) / 2;
    return (struct ui_rect){UI_MARGIN + i * (w + UI_GAP), 960, w, UI_BUTTON_HEIGHT};
}

static struct ui_rect start_rect(void) {
    return (struct ui_rect){screen.width / 2 - 260, 1300, 520, 140};
}

static void draw_options(void) {
    for (int i = 0; i < 3; i++) {
        char text[16];
        snprintf(text, sizeof text, "%d s", durations[i]);
        ui_option(time_option(i), text, seconds == durations[i]);
        if (seconds != durations[i]) ui_frame_round(time_option(i), UI_RADIUS, UI_STROKE, BLACK);
    }
    static const char *const names[2] = {"English", "Français"};
    for (int i = 0; i < 2; i++) {
        ui_option(language_option(i), names[i], language == i);
        if (language != i) ui_frame_round(language_option(i), UI_RADIUS, UI_STROKE, BLACK);
    }
}

// 0 : Start, 1 : la croix.
static int setup_screen(void) {
    ui_clear();
    close_icon(PORT_CLOSE);
    ui_text(UI_MARGIN, 180, tr("Doodle Duo"), 112, 1, BLACK);
    ui_text_wrap((struct ui_rect){UI_MARGIN, 340, screen.width - 2 * UI_MARGIN, 200},
                 tr("One player draws a secret word with the pen, the other guesses out loud. Then swap."),
                 UI_TEXT, 0, 3, BLACK);
    ui_text(UI_MARGIN, 630, tr("Time per turn"), UI_TEXT_TITLE, 1, BLACK);
    ui_text(UI_MARGIN, 890, tr("Words"), UI_TEXT_TITLE, 1, BLACK);
    draw_options();
    ui_button(start_rect(), tr("Start"), UI_FILLED);
    port_show_flash();
    for (;;) {
        struct ui_event e;
        if (ui_wait(&e, -1) != UI_TAP) continue;
        if (ui_inside(PORT_CLOSE, e.x, e.y)) return 1;
        if (ui_inside(start_rect(), e.x, e.y)) {
            port_press(start_rect(), tr("Start"));
            return 0;
        }
        int changed = 0;
        for (int i = 0; i < 3; i++)
            if (ui_inside(time_option(i), e.x, e.y)) seconds = durations[i], changed = 1;
        for (int i = 0; i < 2; i++)
            if (ui_inside(language_option(i), e.x, e.y)) language = i, changed = 1;
        if (!changed) continue;
        save_settings();
        draw_options();
        ui_show_fast((struct ui_rect){0, time_option(0).y, screen.width, language_option(0).y + UI_BUTTON_HEIGHT - time_option(0).y});
    }
}

int doodle_play(void) {
    load_settings();
    if (setup_screen()) return 0;
    ui_pen_hook(stroke_hook);
    shuffle_words();
    int first = 0, quit = 0;
    while (!quit) {
        found[0] = found[1] = skipped[0] = skipped[1] = 0;
        for (int turn = 0; turn < 2 && !quit; turn++) {
            drawer = first ^ turn;
            char title[64], line[160];
            snprintf(title, sizeof title, tr("Player %d draws"), drawer + 1);
            if (turn == 0)
                snprintf(line, sizeof line, tr("Give the reader to Player %d. Player %d guesses out loud."), drawer + 1,
                         2 - drawer);
            else
                snprintf(line, sizeof line, tr_count(found[drawer ^ 1], "Player %d got %d word across. Now Player %d draws: pass the reader.",
                                                     "Player %d got %d words across. Now Player %d draws: pass the reader."),
                         1 + (drawer ^ 1), found[drawer ^ 1], drawer + 1);
            quit = pass_screen(title, line) || play_turn();
        }
        if (quit) break;
        char title[64], line1[64], line2[64];
        if (found[0] == found[1]) snprintf(title, sizeof title, tr("It's a draw!"));
        else snprintf(title, sizeof title, tr("Player %d wins!"), found[0] > found[1] ? 1 : 2);
        snprintf(line1, sizeof line1, tr_count(found[0], "Player %d drew %d word", "Player %d drew %d words"), 1, found[0]);
        snprintf(line2, sizeof line2, tr_count(found[1], "Player %d drew %d word", "Player %d drew %d words"), 2, found[1]);
        quit = end_screen(title, line1, line2, NULL);
        first ^= 1; // les rôles échangés
    }
    ui_pen_hook(NULL);
    drawing = running = 0;
    return 0;
}

// Le petit dessin du menu : une maison tracée à main levée et le stylet qui la dessine.
void doodle_picture(int cx, int cy) {
    int x = cx - 110, y = cy + 60;
    ui_line(x, y, x + 140, y, 5, BLACK);
    ui_line(x, y, x, y - 80, 5, BLACK);
    ui_line(x + 140, y, x + 140, y - 80, 5, BLACK);
    ui_line(x - 14, y - 76, x + 70, y - 136, 5, BLACK);
    ui_line(x + 70, y - 136, x + 154, y - 76, 5, BLACK);
    ui_frame((struct ui_rect){x + 52, y - 50, 36, 50}, 5, BLACK);
    ui_line(cx + 70, cy + 70, cx + 160, cy - 40, 16, BLACK); // le stylet
    ui_line(cx + 60, cy + 82, cx + 70, cy + 70, 6, BLACK);
}
