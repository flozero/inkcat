// Audiobooks : les livres audio du dossier Audiobooks de la liseuse, joués sur un casque ou une enceinte
// Bluetooth.
//   Un livre : un dossier de MP3 (les pistes, dans l'ordre des noms), ou un MP3 seul.
//   La liste : le dernier écouté en premier, avec où on en est.
//   La page d'un livre : écouter, le garder dans le cloud, l'effacer, et ses pistes (en toucher une la joue).
//   Le lecteur : la piste, la barre de progression (toucher pour aller ailleurs), ±30 s, piste précédente ou
//   suivante, lecture / pause, la vitesse (toucher : 1×, 1,25×, 1,5×, 1,75×, 2×), et la sortie (toucher : les appareils Bluetooth) ;
//   « Sleep timer » en haut : le son s'arrête après un temps, ou à la fin de la piste. L'écran bouge le moins possible :
//   le temps toutes les 10 s (une onde qui défilait coûtait +38 % de batterie : 339 mA contre 245 sans dessin).
// La position de chaque livre : data/audiobooks/progress.json, gardée toutes les 10 s et en sortant.
// Pas de veille pendant la lecture ; le bouton de marche, si (le son s'arrête : la puce est coupée).
//
// Usage : la tuile « Audio » de Reading, sur l'accueil.

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "bluetooth.h"
#include "buttons.h"
#include "cJSON.h"
#include "json_file.h"
#include "lang.h"
#include "media.h"
#include "media_bar.h"
#include "media_screen.h"
#include "panels.h"
#include "paths.h"
#include "player.h"
#include "sleep.h"
#include "stats.h"
#include "status_bar.h"
#include "timing.h"
#include "ui.h"

#define MAX_BOOKS 200
#define MAX_TRACKS 300

struct book {
    char name[256];  // le nom du dossier (ou du fichier, sans .mp3)
    char dir[900];   // le dossier des pistes
    char single[256]; // un MP3 seul : son nom de fichier (dans dir) ; vide pour un dossier
    int track;        // la piste en cours (à partir de 0)
    long position;    // dans cette piste, en ms
    long listened;    // quand (secondes), 0 : jamais
};

static struct book books[MAX_BOOKS];
static int book_count;

static char tracks[MAX_TRACKS][256];
static long durations[MAX_TRACKS];
static int track_count;

static struct ui_rect full(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

// ---------------------------------------------------------------------------
// Les livres et leur progression
// ---------------------------------------------------------------------------

static const char *books_dir(void) {
    static char dir[600];
    if (!strncmp(path_root(), "/mnt/onboard/", 13)) snprintf(dir, sizeof dir, "/mnt/onboard/Audiobooks");
    else snprintf(dir, sizeof dir, "%s/onboard/Audiobooks", path_root()); // sur le PC
    return dir;
}

static int is_mp3(const char *name) {
    size_t n = strlen(name);
    return n > 4 && !strcasecmp(name + n - 4, ".mp3") && name[0] != '.';
}

static char *progress_path(char *out, size_t size) {
    char dir[500];
    snprintf(out, size, "%s/progress.json", path_data(dir, sizeof dir, "audiobooks"));
    return out;
}

static void progress_load(void) {
    char path[600];
    cJSON *root = json_read(progress_path(path, sizeof path));
    for (int i = 0; i < book_count; i++) {
        const cJSON *b = cJSON_GetObjectItemCaseSensitive(root, books[i].name);
        if (!b) continue;
        books[i].track = (int)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(b, "track"));
        books[i].position = (long)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(b, "position"));
        books[i].listened = (long)cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(b, "listened"));
        if (books[i].track < 0) books[i].track = 0;
        if (books[i].position < 0) books[i].position = 0;
    }
    cJSON_Delete(root);
}

static void progress_save(void) {
    cJSON *root = cJSON_CreateObject();
    for (int i = 0; i < book_count; i++) {
        if (!books[i].listened) continue;
        cJSON *b = cJSON_AddObjectToObject(root, books[i].name);
        cJSON_AddNumberToObject(b, "track", books[i].track);
        cJSON_AddNumberToObject(b, "position", (double)books[i].position);
        cJSON_AddNumberToObject(b, "listened", (double)books[i].listened);
    }
    char path[600], temp[620];
    progress_path(path, sizeof path);
    snprintf(temp, sizeof temp, "%s.new", path);
    char *text = cJSON_Print(root);
    FILE *f = text ? fopen(temp, "w") : NULL;
    if (f) {
        fputs(text, f);
        fclose(f);
        rename(temp, path);
    }
    free(text);
    cJSON_Delete(root);
}

static int by_listened(const void *a, const void *b) {
    const struct book *x = a, *y = b;
    if (x->listened != y->listened) return x->listened > y->listened ? -1 : 1;
    return strcasecmp(x->name, y->name);
}

