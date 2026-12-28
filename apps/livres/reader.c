#include "reader.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "annot.h"
#include "bluetooth.h"
#include "buttons.h"
#include "clock.h"
#include "cpu.h"
#include "dict.h"
#include "display.h"
#include "doc.h"
#include "lang.h"
#include "lists.h"
#include "reader_menu.h"
#include "panels.h"
#include "reflow.h"
#include "sleep.h"
#include "speech.h"
#include "stats.h"
#include "timing.h"
#include "touch.h"
#include "ui.h"

#define FOOTER 52        // le bas de l'écran : la page dans le chapitre, l'heure
#define FOOTER_TEXT 28
#define POINT (300.0f / 72) // les pixels d'un point (l'écran : 300 par pouce)
#define SHOTS 3          // les pages rendues gardées (celle-ci, la suivante, la précédente)
#define SAVE_EVERY 5     // la progression est écrite tous les 5 mouvements (et en partant)
#define MAX_SAID 700     // la phrase entendue, sur le widget de la veille
#define CLICK_MS 300     // un clic du bouton du stylet : appuyé et lâché avant, sans toucher l'écran

static const float text_sizes[TEXT_SIZES] = {7, 8.5f, 10, 11.5f, 13.5f, 16, 20};
static const float spacings[SPACINGS] = {1.2f, 1.4f, 1.7f};

// Une page rendue, à une échelle (pixels par point), avec ses passages surlignés.
struct shot {
    fz_location loc;
    float scale;
    fz_pixmap *pix;
    long used;
};

static struct {
    struct book *book;
    fz_location loc;
    int view;           // pages fixes : VIEW_FIT_PAGE ou VIEW_FILL_WIDTH
    int zoom;           // 1 : zoomé (double toucher)
    int zx, zy;         // zoomé : le coin haut gauche de la partie montrée, dans la page agrandie
    int step;           // Fill width : le haut de la partie montrée, dans la page (non zoomée)
    int total;          // toutes les pages (-1 : pas encore compté)
    int counted, pages_before; // le compte en cours : les chapitres déjà comptés, leurs pages
    int moves;
    struct shot shots[SHOTS];
    long tick;
    struct reader_menu menu;
    // La page à l'écran : où elle est (le coin de la page rendue en (ox, oy) de l'écran,
    // la partie (sx, sy) de la page en haut à gauche de la zone).
    fz_pixmap *pix;
    float scale;
    int ox, oy, sx, sy;
    int on_page;  // la page seule à l'écran (pas de menu) : le stylet peut annoter
    int finger;   // annoter au doigt (le menu des annotations, « Use finger »)
    int listening;      // lire à voix haute : la barre du bas, la phrase entendue surlignée
    struct spoken said; // la phrase surlignée (said.seq < 0 : aucune)
    struct found found; // le passage cherché, sur fond gris jusqu'à la page suivante (to 0 : aucun)
} r;

static void draw_finger_bar(void);
static void draw_listen_bar(void);

static struct ui_rect area(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height - FOOTER};
}

static struct ui_rect full(void) {
    return (struct ui_rect){0, 0, screen.width, screen.height};
}

// ---------------------------------------------------------------------------
// La mise en page et l'échelle
// ---------------------------------------------------------------------------

static void layout(void) {
    if (!doc_reflowable()) return;
    if (settings.size < 0 || settings.size >= TEXT_SIZES) settings.size = SIZE_DEFAULT;
    if (settings.spacing < 0 || settings.spacing >= SPACINGS) settings.spacing = SPACING_DEFAULT;
    // Les marges en points (elles ne changent pas avec la taille du texte), l'interligne partout. Les tailles
    // du livre sont remplacées par les nôtres, relatives à la taille choisie : beaucoup de livres les fixent en
    // pixels (20px le texte, 45px les titres), et le réglage de taille ne changerait alors rien.
    char css[1200];
    snprintf(css, sizeof css,
             "@page { margin: 14pt 18pt 4pt 18pt !important }\n"
             "body { margin: 0 !important; padding: 0 !important }\n"
             "* { line-height: %.2f !important; font-size: 1em !important }\n"
             "h1 { font-size: 1.6em !important } h2 { font-size: 1.4em !important }\n"
             "h3 { font-size: 1.2em !important } h4 { font-size: 1.1em !important }\n"
             "code, pre, kbd, samp, tt { font-size: 0.9em !important }\n"
             "pre code, pre kbd, pre samp, pre tt { font-size: 1em !important }\n"
             "small, sub, sup { font-size: 0.8em !important }\n"
             "body { hyphens: auto }\n"
             "a { color: inherit !important }\n",
             spacings[settings.spacing]);
    // Un .txt : MuPDF le met dans des <pre> (une police à chasse fixe) ; une police de livre se lit mieux.
    const char *dot = strrchr(r.book->path, '.');
    if (dot && !strcasecmp(dot, ".txt")) {
        strncat(css, "pre { font-family: serif !important }\n", sizeof css - strlen(css) - 1);
    }
    struct ui_rect a = area();
    doc_layout(a.w / POINT, a.h / POINT, text_sizes[settings.size], css);
    r.total = -1, r.counted = 0, r.pages_before = 0;
}

// L'échelle de la page (pixels par point), sans zoom.
static float base_scale(fz_location l) {
    struct ui_rect a = area();
    fz_rect b = doc_bounds(l);
    float w = b.x1 - b.x0, h = b.y1 - b.y0;
    if (w <= 0 || h <= 0) return 1;
    if (doc_reflowable()) return a.w / w;
    float fit = fminf(a.w / w, a.h / h);
    // Fill width : toute la largeur, sauf si la page dépasse à peine en hauteur (un pas pour rien).
    if (r.view == VIEW_FILL_WIDTH && h * a.w / w > a.h * 1.05f) return a.w / w;
    return fit;
}

