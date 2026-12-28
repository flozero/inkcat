#include "widget.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "display.h"
#include "lang.h"
#include "weather.h"
#include "weather_icons.h"

#define ICON_SIZE 120
#define TEMP_SIZE 96
#define LINE_GAP 14 // entre les deux lignes de droite
#define POLL_MS 1000 // pendant une mise à jour en fond : on regarde chaque seconde si elle a fini

static struct place place;
static struct forecast forecast;
static int have_place, have_forecast;
static char drawn_age[32]; // l'âge affiché (pour redessiner quand il change)

struct ui_rect widget_rect(void) {
    return (struct ui_rect){UI_MARGIN, UI_STATUS_HEIGHT + UI_GAP, screen.width - 2 * UI_MARGIN, WIDGET_HEIGHT};
}

void widget_load(void) {
    weather_load(&place, &forecast);
    have_place = place.name[0] != 0;
    have_forecast = forecast.updated != 0;
    weather_refresh_start(have_forecast ? &forecast : NULL, 0);
}

// Un petit chevron ⌄ après la ville : on peut en changer.
static void chevron(int x, int y) {
    ui_line(x - 10, y - 6, x, y + 4, UI_STROKE, BLACK);
    ui_line(x, y + 4, x + 10, y - 6, UI_STROKE, BLACK);
}

// Pas encore de données : pourquoi, en deux lignes à droite d'une icône de nuage.
static void draw_empty(struct ui_rect r) {
    weather_icon(r.x + ICON_SIZE / 2, r.y + r.h / 2, ICON_SIZE, 3, 1);
    const char *hint = !have_place && !weather_refreshing() ? tr("Tap to choose a city")
                       : weather_refreshing()               ? tr("Loading…")
                                                            : tr("Waiting for Wi-Fi");
    int x = r.x + ICON_SIZE + 2 * UI_GAP, y = r.y + (r.h - UI_TEXT - LINE_GAP - UI_TEXT_SMALL) / 2;
    ui_text(x, y, tr("No weather yet"), UI_TEXT, 1, BLACK);
    ui_text(x, y + UI_TEXT + LINE_GAP, hint, UI_TEXT_SMALL, 0, BLACK);
}

void widget_draw(void) {
    struct ui_rect r = widget_rect();
    ui_fill(r, WHITE);
    ui_pressable_as(r, ui_inset(r, -UI_GAP / 2), UI_RADIUS);
    drawn_age[0] = 0;
    if (!have_forecast) {
        draw_empty(r);
        return;
    }
    const struct forecast *f = &forecast;
    weather_icon(r.x + ICON_SIZE / 2, r.y + r.h / 2, ICON_SIZE, f->code, f->day);
    char temperature[16], line[200], high[16], low[16];
    weather_degrees(temperature, sizeof temperature, f->temperature);
    int x = r.x + ICON_SIZE + UI_GAP;
    ui_text(x, r.y + (r.h - TEMP_SIZE) / 2 - 7, temperature, TEMP_SIZE, 1, BLACK);
    x += ui_text_width(temperature, TEMP_SIZE, 1) + 2 * UI_GAP;

    // À droite : le temps en mots, puis « H 11°   L 8°   Paris ⌄ » et l'âge des données.
    int width = r.x + r.w - x, y = r.y + (r.h - UI_TEXT - LINE_GAP - UI_TEXT_SMALL) / 2;
    ui_text_fit(x, y, width, weather_condition(f->code), UI_TEXT, 1, BLACK);
    y += UI_TEXT + LINE_GAP;
    int today = forecast_first_day(f);
    if (today < f->day_count) {
        snprintf(line, sizeof line, "H %s   L %s   %s", weather_degrees(high, sizeof high, f->days[today].high),
                 weather_degrees(low, sizeof low, f->days[today].low), place.name);
    } else {
        snprintf(line, sizeof line, "%s", place.name);
    }
    weather_age(drawn_age, sizeof drawn_age, f->updated);
    int age = drawn_age[0] ? ui_text_width(drawn_age, UI_TEXT_SMALL, 0) + UI_GAP : 0;
    int shown = ui_text_width(line, UI_TEXT_SMALL, 0), room = width - 40 - age;
    if (shown > room) shown = room;
    ui_text_fit(x, y, room, line, UI_TEXT_SMALL, 0, BLACK);
    chevron(x + shown + 24, y + UI_TEXT_SMALL / 2 + 2);
    if (age) ui_text(x + shown + 24 + UI_GAP, y, drawn_age, UI_TEXT_SMALL, 0, BLACK);
}

// Les données ont changé : la zone est réaffichée comme un nouvel écran (GLR16, sans la trace de l'ancien).
static void show(void) {
    struct ui_rect r = widget_rect();
    display_show_screen(r.x, r.y, r.w, r.h);
}

int widget_tick(int max) {
    if (weather_refresh_poll()) {
        widget_load();
        widget_draw();
        show();
    } else {
        int was = weather_refreshing();
        weather_refresh_start(have_forecast ? &forecast : NULL, 0); // vieilles depuis le dernier tour
        char age[32];
        weather_age(age, sizeof age, forecast.updated);
        if (have_forecast ? strcmp(age, drawn_age) != 0 : was != weather_refreshing()) {
            widget_draw();
            show();
        }
    }
    return weather_refreshing() && max > POLL_MS ? POLL_MS : max;
}