static void scan_books(void) {
    book_count = 0;
    DIR *d = opendir(books_dir());
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && book_count < MAX_BOOKS) {
        if (e->d_name[0] == '.') continue;
        char path[900];
        snprintf(path, sizeof path, "%.599s/%.255s", books_dir(), e->d_name);
        struct stat st;
        if (stat(path, &st) < 0) continue;
        struct book *b = &books[book_count];
        memset(b, 0, sizeof *b);
        if (S_ISDIR(st.st_mode)) {
            // Un dossier : seulement s'il a au moins un MP3.
            DIR *inside = opendir(path);
            int has = 0;
            struct dirent *f;
            while (inside && !has && (f = readdir(inside))) has = is_mp3(f->d_name);
            if (inside) closedir(inside);
            if (!has) continue;
            snprintf(b->name, sizeof b->name, "%s", e->d_name);
            snprintf(b->dir, sizeof b->dir, "%s", path);
        } else if (is_mp3(e->d_name)) {
            snprintf(b->name, sizeof b->name, "%.*s", (int)strlen(e->d_name) - 4, e->d_name);
            snprintf(b->dir, sizeof b->dir, "%s", books_dir());
            snprintf(b->single, sizeof b->single, "%s", e->d_name);
        } else {
            continue;
        }
        book_count++;
    }
    closedir(d);
    progress_load();
    qsort(books, book_count, sizeof books[0], by_listened);
}

static int by_name(const void *a, const void *b) {
    return strcasecmp(a, b);
}

// Les pistes du livre (et leur durée).
static void load_tracks(const struct book *b) {
    track_count = 0;
    if (b->single[0]) {
        snprintf(tracks[track_count++], sizeof tracks[0], "%s", b->single);
    } else {
        DIR *d = opendir(b->dir);
        struct dirent *e;
        while (d && (e = readdir(d)) && track_count < MAX_TRACKS) {
            if (is_mp3(e->d_name)) snprintf(tracks[track_count++], sizeof tracks[0], "%s", e->d_name);
        }
        if (d) closedir(d);
        qsort(tracks, track_count, sizeof tracks[0], by_name);
    }
    for (int i = 0; i < track_count; i++) {
        char path[1200];
        snprintf(path, sizeof path, "%s/%.255s", b->dir, tracks[i]);
        durations[i] = player_duration(path);
    }
}

// « 1:05:03 » ou « 13:49 ».
static void clock_text(char *out, size_t size, long ms) {
    long s = ms / 1000;
    if (s >= 3600) snprintf(out, size, "%ld:%02ld:%02ld", s / 3600, s / 60 % 60, s % 60);
    else snprintf(out, size, "%ld:%02ld", s / 60, s % 60);
}

// Le nom d'une piste, sans .mp3.
static void track_title(char *out, size_t size, int i) {
    snprintf(out, size, "%.*s", (int)strlen(tracks[i]) - 4, tracks[i]);
}

// ---------------------------------------------------------------------------
// Le lecteur
// ---------------------------------------------------------------------------

#define REFRESH_MS 10000 // le temps à l'écran
#define ART_RECT ((struct ui_rect){UI_MARGIN, 470, screen.width - 2 * UI_MARGIN, 360})
#define SLIDER_RECT ((struct ui_rect){UI_MARGIN, 900, screen.width - 2 * UI_MARGIN, UI_SLIDER_HEIGHT})
#define TIMES_RECT ((struct ui_rect){UI_MARGIN, 1004, screen.width - 2 * UI_MARGIN, UI_TEXT_SMALL + 8})
#define CONTROLS_Y 1210
#define OUTPUT_RECT ((struct ui_rect){UI_MARGIN, 1440, screen.width - 2 * UI_MARGIN, UI_ROW_SMALL})
#define SPEED_RECT ((struct ui_rect){screen.width / 2 - 90, 1008, 180, 64}) // entre les temps, sous la barre
#define SPEED_HIT ((struct ui_rect){screen.width / 2 - 110, 990, 220, UI_TOUCH})

static const double speeds[] = {1, 1.25, 1.5, 1.75, 2};
#define SPEEDS (int)(sizeof speeds / sizeof speeds[0])
static double speed = 1; // pour tous les livres : data/audiobooks/settings.json

static char *settings_path(char *out, size_t size) {
    char dir[500];
    snprintf(out, size, "%s/settings.json", path_data(dir, sizeof dir, "audiobooks"));
    return out;
}

static void speed_load(void) {
    char path[600];
    cJSON *root = json_read(settings_path(path, sizeof path));
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(root, "speed");
    if (cJSON_IsNumber(v)) {
        for (int i = 0; i < SPEEDS; i++) {
            if (speeds[i] == v->valuedouble) speed = speeds[i];
        }
    }
    cJSON_Delete(root);
}

static void speed_save(void) {
    char path[600];
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "speed", speed);
    char *text = cJSON_Print(root);
    FILE *f = text ? fopen(settings_path(path, sizeof path), "w") : NULL;
    if (f) {
        fputs(text, f);
        fclose(f);
    }
    free(text);
    cJSON_Delete(root);
}