static int zoom_percent(void) {
    for (int z = 0; z < ZOOMS; z++) {
        if (settings.zoom == zoom_steps[z]) return 100 + settings.zoom;
    }
    return 100 + ZOOM_DEFAULT;
}

// ---------------------------------------------------------------------------
// Les pages rendues
// ---------------------------------------------------------------------------

static void forget_shots(void) {
    for (int k = 0; k < SHOTS; k++) {
        if (r.shots[k].pix) fz_drop_pixmap(ctx, r.shots[k].pix);
        memset(&r.shots[k], 0, sizeof r.shots[k]);
        r.shots[k].loc = fz_make_location(-1, -1);
    }
    r.pix = NULL;
}

// La page l rendue à l'échelle scale (gardée pour la suite). NULL si raté.
static fz_pixmap *shot(fz_location l, float scale) {
    struct shot *slot = &r.shots[0];
    for (int k = 0; k < SHOTS; k++) {
        struct shot *s = &r.shots[k];
        if (s->pix && s->loc.chapter == l.chapter && s->loc.page == l.page && fabsf(s->scale - scale) < 0.001f) {
            s->used = ++r.tick;
            return s->pix;
        }
        if (s->used < slot->used) slot = s;
    }
    if (slot->pix == r.pix) r.pix = NULL;
    if (slot->pix) fz_drop_pixmap(ctx, slot->pix);
    slot->pix = doc_render(l, scale);
    slot->loc = l, slot->scale = scale, slot->used = ++r.tick;
    return slot->pix;
}

// Ramène v dans [0, size - view] (ou centré si la page est plus petite : rend alors -1).
static int clamp(int v, int view, int size) {
    if (size <= view) return -1;
    if (v < 0) return 0;
    if (v > size - view) return size - view;
    return v;
}

// La hauteur de la page non zoomée, en pixels (pour les pas de Fill width).
static int page_height(void) {
    fz_rect b = doc_bounds(r.loc);
    return (int)((b.y1 - b.y0) * base_scale(r.loc));
}

// Le bas de l'écran : la page dans le chapitre (ou le livre), le pourcentage, l'heure.
static void draw_footer(void) {
    struct ui_rect f = {0, screen.height - FOOTER, screen.width, FOOTER};
    ui_fill(f, WHITE);
    char left[64], clock[16];
    if (doc_reflowable()) {
        int n = snprintf(left, sizeof left, "%d / %d", r.loc.page + 1, doc_pages(r.loc.chapter));
        if (r.total > 0) snprintf(left + n, sizeof left - n, "  ·  %d%%", (doc_number(r.loc) + 1) * 100 / r.total);
    } else {
        snprintf(left, sizeof left, "%d / %d", r.loc.page + 1, doc_pages(0));
    }
    clock_text_at(time(NULL), clock, sizeof clock);
    int y = f.y + (FOOTER - FOOTER_TEXT) / 2 - 4;
    ui_text(UI_MARGIN, y, left, FOOTER_TEXT, 0, BLACK);
    ui_text(screen.width - UI_MARGIN - ui_text_width(clock, FOOTER_TEXT, 0), y, clock, FOOTER_TEXT, 0, BLACK);
}

// La page à l'écran, pour les annotations.
static struct annot_view view(void) {
    return (struct annot_view){r.loc, r.pix, r.scale, r.ox, r.oy, r.sx, r.sy, area()};
}

// Recopie la page rendue dans l'écran (en mémoire) : la partie (sx, sy), ou centrée, et ses annotations.
static void blit(void) {
    struct ui_rect a = area();
    ui_fill(a, WHITE);
    if (!r.pix) {
        ui_text_center(a, tr("This page can't be shown"), UI_TEXT, 1, BLACK);
        return;
    }
    int w = fz_pixmap_width(ctx, r.pix), h = fz_pixmap_height(ctx, r.pix), stride = fz_pixmap_stride(ctx, r.pix);
    const unsigned char *samples = fz_pixmap_samples(ctx, r.pix);
    for (int y = 0; y < a.h; y++) {
        int sy = r.sy + y - r.oy;
        if (sy < 0 || sy >= h) continue;
        const unsigned char *src = samples + (size_t)sy * stride;
        uint32_t *dst = &screen.pixels[(size_t)(a.y + y) * screen.pixels_per_line];
        for (int x = 0; x < a.w; x++) {
            int sx = r.sx + x - r.ox;
            if (sx < 0 || sx >= w) continue;
            uint32_t v = src[sx];
            dst[x] = 0xFF000000 | v << 16 | v << 8 | v;
        }
    }
    struct annot_view v = view();
    annot_paint(&v);
    if (r.found.to) annot_spoken(&v, r.found.unit, r.found.from, r.found.to, 1);
    if (r.listening && r.said.seq >= 0) annot_spoken(&v, r.said.unit, r.said.from, r.said.to, 1);
}

