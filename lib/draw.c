#include "draw.h"

#include <stdlib.h>

#include "image.h"
#include "display.h"
#include "screen.h"

// Un pixel de la moyenne du bloc [x0, x1) x [y0, y1) de l'image.
static uint32_t average(const uint8_t *rgb, int width, int x0, int x1, int y0, int y1) {
    unsigned r = 0, g = 0, b = 0, n = 0;
    for (int y = y0; y < y1; y++) {
        const uint8_t *p = &rgb[((size_t)y * width + x0) * 3];
        for (int x = x0; x < x1; x++, p += 3) r += p[0], g += p[1], b += p[2], n++;
    }
    if (n == 0) return WHITE;
    return RGB(r / n, g / n, b / n);
}

struct ui_rect draw_image_into(uint32_t *pixels, int stride, struct ui_rect r, const uint8_t *rgb, int width,
                               int height, int mode) {
    if (r.w <= 0 || r.h <= 0 || width <= 0 || height <= 0) return (struct ui_rect){r.x, r.y, 0, 0};
    // La partie de l'image montrée (crop) et la zone de l'écran couverte (out).
    int crop_x = 0, crop_y = 0, crop_w = width, crop_h = height;
    struct ui_rect out = r;
    int wider = (long)width * r.h > (long)height * r.w; // l'image est plus large que r, en proportion
    if (mode == DRAW_FIT) {
        if (wider) out.h = (int)((long)height * r.w / width), out.y = r.y + (r.h - out.h) / 2;
        else out.w = (int)((long)width * r.h / height), out.x = r.x + (r.w - out.w) / 2;
    } else {
        if (wider) crop_w = (int)((long)height * r.w / r.h), crop_x = (width - crop_w) / 2;
        else crop_h = (int)((long)width * r.h / r.w), crop_y = (height - crop_h) / 2;
    }
    if (out.w <= 0 || out.h <= 0) return out;

    // Pour chaque colonne : le pixel source de gauche et le poids du suivant (sur 256), en virgule fixe.
    int *columns = malloc(out.w * 2 * sizeof *columns);
    if (!columns) return out;
    int shrink = crop_w >= 2 * out.w; // beaucoup plus petite : la moyenne de chaque bloc
    // Seulement ce qui tombe dans l'écran (une image agrandie, zoomée, en dépasse beaucoup).
    int x_from = out.x < 0 ? -out.x : 0, x_to = out.w < screen.width - out.x ? out.w : screen.width - out.x;
    int y_from = out.y < 0 ? -out.y : 0, y_to = out.h < screen.height - out.y ? out.h : screen.height - out.y;
    for (int x = 0; x < out.w; x++) {
        // Sur 64 bits : sur la liseuse, long n'en a que 32 (une grande image agrandie dépasserait).
        long long fx = ((2LL * x + 1) * crop_w * 256) / (2LL * out.w) - 128; // le centre du pixel, en 1/256
        if (fx < 0) fx = 0;
        int sx = (int)(fx >> 8);
        if (sx >= crop_w - 1) sx = crop_w - 1, fx = (long long)sx << 8;
        columns[2 * x] = crop_x + sx;
        columns[2 * x + 1] = (int)(fx & 255);
    }
    for (int y = y_from; y < y_to; y++) {
        int sy_screen = out.y + y;
        if (sy_screen < 0 || sy_screen >= screen.height) continue;
        uint32_t *row = &pixels[(size_t)sy_screen * stride];
        if (shrink) {
            int y0 = crop_y + (int)((long)y * crop_h / out.h), y1 = crop_y + (int)((long)(y + 1) * crop_h / out.h);
            for (int x = x_from; x < x_to; x++) {
                int sx = out.x + x;
                int x0 = crop_x + (int)((long)x * crop_w / out.w), x1 = crop_x + (int)((long)(x + 1) * crop_w / out.w);
                row[sx] = average(rgb, width, x0, x1 > x0 ? x1 : x0 + 1, y0, y1 > y0 ? y1 : y0 + 1);
            }
            continue;
        }
        long long fy = ((2LL * y + 1) * crop_h * 256) / (2LL * out.h) - 128;
        if (fy < 0) fy = 0;
        int sy = (int)(fy >> 8), wy = (int)(fy & 255);
        if (sy >= crop_h - 1) sy = crop_h - 1, wy = 0;
        const uint8_t *top = &rgb[(size_t)(crop_y + sy) * width * 3];
        const uint8_t *bottom = sy + 1 < crop_h ? top + (size_t)width * 3 : top;
        for (int x = x_from; x < x_to; x++) {
            int sx = out.x + x;
            int c = columns[2 * x], wx = columns[2 * x + 1];
            int next = c + 1 < width ? 3 : 0;
            const uint8_t *a = &top[c * 3], *b = &bottom[c * 3];
            int v[3];
            for (int k = 0; k < 3; k++) {
                int upper = a[k] * (256 - wx) + a[k + next] * wx;
                int lower = b[k] * (256 - wx) + b[k + next] * wx;
                v[k] = (upper * (256 - wy) + lower * wy) >> 16;
            }
            row[sx] = RGB(v[0], v[1], v[2]);
        }
    }
    free(columns);
    return out;
}

struct ui_rect draw_image(struct ui_rect r, const uint8_t *rgb, int width, int height, int mode) {
    return draw_image_into(screen.pixels, screen.pixels_per_line, r, rgb, width, height, mode);
}

void draw_cover(struct ui_rect r, const char *path, const char *title) {
    int width, height;
    uint8_t *rgb = path && path[0] ? image_load(path, &width, &height) : NULL;
    ui_fill(r, WHITE);
    if (rgb) {
        draw_image(r, rgb, width, height, DRAW_FILL);
        image_free(rgb);
        display_prepare(r.x, r.y, r.w, r.h);
        ui_frame(r, 2, BLACK);
        return;
    }
    // Pas d'image : le titre, au milieu d'un cadre.
    ui_frame(r, 2, BLACK);
    ui_text_wrap(ui_inset(r, 24), title ? title : "", UI_TEXT_SMALL, 1, 0, BLACK);
}