static void draw_speed(int pressed) {
    struct ui_rect r = SPEED_RECT;
    ui_fill(r, WHITE);
    char text[16];
    snprintf(text, sizeof text, "%g×", speed); // 1×, 1.25×, 1.5×
    if (pressed) ui_fill_round(r, r.h / 2, BLACK);
    else ui_frame_round(r, r.h / 2, UI_STROKE, BLACK);
    ui_text_center(r, text, UI_TEXT_SMALL, 1, pressed ? WHITE : BLACK);
}

// Le minuteur : le son s'arrête après un temps, ou à la fin de la piste. Dans la barre de titre du lecteur.
enum { TIMER_OFF, TIMER_15, TIMER_30, TIMER_60, TIMER_TRACK };
static const int timer_minutes[] = {0, 15, 30, 60, 0};
static int timer;
static long timer_end;  // now_ms, pour un temps
static int timer_shown; // les minutes écrites

static int timer_left(void) { // en minutes, au-dessus
    return (int)((timer_end - now_ms() + 59999) / 60000);
}

// Le temps est passé.
static int timer_over(void) {
    return timer && timer != TIMER_TRACK && now_ms() >= timer_end;
}

static void timer_text(char *out, size_t size) {
    timer_shown = timer_left();
    if (timer == TIMER_OFF) snprintf(out, size, tr("Sleep timer"));
    else if (timer == TIMER_TRACK) snprintf(out, size, tr("End of track"));
    else snprintf(out, size, tr("%d min left"), timer_shown > 0 ? timer_shown : 0);
}

static void timer_menu(void) {
    struct ui_filter menu = {tr("Stop playing after"), {tr("Never"), tr("15 minutes"), tr("30 minutes"), tr("1 hour"), tr("This track"), NULL}, timer};
    if (!ui_filter_menu(&menu, 1)) return;
    timer = menu.current;
    timer_end = now_ms() + timer_minutes[timer] * 60000L;
}

enum { PREVIOUS, BACK, PLAY, FORWARD, NEXT, CONTROLS };

static struct book *book; // le livre ouvert
static int output = -1;   // 1 : un appareil Bluetooth est connecté (-1 : à chercher au prochain lancement)
static char output_name[64];

static struct ui_rect control_rect(int i) {
    static const int offsets[CONTROLS] = {-440, -230, 0, 230, 440};
    int size = i == PLAY ? 200 : UI_TOUCH + 20;
    int cx = screen.width / 2 + offsets[i];
    return (struct ui_rect){cx - size / 2, CONTROLS_Y - size / 2, size, size};
}

// ⏮ / ⏭ : un triangle et une barre ; ‹30 / 30› : une flèche en arc et « 30 » ; ▶ / ❚❚ dans un rond noir.
static void draw_control_at(int i, struct ui_rect r, int pressed);

static void draw_control(int i, int pressed) {
    draw_control_at(i, control_rect(i), pressed);
}

static void draw_control_at(int i, struct ui_rect r, int pressed) {
    ui_fill(r, WHITE);
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    uint32_t ink = BLACK, paper = WHITE;
    if (i == PLAY) {
        ui_circle(cx, cy, r.w / 2, 0, BLACK);
        if (pressed) ui_circle(cx, cy, r.w / 2 - 10, UI_STROKE, WHITE);
        ink = WHITE;
        if (player_playing()) {
            ui_fill((struct ui_rect){cx - 30, cy - 38, 20, 76}, ink);
            ui_fill((struct ui_rect){cx + 10, cy - 38, 20, 76}, ink);
        } else {
            int t[] = {cx - 24, cy - 42, cx - 24, cy + 42, cx + 46, cy};
            ui_polygon(t, 3, ink);
        }
        return;
    }
    if (pressed) {
        ui_fill_round(r, UI_RADIUS, BLACK);
        ink = WHITE, paper = BLACK;
    }
    (void)paper;
    if (i == PREVIOUS || i == NEXT) {
        int s = i == NEXT ? 1 : -1;
        int t[] = {cx - s * 22, cy - 26, cx - s * 22, cy + 26, cx + s * 18, cy};
        ui_polygon(t, 3, ink);
        ui_fill((struct ui_rect){i == NEXT ? cx + 18 : cx - 24, cy - 26, 6, 52}, ink);
        return;
    }
    // ±30 : un arc presque fermé, sa pointe, et le nombre au milieu.
    int forward = i == FORWARD;
    ui_arc(cx, cy, 40, UI_STROKE, -60, 240, ink); // ouvert en bas
    int tip = forward ? 1 : -1;
    int head[] = {cx + tip * 8, cy - 52, cx + tip * 8, cy - 28, cx + tip * 26, cy - 40};
    ui_polygon(head, 3, ink);
    ui_text_center((struct ui_rect){cx - 40, cy - UI_TEXT_SMALL / 2, 80, UI_TEXT_SMALL}, "30", UI_TEXT_SMALL, 1, ink);
}