// Prépare l'écran (en mémoire) : la page, zoomée ou non, et le bas.
static void draw_view(void) {
    ui_status_bar_off(); // la page recouvre tout l'écran (la barre d'état n'est là qu'avec le menu)
    struct ui_rect a = area();
    float scale = base_scale(r.loc);
    if (r.zoom) scale = scale * zoom_percent() / 100;
    r.scale = scale;
    r.pix = shot(r.loc, scale);
    r.ox = r.oy = r.sx = r.sy = 0;
    if (r.pix) {
        int w = fz_pixmap_width(ctx, r.pix), h = fz_pixmap_height(ctx, r.pix);
        int x = r.zoom ? clamp(r.zx, a.w, w) : clamp(0, a.w, w);
        int y = r.zoom ? clamp(r.zy, a.h, h) : clamp(r.step, a.h, h);
        if (x < 0) r.ox = (a.w - w) / 2;
        else r.sx = x;
        if (y < 0) r.oy = doc_reflowable() ? 0 : (a.h - h) / 2;
        else r.sy = y;
        if (r.zoom) r.zx = x < 0 ? 0 : x, r.zy = y < 0 ? 0 : y;
    }
    blit();
    struct ui_rect page = area();
    display_prepare(page.x, page.y, page.w, page.h); // les 16 gris, ou la couleur
    draw_footer();
    if (r.finger) draw_finger_bar();
    if (r.listening) draw_listen_bar();
}

// Affiche la page (l'affichage choisi : lib/display.h). pressed_ms : le geste (pour les mesures).
static void show(long pressed_ms, const char *what) {
    long start = now_ms();
    cpu_boost(1);
    draw_view();
    long drawn = now_ms();
    cpu_boost(0);
    ui_show(full());
    ui_show_wait();
    printf("%s, page %d.%d : attente %ld ms, rendu %ld ms, encre %ld ms, depuis le geste %ld ms\n", what,
           r.loc.chapter, r.loc.page + 1, start - pressed_ms, drawn - start, now_ms() - drawn, now_ms() - pressed_ms);
    fflush(stdout);
}

static void save_progress(int now) {
    struct anchor a = doc_anchor(r.loc);
    r.book->unit = a.unit, r.book->offset = a.offset;
    int total = doc_reflowable() ? r.total : doc_pages(0);
    if (total > 0) r.book->percent = (doc_number(r.loc) + 1) * 100 / total;
    r.book->last_read = (long)time(NULL);
    if (now || ++r.moves >= SAVE_EVERY) {
        store_save();
        r.moves = 0;
    }
}

// En attendant un geste : la page d'après rendue d'avance, puis celle d'avant, puis le nombre de pages.
static void idle(void) {
    fz_location next = r.loc, previous = r.loc;
    float scale;
    if (ui_pending()) return;
    if (doc_next(&next)) {
        scale = base_scale(next);
        shot(next, scale);
    }
    if (ui_pending()) return;
    if (doc_previous(&previous)) {
        scale = base_scale(previous);
        shot(previous, scale);
    }
    // Le nombre de pages en tout (pour le pourcentage) : chapitre par chapitre, chacun mis en page,
    // jusqu'au prochain geste (un gros livre prend plus d'une seconde).
    if (r.total >= 0) return;
    long start = now_ms();
    while (r.counted < doc_chapters() && !ui_pending()) r.pages_before += doc_pages(r.counted++);
    if (r.counted < doc_chapters()) return;
    r.total = r.pages_before;
    printf("%d pages en tout (le dernier morceau en %ld ms)\n", r.total, now_ms() - start);
    fflush(stdout);
}

// ---------------------------------------------------------------------------
// Tourner les pages (les boutons seulement)
// ---------------------------------------------------------------------------

static void turn(int direction, long pressed_ms) {
    struct ui_rect a = area();
    stats_active();
    if (r.zoom) r.zoom = 0; // un bouton dézoome, puis tourne
    if (!doc_reflowable() && r.view == VIEW_FILL_WIDTH) {
        // Fill width : un écran plus bas dans la page, puis la page suivante.
        int h = page_height();
        if (direction > 0 && r.step + a.h < h) {
            r.step = r.step + a.h < h - a.h ? r.step + a.h : h - a.h;
            show(pressed_ms, "plus bas");
            return;
        }
        if (direction < 0 && r.step > 0) {
            r.step = r.step - a.h > 0 ? r.step - a.h : 0;
            show(pressed_ms, "plus haut");
            return;
        }
    }
    fz_location l = r.loc;
    if (!(direction > 0 ? doc_next(&l) : doc_previous(&l))) {
        ui_say(direction > 0 ? tr("This is the last page") : tr("This is the first page"), 1600);
        return;
    }
    r.loc = l;
    r.step = 0;
    r.found.to = 0;
    if (direction < 0 && !doc_reflowable() && r.view == VIEW_FILL_WIDTH) {
        int h = page_height();
        r.step = h > a.h ? h - a.h : 0; // en reculant : le bas de la page d'avant
    }
    show(pressed_ms, "page");
    save_progress(0);
}

// Va à une page (table des matières, notes), sans zoom.
static void go(fz_location l) {
    long start = now_ms();
    r.loc = l;
    r.zoom = 0;
    r.step = 0;
    r.found.to = 0;
    save_progress(1);
    printf("saut au chapitre %d, page %d : ancre en %ld ms\n", l.chapter, l.page + 1, now_ms() - start);
}

// ---------------------------------------------------------------------------
// Le zoom
// ---------------------------------------------------------------------------

// Zoome autour de (x, y) de l'écran : ce point devient le centre de la vue.
static void zoom_in(int x, int y, long pressed_ms) {
    struct ui_rect a = area();
    int px = x - r.ox + r.sx, py = y - r.oy + r.sy; // dans la page rendue
    float z = zoom_percent() / 100.0f;
    r.zoom = 1;
    r.zx = (int)(px * z) - a.w / 2;
    r.zy = (int)(py * z) - a.h / 2;
    show(pressed_ms, "zoom");
}

