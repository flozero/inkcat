// Un dessin ouvert : la page sous une barre fine, on dessine au doigt ou au stylet.
//
// Le stylet (lib/touch.h) : l'épaisseur suit la pression ; en survol, rien ne s'écrit. Pendant que
// le stylet est près, un doigt ou la paume n'écrit pas sur la page : il ne sert qu'à la barre.
// Son bouton latéral, une bascule à deux moitiés, quel que soit l'outil choisi : le haut tenu en
// écrivant, la gomme (comme le bout gomme) ; le bas tenu, le surligneur. Pas de double clic.
//
// La barre, sur une ligne : retour, le stylo (un bouton : toucher change l'épaisseur, 3 au choix ; depuis
// la gomme, il revient au stylo), la gomme (elle retire les traits entiers qu'elle touche), annuler,
// refaire, le menu (le modèle de la page, l'export en PNG ; la barre d'état entière remplace la barre
// tant qu'il est ouvert), nouvelle page, supprimer la page ; à droite « 2 / 5 », rafraîchir (la page
// redessinée, avec un flash : plus aucune trace) et la batterie. Les boutons de page vont à la page
// d'avant ou d'après.
//
// L'encre : chaque morceau de trait est dessiné en mémoire et affiché aussitôt en A2 (lib/pen_ink.h).
// Une seconde après le dernier trait, la zone écrite est redessinée à partir des vecteurs et
// réaffichée proprement (l'affichage choisi, lib/display.h) : plus de traces du mode rapide. Pas tout
// de suite : l'affichage propre ferait attendre les traits suivants qui le chevauchent. Ce qui a été
// gommé (ou annulé) : son rectangle en GC16 avec un flash, sur lui seul : les modes sans flash ne
// touchent pas un point qui reste blanc, et la trace du trait y resterait.
//
// Ici, on lit le tactile directement (touch_read) et pas par ui_wait, qui ne garde que le dernier
// mouvement : un trait a besoin de tous les points.
//
// Sauvegarde : 3 secondes après le dernier changement, en changeant de page, en quittant, et si
// l'app est arrêtée (SIGTERM).

#include "canvas.h"

#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "buttons.h"
#include "alarm.h"
#include "display.h"
#include "draw.h"
#include "lang.h"
#include "pen_ink.h"
#include "sleep.h"
#include "status.h"
#include "status_bar.h"
#include "timing.h"
#include "touch.h"

#define BAR 120           // la barre d'outils
#define SLOT UI_TOUCH     // la largeur d'un outil (sa zone de toucher)
#define SAVE_MS 3000      // sauvegarde après 3 s sans changement
#define CLEAN_MS 1000     // affichage propre 1 s après le dernier trait
#define ERASER_RADIUS 22  // la gomme : un rond de ce rayon autour du doigt
#define HIGHLIGHT_WIDTH 36 // le surligneur, en pixels (~3 mm)
#define BATTERY_MS 60000  // la batterie relue chaque minute

static const int widths[3] = {4, 7, 12}; // les trois épaisseurs du stylo

// Les outils de la barre, de gauche à droite ; rafraîchir, à droite (après « 2 / 5 »).
enum { T_BACK, T_PEN, T_ERASER, T_UNDO, T_REDO, T_MENU, T_NEW, T_DELETE, T_REFRESH, T_COUNT };

// Une action à annuler : des traits ajoutés (un) ou gommés (un ou plusieurs).
struct action {
    int erase;   // 0 : ajouté ; 1 : gommé
    int *strokes;
    int count;
};

static struct {
    struct notebook *book;
    int index;           // la page ouverte
    struct page page;
    int pen;             // 0..2 ; -1 : la gomme
    int size;            // l'épaisseur du stylo, 0..2 (gardée pendant la gomme)
    struct action *done; // ce qu'annuler peut défaire (le dernier à la fin)
    int done_count, done_capacity;
    struct action *undone; // ce que refaire peut refaire
    int undone_count, undone_capacity;
    int dirty;           // la page a changé depuis la sauvegarde
    long changed_ms;     // le dernier changement
    struct ui_rect clean; // la zone à réafficher proprement (page)
    struct ui_rect wiped; // ce qui a été gommé ou annulé, dedans : avec un flash (page)
    long clean_ms;       // quand (0 : rien)
    int battery, charging; // ce que la batterie montre
    long battery_ms;     // quand la relire
} c;