// Un grand casque, dessiné une fois.
static void draw_art(void) {
    struct ui_rect r = ART_RECT;
    ui_fill(r, WHITE);
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2 + 20, radius = 120, t = 12;
    ui_arc(cx, cy, radius, t, 0, 180, BLACK);
    ui_line(cx - radius + t / 2, cy, cx - radius + t / 2, cy + 40, t, BLACK);
    ui_line(cx + radius - t / 2, cy, cx + radius - t / 2, cy + 40, t, BLACK);
    ui_fill_round((struct ui_rect){cx - radius - 30, cy - 10, 62, 120}, 22, BLACK);
    ui_fill_round((struct ui_rect){cx + radius - 32, cy - 10, 62, 120}, 22, BLACK);
}

static long track_duration(void) {
    return durations[book->track] > 0 ? durations[book->track] : 1;
}

static void draw_progress(void) {
    long position = player_playing() ? player_position() : book->position;
    long duration = track_duration();
    ui_fill(SLIDER_RECT, WHITE);
    ui_slider(SLIDER_RECT, (int)(position / 1000), (int)(duration / 1000));
    struct ui_rect t = TIMES_RECT;
    ui_fill(t, WHITE);
    char left[32], right[40], rest[32];
    clock_text(left, sizeof left, position);
    clock_text(rest, sizeof rest, duration - position > 0 ? duration - position : 0);
    snprintf(right, sizeof right, "-%s", rest);
    ui_text(t.x, t.y, left, UI_TEXT_SMALL, 0, BLACK);
    ui_text(t.x + t.w - ui_text_width(right, UI_TEXT_SMALL, 0), t.y, right, UI_TEXT_SMALL, 0, BLACK);
    draw_speed(0); // entre les deux temps : effacée avec eux
}

static void draw_output(void) {
    struct ui_rect r = OUTPUT_RECT;
    ui_fill(r, WHITE);
    char text[120];
    if (bt_connected(output_name, sizeof output_name)) snprintf(text, sizeof text, "%s", output_name);
    else snprintf(text, sizeof text, tr("No speaker · tap to connect one"));
    int width = ui_text_width(text, UI_TEXT, 0) + UI_ICON + UI_GAP / 2;
    int x = r.x + (r.w - width) / 2;
    icon_bluetooth(x + UI_ICON / 2, r.y + r.h / 2, bt_enabled(), BLACK);
    ui_text(x + UI_ICON + UI_GAP / 2, r.y + (r.h - UI_TEXT) / 2, text, UI_TEXT, 0, BLACK);
    ui_pressable(r, UI_RADIUS);
}

static void draw_title(void) {
    char text[32];
    timer_text(text, sizeof text);
    ui_title_bar(book->name, text);
}

static void draw_player(void) {
    ui_clear();
    draw_title();
    char title[260], count[64];
    track_title(title, sizeof title, book->track);
    snprintf(count, sizeof count, tr("Track %d of %d"), book->track + 1, track_count);
    struct ui_rect r = {UI_MARGIN, 290, screen.width - 2 * UI_MARGIN, UI_TEXT_TITLE};
    ui_text_center(r, title, UI_TEXT_TITLE, 1, BLACK);
    ui_text_center((struct ui_rect){r.x, r.y + UI_TEXT_TITLE + 16, r.w, UI_TEXT_SMALL}, count, UI_TEXT_SMALL, 0, BLACK);
    draw_art();
    draw_progress();
    for (int i = 0; i < CONTROLS; i++) draw_control(i, 0);
    draw_output();
}

// La sortie : le Bluetooth (allumé au besoin : on attend que l'appareil se reconnecte).
// -1 : aucune (la page des appareils Bluetooth s'ouvre).
static int find_output(void) {
    char name[64];
    if (bt_connected(name, sizeof name)) return 1;
    if (!bt_enabled()) {
        bt_enable(1);
        ui_message(tr("Turning Bluetooth on…"));
        for (int i = 0; i < 15 && !bt_connected(name, sizeof name); i++) sleep_ms(1000);
        ui_message_hide();
        status_bar_redraw();
        if (bt_connected(name, sizeof name)) return 1;
    }
    ui_say(tr("Connect a Bluetooth speaker"), 1500);
    bt_page();
    return bt_connected(name, sizeof name) ? 1 : -1;
}

static void play(void) {
    if (output < 0) output = find_output();
    if (output < 0) return;
    char path[1200];
    snprintf(path, sizeof path, "%s/%.255s", book->dir, tracks[book->track]);
    book->listened = time(NULL);
    if (timer_over()) timer = TIMER_OFF; // passé pendant une pause
    player_start(path, book->position, speed);
    stats_start(STATS_AUDIO);
}