// ---------------------------------------------------------------------------
// Le menu
// ---------------------------------------------------------------------------

const char *reader_back_label;

static struct reader_menu_item book_items[] = {
    {"Contents", READER_MENU_CHAPTERS}, {"Search", READER_MENU_SEARCH},
    {"Annotate", READER_MENU_HIGHLIGHT}, {"Annotations", READER_MENU_NOTES},
    {"Listen", READER_MENU_LISTEN},      {"Book", READER_MENU_LIBRARY},
};

static void open_menu(void) {
    char info[160];
    if (doc_reflowable()) {
        int n = snprintf(info, sizeof info, tr("Page %d of %d in this chapter"), r.loc.page + 1, doc_pages(r.loc.chapter));
        if (r.total > 0) snprintf(info + n, sizeof info - n, tr(" · %d%% of the book"), (doc_number(r.loc) + 1) * 100 / r.total);
    } else {
        snprintf(info, sizeof info, tr("Page %d of %d"), r.loc.page + 1, doc_pages(0));
    }
    struct reader_menu *m = &r.menu;
    memset(m, 0, sizeof *m);
    if (reader_back_label) book_items[5].label = reader_back_label;
    m->title = r.book->title;
    m->info = info;
    m->zoom = zoom_percent() - 100;
    m->view = r.view;
    if (doc_reflowable()) {
        m->sizes = TEXT_SIZES, m->size = settings.size;
        m->spacings = SPACINGS, m->spacing = settings.spacing;
        m->no_view = 1;
    }
    if (reflow_possible(r.book)) m->layouts = LAYOUTS, m->layout = r.book->reflow ? LAYOUT_REFLOW : LAYOUT_ORIGINAL;
    for (size_t k = 0; k < sizeof book_items / sizeof book_items[0]; k++) m->items[k] = book_items[k];
    struct ui_rect menu_area = reader_menu_draw(m);
    ui_status_bar(1); // en haut, le temps du menu : la lumière, le wifi… sans quitter le livre
    ui_show(ui_status_rect());
    ui_show(menu_area);
    ui_show_wait();
}

// Le menu se ferme : la page revient, préparée pour l'affichage choisi (il a pu changer, dans le centre de
// contrôle) ; tout l'écran, mais seuls les points qui changent bougent.
static void close_menu(void) {
    draw_view();
    ui_show(full());
    ui_show_wait();
}

// La taille du texte ou l'interligne a changé : nouvelle mise en page, au même endroit.
static void relayout(long pressed_ms) {
    long start = now_ms();
    cpu_boost(1);
    struct anchor a = doc_anchor(r.loc);
    forget_shots();
    layout();
    r.loc = doc_locate(a);
    long laid = now_ms();
    cpu_boost(0);
    printf("mise en page (taille %g, interligne %g) : %ld ms\n", text_sizes[settings.size], spacings[settings.spacing],
           laid - start);
    r.zoom = 0;
    show(pressed_ms, "après la mise en page");
    store_save();
}

// Un PDF : Original ou Reflow (reflow.h), à la même page du PDF.
static void switch_layout(int to, long pressed_ms) {
    struct book *b = r.book;
    long start = now_ms();
    int page = r.loc.page;
    if (b->reflow) {
        fz_location next = r.loc;
        struct anchor end = doc_next(&next) ? doc_anchor(next) : (struct anchor){INT_MAX, 0};
        page = reflow_page(doc_anchor(r.loc), end);
    }
    forget_shots();
    cpu_boost(1);
    if (to == LAYOUT_REFLOW && reflow_open(b) < 0) {
        cpu_boost(0);
        ui_say(tr("This book can't be reflowed"), 1600);
        to = LAYOUT_ORIGINAL;
    }
    if (to == LAYOUT_ORIGINAL && doc_reflowable()) doc_open(b->path);
    b->reflow = to == LAYOUT_REFLOW;
    r.found.to = 0; // ses ancres ne sont pas celles de cette version
    marks_load(b); // les passages de cette version
    layout();
    r.loc = doc_locate(b->reflow ? reflow_anchor(page) : (struct anchor){page, 0});
    cpu_boost(0);
    printf("%s, page %d du PDF : %ld ms\n", layout_names[to], page + 1, now_ms() - start);
    r.zoom = 0, r.step = 0;
    show(pressed_ms, layout_names[to]);
    save_progress(1);
}

// ---------------------------------------------------------------------------
// Annoter (annot.h)
// ---------------------------------------------------------------------------

#define BAR_HEIGHT (UI_BUTTON_HEIGHT + 2 * UI_GAP)

static struct ui_rect bar_rect(void) {
    return (struct ui_rect){0, screen.height - BAR_HEIGHT, screen.width, BAR_HEIGHT};
}

// La barre du bas pendant qu'on annote au doigt : un texte, et des boutons à droite (labels, count).
static struct ui_rect bar_button(int k, int count) {
    struct ui_rect b = bar_rect();
    int width = 260, top = b.y + (b.h - UI_BUTTON_HEIGHT) / 2;
    return (struct ui_rect){b.w - UI_MARGIN - (count - k) * (width + UI_GAP) + UI_GAP, top, width,
                            UI_BUTTON_HEIGHT};
}