static volatile sig_atomic_t stop_requested;

static void on_stop(int signal) {
    (void)signal;
    stop_requested = 1;
}

// ---------------------------------------------------------------------------
// La barre d'outils
// ---------------------------------------------------------------------------

// Les outils, chacun dans une case de SLOT ; un peu d'espace entre les groupes. La flèche retour
// commence sur la marge, comme dans la barre de titre. À droite, comme dans la barre d'état : la batterie
// finit sur la marge droite, rafraîchir juste avant, et le numéro de page avant eux.
#define BATTERY_WIDTH (80 + SLOT - UI_ICON) // la case de la batterie (lib/status_bar.c)

static struct ui_rect battery_rect(void) {
    int right = screen.width - UI_MARGIN + (SLOT - UI_ICON) / 2;
    return (struct ui_rect){right - BATTERY_WIDTH, 0, BATTERY_WIDTH, BAR - UI_STROKE};
}

static struct ui_rect slot_rect(int tool) {
    static const int groups[T_COUNT] = {0, 0, 1, 2, 2, 3, 3, 3, 0}; // le groupe de chaque outil
    if (tool == T_BACK) return (struct ui_rect){0, 0, UI_BACK_WIDTH + UI_GAP / 2, BAR - UI_STROKE}; // au-dessus du trait du bas
    if (tool == T_REFRESH) return (struct ui_rect){battery_rect().x - SLOT, 0, SLOT, BAR - UI_STROKE};
    int x = UI_BACK_WIDTH + UI_GAP / 2 + (tool - 1) * SLOT + groups[tool] * UI_GAP / 2;
    return (struct ui_rect){x, 0, SLOT, BAR - UI_STROKE};
}

static struct ui_rect indicator_rect(void) {
    struct ui_rect last = slot_rect(T_DELETE), refresh = slot_rect(T_REFRESH);
    int x = last.x + last.w;
    return (struct ui_rect){x, 0, refresh.x - UI_GAP / 2 - x, BAR - UI_STROKE};
}

static void draw_icon(int tool, uint32_t ink, uint32_t paper) {
    struct ui_rect r = slot_rect(tool);
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    switch (tool) {
    case T_BACK:
        ui_back_icon(UI_MARGIN + 10, cy, ink);
        break;
    case T_PEN: { // un rond de l'épaisseur choisie
        static const int radius[3] = {4, 7, 11};
        ui_circle(cx, cy, radius[c.size], 0, ink);
        break;
    }
    case T_ERASER: { // une gomme penchée : le corps vide, le bout plein, posée sur un trait
        int outline[] = {cx - 21, cy - 3, cx + 1, cy - 25, cx + 21, cy - 5, cx - 1, cy + 16};
        ui_polygon(outline, 4, ink);
        int inside[] = {cx - 15, cy - 3, cx + 1, cy - 19, cx + 15, cy - 5, cx - 1, cy + 10};
        ui_polygon(inside, 4, paper);
        int tip[] = {cx - 21, cy - 3, cx - 10, cy - 14, cx + 10, cy + 6, cx - 1, cy + 16};
        ui_polygon(tip, 4, ink);
        ui_line(cx - 22, cy + 22, cx + 22, cy + 22, UI_STROKE, ink);
        break;
    }
    case T_UNDO:
    case T_REDO: { // une flèche en arc
        int d = tool == T_UNDO ? 1 : -1;
        if (d > 0) ui_arc(cx + 2, cy + 6, 18, UI_STROKE, -90, 120, ink);
        else ui_arc(cx - 2, cy + 6, 18, UI_STROKE, 60, 270, ink);
        int ex = cx - 7 * d, ey = cy - 10; // le bout de l'arc, en haut à gauche (ou à droite)
        int head[] = {ex - d * 12, ey, ex + d * 4, ey - 12, ex + d * 4, ey + 12};
        ui_polygon(head, 3, ink);
        break;
    }
    case T_MENU:
        ui_filter_icon(cx, cy, ink);
        break;
    case T_NEW: // une page et un +
        ui_frame_round((struct ui_rect){cx - 18, cy - 24, 36, 48}, 6, UI_STROKE, ink);
        ui_line(cx, cy - 10, cx, cy + 10, UI_STROKE, ink);
        ui_line(cx - 10, cy, cx + 10, cy, UI_STROKE, ink);
        break;
    case T_DELETE: // une poubelle
        ui_fill((struct ui_rect){cx - 22, cy - 18, 44, UI_STROKE}, ink);
        ui_fill((struct ui_rect){cx - 7, cy - 24, 14, 8}, ink);
        ui_frame_round((struct ui_rect){cx - 16, cy - 12, 32, 36}, 6, UI_STROKE, ink);
        ui_line(cx - 5, cy - 4, cx - 5, cy + 16, UI_STROKE, ink);
        ui_line(cx + 5, cy - 4, cx + 5, cy + 16, UI_STROKE, ink);
        break;
    case T_REFRESH:
        icon_refresh(cx, cy, ink);
        break;
    }
}

