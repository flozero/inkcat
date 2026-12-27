// Les images JPG, PNG et PGM (en gris), décodées par stb_image, et WebP, par libwebp (son décodeur).
// Les pixels sont en RGB : 3 octets par pixel, ligne après ligne.
#pragma once
#include <stdint.h>

// Lit juste l'en-tête, pour connaître la taille. 1 si ok, 0 si ce n'est pas une image lisible.
int image_size(const char *path, int *width, int *height);

// Décode toute l'image. NULL si erreur (message affiché). À libérer avec image_free().
uint8_t *image_load(const char *path, int *width, int *height);

void image_free(uint8_t *rgb);