static void draw_bar(const char *text, const char *const *labels, int count) {
    struct ui_rect b = bar_rect();
    ui_fill(b, WHITE);
    ui_fill((struct ui_rect){0, b.y, b.w, UI_HAIRLINE}, BLACK);
    int text_width = bar_button(0, count).x - UI_MARGIN - UI_GAP;
    if (text) ui_text_wrap((struct ui_rect){UI_MARGIN, b.y + UI_GAP, text_width, b.h - 2 * UI_GAP}, text, UI_TEXT_SMALL, 1, 2, BLACK);
    for (int k = 0; k < count; k++) ui_button(bar_button(k, count), labels[k], k == count - 1 ? UI_FILLED : UI_PLAIN);
}

static int bar_hit(int x, int y, int count) {
    for (int k = 0; k < count; k++) {
        if (ui_inside(bar_button(k, count), x, y)) return k;
    }
    return -1;
}

static void draw_finger_bar(void) {
    const char *const done[] = {tr("Done")};
    char text[100];
    snprintf(text, sizeof text, tr("Draw with your finger · %s"), annot_tool_name());
    draw_bar(text, done, 1);
}

// Réaffiche proprement une zone de la page (après un trait, une annotation changée) : la page et ses
// annotations redessinées, préparées pour l'affichage choisi, puis la zone seule, sans flash.
static void refresh(struct ui_rect zone) {
    long start = now_ms();
    blit();
    struct ui_rect a = area();
    display_prepare(a.x, a.y, a.w, a.h);
    draw_footer();
    if (r.finger) draw_finger_bar();
    if (r.listening) draw_listen_bar();
    if (zone.x < 0) zone.w += zone.x, zone.x = 0;
    if (zone.y < 0) zone.h += zone.y, zone.y = 0;
    if (zone.x + zone.w > screen.width) zone.w = screen.width - zone.x;
    if (zone.y + zone.h > screen.height) zone.h = screen.height - zone.y;
    if (zone.w <= 0 || zone.h <= 0) return;
    ui_show(zone);
    printf("zone réaffichée %dx%d : %ld ms\n", zone.w, zone.h, now_ms() - start);
    fflush(stdout);
}

// Le bouton du stylet, moitié haute (0) et basse (1).
static struct {
    int held;        // tenue
    long pressed_ms; // son appui
    int touched;     // l'écran touché pendant l'appui : pas un clic
} half[2];

// Le crochet du stylet (ui_pen_hook) : le clic en haut (le menu des annotations, par un UI_PEN de 2), et un trait
// qui annote : le stylet posé avec le bas tenu, ou le doigt quand on annote au doigt.
static int pen_hook(const struct finger *f) {
    static int was_down;
    int clicked = 0;
    if (f->pen) {
        int held[2] = {f->upper, f->lower};
        for (int h = 0; h < 2; h++) {
            if (held[h] && !half[h].held) {
                half[h].held = 1, half[h].touched = f->down, half[h].pressed_ms = (long)f->time_ms;
                if (h == 1) printf("pen lower held : annoter (%s)\n", annot_tool_name());
            } else if (held[h]) {
                half[h].touched |= f->down;
            } else if (half[h].held) {
                half[h].held = 0;
                int click = !half[h].touched && !f->down && f->time_ms - half[h].pressed_ms < CLICK_MS;
                printf("pen %s released%s\n", h ? "lower" : "upper", click ? " : clic" : "");
                if (click && h == 0) clicked = 1;
            }
        }
        fflush(stdout);
    }
    int start = f->down && !was_down;
    was_down = f->down;
    if (clicked) {
        printf("pen upper click : le menu des annotations\n");
        fflush(stdout);
        return 2;
    }
    if (!r.on_page || !start || !r.pix) return 0;
    if (!((f->pen && f->lower) || (r.finger && !f->pen && !f->palm && f->y < bar_rect().y))) return 0;
    half[0].touched = half[1].touched = 1;
    struct annot_view v = view();
    struct ui_rect zone = annot_stroke(&v, f, r.book);
    was_down = 0; // le trait a lu le lever
    refresh(zone);
    return 1;
}

// Un toucher sur une annotation : son menu. 1 si c'en était une.
static int tap_annotation(int x, int y) {
    struct annot_view v = view();
    int i = annot_hit(&v, x, y);
    if (i < 0) return 0;
    ui_double_tap(0);
    for (;;) {
        struct ui_rect zone;
        int again = annot_edit(&v, i, r.book, &zone);
        ui_pressable_none(); // la fenêtre part avec la page redessinée
        refresh(zone);
        if (!again) break;
    }
    ui_double_tap(1);
    return 1;
}

// Annoter au doigt (« Use finger » dans le menu des annotations) : chaque trait annote, jusqu'à Done. Les boutons
// tournent les pages ; toucher le texte de la barre rouvre le menu des annotations.
static void finger_mode(void) {
    r.finger = 1;
    printf("annoter au doigt : %s\n", annot_tool_name());
    fflush(stdout);
    ui_double_tap(0);
    draw_finger_bar();
    ui_show(bar_rect());
    for (;;) {
        struct ui_event e;
        r.on_page = 1;
        int type = ui_wait(&e, -1);
        r.on_page = 0;
        if (type == UI_BUTTON) {
            if (e.down) turn(e.button == BUTTON_FORWARD ? 1 : -1, e.time_ms);
            continue;
        }
        int menu = type == UI_PEN && e.button == 2;
        if (type == UI_TAP && e.y >= bar_rect().y) {
            if (bar_hit(e.x, e.y, 1) == 0) break;
            menu = 1;
        }
        if (menu) {
            annot_menu();
            draw_finger_bar();
            ui_show(bar_rect());
        }
    }
    r.finger = 0;
    printf("annoter au doigt : fini\n");
    show(now_ms(), "fin des annotations au doigt");
    ui_double_tap(1);
}