static void pause_playback(void) {
    if (!player_playing() && !player_failed()) return;
    stats_active();
    book->position = player_stop();
    progress_save();
}

// Va à position (ms) dans la piste track ; continue de jouer si ça jouait.
static void go_to(int track, long position) {
    int was = player_playing();
    if (was) player_stop();
    if (track < 0) track = 0, position = 0;
    if (track >= track_count) track = track_count - 1, position = track_duration();
    if (track != book->track) {
        book->track = track;
        if (position < 0) position = durations[track] > 30000 ? durations[track] - 30000 : 0;
    }
    if (position < 0) position = 0;
    if (position > track_duration()) position = track_duration();
    book->position = position;
    progress_save();
    if (was) play();
}

// La piste finie : la suivante (ou la fin du livre) ; la sortie partie, ou le minuteur : en pause. Rend 1 si ça a changé.
static int check_end(void) {
    if (player_playing() || player_finished()) stats_active();
    if (player_playing() && timer_over()) {
        timer = TIMER_OFF;
        pause_playback();
        return 1;
    }
    if (player_finished()) {
        int last = timer == TIMER_TRACK;
        if (last) timer = TIMER_OFF;
        player_stop();
        if (book->track + 1 < track_count) {
            book->track++, book->position = 0;
            if (last) progress_save();
            else play();
        } else {
            book->position = 0, book->track = 0;
            progress_save();
        }
        return 1;
    }
    if (player_failed()) {
        pause_playback();
        output = -1;
        return 1;
    }
    return 0;
}

// ---------------------------------------------------------------------------
// Le widget de l'écran de veille (lib/sleep.h) : le livre, la piste, la progression, ‹30, ▶/❚❚, 30›
// ---------------------------------------------------------------------------

static struct ui_rect widget_area;

static struct ui_rect widget_control(int i) { // BACK, PLAY, FORWARD
    struct ui_rect r = widget_area;
    int size = i == PLAY ? 150 : UI_TOUCH + 20, cy = r.y + r.h - UI_PAD - 75;
    int cx = r.x + r.w / 2 + (i == BACK ? -220 : i == FORWARD ? 220 : 0);
    return (struct ui_rect){cx - size / 2, cy - size / 2, size, size};
}

static void widget_draw(struct ui_rect r) {
    widget_area = r;
    ui_fill(r, WHITE);
    ui_frame_round(r, UI_RADIUS, UI_STROKE, BLACK);
    int x = r.x + UI_PAD, width = r.w - 2 * UI_PAD, y = r.y + UI_PAD;
    ui_text_fit(x, y, width, book->name, UI_TEXT_TITLE, 1, BLACK);
    char title[260];
    track_title(title, sizeof title, book->track);
    ui_text_fit(x, y + UI_TEXT_TITLE + 12, width, title, UI_TEXT, 0, BLACK);
    // La progression : un trait fin, la part écoutée en épais, et le temps.
    long position = player_playing() ? player_position() : book->position, duration = track_duration();
    int bar_y = y + UI_TEXT_TITLE + 12 + UI_TEXT + 40;
    ui_fill((struct ui_rect){x, bar_y, width, UI_HAIRLINE}, BLACK);
    ui_fill((struct ui_rect){x, bar_y - 3, (int)(width * (double)position / duration), 8}, BLACK);
    char left[32], rest[32], right[40];
    clock_text(left, sizeof left, position);
    clock_text(rest, sizeof rest, duration - position > 0 ? duration - position : 0);
    snprintf(right, sizeof right, "-%s", rest);
    ui_text(x, bar_y + 16, left, UI_TEXT_SMALL, 0, BLACK);
    ui_text(x + width - ui_text_width(right, UI_TEXT_SMALL, 0), bar_y + 16, right, UI_TEXT_SMALL, 0, BLACK);
    // Les boutons : les mêmes que le lecteur, à leur place dans le widget.
    for (int i = BACK; i <= FORWARD; i++) {
        draw_control_at(i, widget_control(i), 0);
    }
}

static void widget_tap(int x, int y) {
    long now = player_playing() ? player_position() : book->position;
    if (ui_inside(widget_control(PLAY), x, y)) {
        if (player_playing()) pause_playback();
        else if (output >= 0) play(); // pas de fenêtre pendant la veille : la sortie doit être là
    } else if (ui_inside(widget_control(BACK), x, y)) {
        go_to(book->track, now - 30000);
    } else if (ui_inside(widget_control(FORWARD), x, y)) {
        go_to(book->track, now + 30000);
    }
}

static void widget_tick(void) {
    check_end();
}

static void widget_woke(void) {
    draw_player();
}

static const struct sleep_widget audio_widget = {player_playing, widget_draw, widget_tap, widget_tick, widget_woke};