// Un outil : l'icône, sur un fond noir arrondi si l'outil est choisi (ou sous le doigt).
static void draw_tool(int tool, int pressed) {
    struct ui_rect r = slot_rect(tool);
    ui_fill(r, WHITE);
    int chosen = (tool == T_PEN && c.pen >= 0) || (tool == T_ERASER && c.pen < 0);
    if (chosen || pressed) {
        int cx = tool == T_BACK ? UI_MARGIN + 10 : r.x + r.w / 2, cy = r.y + r.h / 2;
        ui_fill_round((struct ui_rect){cx - UI_ICON / 2 - 12, cy - UI_ICON / 2 - 12, UI_ICON + 24, UI_ICON + 24}, UI_RADIUS, BLACK);
        draw_icon(tool, WHITE, BLACK);
    } else {
        draw_icon(tool, BLACK, WHITE);
    }
}

static void draw_indicator(void) {
    struct ui_rect r = indicator_rect();
    ui_fill(r, WHITE);
    char text[32];
    snprintf(text, sizeof text, "%d / %d", c.index + 1, c.book->pages);
    int width = ui_text_width(text, UI_TEXT_SMALL, 1);
    ui_text(r.x + r.w - width, (BAR - UI_TEXT_SMALL) / 2, text, UI_TEXT_SMALL, 1, BLACK);
}

static void draw_battery(void) {
    struct ui_rect r = battery_rect();
    ui_fill(r, WHITE);
    c.battery = status_battery(), c.charging = status_charging();
    c.battery_ms = now_ms() + BATTERY_MS;
    icon_battery(r.x + (SLOT - UI_ICON) / 2, r.y + r.h / 2, c.battery, c.charging, BLACK);
}

static void draw_bar(void) {
    ui_fill((struct ui_rect){0, 0, screen.width, BAR}, WHITE);
    for (int t = 0; t < T_COUNT; t++) draw_tool(t, 0);
    draw_indicator();
    draw_battery();
    ui_fill((struct ui_rect){0, BAR - UI_HAIRLINE, screen.width, UI_HAIRLINE}, BLACK);
}

// L'outil sous le doigt ; T_COUNT : la barre, sans outil (rien ne s'écrit) ; -1 : la page.
static int tool_at(int x, int y) {
    if (y >= BAR) return -1;
    for (int t = 0; t < T_COUNT; t++) {
        struct ui_rect r = slot_rect(t);
        if (x >= r.x && x < r.x + r.w) return t;
    }
    return T_COUNT;
}

// ---------------------------------------------------------------------------
// La page
// ---------------------------------------------------------------------------

static struct ui_rect page_area(void) {
    return (struct ui_rect){0, BAR, screen.width, screen.height - BAR};
}

static struct ui_rect on_screen(struct ui_rect r) {
    r.y += BAR;
    return r;
}

