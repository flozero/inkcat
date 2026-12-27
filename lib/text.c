#include "text.h"

#include <stdio.h>
#include <stdlib.h>

#include "screen.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb_truetype.h"

static stbtt_fontinfo fonts[2];   // TEXT_REGULAR, TEXT_BOLD
static stbtt_fontinfo *current_font = &fonts[TEXT_REGULAR];
#define font (*current_font)

void text_set_font(int which) {
    current_font = &fonts[which == TEXT_BOLD && fonts[TEXT_BOLD].data ? TEXT_BOLD : TEXT_REGULAR];
}

int text_load(int which, const char *font_path) {
    FILE *f = fopen(font_path, "rb");
    if (!f) {
        perror(font_path);
        return -1;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *font_data = malloc(size);
    if (!font_data || fread(font_data, 1, size, f) != (size_t)size) {
        fclose(f);
        fprintf(stderr, "%s : lecture impossible\n", font_path);
        return -1;
    }
    fclose(f);
    if (!stbtt_InitFont(&fonts[which], font_data, stbtt_GetFontOffsetForIndex(font_data, 0))) {
        fprintf(stderr, "%s : police illisible\n", font_path);
        return -1;
    }
    return 0;
}

// Lit le caractère suivant d'un texte UTF-8 (1 à 4 octets) et avance dans le texte.
static int next_char(const char **text) {
    const unsigned char *p = (const unsigned char *)*text;
    int c = *p++;
    int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (extra) c &= 0x3F >> extra;
    while (extra-- > 0 && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 0x3F);
    *text = (const char *)p;
    return c;
}

int text_width(const char *text, int size) {
    float scale = stbtt_ScaleForPixelHeight(&font, size);
    float x = 0;
    int previous = 0;
    while (*text) {
        int c = next_char(&text);
        int advance, left_bearing;
        stbtt_GetCodepointHMetrics(&font, c, &advance, &left_bearing);
        if (previous) x += scale * stbtt_GetCodepointKernAdvance(&font, previous, c);
        x += scale * advance;
        previous = c;
    }
    return (int)(x + 0.5f);
}

#define SHARP_COVERAGE 80 // tracé net : un point couvert à plus de 80/255 prend la couleur (plus épais qu'à 128)

static int sharp;

void text_set_sharp(int on) {
    sharp = on;
}

// Mélange la couleur au pixel existant, selon la couverture du caractère (0 à 255) : bords lisses.
static void blend(int x, int y, uint32_t color, int coverage) {
    if (sharp) coverage = coverage > SHARP_COVERAGE ? 255 : 0;
    if (x < 0 || y < 0 || x >= screen.width || y >= screen.height || coverage == 0) return;
    uint32_t *pixel = &screen.pixels[y * screen.pixels_per_line + x];
    uint32_t mixed = 0xFF000000;
    for (int shift = 0; shift <= 16; shift += 8) {
        int under = (*pixel >> shift) & 0xFF, over = (color >> shift) & 0xFF;
        mixed |= (uint32_t)((under * (255 - coverage) + over * coverage) / 255) << shift;
    }
    *pixel = mixed;
}

void text_draw(int x, int y, const char *text, int size, uint32_t color) {
    float scale = stbtt_ScaleForPixelHeight(&font, size);
    int ascent;
    stbtt_GetFontVMetrics(&font, &ascent, NULL, NULL);
    int baseline = y + (int)(ascent * scale);
    float pen = x;
    int previous = 0;
    while (*text) {
        int c = next_char(&text);
        if (previous) pen += scale * stbtt_GetCodepointKernAdvance(&font, previous, c);
        int width, height, left, top;
        unsigned char *glyph = stbtt_GetCodepointBitmap(&font, scale, scale, c, &width, &height, &left, &top);
        for (int gy = 0; gy < height; gy++) {
            for (int gx = 0; gx < width; gx++) {
                blend((int)pen + left + gx, baseline + top + gy, color, glyph[gy * width + gx]);
            }
        }
        stbtt_FreeBitmap(glyph, NULL);
        int advance, left_bearing;
        stbtt_GetCodepointHMetrics(&font, c, &advance, &left_bearing);
        pen += scale * advance;
        previous = c;
    }
}
