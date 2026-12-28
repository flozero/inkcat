// L'image de l'écran de veille : le chat, ou une image du dossier Sleep de la mémoire (à côté de Books), mise là depuis un
// téléphone (Files → From phone) ou par USB. Le choix : Settings → Sleep (« sleep_image » : le nom du fichier).
#pragma once
#include <stddef.h>

// Le dossier Sleep. Rend out.
char *sleep_image_folder(char *out, size_t size);
// Le nom du fichier choisi, "" pour le chat. Rend out.
char *sleep_image_name(char *out, size_t size);
// Le fichier choisi, s'il est là et lisible : 1, sinon 0 (le chat).
int sleep_image_path(char *out, size_t size);
void sleep_image_choose(const char *name); // "" : le chat

// 1 si path est une image qu'on peut montrer (pas trop grande pour la mémoire).
int sleep_image_ok(const char *path);