// Redessine une zone de la page (en mémoire) à partir des vecteurs.
static void redraw(struct ui_rect r) {
    struct target t = target_screen(BAR);
    draw_page(&t, &c.page, r);
    // Le surligneur est en couleur : préparé pour l'écran (la couleur ou le gris), une fois, sur la
    // zone qu'il couvre ; l'encre, en noir et blanc pur, n'en change pas.
    struct ui_rect yellow = {0, 0, 0, 0};
    for (int i = 0; i < c.page.count; i++) {
        const struct stroke *s = &c.page.strokes[i];
        if (s->highlight && !s->erased && ui_overlap(s->box, r)) yellow = ui_union(yellow, s->box);
    }
    if (yellow.w <= 0) return;
    int x0 = yellow.x > r.x ? yellow.x : r.x, y0 = yellow.y > r.y ? yellow.y : r.y;
    int x1 = yellow.x + yellow.w < r.x + r.w ? yellow.x + yellow.w : r.x + r.w;
    int y1 = yellow.y + yellow.h < r.y + r.h ? yellow.y + yellow.h : r.y + r.h;
    if (x1 > x0 && y1 > y0) display_prepare(x0, y0 + BAR, x1 - x0, y1 - y0);
}

static void forget(struct action *list, int *count) {
    for (int i = 0; i < *count; i++) free(list[i].strokes);
    *count = 0;
}

static void push_action(int erase, int *strokes, int count) {
    if (c.done_count == c.done_capacity) {
        c.done_capacity = c.done_capacity ? c.done_capacity * 2 : 32;
        c.done = realloc(c.done, c.done_capacity * sizeof *c.done);
    }
    c.done[c.done_count++] = (struct action){erase, strokes, count};
    forget(c.undone, &c.undone_count); // une nouvelle action : plus rien à refaire
}

static void changed(void) {
    c.dirty = 1;
    c.changed_ms = now_ms();
}

static void save(void) {
    if (!c.dirty) return;
    char path[700];
    if (page_save(&c.page, notebook_page_path(c.book, c.index, path, sizeof path)) < 0) return;
    if (c.index == 0) notebook_save_thumb(c.book, &c.page);
    notebook_touch(c.book);
    c.dirty = 0;
}

// Ouvre la page index (la page ouverte est d'abord sauvée) et l'affiche.
static void open_page(int index) {
    save();
    forget(c.done, &c.done_count);
    forget(c.undone, &c.undone_count);
    c.index = index;
    char path[700];
    page_load(&c.page, notebook_page_path(c.book, index, path, sizeof path));
    c.clean = (struct ui_rect){0, 0, 0, 0};
    c.clean_ms = 0;
    redraw((struct ui_rect){0, 0, PAGE_WIDTH, PAGE_HEIGHT});
    draw_indicator();
}

static void show_page(void) {
    ui_show(page_area());
    ui_show(indicator_rect());
}

// Une zone d'où des traits sont partis (gommés, annulés), déjà redessinée : GC16 avec un flash, sur elle
// seule. Les modes sans flash (A2, DU, GLR16, notre forme d'onde) laissent un point qui reste blanc où il
// est : la trace du trait y reste (« même en Best »). Le flash les reprend tous.
static void wipe(struct ui_rect r) {
    struct ui_rect s = on_screen(r);
    if (s.x < 0) s.w += s.x, s.x = 0;
    if (s.y < BAR) s.h -= BAR - s.y, s.y = BAR;
    if (s.x + s.w > screen.width) s.w = screen.width - s.x;
    if (s.y + s.h > screen.height) s.h = screen.height - s.y;
    if (s.w <= 0 || s.h <= 0) return;
    display_wait(); // une demande à la fois sur ces points
    screen_refresh_with(s.x, s.y, s.w, s.h, WAVEFORM_GC16, FLASH, CFA_SKIP, 0);
    printf("drawing : gommé, %dx%d en GC16 avec un flash\n", s.w, s.h);
    fflush(stdout);
}