// Le menu des annotations (le clic en haut du stylet, ou « Annotate » dans le menu du livre).
static void pen_menu(void) {
    ui_double_tap(0);
    int finger = annot_menu();
    ui_double_tap(1);
    if (finger) finger_mode();
}


// ---------------------------------------------------------------------------
// Lire à voix haute (speech.h)
// ---------------------------------------------------------------------------

static struct {
    int paused;
    fz_location page; // en pause : où reprendre
    int from;
    long last_seq;
    int ended;
} listen;

static void draw_listen_bar(void) {
    const char *const playing[] = {tr("Pause"), tr("Stop")}, *const paused[] = {tr("Play"), tr("Stop")};
    char text[200];
    if (speech_error()[0] && !speech_active()) snprintf(text, sizeof text, "%s", speech_error());
    else if (listen.ended) snprintf(text, sizeof text, tr("The end of the book"));
    else if (listen.paused) snprintf(text, sizeof text, tr("Paused"));
    else if (r.said.seq < 0) snprintf(text, sizeof text, tr("Starting…"));
    else {
        char device[64] = "";
        bt_connected(device, sizeof device);
        snprintf(text, sizeof text, tr("Reading aloud%s%s"), device[0] ? " · " : "", device);
    }
    draw_bar(text, listen.paused || listen.ended ? paused : playing, 2);
}

static void show_listen_bar(void) {
    draw_listen_bar();
    ui_show(bar_rect());
}

// Un casque ou une enceinte Bluetooth connecté : allumé au besoin (l'appareil connu revient seul), sinon la page
// des appareils. 1 si c'est bon.
static int speaker_ready(void) {
    char name[64];
    if (bt_connected(name, sizeof name)) return 1;
    if (!bt_enabled()) {
        bt_enable(1);
        ui_message(tr("Turning Bluetooth on…"));
        for (int i = 0; i < 15 && !bt_connected(name, sizeof name); i++) sleep_ms(1000);
        ui_message_hide();
        if (bt_connected(name, sizeof name)) return 1;
    }
    ui_say(tr("Connect a Bluetooth speaker"), 1500);
    bt_page();
    return bt_connected(name, sizeof name);
}

static void listen_play(fz_location page, int from) {
    r.said.seq = -1;
    listen.paused = 0, listen.ended = 0, listen.last_seq = -1;
    if (speech_start(page, from) < 0) listen.paused = 1;
}

static void listen_pause(void) {
    struct spoken now;
    if (speech_current(&now)) listen.page = now.page, listen.from = now.from;
    else listen.page = r.loc, listen.from = -1;
    speech_stop();
    listen.paused = 1;
}

// La phrase entendue a changé : la surligner (en tournant la page s'il le faut).
static void follow_voice(int draw) {
    struct spoken now;
    if (!speech_current(&now) || now.seq == listen.last_seq) return;
    listen.last_seq = now.seq;
    struct annot_view v = view();
    struct ui_rect before = r.said.seq >= 0 ? annot_spoken(&v, r.said.unit, r.said.from, r.said.to, 0) : (struct ui_rect){0, 0, 0, 0};
    r.said = now;
    int other_page = now.page.chapter != r.loc.chapter || now.page.page != r.loc.page;
    if (other_page) {
        r.loc = now.page, r.zoom = 0, r.step = 0;
        save_progress(0);
        if (draw) show(now_ms(), "page lue");
        else draw_view(); // la veille éveillée : l'écran en mémoire, montré au réveil
        return;
    }
    if (!draw) {
        blit();
        return;
    }
    blit();
    struct ui_rect after = annot_spoken(&v, now.unit, now.from, now.to, 0);
    struct ui_rect zone = before.w ? before : after;
    if (before.w && after.w) {
        int x1 = before.x + before.w > after.x + after.w ? before.x + before.w : after.x + after.w;
        int y1 = before.y + before.h > after.y + after.h ? before.y + before.h : after.y + after.h;
        zone.x = before.x < after.x ? before.x : after.x, zone.y = before.y < after.y ? before.y : after.y;
        zone.w = x1 - zone.x, zone.h = y1 - zone.y;
    }
    if (zone.w) refresh(zone); // la phrase d'avant et la nouvelle, sans flash
}

// Le widget de l'écran de veille : le livre, la phrase entendue, lecture / pause.
static struct ui_rect widget_area;

static struct ui_rect widget_button(void) {
    struct ui_rect a = widget_area;
    return (struct ui_rect){a.x + (a.w - 300) / 2, a.y + a.h - UI_PAD - UI_BUTTON_HEIGHT, 300, UI_BUTTON_HEIGHT};
}

static int widget_active(void) {
    return speech_active() && !listen.paused;
}

