// Lire un fichier (tout son texte, ou son JSON), écrire du JSON.
#pragma once
#include "cJSON.h"

// Tout le fichier, terminé par un 0 (à libérer), ou NULL.
char *file_read_all(const char *path);
// Pareil, avec sa taille (sans ce 0) : pour un fichier qui n'est pas du texte.
char *file_read(const char *path, size_t *size);

// Le JSON du fichier (à libérer avec cJSON_Delete), ou NULL s'il manque ou n'est pas du JSON.
cJSON *json_read(const char *path);

// Écrit root dans le fichier (à côté, puis renommé : jamais à moitié) et le libère. 0 si ok.
int json_write(const char *path, cJSON *root);

// Le texte du champ name de object, ou "" s'il n'y en a pas.
const char *json_text(const cJSON *object, const char *name);

// Le nombre du champ name de object, ou 0 s'il n'y en a pas.
double json_number(const cJSON *object, const char *name);