// Annuler (undo 1) ou refaire (undo 0) la dernière action.
static void undo_redo(int undo) {
    struct action *from = undo ? c.done : c.undone;
    int *from_count = undo ? &c.done_count : &c.undone_count;
    if (*from_count == 0) return;
    struct action a = from[--*from_count];
    // Défaire un ajout ou refaire un gommage : les traits disparaissent ; sinon ils reviennent.
    int hide = undo ? !a.erase : a.erase;
    struct ui_rect area = {0, 0, 0, 0};
    for (int i = 0; i < a.count; i++) {
        c.page.strokes[a.strokes[i]].erased = hide;
        area = ui_union(area, c.page.strokes[a.strokes[i]].box);
    }
    struct action **to = undo ? &c.undone : &c.done;
    int *to_count = undo ? &c.undone_count : &c.done_count, *to_capacity = undo ? &c.undone_capacity : &c.done_capacity;
    if (*to_count == *to_capacity) {
        *to_capacity = *to_capacity ? *to_capacity * 2 : 32;
        *to = realloc(*to, *to_capacity * sizeof **to);
    }
    (*to)[(*to_count)++] = a;
    redraw(area);
    if (hide) wipe(area); // des traits qui disparaissent : sans leur trace
    else ui_show(on_screen(area));
    changed();
}

// ---------------------------------------------------------------------------
// Écrire et gommer
// ---------------------------------------------------------------------------

static int stroke = -1;          // le trait en cours (-1 : aucun)
static int erasing;              // 1 : le geste en cours gomme
static float pen_size;           // l'épaisseur au stylet (en %), lissée d'un point à l'autre
static int *erased;              // les traits gommés par le geste en cours
static int erased_count, erased_capacity;
static int last_x, last_y;       // le point d'avant (la gomme)

// La distance au carré entre les segments ab et cd (assez juste pour la gomme : aux bouts).
static float point_segment2(float px, float py, float ax, float ay, float bx, float by) {
    float dx = bx - ax, dy = by - ay, length2 = dx * dx + dy * dy;
    float k = length2 > 0 ? ((px - ax) * dx + (py - ay) * dy) / length2 : 0;
    if (k < 0) k = 0;
    if (k > 1) k = 1;
    float ex = ax + k * dx - px, ey = ay + k * dy - py;
    return ex * ex + ey * ey;
}

static float segments2(struct point a, struct point b, struct point p, struct point q) {
    float d = point_segment2(a.x, a.y, p.x, p.y, q.x, q.y);
    d = fminf(d, point_segment2(b.x, b.y, p.x, p.y, q.x, q.y));
    d = fminf(d, point_segment2(p.x, p.y, a.x, a.y, b.x, b.y));
    return fminf(d, point_segment2(q.x, q.y, a.x, a.y, b.x, b.y));
}

// La gomme passe de (x0, y0) à (x1, y1) : les traits touchés disparaissent.
static void erase(int x0, int y0, int x1, int y1) {
    struct point a = {x0, y0, 100}, b = {x1, y1, 100};
    struct ui_rect path = ui_union((struct ui_rect){x0 - ERASER_RADIUS, y0 - ERASER_RADIUS, 2 * ERASER_RADIUS, 2 * ERASER_RADIUS},
                                     (struct ui_rect){x1 - ERASER_RADIUS, y1 - ERASER_RADIUS, 2 * ERASER_RADIUS, 2 * ERASER_RADIUS});
    struct ui_rect area = {0, 0, 0, 0};
    for (int i = 0; i < c.page.count; i++) {
        struct stroke *s = &c.page.strokes[i];
        if (s->erased || !ui_overlap(s->box, path)) continue;
        float reach = ERASER_RADIUS + s->width / 2.0f;
        int hit = 0;
        for (int j = 0; j < s->count && !hit; j++) {
            struct point p = s->points[j], q = s->points[j + 1 < s->count ? j + 1 : j];
            hit = segments2(a, b, p, q) <= reach * reach;
        }
        if (!hit) continue;
        s->erased = 1;
        area = ui_union(area, s->box);
        if (erased_count == erased_capacity) {
            erased_capacity = erased_capacity ? erased_capacity * 2 : 16;
            erased = realloc(erased, erased_capacity * sizeof *erased);
        }
        erased[erased_count++] = i;
    }
    if (area.w > 0) {
        redraw(area);
        pen_ink_add(on_screen(area));
    }
}