static void widget_draw(struct ui_rect a) {
    widget_area = a;
    ui_fill(a, WHITE);
    ui_frame_round(a, UI_RADIUS, UI_STROKE, BLACK);
    int x = a.x + UI_PAD, w = a.w - 2 * UI_PAD;
    ui_text_fit(x, a.y + UI_PAD, w, r.book->title, UI_TEXT_TITLE, 1, BLACK);
    char said[MAX_SAID];
    said[0] = 0;
    if (r.said.seq >= 0) {
        const struct doc_text *t = doc_text(r.said.page);
        size_t n = 0;
        for (int i = 0; i < t->count && n + 4 < sizeof said; i++) {
            if (t->chars[i].offset < r.said.from && t->chars[i].offset >= 0) continue;
            if (t->chars[i].offset >= r.said.to) break;
            int c = t->chars[i].c;
            if (c < 0x80) said[n++] = (char)c;
            else if (c < 0x800) said[n++] = (char)(0xC0 | c >> 6), said[n++] = (char)(0x80 | (c & 0x3F));
            else said[n++] = (char)(0xE0 | c >> 12), said[n++] = (char)(0x80 | (c >> 6 & 0x3F)), said[n++] = (char)(0x80 | (c & 0x3F));
            if (i + 1 < t->count && t->chars[i + 1].line != t->chars[i].line && said[n - 1] != ' ') said[n++] = ' ';
        }
        said[n] = 0;
    }
    ui_text_wrap((struct ui_rect){x, a.y + UI_PAD + UI_TEXT_TITLE + 20, w, a.h - 2 * UI_PAD - UI_TEXT_TITLE - UI_BUTTON_HEIGHT - 40},
                 said[0] ? said : "…", UI_TEXT, 0, 4, BLACK);
    ui_button(widget_button(), listen.paused ? tr("Play") : tr("Pause"), UI_FILLED);
}

static void widget_tap(int x, int y) {
    if (!ui_inside(widget_button(), x, y)) return;
    if (listen.paused) listen_play(listen.page, listen.from);
    else listen_pause();
}

static void widget_tick(void) {
    if (!speech_active()) return;
    if (speech_feed() != 0) return;
    follow_voice(0);
}

static void widget_woke(void) {
    draw_view();
}

static const struct sleep_widget listen_widget = {widget_active, widget_draw, widget_tap, widget_tick, widget_woke};

// Lire à voix haute depuis la page à l'écran, jusqu'à Stop. Les boutons de page tournent et la lecture
// reprend au début de la nouvelle page ; le bouton de marche : la veille éveillée (lib/sleep.h), le son continue.
static void listen_mode(void) {
    if (!speaker_ready()) {
        draw_view();
        ui_show(full());
        return;
    }
    r.listening = 1;
    ui_double_tap(0);
    sleep_set_widget(&listen_widget);
    listen_play(r.loc, -1);
    if (listen.paused) ui_say(speech_error(), 2000);
    draw_view();
    ui_show(full());
    int shown_state = -2;
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, 250);
        if (!listen.paused && speech_active()) {
            sleep_activity(); // pas de veille pendant la lecture
            stats_active();
            int state = speech_feed();
            if (state != 0) { // la fin, ou une erreur
                listen.ended = state == 1;
                listen_pause();
                if (state == 1) listen.page = r.loc, listen.from = -1;
            } else {
                follow_voice(1);
            }
        }
        int state = listen.paused * 2 + listen.ended + (r.said.seq >= 0) * 4;
        if (state != shown_state) {
            show_listen_bar();
            shown_state = state;
        }
        if (type == UI_HOME) break;
        if (type == UI_BUTTON) {
            if (!e.down) continue;
            int was_paused = listen.paused;
            if (!was_paused) speech_stop();
            r.said.seq = -1;
            turn(e.button == BUTTON_FORWARD ? 1 : -1, e.time_ms);
            if (!was_paused) listen_play(r.loc, -1);
            else listen.page = r.loc, listen.from = -1;
            shown_state = -2;
            continue;
        }
        if (type != UI_TAP || e.y < bar_rect().y) continue;
        int k = bar_hit(e.x, e.y, 2);
        if (k == 1) break;
        if (k == 0) {
            if (listen.paused) {
                if (!speaker_ready()) {
                    draw_view();
                    ui_show(full());
                    continue;
                }
                listen_play(listen.ended ? r.loc : listen.page, listen.ended ? -1 : listen.from);
            } else {
                listen_pause();
            }
            shown_state = -2;
        }
    }
    speech_stop();
    sleep_set_widget(NULL);
    r.listening = 0;
    r.said.seq = -1;
    ui_double_tap(1);
    draw_view();
    ui_show(full());
    save_progress(1);
}

// ---------------------------------------------------------------------------
// La boucle
// ---------------------------------------------------------------------------

// Un PDF ouvert pour la première fois : proposer Reflow, s'il a du texte (pas des pages scannées).
static void offer_reflow(void) {
    int pages = doc_pages(0), letters = 0;
    for (int p = 0; p < pages && p < 10 && letters < 200; p++) letters += doc_text(fz_make_location(0, p))->count;
    if (letters < 200) return;
    if (ui_confirm_text(tr("Reflow this PDF?"),
                        tr("The text is laid out again for this screen, at the size you choose, like an EPUB. Tables and columns may move. To change later: Layout, in the menu."),
                        tr("Reflow"), tr("Original"))) {
        switch_layout(LAYOUT_REFLOW, now_ms());
    }
}

