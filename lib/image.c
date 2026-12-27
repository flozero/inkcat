#include "image.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "webp/decode.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_PNM  // les couvertures des livres, en gris (.pgm)
#define STBI_NO_HDR    // pas besoin des images HDR, ni de la bibliothèque math (pow)
#define STBI_NO_LINEAR
#include "../third_party/stb_image.h"

#define WEBP_HEAD 4096       // l'en-tête d'un WebP (sa taille) tient dans les premiers octets
#define WEBP_MAX (40 << 20)  // un fichier WebP, au plus

// Lit au plus max octets du fichier (tout si max vaut 0). Rend les octets (à libérer), NULL si erreur.
static uint8_t *read_file(const char *path, size_t max, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long length = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (length <= 0 || length > WEBP_MAX) {
        fclose(f);
        return NULL;
    }
    size_t want = max && (size_t)length > max ? max : (size_t)length;
    uint8_t *data = malloc(want);
    *size = data ? fread(data, 1, want, f) : 0;
    fclose(f);
    if (data && *size != want) {
        free(data);
        return NULL;
    }
    return data;
}

// 1 si le fichier est un WebP (« RIFF », la taille, « WEBP »).
static int is_webp(const char *path) {
    unsigned char head[12];
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    size_t n = fread(head, 1, sizeof head, f);
    fclose(f);
    return n == sizeof head && !memcmp(head, "RIFF", 4) && !memcmp(head + 8, "WEBP", 4);
}

int image_size(const char *path, int *width, int *height) {
    if (!is_webp(path)) {
        int channels;
        return stbi_info(path, width, height, &channels);
    }
    size_t size;
    uint8_t *data = read_file(path, WEBP_HEAD, &size);
    int ok = data && WebPGetInfo(data, size, width, height);
    free(data);
    return ok;
}

uint8_t *image_load(const char *path, int *width, int *height) {
    if (!is_webp(path)) {
        int channels;
        uint8_t *rgb = stbi_load(path, width, height, &channels, 3);
        if (!rgb) fprintf(stderr, "%s : %s\n", path, stbi_failure_reason());
        return rgb;
    }
    // Décodé dans notre propre mémoire (malloc) : image_free la libère comme celles de stb_image.
    size_t size;
    uint8_t *data = read_file(path, 0, &size), *rgb = NULL;
    if (data && WebPGetInfo(data, size, width, height) && *width > 0 && *height > 0) {
        size_t bytes = (size_t)*width * *height * 3;
        rgb = malloc(bytes);
        if (rgb && !WebPDecodeRGBInto(data, size, rgb, bytes, *width * 3)) {
            free(rgb);
            rgb = NULL;
        }
    }
    free(data);
    if (!rgb) fprintf(stderr, "%s : WebP illisible\n", path);
    return rgb;
}

void image_free(uint8_t *rgb) {
    stbi_image_free(rgb);
}