// L'épaisseur d'un point, en % de celle du stylo : 100 au doigt ; au stylet, de 30 % (effleuré) à
// 150 % (appuyé), lissée pour que le trait ne tremble pas.
static int point_size(const struct finger *f, int first) {
    if (!f->pen) return 100;
    float size = 30 + 120 * f->pressure;
    pen_size = first ? size : pen_size * 0.6f + size * 0.4f;
    return (int)(pen_size + 0.5f);
}

static void touch_begin(const struct finger *f) {
    int x = f->x, y = f->y - BAR;
    erasing = f->eraser || f->upper || (c.pen < 0 && !f->lower);
    if (!erasing) {
        int highlight = f->lower;
        stroke = page_add_stroke(&c.page, highlight ? HIGHLIGHT_WIDTH : widths[c.pen]);
        struct stroke *s = &c.page.strokes[stroke];
        s->highlight = highlight;
        stroke_add_point(s, x, y, highlight ? 100 : point_size(f, 1));
        struct target t = target_screen(BAR);
        pen_ink_add(on_screen(draw_stroke_piece(&t, s, 0)));
    } else {
        erased_count = 0;
        erase(x, y, x, y);
    }
    last_x = x, last_y = y;
}

static void touch_move(const struct finger *f) {
    int x = f->x, y = f->y - BAR;
    if (stroke >= 0) {
        struct stroke *s = &c.page.strokes[stroke];
        if (!stroke_add_point(s, x, y, s->highlight ? 100 : point_size(f, 0))) return;
        struct target t = target_screen(BAR);
        pen_ink_add(on_screen(draw_stroke_piece(&t, s, s->count - 1)));
    } else if (erasing) {
        erase(last_x, last_y, x, y);
    }
    last_x = x, last_y = y;
}

static void touch_end(void) {
    struct ui_rect area = {0, 0, 0, 0};
    if (stroke >= 0) {
        int *one = malloc(sizeof *one);
        *one = stroke;
        push_action(0, one, 1);
        area = c.page.strokes[stroke].box;
        stroke = -1;
    } else if (erased_count > 0) {
        int *list = malloc(erased_count * sizeof *list);
        memcpy(list, erased, erased_count * sizeof *list);
        push_action(1, list, erased_count);
        for (int i = 0; i < erased_count; i++) area = ui_union(area, c.page.strokes[list[i]].box);
        erased_count = 0;
        c.wiped = ui_union(c.wiped, area);
    }
    if (area.w <= 0) return;
    changed();
    c.clean = ui_union(c.clean, area);
    c.clean_ms = now_ms() + CLEAN_MS;
}

// L'affichage propre de ce qui a été écrit (redessiné à partir des vecteurs : sans les bouts).
// Ce qui a été gommé : avec un flash, sur son rectangle seulement (wipe).
static void clean_now(void) {
    if (c.clean.w <= 0) return;
    redraw(c.clean);
    if (c.wiped.w <= 0 || c.clean.w * c.clean.h > c.wiped.w * c.wiped.h) ui_show(on_screen(c.clean));
    if (c.wiped.w > 0) wipe(c.wiped);
    c.clean = c.wiped = (struct ui_rect){0, 0, 0, 0};
    c.clean_ms = 0;
}

// Rafraîchir : toute la page redessinée à partir des vecteurs (sans les bouts de l'encre rapide), la barre
// aussi, puis tout l'écran avec un flash : plus aucune trace.
static void refresh(void) {
    pen_ink_flush();
    display_wait();
    c.clean = c.wiped = (struct ui_rect){0, 0, 0, 0};
    c.clean_ms = 0;
    redraw((struct ui_rect){0, 0, PAGE_WIDTH, PAGE_HEIGHT});
    draw_bar();
    display_flash();
    printf("drawing : rafraîchir, GC16 avec un flash\n");
    fflush(stdout);
}