void reader_run(struct book *b) {
    memset(&r, 0, sizeof r);
    r.said.seq = -1;
    r.book = b;
    r.total = -1;
    int first = !b->last_read; // jamais ouvert
    r.view = b->view > 0 && b->view <= VIEWS ? b->view - 1 : VIEW_FIT_PAGE;
    for (int k = 0; k < SHOTS; k++) r.shots[k].loc = fz_make_location(-1, -1);
    if (b->reflow && (!reflow_possible(b) || reflow_open(b) < 0)) {
        b->reflow = 0, b->unit = 0, b->offset = 0; // sans sa version qui coule : la première page
        if (reflow_possible(b)) ui_say(tr("This book can't be reflowed"), 1600);
    }
    marks_load(b);
    long start = now_ms();
    cpu_boost(1);
    layout();
    r.loc = doc_locate((struct anchor){b->unit, b->offset});
    cpu_boost(0);
    printf("ouverture de %s : mise en page et position %ld ms\n", b->title, now_ms() - start);
    draw_view();
    ui_show_clean(); // l'ouverture : un écran propre
    ui_show_wait();
    printf("ouverture : %ld ms en tout\n", now_ms() - start);
    fflush(stdout);
    save_progress(1);
    stats_start(STATS_BOOK);
    ui_double_tap(1);
    if (first && !b->reflow && reflow_possible(b)) offer_reflow();
    ui_pen_hook(pen_hook);

    int menu = 0;
    for (;;) {
        struct ui_event e;
        r.on_page = !menu;
        int type = ui_wait(&e, menu ? -1 : 0);
        if (type == UI_TIMEOUT) {
            idle();
            type = ui_wait(&e, -1);
        }
        r.on_page = 0;

        // Le clic en haut du stylet : le menu des annotations.
        if (type == UI_PEN) {
            if (e.button == 2 && !menu) pen_menu();
            continue;
        }

        // Les boutons de page : tourner (le menu ouvert : il se ferme).
        if (type == UI_BUTTON) {
            if (!e.down) continue;
            if (menu) {
                menu = 0;
                ui_double_tap(1);
                close_menu();
                continue;
            }
            turn(e.button == BUTTON_FORWARD ? 1 : -1, e.time_ms);
            continue;
        }

        if (menu) {
            if (type != UI_TAP && type != UI_SWIPE) continue;
            int action = type == UI_TAP ? reader_menu_tap(&r.menu, e.x, e.y) : READER_MENU_CLOSE;
            if (action == READER_MENU_NOTHING) continue;
            if (action == READER_MENU_LIBRARY) break;
            menu = 0;
            ui_double_tap(1);
            switch (action) {
            case READER_MENU_SIZE:
            case READER_MENU_SPACING:
                if (r.menu.size == settings.size && r.menu.spacing == settings.spacing) {
                    close_menu();
                    break;
                }
                settings.size = r.menu.size, settings.spacing = r.menu.spacing;
                relayout(e.time_ms);
                break;
            case READER_MENU_ZOOM: {
                struct ui_rect a = area();
                float before = zoom_percent();
                settings.zoom = r.menu.zoom;
                store_save();
                if (r.zoom) { // la vue garde son centre, à la nouvelle force
                    float ratio = zoom_percent() / before;
                    r.zx = (int)((r.zx + a.w / 2) * ratio) - a.w / 2;
                    r.zy = (int)((r.zy + a.h / 2) * ratio) - a.h / 2;
                    show(e.time_ms, "zoom");
                } else {
                    close_menu();
                }
                break;
            }
            case READER_MENU_LAYOUT:
                if (r.menu.layout == (b->reflow ? LAYOUT_REFLOW : LAYOUT_ORIGINAL)) close_menu();
                else switch_layout(r.menu.layout, e.time_ms);
                break;
            case READER_MENU_VIEW:
                if (r.menu.view == r.view) {
                    close_menu();
                    break;
                }
                r.view = r.menu.view;
                b->view = r.view + 1; // gardé pour ce livre
                store_save();
                r.zoom = 0, r.step = 0;
                forget_shots();
                show(e.time_ms, view_names[r.view]);
                break;
            case READER_MENU_CHAPTERS: {
                fz_location chosen;
                if (contents_screen(r.loc, &chosen)) go(chosen);
                show(now_ms(), "table des matières");
                break;
            }
            case READER_MENU_SEARCH: {
                struct found found;
                if (search_screen(&found)) {
                    go(found.loc);
                    r.found = found;
                }
                show(now_ms(), "recherche");
                break;
            }
            case READER_MENU_NOTES: {
                int chosen = notes_screen(b);
                if (chosen >= 0) go(doc_locate((struct anchor){marks[chosen].unit, marks[chosen].start}));
                forget_shots(); // une note a pu être supprimée
                show(now_ms(), "notes");
                break;
            }
            case READER_MENU_HIGHLIGHT:
                close_menu();
                pen_menu();
                break;
            case READER_MENU_LISTEN:
                close_menu();
                listen_mode();
                break;
            default:
                close_menu();
            }
            continue;
        }

        // Le doigt ne tourne jamais la page. Appui long : le menu, ou la carte d'un mot anglais. Double toucher : zoomer autour
        // du doigt, ou revenir. Zoomé, un glissé déplace la vue.
        if (type == UI_LONG_PRESS) {
            struct annot_view v = view();
            ui_double_tap(0);
            menu = dict_press(&v, e.x, e.y, r.book->title);
            if (menu) open_menu();
            else ui_double_tap(1);
        } else if (type == UI_DOUBLE_TAP) {
            if (r.zoom) {
                r.zoom = 0;
                show(e.time_ms, "dézoom");
            } else {
                zoom_in(e.x, e.y, e.time_ms);
            }
        } else if (type == UI_TAP) {
            tap_annotation(e.x, e.y);
        } else if (r.zoom && (type == UI_SWIPE || type == UI_UP)) {
            int dx = e.x - e.start_x, dy = e.y - e.start_y;
            if (abs(dx) + abs(dy) < UI_TAP_SLOP) continue;
            int zx = r.zx, zy = r.zy;
            r.zx -= dx, r.zy -= dy;
            draw_view(); // ramène la vue dans la page
            if (r.zx != zx || r.zy != zy) show(e.time_ms, "déplacement");
        }
    }

    ui_pen_hook(NULL);
    ui_double_tap(0);
    stats_active();
    stats_save();
    save_progress(1);
    forget_shots();
}
