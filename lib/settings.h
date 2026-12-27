// Les réglages partagés par toutes les apps : data/system/settings.json, par exemple
//   { "swap_buttons": false, "brightness": 40, "warmth": 3, "auto_warmth": false, "display": "best", "colour": "auto" }
// Chaque écriture garde les autres réglages du fichier. start.sh relit l'éclairage au démarrage.
#pragma once
#include "cJSON.h"

// Le chemin du fichier (data/system/settings.json). Rend out.
char *settings_path(char *out, int size);

// Le fichier lu (NULL s'il manque ou n'est pas du JSON) ; à libérer avec cJSON_Delete.
cJSON *settings_read(void);

// Change un réglage (un oui/non, un nombre, un mot) et écrit le fichier.
void settings_set_bool(const char *key, int on);
void settings_set_number(const char *key, int value);
void settings_set_string(const char *key, const char *value);

// Une app éteinte dans Settings → Apps (« hide_games »: true ; program : son nom dans bin/) : l'accueil ne la montre plus.
// Ses données restent.
int app_hidden(const char *program);
void app_hide(const char *program, int hidden);