// ---------------------------------------------------------------------------
// Les actions de la barre
// ---------------------------------------------------------------------------

static void menu(void) {
    struct ui_filter groups[] = {
        {tr("Page"), {tr("Blank"), tr("Lined"), tr("Grid")}, c.page.template},
        {tr("Export"), {tr("Page as PNG")}, -1},
    };
    // Le temps du menu, la barre d'état remplace la barre d'outils : la lumière, le wifi…
    ui_status_bar(1);
    ui_show(ui_status_rect());
    int chosen = ui_filter_menu(groups, 2);
    ui_status_bar_off();
    draw_bar();
    ui_show((struct ui_rect){0, 0, screen.width, BAR});
    if (!chosen) return;
    if (groups[1].current == 0) {
        save();
        char path[700];
        if (notebook_export(c.book, c.index, &c.page, path, sizeof path) == 0) {
            const char *shown = strstr(path, "Notes/"); // « Notes/Carnet/page-2.png »
            char text[800];
            snprintf(text, sizeof text, tr("Saved %s"), shown ? shown : path);
            ui_say(text, 1800);
        } else {
            ui_say(tr("Export failed"), 1800);
        }
        return;
    }
    c.page.template = groups[0].current;
    changed();
    redraw((struct ui_rect){0, 0, PAGE_WIDTH, PAGE_HEIGHT});
    ui_show(page_area());
}

static void new_page(void) {
    int template = c.page.template;
    save();
    notebook_insert_page(c.book, c.index);
    open_page(c.index + 1);
    c.page.template = template; // la nouvelle page garde le modèle de celle d'avant
    changed();
    redraw((struct ui_rect){0, 0, PAGE_WIDTH, PAGE_HEIGHT});
    show_page();
}

static void delete_page(void) {
    char question[64];
    snprintf(question, sizeof question, tr("Delete page %d?"), c.index + 1);
    if (!ui_confirm(question, tr("Delete"), tr("Cancel"))) return;
    c.dirty = 0; // rien à garder
    notebook_delete_page(c.book, c.index);
    int index = c.index < c.book->pages ? c.index : c.book->pages - 1;
    c.index = -1;
    open_page(index);
    if (index == 0) notebook_save_thumb(c.book, &c.page); // la première page a peut-être changé
    notebook_touch(c.book);
    show_page();
}

static void tool_tap(int tool) {
    switch (tool) {
    case T_PEN: // depuis la gomme : le stylo ; sinon l'épaisseur suivante
    case T_ERASER: {
        if (tool == T_ERASER) c.pen = -1;
        else if (c.pen < 0) c.pen = c.size;
        else c.pen = c.size = (c.size + 1) % 3;
        draw_tool(T_PEN, 0), draw_tool(T_ERASER, 0);
        struct ui_rect first = slot_rect(T_PEN), last = slot_rect(T_ERASER);
        ui_show((struct ui_rect){first.x, 0, last.x + last.w - first.x, BAR - UI_STROKE});
        break;
    }
    case T_REFRESH: refresh(); break;
    case T_UNDO: undo_redo(1); break;
    case T_REDO: undo_redo(0); break;
    case T_MENU: menu(); break;
    case T_NEW: new_page(); break;
    case T_DELETE: delete_page(); break;
    }
}

// ---------------------------------------------------------------------------
// La boucle
// ---------------------------------------------------------------------------

