#include "weather_icons.h"

#include <math.h>

#include "lang.h"
#include "ui.h"

// Les icônes sont pensées dans un carré de 100 unités, centré en (0, 0), y vers le bas.
// k : les pixels par unité, t : l'épaisseur des traits (en pixels).
static int ox, oy, t;
static float k;
#define X(u) (ox + (int)lroundf((u) * k))
#define Y(u) (oy + (int)lroundf((u) * k))
#define L(u) ((int)lroundf((u) * k))

// Un soleil : un rond et huit rayons, centré en (x, y), s : sa taille (1 : rayons jusqu'à 38).
// first : le premier rayon dessiné (0 à droite, puis dans le sens des aiguilles) ; 3 : sans ceux
// de droite et du bas, qu'un nuage devant cacherait mal.
static void sun(float x, float y, float s, int first) {
    ui_circle(X(x), Y(y), L(18 * s), t, BLACK);
    for (int i = first; i < 8; i++) {
        float a = i * (float)M_PI / 4, c = cosf(a), d = sinf(a);
        ui_line(X(x + 28 * s * c), Y(y + 28 * s * d), X(x + 38 * s * c), Y(y + 38 * s * d), t, BLACK);
    }
}

// Un croissant de lune, en trait : un rond (rayon 30 × s) moins un autre, décalé en haut à droite.
static void moon(float x, float y, float s) {
    int cx = X(x), cy = Y(y), r = L(30 * s);
    int bx = X(x + 15 * s), by = Y(y - 13 * s), br = L(25 * s); // celui qui creuse
    for (int py = cy - r; py <= cy + r; py++) {
        for (int px = cx - r; px <= cx + r; px++) {
            float d = hypotf(px - cx, py - cy), e = hypotf(px - bx, py - by);
            if (d > r + 0.5f || e < br - 0.5f) continue; // hors du croissant
            if (d > r - t + 0.5f || e < br + t - 0.5f) ui_fill((struct ui_rect){px, py, 1, 1}, BLACK);
        }
    }
}

// Un nuage en trait, centré en (x, y), s : sa taille (1 : 100 unités de large, 64 de haut).
// Dessiné plein en noir, puis en blanc un peu plus petit : il cache ce qui est derrière.
static void cloud(float x, float y, float s) {
    for (int pass = 0; pass < 2; pass++) {
        uint32_t color = pass ? WHITE : BLACK;
        int d = pass ? t : 0;
        ui_circle(X(x - 28 * s), Y(y + 10 * s), L(22 * s) - d, 0, color);
        ui_circle(X(x + 1 * s), Y(y - 3 * s), L(29 * s) - d, 0, color);
        ui_circle(X(x + 30 * s), Y(y + 12 * s), L(20 * s) - d, 0, color);
        // Le bas, plat : entre le centre du rond de gauche et celui de droite (les ronds font les bouts).
        int left = X(x - 28 * s), right = X(x + 30 * s), bottom = Y(y + 32 * s) - d;
        ui_fill((struct ui_rect){left, Y(y + 8 * s), right - left, bottom - Y(y + 8 * s) + 1}, color);
    }
}

// Des gouttes : des traits penchés sous le nuage.
static void drops(int count, float length) {
    for (int i = 0; i < count; i++) {
        float x = -20 + i * 40.0f / (count - 1) + 4, y = 22 + (i % 2) * 8;
        ui_line(X(x), Y(y), X(x - length / 2), Y(y + length), t, BLACK);
    }
}

// Un flocon à six branches en (x, y).
static void flake(float x, float y) {
    int w = t * 3 / 4 > 2 ? t * 3 / 4 : 2;
    for (int i = 0; i < 3; i++) {
        float a = i * (float)M_PI / 3 + (float)M_PI / 2, c = 9 * cosf(a), d = 9 * sinf(a);
        ui_line(X(x - c), Y(y - d), X(x + c), Y(y + d), w, BLACK);
    }
}

enum { CLEAR, PARTLY, CLOUDY, FOG, DRIZZLE, RAIN, SNOW, STORM };

static int kind(int code) {
    if (code == 0) return CLEAR;
    if (code <= 2) return PARTLY;
    if (code == 3) return CLOUDY;
    if (code == 45 || code == 48) return FOG;
    if (code >= 51 && code <= 57) return DRIZZLE;
    if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return RAIN;
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return SNOW;
    if (code >= 95) return STORM;
    return CLOUDY;
}

void weather_icon(int cx, int cy, int size, int code, int day) {
    ox = cx, oy = cy, k = size / 100.0f;
    t = (int)lroundf(4.5f * k);
    if (t < 3) t = 3;
    switch (kind(code)) {
    case CLEAR:
        if (day) sun(0, 0, 1.15f, 0);
        else moon(-2, 2, 1.3f);
        break;
    case PARTLY:
        if (day) sun(-16, -14, 0.8f, 3);
        else moon(-14, -14, 0.85f);
        cloud(8, 14, 0.8f);
        break;
    case CLOUDY:
        cloud(0, 2, 1);
        break;
    case FOG:
        cloud(0, -14, 0.9f);
        ui_line(X(-40), Y(28), X(30), Y(28), t, BLACK);
        ui_line(X(-28), Y(42), X(42), Y(42), t, BLACK);
        break;
    case DRIZZLE:
        cloud(0, -14, 0.9f);
        drops(3, 9);
        break;
    case RAIN:
        cloud(0, -14, 0.9f);
        drops(3, 18);
        break;
    case SNOW:
        cloud(0, -14, 0.9f);
        flake(-20, 30);
        flake(2, 40);
        flake(24, 30);
        break;
    case STORM: {
        cloud(0, -16, 0.9f);
        int bolt[] = {X(4), Y(16), X(-12), Y(36), X(-1), Y(36), X(-8), Y(52), X(14), Y(28), X(3), Y(28), X(11), Y(16)};
        ui_polygon(bolt, 7, BLACK);
        break;
    }
    }
}

const char *weather_condition(int code) {
    switch (code) {
    case 0: return tr("Clear");
    case 1: return tr("Mainly clear");
    case 2: return tr("Partly cloudy");
    case 3: return tr("Overcast");
    case 45: return tr("Fog");
    case 48: return tr("Freezing fog");
    case 51: return tr("Light drizzle");
    case 53: return tr("Drizzle");
    case 55: return tr("Heavy drizzle");
    case 56: case 57: return tr("Freezing drizzle");
    case 61: return tr("Light rain");
    case 63: return tr("Rain");
    case 65: return tr("Heavy rain");
    case 66: case 67: return tr("Freezing rain");
    case 71: return tr("Light snow");
    case 73: return tr("Snow");
    case 75: return tr("Heavy snow");
    case 77: return tr("Snow grains");
    case 80: return tr("Light showers");
    case 81: return tr("Showers");
    case 82: return tr("Heavy showers");
    case 85: return tr("Snow showers");
    case 86: return tr("Heavy snow showers");
    case 95: return tr("Thunderstorm");
    case 96: case 99: return tr("Thunderstorm with hail");
    }
    return tr("Cloudy");
}