// Le lecteur du livre ouvert (book, ses pistes lues) ; il joue tout de suite.
static void player_screen(void) {
    output = -1;
    book->listened = time(NULL); // commencé, même sans haut-parleur
    speed_load();
    sleep_set_widget(&audio_widget); // le bouton de marche pendant la lecture : la veille éveillée
    play();
    draw_player();
    ui_show(full());
    int pressed = -1, sliding = 0, was_playing = 0;
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, player_playing() ? REFRESH_MS : -1);
        if (player_playing()) sleep_activity(); // pas de veille pendant la lecture
        // La piste est finie : la suivante ; ou la sortie a lâché : en pause.
        int failed = player_failed();
        if (check_end()) {
            draw_player();
            ui_show(full());
            if (failed) ui_say(tr("Speaker disconnected"), 1500);
            continue;
        }
        if (type == UI_TIMEOUT) { // le temps, et la position gardée
            draw_progress();
            ui_show_fast((struct ui_rect){0, SLIDER_RECT.y, screen.width, TIMES_RECT.y + TIMES_RECT.h - SLIDER_RECT.y});
            book->position = player_position();
            progress_save();
            if (timer && timer != TIMER_TRACK && timer_left() != timer_shown) {
                draw_title();
                ui_show(UI_BAR_RECT);
            }
            continue;
        }
        if (type == UI_HOME) {
            pause_playback();
            sleep_set_widget(NULL);
            return;
        }
        if (type == UI_BUTTON && e.down && e.button == BUTTON_BACK) {
            go_to(book->track, (player_playing() ? player_position() : book->position) - 30000);
            draw_progress();
            ui_show(SLIDER_RECT);
            continue;
        }
        if (type == UI_BUTTON && e.down && e.button == BUTTON_FORWARD) {
            go_to(book->track, (player_playing() ? player_position() : book->position) + 30000);
            draw_progress();
            ui_show(SLIDER_RECT);
            continue;
        }
        if (type == UI_DOWN) {
            pressed = -1;
            for (int i = 0; i < CONTROLS; i++) {
                if (ui_inside(control_rect(i), e.x, e.y)) pressed = i;
            }
            if (ui_inside(SPEED_HIT, e.x, e.y)) {
                draw_speed(1);
                ui_show_fast(SPEED_RECT);
                continue;
            }
            struct ui_rect slider = SLIDER_RECT;
            slider.y -= UI_GAP, slider.h += 2 * UI_GAP;
            if (pressed < 0 && ui_inside(slider, e.x, e.y)) {
                sliding = 1;
                was_playing = player_playing();
                if (was_playing) book->position = player_stop();
            }
            if (pressed >= 0) {
                draw_control(pressed, 1);
                ui_show_fast(control_rect(pressed));
            }
            continue;
        }
        if (type == UI_MOVE && sliding) {
            book->position = ui_slider_value(SLIDER_RECT, (int)(track_duration() / 1000), e.x) * 1000L;
            draw_progress();
            ui_show_fast((struct ui_rect){0, SLIDER_RECT.y, screen.width, TIMES_RECT.y + TIMES_RECT.h - SLIDER_RECT.y});
            continue;
        }
        if (type != UI_TAP && type != UI_UP && type != UI_SWIPE) continue;
        if (sliding) {
            sliding = 0;
            book->position = ui_slider_value(SLIDER_RECT, (int)(track_duration() / 1000), e.x) * 1000L;
            progress_save();
            if (was_playing) play();
            draw_progress();
            draw_control(PLAY, 0);
            ui_show((struct ui_rect){0, SLIDER_RECT.y, screen.width, CONTROLS_Y + 100 - SLIDER_RECT.y});
            continue;
        }
        if (pressed < 0 && ui_inside(SPEED_HIT, e.x, e.y)) { // la vitesse suivante, et on reprend à la nouvelle
            if (type == UI_TAP) {
                int i = 0;
                while (i < SPEEDS && speeds[i] != speed) i++;
                speed = speeds[(i + 1) % SPEEDS];
                speed_save();
                go_to(book->track, player_playing() ? player_position() : book->position);
            }
            draw_speed(0);
            ui_show(SPEED_RECT);
            continue;
        }
        int chosen = pressed;
        pressed = -1;
        if (chosen >= 0) {
            int hit = type == UI_TAP && ui_inside(control_rect(chosen), e.x, e.y);
            long now = player_playing() ? player_position() : book->position;
            if (hit && chosen == PLAY) {
                if (player_playing()) pause_playback();
                else play();
            } else if (hit && chosen == BACK) {
                go_to(book->track, now - 30000);
            } else if (hit && chosen == FORWARD) {
                go_to(book->track, now + 30000);
            } else if (hit && chosen == PREVIOUS) {
                // Au début d'une piste : la précédente ; sinon le début de celle-ci.
                if (now < 5000 && book->track > 0) go_to(book->track - 1, 0);
                else go_to(book->track, 0);
            } else if (hit && chosen == NEXT && book->track + 1 < track_count) {
                go_to(book->track + 1, 0);
            }
            draw_player();
            ui_show(full());
            continue;
        }
        if (type == UI_TAP && ui_inside(OUTPUT_RECT, e.x, e.y)) {
            pause_playback();
            if (!bt_enabled()) bt_enable(1);
            bt_page();
            output = -1;
            draw_player();
            ui_show(full());
            continue;
        }
        if (type == UI_TAP && ui_title_bar_hit(e.x, e.y) == UI_ACTION) {
            timer_menu();
            draw_title();
            ui_show(UI_BAR_RECT);
            continue;
        }
        if (type == UI_TAP && ui_title_bar_hit(e.x, e.y) == UI_BACK) {
            timer = TIMER_OFF;
            pause_playback();
            stats_save();
            sleep_set_widget(NULL);
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// La liste des livres
// ---------------------------------------------------------------------------

#define LIST_TOP (UI_BAR_HEIGHT + UI_GAP)
#define ROWS ((1680 - UI_PAGER_HEIGHT - LIST_TOP) / UI_ROW_HEIGHT)

static int list_page;

static int list_pages(void) {
    int n = (book_count + ROWS - 1) / ROWS;
    return n > 0 ? n : 1;
}

static struct ui_rect row_rect(int row) {
    return (struct ui_rect){UI_MARGIN, LIST_TOP + row * UI_ROW_HEIGHT, screen.width - 2 * UI_MARGIN, UI_ROW_HEIGHT};
}

static void draw_list(void) {
    ui_clear();
    ui_title_bar(tr("Audiobooks"), tr("Discover"));
    if (book_count == 0) {
        struct ui_rect r = {UI_MARGIN, LIST_TOP + 200, screen.width - 2 * UI_MARGIN, UI_TEXT_TITLE};
        ui_text_center(r, tr("No audiobook yet"), UI_TEXT_TITLE, 1, BLACK);
        ui_text_center((struct ui_rect){r.x, r.y + 100, r.w, UI_TEXT}, tr("Tap « Discover », or put MP3 files in the Audiobooks folder"),
                       UI_TEXT, 0, BLACK);
        return;
    }
    if (list_page >= list_pages()) list_page = list_pages() - 1;
    for (int row = 0; row < ROWS; row++) {
        int i = list_page * ROWS + row;
        if (i >= book_count) break;
        char subtitle[120];
        if (!books[i].listened) snprintf(subtitle, sizeof subtitle, tr("Not started"));
        else {
            char at[32];
            clock_text(at, sizeof at, books[i].position);
            snprintf(subtitle, sizeof subtitle, tr("Track %d · %s"), books[i].track + 1, at);
        }
        ui_row(row_rect(row), books[i].name, subtitle);
    }
    ui_pager(list_page, list_pages(), 0);
}

// ---------------------------------------------------------------------------
// La page d'un livre : où on en est, les boutons, et ses pistes
// ---------------------------------------------------------------------------

#define PAGE_TOP (UI_BAR_HEIGHT + UI_GAP)
#define PAGE_BAR (PAGE_TOP + 2 * UI_TEXT_TITLE * 4 / 3 + UI_GAUGE_HEIGHT + 20 + UI_TEXT_SMALL + 2 * UI_GAP)
#define TRACKS_TOP (PAGE_BAR + UI_BUTTON_HEIGHT + UI_GAP)
#define TRACK_ROWS ((screen.height - UI_PAGER_HEIGHT - TRACKS_TOP) / UI_ROW_SMALL)

static int track_page;

static int track_pages(void) {
    return (track_count + TRACK_ROWS - 1) / TRACK_ROWS;
}

static struct ui_rect track_rect(int row) {
    return (struct ui_rect){UI_MARGIN, TRACKS_TOP + row * UI_ROW_SMALL, screen.width - 2 * UI_MARGIN, UI_ROW_SMALL};
}

// Une piste : son nom, sa durée à droite ; celle en cours en gras.
static void draw_track(int row, int i) {
    struct ui_rect r = track_rect(row);
    char title[260], length[32];
    track_title(title, sizeof title, i);
    clock_text(length, sizeof length, durations[i]);
    int current = book->listened && i == book->track, width = ui_text_width(length, UI_TEXT_SMALL, current);
    ui_text_fit(r.x, r.y + (r.h - UI_TEXT) / 2, r.w - width - UI_GAP, title, UI_TEXT, current, BLACK);
    ui_text(r.x + r.w - width, r.y + (r.h - UI_TEXT_SMALL) / 2, length, UI_TEXT_SMALL, current, BLACK);
    ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
    ui_pressable_row(r);
}

static void draw_page(void) {
    ui_clear();
    ui_title_bar(tr("Audiobooks"), NULL);
    int width = screen.width - 2 * UI_MARGIN;
    ui_text_wrap((struct ui_rect){UI_MARGIN, PAGE_TOP, width, 2 * UI_TEXT_TITLE * 4 / 3}, book->name, UI_TEXT_TITLE, 1, 2, BLACK);
    long total = 0, heard = book->position;
    for (int i = 0; i < track_count; i++) {
        total += durations[i];
        if (i < book->track) heard += durations[i];
    }
    char at[32], all[32], text[100];
    clock_text(at, sizeof at, heard);
    clock_text(all, sizeof all, total);
    snprintf(text, sizeof text, tr("%s of %s"), at, all);
    int y = PAGE_BAR - UI_GAP - UI_TEXT_SMALL - 20 - UI_GAUGE_HEIGHT;
    ui_gauge(UI_MARGIN, y, width, total > 0 ? (double)heard / total : 0);
    ui_text(UI_MARGIN, y + UI_GAUGE_HEIGHT + 20, text, UI_TEXT_SMALL, 0, BLACK);
    media_bar(PAGE_BAR, book->listened ? tr("Continue") : tr("Listen"));
    for (int row = 0; row < TRACK_ROWS && track_page * TRACK_ROWS + row < track_count; row++) draw_track(row, track_page * TRACK_ROWS + row);
    ui_pager(track_page, track_pages(), 0);
}

static void show_page(void) {
    track_page = book->track / TRACK_ROWS;
    draw_page();
    ui_show(full());
}

// Ce que le livre est sur la liseuse : son dossier, ou son MP3.
static void book_path(char *out, size_t size) {
    if (book->single[0]) snprintf(out, size, "%s/%s", book->dir, book->single);
    else snprintf(out, size, "%s", book->dir);
}

static void book_screen(struct book *b) {
    book = b;
    ui_message(tr("Opening…"));
    load_tracks(b);
    ui_message_hide();
    if (track_count == 0) return;
    if (book->track >= track_count) book->track = 0, book->position = 0;
    show_page();
    char path[1200];
    book_path(path, sizeof path);
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1), turn = ui_pager_turn(&e);
        if (turn && track_page + turn >= 0 && track_page + turn < track_pages()) {
            track_page += turn;
            draw_page();
            ui_show(full());
        }
        if (turn || type != UI_TAP) continue;
        if (ui_title_bar_hit(e.x, e.y) == UI_BACK) return;
        int button = media_bar_hit(PAGE_BAR, e.x, e.y), chosen = -1;
        for (int row = 0; row < TRACK_ROWS && track_page * TRACK_ROWS + row < track_count; row++) {
            if (ui_inside(track_rect(row), e.x, e.y)) chosen = track_page * TRACK_ROWS + row;
        }
        if (button == MEDIA_BAR_CLOUD) {
            media_save_file(MEDIA_AUDIO, path, book->name, "");
        } else if (button == MEDIA_BAR_DELETE && ui_confirm(tr("Delete this audiobook?"), tr("Delete"), tr("Keep"))) {
            media_erase(path);
            b->listened = 0; // sa progression part aussi (progress_save)
            return;
        } else if (button == MEDIA_BAR_PLAY || chosen >= 0) {
            if (chosen >= 0 && chosen != book->track) book->track = chosen, book->position = 0; // une autre piste : au début
            player_screen();
            show_page();
        }
    }
}