void canvas_open(struct notebook *book) {
    memset(&c, 0, sizeof c);
    c.book = book;
    c.pen = 0;
    pen_ink_open();
    struct sigaction stop = {.sa_handler = on_stop}, previous[3];
    sigaction(SIGTERM, &stop, &previous[0]);
    sigaction(SIGINT, &stop, &previous[1]);
    sigaction(SIGHUP, &stop, &previous[2]);

    ui_clear();
    draw_bar();
    c.index = -1;
    open_page(0);
    display_flash(); // une page à dessiner : sans aucune trace de la liste

    int down = 0, pressed = -1; // le doigt posé ; l'outil sous le doigt (-1 : il écrit)
    int ignored = 0;            // 1 : le contact posé est la paume, sur la page : rien jusqu'à son lever
    for (;;) {
        // Combien attendre : l'affichage propre, la sauvegarde.
        long now = now_ms(), wait = -1;
        if (!down && c.clean_ms) wait = c.clean_ms > now ? c.clean_ms - now : 0;
        if (!down && c.dirty) {
            long until_save = c.changed_ms + SAVE_MS > now ? c.changed_ms + SAVE_MS - now : 0;
            if (wait < 0 || until_save < wait) wait = until_save;
        }
        if (!down) {
            long until_battery = c.battery_ms > now ? c.battery_ms - now : 0;
            if (wait < 0 || until_battery < wait) wait = until_battery;
        }
        long idle = down ? -1 : sleep_wait_ms(); // la veille (lib/sleep.h), pas pendant un trait
        if (idle >= 0 && (wait < 0 || idle < wait)) wait = idle;
        long ring = down ? -1 : alarm_left_ms(); // la minuterie ou un rappel (lib/alarm.h), pas pendant un trait
        if (ring >= 0 && (wait < 0 || ring < wait)) wait = ring;
        struct pollfd fds[4] = {{touch_fd(), POLLIN, 0}, {buttons_fd(), POLLIN, 0}, {pen_ink_fd(), POLLIN, 0},
                                {buttons_power_fd(), POLLIN, 0}};
        poll(fds, 4, (int)wait);
        if (stop_requested) break;
        if (fds[2].revents & POLLIN) pen_ink_done();

        struct finger f;
        while (touch_read(&f)) {
            sleep_activity();
            if (f.down && !down) {
                down = 1;
                pressed = tool_at(f.x, f.y);
                ignored = pressed < 0 && f.palm; // la paume pendant que le stylet écrit
                if (pressed == T_COUNT) {
                    // la barre, entre deux outils : rien
                } else if (pressed >= 0) {
                    draw_tool(pressed, 1);
                    ui_show_fast(slot_rect(pressed));
                } else if (!ignored) {
                    touch_begin(&f);
                }
            } else if (f.down) {
                if (pressed < 0 && !ignored) touch_move(&f);
            } else if (down) {
                down = 0;
                if (ignored) {
                    ignored = 0;
                    continue;
                }
                if (pressed < 0) {
                    touch_end();
                    continue;
                }
                int tool = pressed;
                pressed = -1;
                if (tool == T_COUNT) continue;
                draw_tool(tool, 0);
                ui_show(slot_rect(tool));
                if (tool_at(f.x, f.y) != tool) continue;
                if (tool == T_BACK) goto quit;
                pen_ink_flush();
                tool_tap(tool);
            }
        }
        pen_ink_flush();

        struct button b;
        while (buttons_read(&b)) {
            sleep_activity();
            if (!b.down || down) continue;
            int next = c.index + (b.which == BUTTON_FORWARD ? 1 : -1);
            if (next < 0 || next >= c.book->pages) continue; // pas de page créée par les boutons
            open_page(next);
            show_page();
        }

        if (!down) {
            pen_ink_flush();
            if (sleep_check()) down = 0, pressed = -1; // la veille : au réveil, la même page
            if (alarm_ring()) pressed = -1;
        }

        now = now_ms();
        if (!down && c.clean_ms && now >= c.clean_ms) clean_now();
        if (!down && c.dirty && now >= c.changed_ms + SAVE_MS) save();
        if (!down && now >= c.battery_ms) { // la batterie : réaffichée si elle a changé
            int before = c.battery, charging = c.charging;
            draw_battery();
            if (c.battery != before || c.charging != charging) ui_show(battery_rect());
        }
    }
quit:
    save();
    page_free(&c.page);
    forget(c.done, &c.done_count);
    forget(c.undone, &c.undone_count);
    free(c.done);
    free(c.undone);
    sigaction(SIGTERM, &previous[0], NULL);
    sigaction(SIGINT, &previous[1], NULL);
    sigaction(SIGHUP, &previous[2], NULL);
    if (stop_requested) exit(0);
    ui_flush_input();
}