// ---------------------------------------------------------------------------
// La fenêtre
// ---------------------------------------------------------------------------

#define PAD UI_PAD
#define UNIT_WIDTH 160

struct panel {
    struct ui_rect box, area, location, units[2], open;
};

static struct panel layout(void) {
    struct panel p;
    int top = UI_STATUS_HEIGHT + UI_GAP / 2;
    int height = PAD + UI_TEXT_TITLE + UI_GAP / 2 + 2 * UI_TOUCH + UI_GAP / 2 + UI_GAP + UI_BUTTON_HEIGHT + PAD;
    p.box = (struct ui_rect){UI_MODAL_SIDE, top, UI_MODAL_WIDTH, height};
    p.area = (struct ui_rect){p.box.x, p.box.y, p.box.w + UI_SHADOW, p.box.h + UI_SHADOW};
    int x = p.box.x + PAD, w = p.box.w - 2 * PAD, y = p.box.y + PAD + UI_TEXT_TITLE + UI_GAP / 2;
    p.location = (struct ui_rect){x, y, w, UI_TOUCH};
    y += UI_TOUCH + UI_GAP / 2;
    for (int i = 0; i < 2; i++)
        p.units[i] = (struct ui_rect){x + w - (2 - i) * UNIT_WIDTH - (1 - i) * UI_GAP / 2, y, UNIT_WIDTH, UI_TOUCH};
    y += UI_TOUCH + UI_GAP;
    p.open = (struct ui_rect){x, y, w, UI_BUTTON_HEIGHT};
    return p;
}

// « Location », et la ville à droite avec une flèche › : la toucher ouvre la recherche.
static void draw_location(const struct panel *p) {
    struct ui_rect r = p->location;
    ui_fill(r, WHITE);
    int y = r.y + (r.h - UI_TEXT) / 2;
    ui_text(r.x, y, tr("Location"), UI_TEXT, 0, BLACK);
    const char *name = have_place ? place.name : tr("Choose");
    int label = ui_text_width(tr("Location"), UI_TEXT, 0) + UI_GAP;
    int width = ui_text_width(name, UI_TEXT, 1), room = r.w - label - 40;
    if (width > room) width = room;
    int x = r.x + r.w - 40 - width;
    ui_text_fit(x, y, width, name, UI_TEXT, 1, BLACK);
    ui_chevron(r);
    ui_fill((struct ui_rect){r.x, r.y + r.h - UI_HAIRLINE, r.w, UI_HAIRLINE}, BLACK);
    ui_pressable_row(r);
}

static void draw_units(const struct panel *p) {
    struct ui_rect row = {p->location.x, p->units[0].y, p->location.w, UI_TOUCH};
    ui_fill(row, WHITE);
    ui_text(row.x, row.y + (row.h - UI_TEXT) / 2, tr("Units"), UI_TEXT, 0, BLACK);
    ui_option(p->units[0], "°C", !weather_fahrenheit());
    ui_option(p->units[1], "°F", weather_fahrenheit());
}

int widget_panel(void (*redraw)(void)) {
    struct panel p = layout();
    uint32_t *under = ui_save(p.area);
    ui_modal(p.box);
    ui_modal_header(p.box, tr("Weather"), NULL, 0);
    draw_location(&p);
    draw_units(&p);
    ui_button(p.open, tr("Open Weather"), UI_PLAIN);
    ui_show(p.area);

    int changed = 0, result = 0;
    for (;;) {
        struct ui_event e;
        int type = ui_wait(&e, -1);
        if (type == UI_HOME || (type == UI_BUTTON && e.down)) break;
        if (type != UI_TAP) continue;
        if (!ui_inside(p.box, e.x, e.y)) break; // à côté : fermer
        if (ui_inside(p.open, e.x, e.y)) {
            result = 1;
            break;
        }
        for (int i = 0; i < 2; i++) {
            if (!ui_inside(p.units[i], e.x, e.y) || weather_fahrenheit() == i) continue;
            weather_set_fahrenheit(i);
            changed = 1;
            draw_units(&p);
            ui_show(p.units[0]);
            ui_show(p.units[1]);
        }
        if (ui_inside(p.location, e.x, e.y)) {
            int chosen = weather_choose_city(&place);
            if (chosen < 0) continue; // le clavier fermé : la fenêtre est revenue
            free(under);
            if (chosen == 1) {
                have_forecast = 0;
                weather_refresh_start(NULL, 1);
            }
            widget_load();
            redraw();
            ui_show_open(); // après le clavier et la liste : sans leurs traces, comme au retour d'une app
            return 0;
        }
    }
    if (result) {
        free(under);
        return 1; // l'app recouvre tout
    }
    if (under) ui_restore(p.area, under);
    free(under);
    if (changed) widget_draw();
    ui_show(p.area);
    return 0;
}