static void quit_save(void) {
    if (book && (player_playing() || player_failed())) book->position = player_stop();
    progress_save();
}

// Relit les livres de la liseuse (un livre téléchargé, effacé) et montre l'écran.
static void rescan(void) {
    scan_books();
    draw_list();
    ui_show(full());
}

int main(int argc, char **argv) {
    if (media_worker(argc, argv)) return 0;
    if (ui_open() < 0) return 1;
    scan_books();
    media_start();
    atexit(quit_save); // la maison de la barre d'état quitte par exit : la position est gardée
    draw_list();
    ui_show_open();
    int downloading = media_refresh();
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, downloading ? 3000 : -1);
        if (type == UI_TIMEOUT) {
            downloading = media_refresh();
            if (!downloading) rescan(); // les livres demandés sont là
            continue;
        }
        int turn = ui_pager_turn(&e);
        if (turn) {
            if (list_page + turn >= 0 && list_page + turn < list_pages()) {
                list_page += turn;
                draw_list();
                ui_show(full());
            }
            continue;
        }
        if (type != UI_TAP) continue;
        int hit = ui_title_bar_hit(e.x, e.y);
        if (hit == UI_BACK) return 0;
        if (hit == UI_ACTION) {
            media_screen(MEDIA_AUDIO);
            downloading = media_refresh();
            rescan();
            continue;
        }
        for (int row = 0; row < ROWS; row++) {
            int i = list_page * ROWS + row;
            if (i >= book_count || !ui_inside(row_rect(row), e.x, e.y)) continue;
            book_screen(&books[i]);
            book = NULL;
            progress_save();
            downloading = media_refresh();
            list_page = 0;
            rescan(); // le dernier écouté passe en premier, un livre effacé s'en va
            break;
        }
    }
}
